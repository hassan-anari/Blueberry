#!/usr/bin/env python3
"""PRV-INT01 combined installed-product boundaries (Issue #136 G) on REAL Windows bundles, isolated per-user roots.

usage: prv_int01_scenarios.py --bundle-n DIR --int06-bundle DIR --eng DIR --pkg-test EXE --source-sha SHA
                              --work DIR --report FILE [--gui]

  --bundle-n      the PRV-INT01 engineering bundle (Blueberry-<N>-windows-x64, integrated TEST-TRUST configuration)
  --int06-bundle  the ISSUED INT06 bundle (Blueberry-0.2.0-windows-x64, artifact 16651401583, digests verified by the
                  workflow before this script runs); never rebuilt
  --eng           the owner acquisition folder (<dest>/engineering: the nine accepted identities), outside every root
  --pkg-test      test_rel_unified_pkg (installs the accepted identities with the package manager, as INT06's U4 did)

Checks (each PASS / FAIL / NOT RUN, never a skipped PASS):
  I1  INT06 installed as issued (release 0.2.0, source b01b984e, trust engineering-test-trust)
  I2  user data + the nine packages present under INT06 (INT06's own registry diagnosis: current)
  I3  upgrade INT06 -> N with the ordinary setup: current N, previous 0.2.0, exact source SHA, installed executable
      SHA-256 == bundle payload, user data and package store preserved, registry current, the nine identities ready
      through the R03 pinned service (blueberry --provision status --deep), startup without network or module
  I4  ordinary launch of the installed product (launcher, native window, closed normally; no developer tool)
  I5  repair of the damaged current version by the same setup
  I6  rollback to INT06 0.2.0 (retained version) with data + packages preserved, then the update again to N
  P1  clean profile: native import of the nine identities through the actual R03 pinned service (all, one plan)
  P2  dependency refusal (module.media without runtime.ffmpeg-min), tamper refusal, retry after refusal, idempotent rerun
  P3  anonymous public route: an eligible published group downloads; held identities are refused truthfully
Exit 1 when any check FAILs."""
import argparse, glob, hashlib, json, os, shutil, subprocess, sys, time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import install_scenarios as S  # noqa: E402  (shared Env, checks)

WIN, EXE = S.WIN, S.EXE
check, not_run = S.check, S.not_run
NINE = (("runtime.ffmpeg-min", "8.1.4-bb.4"), ("module.media", "1.1.1"), ("font.base", "1.0.0"), ("bb.tpl.core", "1.0.0"),
        ("bb.subtitle", "1.1.0"), ("module.asr", "1.1.0"), ("bb.director", "0.8.2"), ("bb.materials.core", "1.0.1"),
        ("bb.assets.interior", "1.0.1"))
INT06_SOURCE = "b01b984e215a0c86b82fa2c51c7c98aad4f5038d"


def sha(p):
    with open(p, "rb") as f:
        return hashlib.sha256(f.read()).hexdigest()


def last_json(out):
    for line in reversed(out.strip().splitlines()):
        line = line.strip()
        if line.startswith("{"):
            try:
                return json.loads(line)
            except Exception:
                pass
    try:
        return json.loads(out)
    except Exception:
        return {}


def ready_ids(status_out):
    """identities the R03 status reports ready (the status document is one JSON object with items[])"""
    d = last_json(status_out)
    return {(i.get("id"), i.get("version")) for i in d.get("items", []) if i.get("state") == "ready"}, d


def product(env):
    act = env.activation() or {}
    return os.path.join(env.prefix, "versions", act.get("current", ""), "blueberry" + EXE), act


def running(env):
    if not WIN:
        return False
    ps = "(Get-Process blueberry -ErrorAction SilentlyContinue | Where-Object { $_.Path -like '%s*' } | Measure-Object).Count" % env.prefix
    r = subprocess.run(["powershell", "-NoProfile", "-Command", ps], capture_output=True, text=True)
    return (r.stdout or "0").strip() not in ("", "0")


def main():
    ap = argparse.ArgumentParser()
    for k in ("--bundle-n", "--int06-bundle", "--eng", "--pkg-test", "--source-sha", "--work", "--report"):
        ap.add_argument(k, required=True)
    ap.add_argument("--gui", action="store_true")
    a = ap.parse_args()
    bn, b6, eng = os.path.abspath(a.bundle_n), os.path.abspath(a.int06_bundle), os.path.abspath(a.eng)
    work = os.path.abspath(a.work)
    os.makedirs(work, exist_ok=True)
    vn = S.version_of(bn)
    v6 = S.version_of(b6)
    m6 = json.load(open(os.path.join(b6, "release-manifest.json")))
    check("I1.int06_bundle_identity", v6 == "0.2.0" and vn != v6 and m6.get("trust") == "engineering-test-trust"
          and INT06_SOURCE in json.dumps(m6), f"int06={v6} new={vn} trust={m6.get('trust')}")

    # ------------------------------------------------------------------ I: upgrade from the issued INT06 build
    u = S.Env(work, "int06-upgrade")
    fx = S.seed_user_data(u)
    rc, out = u.setup(b6, "install")
    act = u.activation() or {}
    rc_v, out_v = u.launcher("--version")
    check("I1.int06_installed", rc == 0 and act.get("current") == "0.2.0" and "release=0.2.0" in out_v, f"exit={rc} {out_v.strip()[-80:]}")
    rc, out, cases, fails = (lambda r: (r[0], r[1], [l for l in r[1].splitlines() if l.startswith("CASE ")], None))(
        u.run(os.path.abspath(a.pkg_test), "install", u.data, eng, timeout=900))
    fails = [l for l in cases if " FAIL " in l]
    check("I2.nine_packages_installed_under_int06", rc == 0 and not fails, f"exit={rc} cases={len(cases)} failed={fails[:3]}")
    rc_d, out_d = u.launcher("--diagnose-packages")
    dg = last_json(out_d)
    check("I2.int06_registry_current", rc_d == 0 and dg.get("classification") == "current", f"classification={dg.get('classification')}")
    data_before = S.sha_tree(u.data, skip=("temp", "cache", "logs"))
    store_before = {k: v for k, v in S.sha_tree(os.path.join(u.data, "packages")).items() if k.startswith("store/")}

    rc, out = u.setup(bn, "install")   # the ordinary upgrade: the new bundle's setup over the installed INT06
    exe, act = product(u)
    check("I3.upgrade_activates_new_version", rc == 0 and act.get("current") == vn and act.get("previous") == "0.2.0",
          f"exit={rc} {json.dumps(act)}")
    rc_b, out_b = u.launcher("--build-info")
    bi = last_json(out_b)
    check("I3.installed_build_identity", rc_b == 0 and bi.get("source_sha", bi.get("source")) == a.source_sha and bi.get("trust") == "engineering-test-trust"
          and bi.get("release") is False, f"source={bi.get('source_sha', bi.get('source'))} trust={bi.get('trust')} release_version={bi.get('release_version')}")
    pay = os.path.join(bn, "payload", "blueberry" + EXE)
    inst_sha, pay_sha = (sha(exe) if os.path.exists(exe) else ""), (sha(pay) if os.path.exists(pay) else "")
    check("I3.installed_executable_identity", inst_sha and inst_sha == pay_sha, f"installed={inst_sha} payload={pay_sha}")
    missing, changed = S.data_kept(data_before, u, "upgrade")
    missing = [m for m in missing if not m.startswith("packages/")]   # registry files are checked below
    changed = [c for c in changed if not c.startswith("packages/")]
    check("I3.user_data_preserved", S.fixture_hashes(u) == fx and not missing and not changed, f"missing={missing[:3]} changed={changed[:3]}")
    store_after = {k: v for k, v in S.sha_tree(os.path.join(u.data, "packages")).items() if k.startswith("store/")}
    check("I3.installed_package_store_preserved", store_before and store_after == store_before, f"{len(store_before)} store files")
    rc_d, out_d = u.launcher("--diagnose-packages")
    dg = last_json(out_d)
    check("I3.registry_current_after_upgrade", rc_d == 0 and dg.get("classification") in ("current", "older_supported") and dg.get("blocks_open") is False,
          f"classification={dg.get('classification')} blocks_open={dg.get('blocks_open')}")
    rc_s, out_s = u.run(exe, "--provision", "status", "--deep", timeout=600)
    rd, sd = ready_ids(out_s)
    check("I3.nine_identities_ready_via_r03_service", rc_s == 0 and all(n in rd for n in NINE) and '"damaged"' not in out_s,
          f"ready {sum(1 for n in NINE if n in rd)}/9")
    rc_t, out_t = u.run(exe, "--status", timeout=120)
    check("I3.startup_no_network_no_module", "network access: none" in out_t, out_t.strip()[-120:])
    with open(os.path.join(work, "int06-upgrade-status.json"), "w", encoding="utf-8") as f:
        json.dump({"build_info": bi, "activation": act, "provision_status": sd, "diagnose": dg}, f, indent=2)

    # I4 ordinary launch of the installed product (the native window, closed normally)
    if a.gui and WIN:
        ok, secs, how = S.gui_session(u, lambda: running(u), timeout=60, settle=8)
        check("I4.ordinary_launch_native_window", ok and how == "closed", f"{secs:.1f}s {how}")
    else:
        not_run("I4.ordinary_launch_native_window", "no --gui on Windows")

    # I5 repair: damage the current version, the same setup repairs it
    with open(os.path.join(u.prefix, "versions", vn, "BUILD_CONFIG.txt"), "a") as fh:
        fh.write("damage\n")
    rc, out = u.setup(bn, "install")
    st = u.status()
    vv = next((v for v in st.get("versions", []) if v.get("version") == vn), {})
    check("I5.repair", rc == 0 and "repairing" in out and vv.get("verified") is True, f"exit={rc} {json.dumps(vv)}")

    # I6 rollback to the retained INT06 version, then the update again
    rc, out = u.installed_setup("rollback")
    act = u.activation() or {}
    rc_l, out_l = u.launcher("--version")
    check("I6.rollback_to_int06", rc == 0 and act.get("current") == "0.2.0" and "release=0.2.0" in out_l, f"exit={rc} current={act.get('current')}")
    rc_d, out_d = u.launcher("--diagnose-packages")
    dg6 = last_json(out_d)
    check("I6.int06_reads_registry_after_rollback", rc_d == 0 and dg6.get("blocks_open") is False,
          f"classification={dg6.get('classification')} blocks_open={dg6.get('blocks_open')}")
    check("I6.data_preserved_after_rollback", S.fixture_hashes(u) == fx, f"{len(fx)} files")
    rc, out = u.setup(bn, "install")
    act = u.activation() or {}
    exe, _ = product(u)
    rc_s, out_s = u.run(exe, "--provision", "status", timeout=300)
    rd, _ = ready_ids(out_s)
    store_after = {k: v for k, v in S.sha_tree(os.path.join(u.data, "packages")).items() if k.startswith("store/")}
    check("I6.update_again_preserves_packages_and_data", rc == 0 and act.get("current") == vn and all(n in rd for n in NINE)
          and store_after == store_before and S.fixture_hashes(u) == fx, f"exit={rc} current={act.get('current')} ready={len(rd)}")

    # ------------------------------------------------------------------ P: R03 pinned native import on a clean profile
    p = S.Env(work, "r03-native")
    rc, out = p.setup(bn, "install")
    exe, act = product(p)
    check("P1.clean_install", rc == 0 and act.get("current") == vn, f"exit={rc}")
    # P2 dependency refusal: module.media alone from a folder without runtime.ffmpeg-min
    dep = os.path.join(work, "src-no-runtime")
    shutil.rmtree(dep, ignore_errors=True)
    shutil.copytree(eng, dep)
    for d in sorted(glob.glob(os.path.join(dep, "**", "runtime.ffmpeg-min*"), recursive=True), key=len):
        if os.path.isdir(d):
            shutil.rmtree(d, ignore_errors=True)
        elif os.path.exists(d):   # a file inside an already removed folder is gone with it
            os.remove(d)
    rc, out = p.run(exe, "--provision", "install", "--source", dep, "--select", "module.media", timeout=600)
    rd, _ = ready_ids(p.run(exe, "--provision", "status", timeout=120)[1])
    check("P2.dependency_refused_nothing_installed", rc == 5 and ("module.media", "1.1.1") not in rd, f"exit={rc} {out.strip()[-160:]}")
    # P2 tamper refusal: one archive byte changed
    bad = os.path.join(work, "src-tampered")
    shutil.rmtree(bad, ignore_errors=True)
    shutil.copytree(eng, bad)
    z = (glob.glob(os.path.join(bad, "**", "bb.director-0.8.2.zip"), recursive=True) or [None])[0]
    if z:
        b = bytearray(open(z, "rb").read())
        b[100] ^= 0xFF
        open(z, "wb").write(bytes(b))
    rc, out = p.run(exe, "--provision", "install", "--source", bad, "--select", "all", timeout=900)
    rd, _ = ready_ids(p.run(exe, "--provision", "status", timeout=120)[1])
    check("P2.tamper_refused_nothing_installed", z is not None and rc == 5 and not rd, f"exit={rc} ready={len(rd)} {out.strip()[-160:]}")
    # P1 all nine through the R03 pinned service (the service SET-02's import and the first-use offer call), then retry
    rc, out = p.run(exe, "--provision", "install", "--source", eng, "--select", "all", timeout=1800)
    rc_s, out_s = p.run(exe, "--provision", "status", "--deep", timeout=600)
    rd, _ = ready_ids(out_s)
    check("P1.nine_identities_imported_via_r03_pinned_service", rc == 0 and all(n in rd for n in NINE) and '"damaged"' not in out_s,
          f"exit={rc} ready {sum(1 for n in NINE if n in rd)}/9 (after refusals: retry succeeds)")
    rc, out = p.run(exe, "--provision", "install", "--source", eng, "--select", "all", timeout=900)
    check("P2.idempotent_rerun", rc == 0 and '"import_count":0' in out, f"exit={rc}")
    # P3 anonymous public route on a third clean profile (no token in this process environment)
    q = S.Env(work, "public")
    q.env.pop("GH_TOKEN", None)
    q.env.pop("GITHUB_TOKEN", None)
    rc, out = q.setup(bn, "install")
    exe, act = product(q)
    rc_h, out_h = q.run(exe, "--provision", "download", "--select", "group:asr", timeout=600)
    check("P3.held_identity_refused_truthfully", rc_h not in (0, 4), f"exit={rc_h} (6 = not published / network)")
    rc_p, out_p = q.run(exe, "--provision", "download", "--select", "group:director", timeout=1200)
    rd, _ = ready_ids(q.run(exe, "--provision", "status", "--deep", timeout=600)[1])
    check("P3.public_anonymous_download_director", rc_p == 0 and ("bb.director", "0.8.2") in rd and ("bb.assets.interior", "1.0.1") in rd,
          f"exit={rc_p} ready={sorted(i for i, _ in rd)}")

    res = {"versions": {"n": vn, "int06": v6}, "checks": S.CHECKS,
           "summary": {k: sum(1 for c in S.CHECKS if c["result"] == k) for k in ("PASS", "FAIL", "NOT RUN")}}
    json.dump(res, open(a.report, "w"), indent=2, ensure_ascii=False)
    print(json.dumps(res["summary"]))
    sys.exit(1 if res["summary"]["FAIL"] else 0)


if __name__ == "__main__":
    main()
