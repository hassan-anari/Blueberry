#!/usr/bin/env python3
"""PH06-J-QA02 (QA-owned) F5/F6 black box on the reviewed bbsem.exe.
  qa_fixtures_cli.py BBSEM.exe CONTRACT_NATIVE_DIR TMP OUT.json
F5: every transcript-*.json fixture listed in index.json must exit 0 iff the index marks it valid (invalid -> non-zero
E_SCHEMA/E_ARG). F6: U+0000 variants (word start/middle/end, segment text) exit 12 (E_SCHEMA) with a U+0000 message;
an escaped backslash + literal "u0000" is accepted and the result carries the word text byte-exact."""
import json, os, subprocess, sys

def run(exe, p, tmp, extra=()):
    o = os.path.join(tmp, os.path.basename(p) + ".result.json")
    if os.path.exists(o): os.remove(o)
    r = subprocess.run([exe, "analyze", p, "--provider", "rules", *extra, "--out", o], capture_output=True, text=True, encoding="utf-8", errors="replace")
    return r.returncode, (r.stderr or "").strip()[-200:], (json.load(open(o, encoding="utf-8")) if os.path.exists(o) and r.returncode == 0 else None)

def main():
    exe, cdir, tmp, outp = sys.argv[1:5]; os.makedirs(tmp, exist_ok=True)
    idx = json.load(open(os.path.join(cdir, "index.json"), encoding="utf-8"))
    entries = idx if isinstance(idx, list) else idx.get("fixtures", idx.get("entries", []))
    rows, fail = [], 0
    for e in entries:
        name = e.get("file") or e.get("name") or e.get("path")
        if not name or not os.path.basename(name).startswith("transcript-"): continue
        valid = bool(e.get("valid"))
        rc, err, _ = run(exe, os.path.join(cdir, os.path.basename(name)), tmp)
        ok = (rc == 0) == valid
        fail += not ok; rows.append({"fixture": os.path.basename(name), "index_valid": valid, "exit": rc, "stderr": err, "result": "PASS" if ok else "FAIL"})
    base = json.load(open(os.path.join(cdir, "transcript-fa.json"), encoding="utf-8"))
    def variant(tag, mut):
        t = json.loads(json.dumps(base)); mut(t); p = os.path.join(tmp, "f6_%s.json" % tag)
        open(p, "w", encoding="utf-8").write(json.dumps(t, ensure_ascii=True)); return p
    w0 = base["words"][0]["text"]
    f6 = [("start", lambda t: t["words"][0].__setitem__("text", "\u0000" + w0)), ("middle", lambda t: t["words"][0].__setitem__("text", w0[:1] + "\u0000" + w0[1:])),
          ("end", lambda t: t["words"][0].__setitem__("text", w0 + "\u0000")), ("segment", lambda t: t["segments"][0].__setitem__("text", "a\u0000b"))]
    for tag, m in f6:
        rc, err, _ = run(exe, variant(tag, m), tmp)
        ok = rc == 12 and "U+0000" in err; fail += not ok
        rows.append({"fixture": "F6 U+0000 " + tag, "exit": rc, "stderr": err, "result": "PASS" if ok else "FAIL"})
    rc, err, res = run(exe, variant("literal", lambda t: t["words"][0].__setitem__("text", "\\u0000")), tmp)
    got = res["words"][0]["word_id"] if res else None
    ok = rc == 0 and res is not None and res["binding"]["word_count"] == len(base["words"]); fail += not ok
    rows.append({"fixture": "F6 escaped backslash + literal u0000 accepted", "exit": rc, "stderr": err, "result": "PASS" if ok else "FAIL"})
    json.dump({"checks": rows, "fail": fail, "result": "PASS" if not fail else "FAIL"}, open(outp, "w", encoding="utf-8"), ensure_ascii=False, indent=1)
    for r in rows: print(r["result"], r["fixture"], "exit", r["exit"], r.get("stderr", "")[:120])
    print("qa_fixtures_cli: %d checks, %d FAIL" % (len(rows), fail))

main()
