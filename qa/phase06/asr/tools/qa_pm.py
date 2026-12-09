#!/usr/bin/env python3
"""PH06-H-QA01: re-runs the EXACT reviewed asr_pkg_probe.exe (from test artifact 16298196859) against the real package
manager, then QA negative controls on mutated copies of the package set (QA-owned).

    python qa_pm.py --probe asr_pkg_probe.exe --dist dist --work DIR --report DIR/qa_pm.json
"""
import argparse, json, os, re, shutil, subprocess, sys

R = []


def rec(cid, status, title, details=""):
    R.append({"id": cid, "status": status, "title": title, "details": details})
    print(f"{status:4} {cid:<5} {title} — {details}")


def probe(a, root, dist, *extra):
    p = subprocess.run([a.probe, *extra] if extra else [a.probe, "install", root, dist], capture_output=True, text=True,
                       encoding="utf-8", errors="replace", timeout=900)
    lines = {}
    for l in p.stdout.splitlines():
        m = re.match(r"^(PASS|FAIL) (K\d\d)\s+(.*)$", l)
        if m:
            lines[m.group(2)] = (m.group(1), m.group(3))
    return p.returncode, lines, p.stdout


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--probe", required=True)
    ap.add_argument("--dist", required=True)
    ap.add_argument("--work", required=True)
    ap.add_argument("--report", required=True)
    a = ap.parse_args()
    work = os.path.abspath(a.work)
    shutil.rmtree(work, ignore_errors=True)
    os.makedirs(work)
    log = open(os.path.join(work, "probe_runs.txt"), "w", encoding="utf-8")

    rc, k, out = probe(a, os.path.join(work, "pm0"), a.dist)
    log.write("== control\n" + out)
    fails = [x for x, v in k.items() if v[0] != "PASS"]
    rec("M01", "PASS" if rc == 0 and len(k) >= 12 and not fails else "FAIL",
        "exact reviewed asr_pkg_probe: install/verify/tamper on the real package manager (test-trust build)",
        f"exit {rc}; {len(k)} checks; failing {fails}")
    rc2, k2, out2 = probe(a, None, None, "remove", os.path.join(work, "pm0"), "bb.asr.fa.shenava-rizeh-v1.6")
    log.write("== remove\n" + out2)
    rec("M02", "PASS" if rc2 == 0 and k2.get("K13", ("",))[0] == "PASS" else "FAIL", "removal through the package manager", f"exit {rc2}")

    def mutated(cid, title, mutate, expect_fail_id, want_rc_re):
        d = os.path.join(work, cid + "_dist")
        shutil.copytree(a.dist, d)
        mutate(d)
        rc, k, out = probe(a, os.path.join(work, cid), d)
        log.write(f"== {cid}\n" + out)
        st, det = k.get(expect_fail_id, ("MISSING", ""))
        m = re.search(r"rc=(-?\d+)", det)
        got = int(m.group(1)) if m else None
        ok = rc != 0 and st == "FAIL" and got is not None and re.fullmatch(want_rc_re, str(got))
        rec(cid, "PASS" if ok else "FAIL", title, f"probe exit {rc}; {expect_fail_id} {st} rc={got} (want {want_rc_re}); {det[:160]}")

    mod = lambda d: os.path.join(d, "packages", "module.asr")

    def flip_zip(d):
        p = os.path.join(mod(d), "module.asr-1.0.0.zip")
        b = bytearray(open(p, "rb").read())
        b[len(b) // 2] ^= 0x01
        open(p, "wb").write(bytes(b))
    mutated("M10", "engine archive with one flipped byte refused at import", flip_zip, "K04", r"-5|-9|-4")

    def flip_sig(d):
        p = os.path.join(mod(d), "module.asr-1.0.0.manifest.json.sig")
        s = open(p, "rb").read()
        j = json.loads(s)
        sig = j.get("signature") or j.get("sig")
        key = "signature" if "signature" in j else "sig"
        if isinstance(sig, str) and len(sig) > 4:
            c = sig[2]
            j[key] = sig[:2] + ("0" if c != "0" else "1") + sig[3:]
            open(p, "w").write(json.dumps(j))
        else:
            b = bytearray(s); b[len(b) // 2] ^= 0x01; open(p, "wb").write(bytes(b))
    mutated("M11", "engine manifest signature altered refused at import", flip_sig, "K04", r"-5|-6|-4")

    def edit_manifest(d):
        p = os.path.join(mod(d), "module.asr-1.0.0.manifest.json")
        j = json.load(open(p, encoding="utf-8"))
        j["description"] = j.get("description", "") + " (tampered)"
        open(p, "w", encoding="utf-8").write(json.dumps(j, indent=1, ensure_ascii=False) + "\n")
    mutated("M12", "engine manifest edited after signing refused at import", edit_manifest, "K04", r"-5|-6")

    def foreign_key(d):
        p = os.path.join(d, "test-trust.json")
        j = json.load(open(p, encoding="utf-8"))
        for k in j["keys"]:
            k["public_key_hex"] = "11" * 32
        open(p, "w", encoding="utf-8").write(json.dumps(j))
    mutated("M13", "packages signed by a key the trust store does not hold refused", foreign_key, "K04", r"-6|-5")

    def no_engine(d):
        shutil.rmtree(mod(d))
        os.makedirs(mod(d))
    rc, k, out = (None, None, None)
    d = os.path.join(work, "M14_dist")
    shutil.copytree(a.dist, d)
    no_engine(d)
    rc, k, out = probe(a, os.path.join(work, "M14"), d)
    log.write("== M14\n" + out)
    dep = [x for x in ("K06", "K07", "K08") if x in k and "rc=-8" in k[x][1]]
    rec("M14", "PASS" if rc != 0 and len(dep) == 3 else "FAIL", "model packages refused without the engine package (dependency enforcement)",
        f"exit {rc}; K06-K08 with BBF_E_DEPENDENCY: {dep}; " + "; ".join(f"{x}:{k.get(x, ('?', ''))[1][:60]}" for x in ("K06", "K07", "K08")))
    log.close()
    s = {"PASS": 0, "FAIL": 0, "INFO": 0}
    for r in R:
        s[r["status"]] += 1
    json.dump({"summary": s, "results": R}, open(a.report, "w", encoding="utf-8"), indent=1, ensure_ascii=False)
    print(f"qa_pm: {s['PASS']} PASS, {s['FAIL']} FAIL")
    sys.exit(1 if s["FAIL"] else 0)


if __name__ == "__main__":
    main()
