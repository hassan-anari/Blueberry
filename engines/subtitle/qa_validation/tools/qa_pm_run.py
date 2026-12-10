"""PH06-I-QA01 (QA-owned): real package-manager integration scenarios (Windows runner).

  qa_pm_run.py PROBE_EXE HOST_EXE WORK CASES PLAN_OUT PMOUT
    PROBE_EXE  qa_pm_probe.exe (MinGW, root build, bb_packages_testtrust)
    HOST_EXE   qa_sub_host.exe (MSVC)  - loads the module from the path the package manager resolves
    WORK       qa_artifacts.py work dir (import/, test_key.json)
    CASES      qa_cases.py output (requests/)
    PLAN_OUT   output dir of the staged-layout plan run (r01.png, p01.png for byte comparison)
    PMOUT      writes pm_probe.txt (PASS/FAIL/INFO lines, read by qa_check.py) and pm_log.txt

The reviewed packages are imported unchanged; tampering is done on the INSTALLED copy only and always restored.
"""
import hashlib
import os
import re
import shutil
import subprocess
import sys

# AUTHOR-VALIDATION ADAPTATION V1: the DLL of the PH06-I02 author artifact (../EXPECT_I02.json) instead of the PH06-I01 DLL
import json  # noqa: E402
_EXP = json.load(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "EXPECT_I02.json"), encoding="utf-8"))
REVIEWED_DLL = _EXP["dll"]
VER = _EXP["versions"]   # AUTHOR-VALIDATION ADAPTATION V2


def main():
    probe, host, work, cases, plan_out, pmout = sys.argv[1:7]
    os.makedirs(pmout, exist_ok=True)
    log = open(os.path.join(pmout, "pm_log.txt"), "w", encoding="utf-8")
    rep = open(os.path.join(pmout, "pm_probe.txt"), "w", encoding="utf-8")
    imp, key = os.path.join(work, "import"), os.path.join(work, "test_key.json")
    fails = [0]

    def rec(okk, pid, what, detail=""):
        v = "PASS" if okk is True else ("FAIL" if okk is False else okk)
        line = "%s %s %s :: %s" % (v, pid, what, detail)
        rep.write(line + "\n"); rep.flush(); print(line)
        if v == "FAIL":
            fails[0] += 1

    def pm(root, *args, trust=None):
        envp = dict(os.environ)
        envp.pop("QA_PM_TRUST_KEY", None); envp.pop("QA_PM_TRUST_ALLOW", None)
        if trust:
            envp["QA_PM_TRUST_KEY"], envp["QA_PM_TRUST_ALLOW"] = key, trust
        p = subprocess.run([probe, args[0], root] + list(args[1:]), capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=300, env=envp)
        log.write("$ qa_pm_probe %s %s\n%s%s\n" % (args[0], " ".join(args[1:]), p.stdout, p.stderr)); log.flush()
        m = re.search(r"^PM rc=(-?\d+) status=(\S+) (.*?) msg=(.*)$", p.stdout, re.M)
        if not m:
            return {"rc": None, "status": "NO_OUTPUT(exit %s)" % p.returncode, "kv": {}, "msg": p.stderr[-300:]}
        kv = dict(re.findall(r"(\w+)=(\S*)", m.group(3)))
        return {"rc": int(m.group(1)), "status": m.group(2), "kv": kv, "msg": m.group(4), "out": p.stdout}

    def hp(dll, pkgroot, req, png):
        if os.path.exists(png):
            os.remove(png)
        p = subprocess.run([host, "probe", dll, pkgroot, os.path.join(cases, "requests", req + ".json"), png], capture_output=True, text=True,
                           encoding="utf-8", errors="replace", timeout=300)
        log.write("$ qa_sub_host probe %s %s\n%s%s\n" % (req, png, p.stdout, p.stderr)); log.flush()
        m = re.search(r"PROBE rc=(-?\d+) status=(\S*) file=(\d) module=(.*?) msg=(.*)$", p.stdout, re.M)
        return {"rc": int(m.group(1)), "status": m.group(2), "file": m.group(3) == "1", "module": m.group(4), "msg": m.group(5)} if m else \
            {"rc": None, "status": "NO_OUTPUT(exit %s)" % p.returncode, "file": False, "module": "", "msg": (p.stdout + p.stderr)[-300:]}

    def sha(p):
        return hashlib.sha256(open(p, "rb").read()).hexdigest() if os.path.exists(p) else "missing"

    # ---------------------------------------------------------------- root A: fail-closed behaviour
    A = os.path.join(pmout, "rootA")
    shutil.rmtree(A, ignore_errors=True)
    r = pm(A, "open")
    rec(r["rc"] == 0 and r["kv"].get("trust_count") == "0", "PM01", "fresh manager opens; trust store empty (production default)", r["kv"])
    r = pm(A, "import", imp, "font.base", "1.0.0")
    rec(r["rc"] not in (0, None), "PM02", "import with no trusted key is refused (fail closed)", "%s %s" % (r["status"], r["msg"][:200]))
    r = pm(A, "trust", key, "data")
    rec(r["rc"] == 0, "PM03a", "fixture key trusted for class data only", r["kv"])
    r = pm(A, "open")
    rec(r["rc"] == 0 and r["kv"].get("trust_count") == "0", "PM03d", "trust added at run time is not persisted: a new session starts with an empty trust store", r["kv"])
    r = pm(A, "import", imp, "bb.subtitle", VER["bb.subtitle"], trust="data")   # AUTHOR-VALIDATION ADAPTATION V2
    rec(r["status"] == "BBF_E_UNTRUSTED" and "not in the trust store" not in r["msg"], "PM03b", "native module signed by a data-only key is refused", "%s %s" % (r["status"], r["msg"][:200]))
    r = pm(A, "entry", "bb.subtitle", trust="data")
    rec(r["rc"] != 0, "PM03c", "nothing resolvable after the refused native import", "%s" % r["status"])
    # tampered archive copy (one byte) must be refused even with the key
    tam = os.path.join(pmout, "tampered")
    shutil.rmtree(tam, ignore_errors=True); shutil.copytree(imp, tam)
    zp = os.path.join(tam, "bb.tpl.core-1.0.0.zip")
    b = bytearray(open(zp, "rb").read()); b[len(b) // 2] ^= 0x01; open(zp, "wb").write(bytes(b))
    r = pm(A, "import", tam, "bb.tpl.core", "1.0.0", trust="native,data")
    rec(r["rc"] not in (0, None) and "not in the trust store" not in r["msg"], "PM04", "archive altered after signing is refused", "%s %s" % (r["status"], r["msg"][:200]))
    r = pm(A, "active", "bb.tpl.core", trust="native,data")
    rec(r["rc"] != 0, "PM04b", "refused import leaves nothing active", r["kv"])

    # ---------------------------------------------------------------- root B: the reviewed packages, installed for real
    B = os.path.join(pmout, "rootB")
    shutil.rmtree(B, ignore_errors=True)
    r = pm(B, "open", trust="native,data")
    rec(r["rc"] == 0 and "SESSION_TRUST" in r.get("out", ""), "PM05", "session trust: fixture key trusted for native,data after bbf_pkg_open (runtime state, re-added per session)", r["kv"])
    for i, pid in enumerate(("font.base", "bb.tpl.core", "bb.subtitle")):
        r = pm(B, "import", imp, pid, VER[pid], trust="native,data")   # AUTHOR-VALIDATION ADAPTATION V2
        rec(r["rc"] == 0, "PM06%s" % "abc"[i], "import %s@%s (exact reviewed archive)" % (pid, VER[pid]), "%s %s" % (r["status"], r["msg"][:200]))
    for i, pid in enumerate(("font.base", "bb.tpl.core", "bb.subtitle")):
        r = pm(B, "verify", pid, trust="native,data")
        rec(r["rc"] == 0, "PM07%s" % "abc"[i], "bbf_pkg_verify %s" % pid, "%s %s" % (r["status"], r["msg"][:200]))
    dirs = {}
    for pid in ("font.base", "bb.tpl.core", "bb.subtitle"):
        r = pm(B, "active", pid, trust="native,data")
        dirs[pid] = r["kv"].get("dir", "")
        rec(r["rc"] == 0 and r["kv"].get("version") == VER[pid] and os.path.abspath(dirs[pid]).lower().startswith(os.path.abspath(B).lower()), "PM08",
            "%s@%s active inside the managed store" % (pid, VER[pid]), dirs[pid])   # AUTHOR-VALIDATION ADAPTATION V2
    r = pm(B, "entry", "bb.subtitle", trust="native,data")
    entry = r["kv"].get("entry", "")
    rec(r["rc"] == 0 and entry.lower().endswith("bb_subtitle.dll") and sha(entry) == REVIEWED_DLL, "PM09", "bbf_pkg_native_entry resolves the reviewed DLL inside the store",
        "%s sha256=%s" % (entry, sha(entry)[:16]))
    r = pm(B, "list", trust="native,data")
    log.write("list: %s\n" % r.get("out", ""))
    pkgroot = os.path.join(B, "packages")
    # module loaded from the installed path by the independent MSVC host; same bytes as the staged-layout run
    out = os.path.join(pmout, "probe"); os.makedirs(out, exist_ok=True)
    h = hp(entry, pkgroot, "R01_base", os.path.join(out, "r01.png"))
    same = sha(os.path.join(out, "r01.png")) == sha(os.path.join(plan_out, "r01.png"))
    rec(h["rc"] == 0 and h["module"].lower() == os.path.abspath(entry).lower() and same, "PM10", "installed module renders; frame identical to the staged-layout run",
        "rc=%s %s module=%s identical=%s" % (h["rc"], h["status"], h["module"], same))
    h = hp(entry, pkgroot, "P01_pin_exact", os.path.join(out, "p01.png"))
    same = sha(os.path.join(out, "p01.png")) == sha(os.path.join(plan_out, "p01.png"))
    rec(h["rc"] == 0 and same, "PM11", "pinned bb.karaoke@1.0.0 (template_sha256) resolved from the installed bb.tpl.core; frame identical to staged",
        "rc=%s %s identical=%s" % (h["rc"], h["status"], same))
    # find the installed bb.karaoke template.json
    tj = None
    for base, _, files in os.walk(dirs.get("bb.tpl.core") or pkgroot):
        if "template.json" in files and base.replace("\\", "/").rstrip("/").endswith("bb.karaoke/1.0.0"):
            tj = os.path.join(base, "template.json")
    rec(tj is not None, "PM12", "installed bb.karaoke template located", tj)
    if tj:
        orig = open(tj, "rb").read()
        try:
            open(tj, "wb").write(orig + b"\n")
            h = hp(entry, pkgroot, "P01_pin_exact", os.path.join(out, "p01_t.png"))
            rec(h["status"] == "BBF_E_VERIFY" and not h["file"], "PM13a", "installed template modified (1 byte appended): pinned render refused BBF_E_VERIFY, no output",
                "rc=%s %s file=%s msg=%s" % (h["rc"], h["status"], h["file"], h["msg"][:160]))
            r = pm(B, "verify", "bb.tpl.core", trust="native,data")
            rec(r["rc"] != 0, "PM13b", "bbf_pkg_verify detects the modified installed template", "%s %s" % (r["status"], r["msg"][:200]))
        finally:
            open(tj, "wb").write(orig)
        r = pm(B, "verify", "bb.tpl.core", trust="native,data")
        rec(r["rc"] == 0, "PM13c", "restored template verifies again", r["status"])
    # installed DLL modified on disk (not loaded): verify must notice
    db = open(entry, "rb").read() if os.path.exists(entry) else b""
    if db:
        try:
            bb = bytearray(db); bb[-1] ^= 0x01; open(entry, "wb").write(bytes(bb))
            r = pm(B, "verify", "bb.subtitle", trust="native,data")
            rec(r["rc"] != 0, "PM14a", "bbf_pkg_verify detects a modified installed bb_subtitle.dll", "%s %s" % (r["status"], r["msg"][:200]))
        finally:
            open(entry, "wb").write(db)
        rec(sha(entry) == REVIEWED_DLL, "PM14b", "installed DLL restored to the reviewed bytes", sha(entry)[:16])
    # template pack removed -> pinned template unavailable; module + fonts still work
    r = pm(B, "remove", "bb.tpl.core", "1.0.0", trust="native,data")
    rec(r["rc"] == 0, "PM15a", "bb.tpl.core@1.0.0 removed through the manager", "%s %s" % (r["status"], r["kv"].get("impact")))
    h = hp(entry, pkgroot, "P01_pin_exact", os.path.join(out, "p01_rm.png"))
    rec(h["status"] in ("BBF_E_NOT_FOUND", "BBF_E_UNAVAILABLE"), "PM15b", "pinned template after its package was removed: refused (NOT_FOUND/UNAVAILABLE)",
        "rc=%s %s file=%s msg=%s" % (h["rc"], h["status"], h["file"], h["msg"][:160]))
    r = pm(B, "import", imp, "bb.tpl.core", "1.0.0", trust="native,data")
    h = hp(entry, pkgroot, "P01_pin_exact", os.path.join(out, "p01_re.png"))
    same = sha(os.path.join(out, "p01_re.png")) == sha(os.path.join(plan_out, "p01.png"))
    rec(r["rc"] == 0 and h["rc"] == 0 and same, "PM15c", "re-import restores the pinned template; identical frame", "import %s, render %s, identical=%s" % (r["status"], h["status"], same))
    # font package removed -> render must fail truthfully, not fall back silently to a system font
    r = pm(B, "remove", "font.base", "1.0.0", trust="native,data")
    rec(r["rc"] == 0, "PM16a", "font.base@1.0.0 removed through the manager", "%s %s" % (r["status"], r["kv"].get("impact")))
    h = hp(entry, pkgroot, "R01_base", os.path.join(out, "r01_nofont.png"))
    rec(h["status"] in ("BBF_E_UNAVAILABLE", "BBF_E_NOT_FOUND") and not h["file"], "PM16b", "render without the font package: refused (UNAVAILABLE/NOT_FOUND), no output",
        "rc=%s %s msg=%s" % (h["rc"], h["status"], h["msg"][:160]))
    r = pm(B, "import", imp, "font.base", "1.0.0", trust="native,data")
    rec(r["rc"] == 0, "PM16c", "font.base re-imported", r["status"])
    rep.write("RESULT fail=%d\n" % fails[0]); rep.close(); log.close()
    return 1 if fails[0] else 0


if __name__ == "__main__":
    sys.exit(main())
