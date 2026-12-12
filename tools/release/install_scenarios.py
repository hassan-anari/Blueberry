#!/usr/bin/env python3
"""PH09-REL-I01 installation / upgrade / interruption / rollback / uninstall scenarios against REAL built bundles.

usage: install_scenarios.py --bundle-n DIR --bundle-n1 DIR --tamper DIR --work DIR --report FILE [--gui]

Runs every scenario in an isolated per-user root (LOCALAPPDATA on Windows, XDG_DATA_HOME elsewhere) so the runner's
own profile is never touched (the HKCU uninstall entry is the one real per-user registry write; it is removed by the
uninstall scenarios). --gui (Windows runner only) additionally starts the real native UI through the launcher: the
first run creates real user data, and an upgrade's trial is confirmed by the app's own first-idle health check
(CR-003 step 8) — not by this script. Without --gui those steps are reported NOT RUN, never PASS.
Exit 1 when any check FAILs. Report: JSON list of checks {id, result, detail}."""
import argparse, hashlib, json, os, shutil, subprocess, sys, time

WIN = os.name == "nt"
EXE = ".exe" if WIN else ""
CHECKS = []


def check(cid, ok, detail="", result=None):
    r = result or ("PASS" if ok else "FAIL")
    CHECKS.append({"id": cid, "result": r, "detail": detail})
    print(f"[{r}] {cid}: {detail}", flush=True)
    return ok


def not_run(cid, why):
    CHECKS.append({"id": cid, "result": "NOT RUN", "detail": why})
    print(f"[NOT RUN] {cid}: {why}", flush=True)


class Env:
    def __init__(self, work, name):
        self.base = os.path.join(work, name)
        if os.path.exists(self.base):
            shutil.rmtree(self.base, ignore_errors=True)
        self.lad = os.path.join(self.base, "LocalAppData")
        os.makedirs(self.lad)
        self.env = dict(os.environ)
        self.env.pop("BBF_CRASH_AT", None)
        if WIN:
            self.env["LOCALAPPDATA"] = self.lad
            self.prefix = os.path.join(self.lad, "Programs", "Blueberry")
            self.data = os.path.join(self.lad, "Blueberry")
        else:
            self.env["XDG_DATA_HOME"] = self.lad
            self.prefix = os.path.join(self.lad, "Programs", "Blueberry")
            self.data = os.path.join(self.lad, "blueberry")

    def run(self, exe, *args, crash=None, timeout=180, env_extra=None):
        e = dict(self.env)
        if crash:
            e["BBF_CRASH_AT"] = crash
        if env_extra:
            e.update(env_extra)
        # output through a file, not a pipe: a detached child (uninstall's self-relaunch) must not keep this call
        # waiting on an inherited pipe while its parent stays unreaped
        of = os.path.join(self.base, "last-output.txt")
        try:
            with open(of, "wb") as fo:
                p = subprocess.run([exe] + list(args), env=e, stdout=fo, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL, timeout=timeout)
            out = open(of, "rb").read().decode("utf-8", "replace")
            code = p.returncode
        except (FileNotFoundError, OSError) as x:
            out, code = f"cannot start {exe}: {x}\n", 127
        except subprocess.TimeoutExpired:
            out, code = f"timeout after {timeout}s\n", 124
        with open(os.path.join(self.base, "commands.log"), "a", encoding="utf-8") as f:
            f.write(f"$ {os.path.basename(exe)} {' '.join(args)}{' [BBF_CRASH_AT=' + crash + ']' if crash else ''}\n{out}exit={code}\n\n")
        return code, out

    def setup(self, bundle, *args, **kw):
        return self.run(os.path.join(bundle, "blueberry-setup" + EXE), *args, **kw)

    def installed_setup(self, *args, **kw):
        return self.run(os.path.join(self.prefix, "blueberry-setup" + EXE), *args, **kw)

    def launcher(self, *args, **kw):
        return self.run(os.path.join(self.prefix, "blueberry-launcher" + EXE), "--wait-child", "--", *args, **kw)

    def status(self):
        rc, out = self.installed_setup("status") if os.path.exists(os.path.join(self.prefix, "blueberry-setup" + EXE)) else (1, "")
        try:
            return json.loads(out.strip().splitlines()[-1])
        except Exception:
            return {"installed": False, "raw": out}

    def activation(self):
        p = os.path.join(self.prefix, "activation.json")
        return json.load(open(p)) if os.path.exists(p) else None


def sha_tree(top, skip=()):
    out = {}
    if not os.path.isdir(top):
        return out
    for r, ds, fs in os.walk(top):
        for f in fs:
            full = os.path.join(r, f)
            rel = os.path.relpath(full, top).replace(os.sep, "/")
            if rel.split("/")[0] in skip:
                continue
            with open(full, "rb") as fh:
                out[rel] = hashlib.sha256(fh.read()).hexdigest()
    return out


def version_of(bundle):
    return json.load(open(os.path.join(bundle, "release-manifest.json")))["version"]


def reg_version():
    if not WIN:
        return None
    p = subprocess.run(["reg", "query", r"HKCU\Software\Microsoft\Windows\CurrentVersion\Uninstall\Blueberry", "/v", "DisplayVersion"],
                       capture_output=True, text=True)
    if p.returncode != 0:
        return ""
    for line in p.stdout.splitlines():
        if "DisplayVersion" in line:
            return line.split()[-1]
    return ""


def reg_location():
    if not WIN:
        return None
    p = subprocess.run(["reg", "query", r"HKCU\Software\Microsoft\Windows\CurrentVersion\Uninstall\Blueberry", "/v", "InstallLocation"],
                       capture_output=True, text=True)
    if p.returncode != 0:
        return ""
    for line in p.stdout.splitlines():
        if "InstallLocation" in line:
            return line.split("REG_SZ", 1)[-1].strip()
    return ""


class InstallLock:
    """Holds <prefix>/install.lock exclusively the way bbf_file_lock does (byte 0, length 1): stands in for an in-app
    update manager that is staging a version (PH09-REL-I02 N1)."""
    def __init__(self, prefix):
        self.path = os.path.join(prefix, "install.lock")
        self.f = None

    def __enter__(self):
        os.makedirs(os.path.dirname(self.path), exist_ok=True)
        self.f = open(self.path, "a+b")
        if WIN:
            import msvcrt
            self.f.seek(0)
            msvcrt.locking(self.f.fileno(), msvcrt.LK_NBLCK, 1)
        else:
            import fcntl
            fcntl.flock(self.f.fileno(), fcntl.LOCK_EX | fcntl.LOCK_NB)
        return self

    def __exit__(self, *exc):
        if WIN:
            import msvcrt
            self.f.seek(0)
            msvcrt.locking(self.f.fileno(), msvcrt.LK_UNLCK, 1)
        else:
            import fcntl
            fcntl.flock(self.f.fileno(), fcntl.LOCK_UN)
        self.f.close()


def make_link(target, link):
    """directory link inside an installation (junction on Windows, symlink elsewhere); False when not possible"""
    try:
        if WIN:
            r = subprocess.run(["cmd", "/c", "mklink", "/J", link, target], capture_output=True, text=True)
            return r.returncode == 0
        os.symlink(target, link, target_is_directory=True)
        return True
    except OSError:
        return False


def sleeper(directory, name="sleeper"):
    """a process whose IMAGE lives in `directory` (stands in for a running legacy launcher/app/updater there): a copy
    of the system's PING.EXE (Windows) or sleep (POSIX), running ~2 minutes; returns the Popen"""
    os.makedirs(directory, exist_ok=True)
    if WIN:
        dst = os.path.join(directory, name if name.lower().endswith(".exe") else name + ".exe")
        shutil.copyfile(os.path.join(os.environ.get("SystemRoot", r"C:\Windows"), "System32", "PING.EXE"), dst)
        args = [dst, "-n", "150", "127.0.0.1"]
    else:
        dst = os.path.join(directory, name)
        shutil.copyfile(shutil.which("sleep") or "/bin/sleep", dst)
        os.chmod(dst, 0o755)
        args = [dst, "150"]
    p = subprocess.Popen(args, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, stdin=subprocess.DEVNULL)
    time.sleep(1.0)
    return p, dst


def stop(p):
    try:
        p.kill()
        p.wait(timeout=30)
    except Exception:
        pass
    time.sleep(1.0)


def gui_session(env, until, timeout=90, settle=3):
    """Windows: start the native UI through the launcher (as a user would), wait for until(), then close it."""
    lp = os.path.join(env.prefix, "blueberry-launcher" + EXE)
    subprocess.Popen([lp], env=env.env)
    t0 = time.time()
    ok = False
    while time.time() - t0 < timeout:
        try:
            if until():
                ok = True
                break
        except Exception:
            pass
        time.sleep(1)
    time.sleep(settle)
    ps = ("$p = Get-Process blueberry -ErrorAction SilentlyContinue | Where-Object { $_.Path -like '%s*' }; "
          "foreach ($x in $p) { [void]$x.CloseMainWindow() }; Start-Sleep -Seconds 8; "
          "$p = Get-Process blueberry -ErrorAction SilentlyContinue | Where-Object { $_.Path -like '%s*' }; "
          "if ($p) { $p | Stop-Process -Force; 'forced' } else { 'closed' }") % (env.prefix, env.prefix)
    r = subprocess.run(["powershell", "-NoProfile", "-Command", ps], capture_output=True, text=True)
    return ok, time.time() - t0, (r.stdout or "").strip()


def seed_user_data(env):
    fx = os.path.join(env.data, "user", "ph09-fixture-workspace")
    os.makedirs(fx, exist_ok=True)
    files = {"project.json": json.dumps({"fixture": "PH09-REL-I01", "title": "پروژه آزمایشی / test project"}, ensure_ascii=False),
             "notes.txt": "fixture user data that every supported upgrade must preserve\n",
             "media/clip-reference.bin": os.urandom(0) + bytes(range(256)) * 64}
    for rel, data in files.items():
        p = os.path.join(fx, rel)
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, "wb") as f:
            f.write(data.encode("utf-8") if isinstance(data, str) else data)
    return sha_tree(fx)


def fixture_hashes(env):
    return sha_tree(os.path.join(env.data, "user", "ph09-fixture-workspace"))


def data_kept(before, env, label):
    after = sha_tree(env.data, skip=("temp", "cache", "logs"))
    missing = sorted(k for k in before if k not in after)
    changed = sorted(k for k in before if k in after and before[k] != after[k])
    return missing, changed


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--bundle-n", required=True)
    ap.add_argument("--bundle-n1", required=True)
    ap.add_argument("--tamper", required=True)
    ap.add_argument("--work", required=True)
    ap.add_argument("--report", required=True)
    ap.add_argument("--gui", action="store_true")
    ap.add_argument("--inapp-test", default="", help="tests/release test_rel_inapp_update executable")
    ap.add_argument("--fixture", default="", help="bbrel.py fixture directory (GitHub-shaped releases)")
    a = ap.parse_args()
    bn, bn1 = os.path.abspath(a.bundle_n), os.path.abspath(a.bundle_n1)
    vn, vn1 = version_of(bn), version_of(bn1)
    work = os.path.abspath(a.work)
    os.makedirs(work, exist_ok=True)
    gui = a.gui and WIN

    # ------------------------------------------------------------ S1 clean install + launch + identity
    m = Env(work, "main")
    rc, out = m.setup(bn, "install")
    check("S1.install.fresh", rc == 0 and "mode=fresh" in out, f"exit={rc}")
    act = m.activation() or {}
    check("S1.activation.current", act.get("current") == vn and not act.get("pending"), json.dumps(act))
    check("S1.per_user_prefix", os.path.isdir(os.path.join(m.prefix, "versions", vn)) and m.prefix.startswith(m.lad), m.prefix)
    st = m.status()
    check("S1.status.verified", any(v.get("version") == vn and v.get("verified") for v in st.get("versions", [])), json.dumps(st))
    if WIN:
        check("S1.registry.uninstall_entry", reg_version() == vn, f"DisplayVersion={reg_version()}")
    else:
        not_run("S1.registry.uninstall_entry", "Windows only")
    rc, out = m.launcher("--version")
    check("S1.launch.version", rc == 0 and f"release={vn}" in out and "build=b" in out, out.strip())
    rc, out = m.launcher("--build-info")
    try:
        bi = json.loads(out.strip().splitlines()[-1])
    except Exception:
        bi = {}
    check("S1.launch.build_info", rc == 0 and bi.get("release_version") == vn and bi.get("launched_version") == vn and bi.get("signed") is False,
          out.strip()[-400:])
    rc, out = m.launcher("--status")
    check("S1.launch.status_probe", rc == 0 and "NOT A RELEASE" in out, f"exit={rc}")
    # ------------------------------------------------------------ S2 first real GUI run creates user data
    if gui:
        ok, secs, how = gui_session(m, lambda: os.path.isdir(os.path.join(m.data, "user")) and os.path.isdir(os.path.join(m.data, "logs")), timeout=60, settle=6)
        check("S2.gui.first_run_creates_user_data", ok, f"{secs:.1f}s, {how}, data root {m.data}")
    else:
        not_run("S2.gui.first_run_creates_user_data", "needs --gui on a Windows runner")
    fx_before = seed_user_data(m)
    data_before = sha_tree(m.data, skip=("temp", "cache", "logs"))
    check("S2.user_data.seeded", len(fx_before) == 3, f"{len(data_before)} files in the user data root (excluding temp/cache/logs)")

    # ------------------------------------------------------------ S3 tamper variants never change the installation
    plan = json.load(open(os.path.join(a.tamper, "plan.json")))
    snap = sha_tree(m.prefix)
    for name, expect in sorted(plan.items()):
        rc, out = m.setup(os.path.join(a.tamper, name), "install")
        unchanged = sha_tree(m.prefix) == snap
        check(f"S3.tamper.{name}", rc == expect and unchanged, f"exit={rc} expected={expect} installation_unchanged={unchanged}")
    rc, out = m.setup(os.path.join(a.tamper, "payload-byte-flip"), "verify")
    check("S3.verify_only.detects_tamper", rc == 3 and "SHA-256 mismatch" in out, out.strip().splitlines()[0] if out.strip() else "")

    # ------------------------------------------------------------ S4 interruption at every install stage (fresh + upgrade)
    points = ["setup.verified", "setup.copy.partial", "setup.staged", "setup.switched", "setup.activated", "setup.launcher", "setup.registered"]
    upg_points = points[:4] + ["setup.pending"] + points[4:]
    before_activation = {"setup.verified", "setup.copy.partial", "setup.staged", "setup.switched"}
    for pt in points:
        e = Env(work, "intr-fresh-" + pt.replace(".", "-"))
        rc, out = e.setup(bn, "install", crash=pt)
        a1 = e.activation()
        if pt in before_activation:
            safe = a1 is None
            rc_l, _ = (3, "") if not os.path.exists(os.path.join(e.prefix, "blueberry-launcher" + EXE)) else e.launcher("--version")
            detail = f"exit={rc} activation=none launcher_exit={rc_l} (nothing activated)"
            safe = safe and rc_l != 0
        else:
            safe = a1 is not None and a1.get("current") == vn
            detail = f"exit={rc} current={a1 and a1.get('current')}"
        check(f"S4.fresh.interrupt.{pt}", rc == 77 and safe, detail)
        rc2, out2 = e.setup(bn, "install")
        rc3, out3 = e.launcher("--version")
        leftovers = [d for d in os.listdir(os.path.join(e.prefix, "versions")) if not d[0].isdigit() or d.endswith((".staging", ".damaged"))]
        check(f"S4.fresh.rerun_completes.{pt}", rc2 == 0 and rc3 == 0 and f"release={vn}" in out3 and not leftovers,
              f"rerun exit={rc2} launch exit={rc3} leftovers={leftovers}")
    for pt in upg_points:
        e = Env(work, "intr-upg-" + pt.replace(".", "-"))
        e.setup(bn, "install")
        fx = seed_user_data(e)
        rc, out = e.setup(bn1, "install", crash=pt)
        a1 = e.activation() or {}
        if pt in before_activation:
            rc_l, out_l = e.launcher("--version")
            ok = rc == 77 and a1.get("current") == vn and not a1.get("pending") and rc_l == 0 and f"release={vn}" in out_l
            detail = f"exit={rc} current={a1.get('current')} pending={a1.get('pending')!r}; previous version starts: {out_l.strip()[-60:]}"
        elif pt == "setup.pending":
            ok = rc == 77 and a1.get("current") == vn and a1.get("pending") == vn1
            detail = f"exit={rc} current={a1.get('current')} pending={a1.get('pending')} (trial: confirmed by a healthy start, else the launcher returns to {vn})"
        else:
            ok = rc == 77 and a1.get("current") == vn1 and a1.get("previous") == vn
            detail = f"exit={rc} current={a1.get('current')} previous={a1.get('previous')} (health-probed and confirmed before the interruption)"
        check(f"S4.upgrade.interrupt.{pt}", ok, detail)
        if pt == "setup.staged":
            rc_r, out_r = e.installed_setup("recover")
            check("S4.recover.discards_staging", rc_r == 0 and not os.path.exists(os.path.join(e.prefix, "versions", vn1 + ".staging")), out_r.strip().splitlines()[-1] if out_r.strip() else "")
        rc2, out2 = e.setup(bn1, "install")
        a2 = e.activation() or {}
        rc3, out3 = e.launcher("--version")
        check(f"S4.upgrade.rerun_completes.{pt}", rc2 == 0 and a2.get("current") == vn1 and a2.get("previous") == vn and not a2.get("pending")
              and f"release={vn1}" in out3 and fixture_hashes(e) == fx,
              f"rerun exit={rc2} current={a2.get('current')} previous={a2.get('previous')} launch={out3.strip()[-30:]} fixture_data_intact={fixture_hashes(e) == fx}")

    # ------------------------------------------------------------ S5a post-install health probe failure -> rolled back
    f = Env(work, "failed-health")
    f.setup(bn, "install")
    fxf = seed_user_data(f)
    broken = os.path.join(work, "broken-n1")
    subprocess.run([sys.executable, os.path.join(os.path.dirname(os.path.abspath(__file__)), "bbrel.py"), "broken", bn1, "--out", broken],
                   check=True, capture_output=True)
    rc, out = f.setup(broken, "install")
    a3 = f.activation() or {}
    rc_l, out_l = f.launcher("--version")
    check("S5a.health_probe_failure_rolls_back", rc == 5 and a3.get("current") == vn and not a3.get("pending") and vn1 in a3.get("failed", [])
          and f"release={vn}" in out_l and fixture_hashes(f) == fxf,
          f"exit={rc} current={a3.get('current')} failed={a3.get('failed')} last_event={a3.get('last_event')} launch={out_l.strip()[-30:]}")
    rc, out = f.setup(bn1, "install")
    check("S5a.failed_version_not_retried", rc == 5, f"exit={rc} (a version that failed is never retried automatically)")

    # ------------------------------------------------------------ S6 damaged installation -> repair / recover
    d = Env(work, "damaged")
    d.setup(bn, "install")
    with open(os.path.join(d.prefix, "versions", vn, "BUILD_CONFIG.txt"), "a") as fh:
        fh.write("corruption\n")
    st = d.status()
    check("S6.status_detects_damage", any(v.get("version") == vn and v.get("verified") is False for v in st.get("versions", [])), json.dumps(st.get("versions")))
    rc, out = d.setup(bn, "install")
    st = d.status()
    check("S6.reinstall_repairs_same_version", rc == 0 and any(v.get("version") == vn and v.get("verified") for v in st.get("versions", [])), f"exit={rc}")
    d.setup(bn1, "install")
    os.remove(os.path.join(d.prefix, "versions", vn1, "blueberry" + EXE))
    rc, out = d.installed_setup("recover")
    a4 = d.activation() or {}
    check("S6.recover_damaged_current_to_previous", rc == 0 and a4.get("current") == vn and a4.get("rolled_back_from") == vn1,
          out.strip().splitlines()[-1] if out.strip() else "")
    os.remove(os.path.join(d.prefix, "blueberry-launcher" + EXE))
    rc, out = d.installed_setup("recover")
    rc_l, out_l = d.launcher("--version")
    check("S6.recover_restores_launcher", rc == 0 and rc_l == 0, out_l.strip()[-60:])

    # ------------------------------------------------------------ S7 supported upgrade N -> N+1 with user data (main)
    rc, out = m.setup(bn1, "install")
    a5 = m.activation() or {}
    check("S7.upgrade.health_probed_and_confirmed", rc == 0 and a5.get("current") == vn1 and a5.get("previous") == vn and not a5.get("pending")
          and a5.get("last_event") == "confirmed", f"exit={rc} {json.dumps(a5)}")
    rc, out = m.launcher("--version")
    check("S7.upgrade.launch_new_version", rc == 0 and f"release={vn1}" in out, out.strip())
    if gui:
        ok, secs, how = gui_session(m, lambda: True, timeout=5, settle=12)
        a6 = m.activation() or {}
        check("S7.gui.new_version_runs_and_stays_current", a6.get("current") == vn1 and how in ("closed", "forced"), f"{how} {json.dumps(a6)}")
    else:
        not_run("S7.gui.new_version_runs_and_stays_current", "needs --gui on Windows")
    missing, changed = data_kept(data_before, m, "upgrade")
    check("S7.user_data_preserved", not missing and fixture_hashes(m) == fx_before,
          f"missing={missing} fixture_identical={fixture_hashes(m) == fx_before} app_updated_files={changed}")
    if WIN:
        check("S7.registry.version", reg_version() == vn1, f"DisplayVersion={reg_version()}")

    # ------------------------------------------------------------ S8 explicit rollback to last-known-good
    rc, out = m.installed_setup("rollback")
    a7 = m.activation() or {}
    rc_l, out_l = m.launcher("--version")
    check("S8.rollback.to_previous", rc == 0 and a7.get("current") == vn and a7.get("rolled_back_from") == vn1 and f"release={vn}" in out_l,
          f"exit={rc} {json.dumps(a7)} launch: {out_l.strip()[-50:]}")
    check("S8.rollback.user_data_preserved", fixture_hashes(m) == fx_before, "fixture identical")
    if WIN:
        check("S8.rollback.registry_version", reg_version() == vn, f"DisplayVersion={reg_version()}")
    rc, out = m.installed_setup("rollback")
    check("S8.rollback.only_one_level", rc == 5, f"exit={rc} (previous is now the rolled-back-from version only via reinstall)")

    # ------------------------------------------------------------ S9 uninstall refused while running (Windows GUI)
    if gui:
        lp = os.path.join(m.prefix, "blueberry-launcher" + EXE)
        subprocess.Popen([lp], env=m.env)
        time.sleep(10)
        rc, out = m.setup(bn, "uninstall")
        still = os.path.isdir(os.path.join(m.prefix, "versions"))
        check("S9.uninstall_refused_while_running", rc == 5 and still, f"exit={rc} versions_present={still}")
        gui_session_close = ("Get-Process blueberry -ErrorAction SilentlyContinue | Where-Object { $_.Path -like '%s*' } | "
                             "ForEach-Object { [void]$_.CloseMainWindow() }; Start-Sleep -Seconds 8; "
                             "Get-Process blueberry -ErrorAction SilentlyContinue | Where-Object { $_.Path -like '%s*' } | Stop-Process -Force") % (m.prefix, m.prefix)
        subprocess.run(["powershell", "-NoProfile", "-Command", gui_session_close], capture_output=True)
    else:
        not_run("S9.uninstall_refused_while_running", "Windows GUI only")

    # ------------------------------------------------------------ S10 uninstall keeps user data (installed copy, self-relaunch)
    snap_data = sha_tree(m.data, skip=("temp", "cache", "logs"))
    rc, out = m.installed_setup("uninstall")
    t0 = time.time()
    while os.path.exists(m.prefix) and time.time() - t0 < 60:
        time.sleep(1)
    gone = not os.path.exists(m.prefix)
    missing = [k for k in snap_data if k not in sha_tree(m.data, skip=("temp", "cache", "logs"))]
    check("S10.uninstall.program_files_removed", rc == 0 and gone, f"exit={rc} prefix_removed={gone} after {time.time() - t0:.1f}s")
    check("S10.uninstall.user_data_kept", not missing and fixture_hashes(m) == fx_before, f"missing={missing}")
    if WIN:
        check("S10.uninstall.registry_removed", reg_version() == "", f"DisplayVersion={reg_version()!r}")
    # ------------------------------------------------------------ S11 reinstall finds the kept data; S12 explicit data removal
    rc, out = m.setup(bn1, "install")
    rc_l, out_l = m.launcher("--version")
    check("S11.reinstall_after_uninstall", rc == 0 and "mode=fresh" in out and rc_l == 0 and f"release={vn1}" in out_l and fixture_hashes(m) == fx_before,
          f"exit={rc} launch={out_l.strip()[-40:]}")
    if os.path.isdir(os.path.join(m.data, "logs")):
        shutil.copytree(os.path.join(m.data, "logs"), os.path.join(m.base, "app-logs"), dirs_exist_ok=True)
    rc, out = m.setup(bn1, "uninstall", "--remove-user-data")
    check("S12.uninstall_remove_user_data", rc == 0 and not os.path.exists(m.prefix) and not os.path.exists(m.data), f"exit={rc}")
    if WIN:
        check("S12.registry_removed", reg_version() == "", "")
    rc, out = m.setup(bn1, "uninstall")
    check("S12.uninstall_idempotent", rc == 0, f"exit={rc}")

    # ------------------------------------------------------------ S13 in-app update through bbf_update (GitHub-shaped fixture)
    if a.inapp_test and a.fixture:
        u = Env(work, "inapp")
        u.setup(bn, "install")
        fxu = seed_user_data(u)
        uwork = os.path.join(u.base, "updater-work")
        fxcopy = os.path.join(u.base, "fixture")   # the driver writes a TEST-key .sig: never into the uploaded fixture
        shutil.copytree(a.fixture, fxcopy)
        rc, out = u.run(os.path.abspath(a.inapp_test), fxcopy, u.prefix, vn, vn1,
                        os.path.join(u.data, "user", "ph09-fixture-workspace"), uwork, timeout=600)
        a8 = u.activation() or {}
        check("S13.inapp.update_manager_stages_real_build", rc == 0 and "inapp_update=checked" in out and a8.get("pending") == vn1,
              " | ".join(l for l in out.splitlines() if l.startswith("[")) + f" | exit={rc}")
        if gui:
            ok, secs, how = gui_session(u, lambda: (u.activation() or {}).get("current") == vn1, timeout=90)
            a9 = u.activation() or {}
            rc_l, out_l = u.launcher("--version")
            check("S13.inapp.trial_confirmed_by_app_health", ok and a9.get("previous") == vn and f"release={vn1}" in out_l,
                  f"{secs:.1f}s {how} {json.dumps(a9)}")
        else:
            not_run("S13.inapp.trial_confirmed_by_app_health", "needs --gui on Windows")
        check("S13.inapp.user_data_preserved", fixture_hashes(u) == fxu, "fixture identical")
        u.setup(bn1, "uninstall", "--remove-user-data")
        # S5b: an in-app update whose trial never reports healthy -> the launcher rolls back automatically
        t = Env(work, "unconfirmed-trial")
        t.setup(bn, "install")
        fxt = seed_user_data(t)
        fxcopy2 = os.path.join(t.base, "fixture")
        shutil.copytree(a.fixture, fxcopy2)
        rc, out = t.run(os.path.abspath(a.inapp_test), fxcopy2, t.prefix, vn, vn1, os.path.join(t.data, "user", "ph09-fixture-workspace"),
                        os.path.join(t.base, "updater-work"), timeout=600)
        starts = [t.launcher("--version")[1].strip() for _ in range(3)]   # headless starts never confirm a trial
        a10 = t.activation() or {}
        check("S5b.unconfirmed_trial_rolls_back_automatically", rc == 0 and a10.get("current") == vn and vn1 in a10.get("failed", [])
              and a10.get("last_event") == "rolled_back" and f"release={vn}" in starts[-1] and fixture_hashes(t) == fxt,
              f"driver exit={rc} current={a10.get('current')} failed={a10.get('failed')} starts={[x[-40:] for x in starts]}")
    else:
        not_run("S13.inapp.update_manager_stages_real_build", "no --inapp-test/--fixture")

    # ------------------------------------------------------------ S14 in-app update <-> setup recovery (PH09-REL-I02, B1)
    if a.inapp_test and a.fixture:
        r = Env(work, "inapp-recovery")
        r.setup(bn, "install")
        fxr = seed_user_data(r)
        bk = os.path.join(r.data, "backups", "upd-1700000000000")
        os.makedirs(bk, exist_ok=True)
        open(os.path.join(bk, "ws-fixture.db"), "wb").write(b"workspace backup copy (application-owned)")
        fxc = os.path.join(r.base, "fixture")
        shutil.copytree(a.fixture, fxc)
        rc, out = r.run(os.path.abspath(a.inapp_test), fxc, r.prefix, vn, vn1, os.path.join(r.data, "user", "ph09-fixture-workspace"),
                        os.path.join(r.base, "updater-work"), timeout=600)
        if not WIN:
            # local POSIX supplement only: the update manager's ZIP extraction does not carry the POSIX exec bit (Windows,
            # the supported platform, has none); restore it so the staged build can start. File bytes are unchanged.
            for x in ("blueberry", "blueberry-launcher"):
                px = os.path.join(r.prefix, "versions", vn1, x)
                if os.path.exists(px):
                    os.chmod(px, 0o755)
        a1 = r.activation() or {}
        check("S14.inapp.staged_pending", rc == 0 and a1.get("pending") == vn1, f"driver exit={rc} pending={a1.get('pending')}")
        st = r.status()
        v1 = next((v for v in st.get("versions", []) if v.get("version") == vn1), {})
        check("S14.status.pending_inapp_version_verified", v1.get("verified") is True and v1.get("origin") == "update", json.dumps(v1))
        rc, out = r.installed_setup("recover")
        a2 = r.activation() or {}
        check("S14.recover.keeps_valid_pending_update", rc == 0 and a2.get("pending") == vn1 and a2.get("current") == vn and vn1 not in a2.get("failed", []),
              f"exit={rc} {json.dumps(a2)}")
        if gui:
            ok, secs, how = gui_session(r, lambda: (r.activation() or {}).get("current") == vn1, timeout=90)
            how_c = f"app health check ({secs:.1f}s, {how})"
        else:
            # without a GUI the pending in-app version is completed by setup's own health probe (resume-pending)
            rc, out = r.setup(bn1, "install")
            ok = rc == 0 and "installed by the in-app updater" in out
            how_c = f"setup resume-pending exit={rc}"
        a3 = r.activation() or {}
        check("S14.inapp.confirmed", ok and a3.get("current") == vn1 and a3.get("previous") == vn and not a3.get("pending"), f"{how_c} {json.dumps(a3)}")
        st = r.status()
        byv = {v.get("version"): v for v in st.get("versions", [])}
        check("S14.status.unified_verification", byv.get(vn1, {}).get("verified") is True and byv.get(vn1, {}).get("origin") == "update"
              and byv.get(vn, {}).get("verified") is True and byv.get(vn, {}).get("origin") == "setup", json.dumps(st.get("versions")))
        rc, out = r.installed_setup("recover")
        a4 = r.activation() or {}
        check("S14.recover.never_rolls_back_valid_inapp_update", rc == 0 and a4.get("current") == vn1 and not a4.get("rolled_back_from"),
              (out.strip().splitlines() or [""])[-1])
        rc, out = r.setup(bn1, "install")
        check("S14.reinstall_same_reuses_inapp_version", rc == 0 and "installed by the in-app updater" in out and "repairing" not in out, f"exit={rc}")
        rc_l, out_l = r.launcher("--version")
        check("S14.launch.inapp_version", rc_l == 0 and f"release={vn1}" in out_l, out_l.strip()[-60:])
        with open(os.path.join(r.prefix, "versions", vn1, "BUILD_CONFIG.txt"), "a") as fh:
            fh.write("corruption\n")
        st = r.status()
        v1 = next((v for v in st.get("versions", []) if v.get("version") == vn1), {})
        check("S14.status.detects_damaged_inapp_version", v1.get("verified") is False and v1.get("state") == "damaged", json.dumps(v1))
        rc, out = r.installed_setup("recover")
        a5 = r.activation() or {}
        rc_l, out_l = r.launcher("--version")
        check("S14.recover.rolls_back_damaged_inapp_version", rc == 0 and a5.get("current") == vn and a5.get("rolled_back_from") == vn1
              and f"release={vn}" in out_l and fixture_hashes(r) == fxr, f"exit={rc} {json.dumps(a5)}")
        rc, out = r.setup(bn1, "install")
        a6 = r.activation() or {}
        st = r.status()
        v1 = next((v for v in st.get("versions", []) if v.get("version") == vn1), {})
        check("S14.reinstall_repairs_after_recovery", rc == 0 and a6.get("current") == vn1 and v1.get("verified") is True, f"exit={rc} {json.dumps(v1)}")
        upd_files = sorted(f for f in os.listdir(r.prefix) if f == "update-state.json" or f.startswith("packages-db-before-"))
        # unrelated files must survive uninstall, in the install folder and in the data root
        open(os.path.join(r.prefix, "unrelated-note.txt"), "w").write("not installed by setup")
        open(os.path.join(r.data, "unrelated-other-app.txt"), "w").write("not Blueberry data")
        other_loc = reg_location() if WIN else None
        rc, out = r.setup(bn1, "uninstall", "--remove-user-data")
        left_prefix = sorted(os.listdir(r.prefix)) if os.path.isdir(r.prefix) else []
        left_data = sorted(os.listdir(r.data)) if os.path.isdir(r.data) else []
        check("S14.uninstall.removes_app_owned_files_and_backups", rc == 0 and left_prefix == ["unrelated-note.txt"] and left_data == ["unrelated-other-app.txt"]
              and not os.path.exists(os.path.join(r.data, "backups")),
              f"exit={rc} update-manager files before={upd_files} prefix_left={left_prefix} data_left={left_data}")
        if WIN:
            check("S14.registry.entry_follows_its_installation", reg_location() == other_loc,
                  f"InstallLocation before={other_loc!r} after={reg_location()!r} (removed only when it names the uninstalled prefix)")
    else:
        not_run("S14.inapp.staged_pending", "no --inapp-test/--fixture")

    # ------------------------------------------------------------ S15 negative containment / data / concurrency / trust
    # uninstall refuses a folder without this installation's identity
    n = Env(work, "neg-identity")
    n.setup(bn, "install")
    decoy = os.path.join(n.lad, "Decoy")
    os.makedirs(os.path.join(decoy, "versions", vn), exist_ok=True)
    open(os.path.join(decoy, "versions", vn, "precious.txt"), "w").write("unrelated")
    open(os.path.join(decoy, "activation.json"), "w").write("{}")
    rc, out = n.setup(bn, "uninstall", "--prefix", decoy)
    check("S15.uninstall.no_receipt_refused", rc == 5 and "stage=identity" in out and os.path.exists(os.path.join(decoy, "versions", vn, "precious.txt")), f"exit={rc}")
    shutil.copy(os.path.join(n.prefix, "install.json"), os.path.join(decoy, "install.json"))
    rc, out = n.setup(bn, "uninstall", "--prefix", decoy)
    check("S15.uninstall.foreign_receipt_refused", rc == 5 and "stage=identity" in out and os.path.exists(os.path.join(decoy, "versions", vn, "precious.txt")),
          f"exit={rc} (receipt copied from {n.prefix})")
    # a link inside the program files is never followed and stops the uninstall before anything is removed
    outside = os.path.join(n.lad, "OutsideTarget")
    os.makedirs(outside, exist_ok=True)
    open(os.path.join(outside, "keep.txt"), "w").write("outside the installation")
    if make_link(outside, os.path.join(n.prefix, "versions", "linked")):
        rc, out = n.setup(bn, "uninstall")
        check("S15.uninstall.link_containment_refused", rc == 5 and "stage=containment" in out and os.path.exists(os.path.join(outside, "keep.txt"))
              and os.path.isdir(os.path.join(n.prefix, "versions", vn)), f"exit={rc}")
        try:
            os.rmdir(os.path.join(n.prefix, "versions", "linked")) if WIN else os.unlink(os.path.join(n.prefix, "versions", "linked"))
        except OSError:
            pass
    else:
        not_run("S15.uninstall.link_containment_refused", "cannot create a directory link here")
    # wrong-prefix data removal: the receipt records another data root -> nothing removed
    fxn = seed_user_data(n)
    rp = os.path.join(n.prefix, "install.json")
    rec_text = open(rp, "rb").read()
    rec = json.load(open(rp))
    rec["user_data_root"] = os.path.join(n.lad, "SomeoneElse", "Blueberry")
    json.dump(rec, open(rp, "w"))
    rc, out = n.setup(bn, "uninstall", "--remove-user-data")
    check("S15.data.wrong_root_refused", rc == 5 and "stage=data_fence" in out and fixture_hashes(n) == fxn and os.path.isdir(os.path.join(n.prefix, "versions", vn)),
          f"exit={rc} data_intact={fixture_hashes(n) == fxn}")
    open(rp, "wb").write(rec_text)
    # interrupted concurrent update: an in-app update holds the installation lock with a live staging directory
    stg = os.path.join(n.prefix, "versions", vn1 + ".staging")
    os.makedirs(stg, exist_ok=True)
    open(os.path.join(stg, "partial.bin"), "wb").write(b"\0" * 1024)
    junk = os.path.join(n.prefix, "versions", "not-a-version.staging")
    os.makedirs(junk, exist_ok=True)
    with InstallLock(n.prefix):
        rc1, o1 = n.installed_setup("recover")
        rc2, o2 = n.setup(bn1, "install")
        rc3, o3 = n.setup(bn, "uninstall")
        t0 = time.time()
        rc4, o4 = n.run(os.path.join(n.prefix, "blueberry-launcher" + EXE), "--wait-child", "--", "--version", timeout=90)
        waited = time.time() - t0
        a7 = n.activation() or {}
        check("S15.concurrent.setup_refuses_while_update_holds_installation",
              rc1 == 5 and rc2 == 5 and rc3 == 5 and "stage=lock" in o1 and "stage=lock" in o2 and "stage=lock" in o3 and os.path.isdir(stg) and a7.get("current") == vn and not a7.get("pending")
              and os.path.isdir(os.path.join(n.prefix, "versions", vn)),
              f"recover={rc1} install={rc2} uninstall={rc3} staging_kept={os.path.isdir(stg)} current={a7.get('current')}")
        check("S15.concurrent.launcher_waits_and_starts_nothing", rc4 == 5 and waited >= 25, f"launcher exit={rc4} after {waited:.1f}s")
    rc, out = n.installed_setup("recover")
    check("S15.concurrent.interrupted_update_staging_discarded_after_release", rc == 0 and not os.path.exists(stg) and os.path.isdir(junk)
          and (n.activation() or {}).get("current") == vn, f"exit={rc} staging_removed={not os.path.exists(stg)} unrelated_staging_kept={os.path.isdir(junk)}")
    rc_l, out_l = n.launcher("--version")
    check("S15.concurrent.launcher_starts_after_release", rc_l == 0 and f"release={vn}" in out_l, out_l.strip()[-60:])
    # trust boundary: engineering labels, never stable/production
    mf = json.load(open(os.path.join(bn, "release-manifest.json")))
    rc, out = n.launcher("--build-info")
    try:
        bi = json.loads(out.strip().splitlines()[-1])
    except Exception:
        bi = {}
    rc_v, out_v = n.setup(bn, "--version")
    check("S15.trust.engineering_labels", mf.get("channel") == "engineering" and mf.get("production") is False and bi.get("dist_channel") == "engineering"
          and bi.get("trust") in ("engineering-unsigned", "engineering-test-trust") and "channel=engineering" in out_v and "stable" not in (mf.get("label", "").replace("not a stable", "")),
          f"manifest channel={mf.get('channel')} trust={mf.get('trust')} build-info trust={bi.get('trust')} setup: {out_v.strip()}")
    shutil.rmtree(junk, ignore_errors=True)
    rc, out = n.setup(bn, "uninstall", "--remove-user-data")
    check("S15.uninstall.after_negatives_completes", rc == 0 and not os.path.exists(n.prefix), f"exit={rc}")

    # ------------------------------------------------------------ S16 pilot safety residuals R0-R6 (PH09-REL-INT01)
    mfn = json.load(open(os.path.join(bn, "release-manifest.json")))
    # R4 receipt trust is the bundle's trust (truthful), and an installation keeps its trust
    q = Env(work, "r-trust")
    rc, out = q.setup(bn, "install")
    rec = json.load(open(os.path.join(q.prefix, "install.json")))
    check("S16.R4.receipt_records_bundle_trust", rc == 0 and rec.get("trust") == mfn.get("trust") and rec.get("channel") == "engineering",
          f"receipt trust={rec.get('trust')} bundle trust={mfn.get('trust')}")
    other = "engineering-test-trust" if mfn.get("trust") == "engineering-unsigned" else "engineering-unsigned"
    rp = os.path.join(q.prefix, "install.json")
    rec_text = open(rp, "rb").read()
    rec["trust"] = other
    json.dump(rec, open(rp, "w"))
    a0 = q.activation()
    rc, out = q.setup(bn1, "install")
    check("S16.R4.installation_trust_mismatch_refused", rc == 3 and "stage=trust" in out and q.activation() == a0, f"exit={rc} (receipt says {other})")
    open(rp, "wb").write(rec_text)
    # R6 lock acquisition error (not BUSY): launcher and setup refuse, nothing selected or counted
    lockp = os.path.join(q.prefix, "install.lock")
    if os.path.exists(lockp):
        os.remove(lockp)
    os.makedirs(lockp)
    a0 = q.activation()
    rc_l, out_l = q.launcher("--version")
    rc_s, out_s = q.setup(bn1, "install")
    check("S16.R6.lock_error_refuses_launcher_and_setup", rc_l == 5 and rc_s == 5 and "stage=lock" in out_s and q.activation() == a0,
          f"launcher={rc_l} setup={rc_s}")
    os.rmdir(lockp)
    rc_l, out_l = q.launcher("--version")
    check("S16.R6.launcher_starts_with_lock", rc_l == 0 and f"release={vn}" in out_l, out_l.strip()[-50:])

    # R0 repair is fenced: a damaged version that something runs from is never renamed
    sp, sdst = sleeper(os.path.join(q.prefix, "versions", vn))
    rc, out = q.setup(bn, "install")
    alive = sp.poll() is None
    check("S16.R0.repair_refused_while_version_runs", rc == 5 and "cannot repair" in out and os.path.isfile(sdst) and alive
          and not os.path.exists(os.path.join(q.prefix, "versions", vn + ".damaged")), f"exit={rc} sleeper_alive={alive}")
    stop(sp)
    rc, out = q.setup(bn, "install")
    st = q.status()
    v0 = next((v for v in st.get("versions", []) if v.get("version") == vn), {})
    check("S16.R0.repair_after_exit", rc == 0 and "repairing" in out and v0.get("verified") is True and not os.path.exists(sdst), f"exit={rc} {json.dumps(v0)}")
    # R0 sweep: a moved-aside directory that something runs from is kept, removed once free
    dmg = os.path.join(q.prefix, "versions", vn + ".damaged")
    sp, sdst = sleeper(dmg)
    rc, out = q.installed_setup("recover")
    kept = os.path.isdir(dmg)
    stop(sp)
    rc2, out2 = q.installed_setup("recover")
    check("S16.R0.sweep_keeps_running_aside_dir", rc == 0 and kept and "kept versions/" in out and rc2 == 0 and not os.path.exists(dmg), f"kept={kept} then removed={not os.path.exists(dmg)}")

    # R1 legacy staging contention: a lock-unaware updater's live staging (process running from it) blocks setup
    stg = os.path.join(q.prefix, "versions", vn1 + ".staging")
    sp, sdst = sleeper(stg)
    a0 = q.activation()
    rc1, o1 = q.setup(bn1, "install")
    rc2, o2 = q.installed_setup("recover")
    rc3, o3 = q.installed_setup("rollback")
    alive = sp.poll() is None
    check("S16.R1.legacy_staging_blocks_install_recover_rollback",
          rc1 == 5 and rc2 == 5 and rc3 == 5 and all("stage=legacy_active" in o for o in (o1, o2, o3)) and os.path.isfile(sdst) and alive and q.activation() == a0,
          f"install={rc1} recover={rc2} rollback={rc3} staging_intact={os.path.isfile(sdst)}")
    stop(sp)
    shutil.rmtree(stg, ignore_errors=True)
    # R1 a running legacy version (metadata without coordination) blocks setup; a lock-aware one is recognised
    mrec = os.path.join(q.prefix, "manifests", vn + ".json")
    mtext = open(mrec, "rb").read()
    mj = json.loads(mtext)
    mj.pop("coordination", None)
    open(mrec, "w").write(json.dumps(mj, indent=2))
    st = q.status()
    v0 = next((v for v in st.get("versions", []) if v.get("version") == vn), {})
    sp, sdst = sleeper(os.path.join(q.prefix, "versions", vn), "legacy-app")
    rc1, o1 = q.setup(bn1, "install")
    stop(sp)
    os.remove(sdst)
    check("S16.R1.running_legacy_version_blocks_upgrade", v0.get("lock_aware") is False and rc1 == 5 and "stage=legacy_active" in o1 and not (q.activation() or {}).get("pending"),
          f"lock_aware={v0.get('lock_aware')} install={rc1}")
    open(mrec, "wb").write(mtext)

    # R2 legacy launcher: replaced BEFORE the trial is made pending; refused while it runs
    lp = os.path.join(q.prefix, "blueberry-launcher" + EXE)
    good = open(lp, "rb").read()
    os.remove(lp)
    sp, sdst = sleeper(q.prefix, "blueberry-launcher" + EXE)
    a0 = q.activation()
    rc, out = q.setup(bn1, "install")
    a1 = q.activation() or {}
    check("S16.R2.running_legacy_launcher_refuses_before_trial", rc == 5 and "stage=legacy_active" in out and a1 == a0 and vn1 not in a1.get("failed", []),
          f"exit={rc} activation_unchanged={a1 == a0}")
    stop(sp)
    rc, out = q.setup(bn1, "install")
    a2 = q.activation() or {}
    newl = os.path.join(q.prefix, "versions", vn1, "blueberry-launcher" + EXE)
    same = os.path.exists(newl) and open(lp, "rb").read() == open(newl, "rb").read()
    check("S16.R2.legacy_launcher_replaced_before_trial", rc == 0 and "replaced the legacy launcher before the trial" in out
          and out.index("replaced the legacy launcher") < out.index("health probe") and same and a2.get("current") == vn1, f"exit={rc} launcher_is_new={same} current={a2.get('current')}")

    # R3 user data never removed after a partial program removal
    fxq = seed_user_data(q)
    hold = None
    blocker = os.path.join(q.prefix, "manifests")
    if WIN:
        hold = open(os.path.join(q.prefix, "activation.json"), "rb")   # open handle without FILE_SHARE_DELETE: delete fails
    else:
        os.chmod(blocker, 0o555)
    rc, out = q.setup(bn1, "uninstall", "--remove-user-data")
    if hold:
        hold.close()
    else:
        os.chmod(blocker, 0o755)
    check("S16.R3.no_data_removal_after_partial_program_removal", rc == 6 and "user_data=kept_partial" in out and fixture_hashes(q) == fxq
          and os.path.exists(os.path.join(q.prefix, "install.json")), f"exit={rc} data_intact={fixture_hashes(q) == fxq}")
    rc, out = q.setup(bn1, "uninstall", "--remove-user-data")
    check("S16.R3.completes_after_release", rc == 0 and "user_data=removed" in out and not os.path.exists(q.prefix) and not os.path.exists(q.data), f"exit={rc}")

    # R5 stale setup record next to a verified in-app installation
    if a.inapp_test and a.fixture:
        s5 = Env(work, "r-stale")
        s5.setup(bn, "install")
        fx5 = os.path.join(s5.base, "fixture")
        shutil.copytree(a.fixture, fx5)
        fxs = seed_user_data(s5)
        rc, out = s5.run(os.path.abspath(a.inapp_test), fx5, s5.prefix, vn, vn1, os.path.join(s5.data, "user", "ph09-fixture-workspace"),
                         os.path.join(s5.base, "updater-work"), timeout=600)
        if not WIN:
            for x in ("blueberry", "blueberry-launcher"):
                px = os.path.join(s5.prefix, "versions", vn1, x)
                if os.path.exists(px):
                    os.chmod(px, 0o755)
        # the record an interrupted setup run of the same version would have left (setup.switched reached, then an
        # in-app update installed that version)
        shutil.copyfile(os.path.join(bn1, "release-manifest.json"), os.path.join(s5.prefix, "manifests", vn1 + ".json"))
        st = s5.status()
        v1 = next((v for v in st.get("versions", []) if v.get("version") == vn1), {})
        check("S16.R5.stale_record_classified", rc == 0 and v1.get("verified") is True and v1.get("origin") == "update" and v1.get("stale_setup_record") is True, json.dumps(v1))
        rc, out = s5.installed_setup("recover")
        a5 = s5.activation() or {}
        check("S16.R5.recover_keeps_valid_inapp_version_and_drops_stale_record", rc == 0 and a5.get("pending") == vn1 and vn1 not in a5.get("failed", [])
              and not os.path.exists(os.path.join(s5.prefix, "manifests", vn1 + ".json")) and "stale setup record" in out, f"exit={rc} {json.dumps(a5)}")
        rc, out = s5.setup(bn1, "install")
        a6 = s5.activation() or {}
        check("S16.R5.inapp_version_completes", rc == 0 and a6.get("current") == vn1 and fixture_hashes(s5) == fxs, f"exit={rc} current={a6.get('current')}")
        s5.setup(bn1, "uninstall", "--remove-user-data")
    else:
        not_run("S16.R5.stale_record_classified", "no --inapp-test/--fixture")

    res = {"versions": {"n": vn, "n1": vn1}, "gui": gui, "platform": sys.platform, "checks": CHECKS,
           "summary": {k: sum(1 for c in CHECKS if c["result"] == k) for k in ("PASS", "FAIL", "NOT RUN")}}
    json.dump(res, open(a.report, "w"), indent=2)
    print(json.dumps(res["summary"]))
    sys.exit(1 if res["summary"]["FAIL"] else 0)


if __name__ == "__main__":
    main()
