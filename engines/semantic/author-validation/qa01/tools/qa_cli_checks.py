#!/usr/bin/env python3
"""PH06-J-QA01 QA1 black-box checks of the REVIEWED bbsem.exe (exact artifact binary), driven by subprocess.
  qa_cli_checks.py BBSEM_EXE CONTRACT_FIXTURES_DIR WORK_DIR OUT.json [--model DIR --plugin DLL]
Checks (PASS/FAIL/INFO): X1 Rules determinism (byte-identical output, 3 processes); X2 output independent of ASR confidence;
X3 contract fixtures (valid accepted; the three contract-invalid transcripts refused); X4 malformed CLI inputs -> non-zero
exit 10+code, no crash; X5 binding pass-through (generation, host revision, transcript digest); X6 overrides via the CLI
survive Rules -> AUTO(model) and are labelled; X7 U+0000 in word text; X8 AUTO provenance with/without a model;
X9 no visual fields in the result (colour/font/style/layout/animation/position/start_us/end_us)."""
import json, os, subprocess, sys

R = []
def rec(kind, cid, detail): R.append({"id": cid, "result": kind, "detail": detail}); print(kind, cid, "-", detail, flush=True)
def chk(cid, ok, detail): rec("PASS" if ok else "FAIL", cid, detail)
def run(args, **kw): return subprocess.run(args, capture_output=True, timeout=600, **kw)

def main():
    exe, cfix, work, out = sys.argv[1:5]
    model = sys.argv[sys.argv.index("--model") + 1] if "--model" in sys.argv else None
    plugin = sys.argv[sys.argv.index("--plugin") + 1] if "--plugin" in sys.argv else None
    os.makedirs(work, exist_ok=True)
    base = json.load(open(os.path.join(cfix, "transcript-fa.json"), encoding="utf-8"))
    def write(name, doc, raw=None):
        p = os.path.join(work, name)
        with open(p, "wb") as f: f.write(raw if raw is not None else json.dumps(doc, ensure_ascii=False).encode("utf-8"))
        return p
    def analyze(path, *extra):
        o = path + ".out.json"
        if os.path.exists(o): os.remove(o)
        r = run([exe, "analyze", path, *extra, "--out", o])
        return r.returncode, (open(o, encoding="utf-8").read() if os.path.exists(o) else ""), r.stderr.decode("utf-8", "replace")
    p0 = write("t_base.json", base)
    outs = [analyze(p0)[1] for _ in range(3)]
    chk("X1", outs[0] and outs[0] == outs[1] == outs[2] and '"timing"' not in outs[0], f"Rules output byte-identical over 3 processes ({len(outs[0])} bytes, no timing)")
    d2 = json.loads(json.dumps(base))
    for i, w in enumerate(d2["words"]): w["confidence"] = [None, 0.0, 1.0, 0.123457][i % 4]
    rc, o2, _ = analyze(write("t_conf.json", d2))
    chk("X2", rc == 0 and o2 == outs[0] and "0.123457" not in o2 and '"semantic_scores_are_not_asr_confidence":true' in o2,
        "changing every ASR confidence (null/0/1/0.123457) leaves the result byte-identical; no ASR value echoed")
    exp = {"transcript-fa.json": 0, "transcript-word-ends-before-start.json": 12, "transcript-confidence-range.json": 12, "transcript-unknown-segment.json": 12}
    for f, want in exp.items():
        rc, _, err = analyze(os.path.join(cfix, f))
        chk("X3", (rc == 0) == (want == 0), f"contract fixture {f} (index valid={want == 0}): exit {rc} {err.strip()[:120]}")
    bad = {"not json": b"{", "empty": b"", "wrong schema": json.dumps({**base, "schema": "blueberry.transcript.v2"}).encode(),
           "words missing": json.dumps({k: v for k, v in base.items() if k != "words"}).encode(),
           "id pattern": json.dumps({**base, "words": [{**base["words"][0], "id": "w1"}]}).encode(),
           "invalid utf-8": json.dumps(base, ensure_ascii=False).encode("utf-8").replace("کافه".encode(), b"\xc3\x28")}
    for name, raw in bad.items():
        rc, _, err = analyze(write("bad_" + name.replace(" ", "_") + ".json", None, raw))
        chk("X4", rc not in (0,) and rc < 128 and rc != 0xC0000005, f"malformed '{name}': exit {rc} {err.strip()[:100]}")
    rc, o5, _ = analyze(p0, "--generation", "4242", "--host-revision", "subdoc-9/r17", "--transcript-sha256", "ab" * 32)
    j5 = json.loads(o5) if rc == 0 else {}
    b = j5.get("binding", {})
    chk("X5", rc == 0 and b.get("generation") == 4242 and b.get("host_revision") == "subdoc-9/r17" and b.get("transcript_sha256") == "ab" * 32 and len(b.get("projection_sha256", "")) == 64,
        f"binding pass-through: {json.dumps(b)[:200]}")
    rc, _, err = analyze(p0, "--transcript-sha256", "AB" * 32)
    chk("X5b", rc == 11, f"uppercase host transcript digest refused: exit {rc} {err.strip()[:80]}")
    ov = [{"word_id": "w000003", "emphasis": 0.91, "highlight": True, "approved": True}, {"word_id": "w000001", "highlight": False, "break_after": "sentence"},
          {"word_id": "w999999", "emphasis": 0.2}]
    po = write("ov.json", ov)
    rc1, a1, _ = analyze(p0, "--overrides", po)
    margs = ["--provider", "auto", "--model", model, "--plugin", plugin, "--threads", "2"] if model else ["--provider", "auto"]
    rc2, a2, _ = analyze(p0, "--overrides", po, *margs)
    def word(js, wid): return next(w for w in json.loads(js)["words"] if w["word_id"] == wid)
    ok = rc1 == 0 and rc2 == 0
    if ok:
        for js in (a1, a2):
            w3, w1 = word(js, "w000003"), word(js, "w000001")
            ok = ok and abs(w3["emphasis"] - 0.91) < 1e-9 and w3["highlight"] is True and w3["approved"] is True and w3["emphasis_source"] == "override" \
                 and w1["highlight"] is False and w1["break_after"] == "sentence" and w1["break_source"] == "override" and json.loads(js)["orphan_overrides"] == 1
    prov2 = json.loads(a2)["provenance"]["provider"] if rc2 == 0 else "-"
    chk("X6", ok, f"CLI overrides identical under rules and auto (auto provider: {prov2}); orphan counted")
    raw = json.dumps(base, ensure_ascii=False).replace('"text": "سلام"', '"text": "سل\\u0000ام"', 1).encode("utf-8")
    rc, o7, err = analyze(write("t_nul.json", None, raw))
    if rc != 0: chk("X7", True, f"word text with U+0000 refused: exit {rc} {err.strip()[:80]}")
    else:
        chk("X7", False, "word text \"سل\\u0000ام\" accepted; bound projection digest covers the truncated text \"سل\" (projection not byte-identical)")
    rc, o8, _ = analyze(p0, "--provider", "auto")
    p8 = json.loads(o8)["provenance"] if rc == 0 else {}
    chk("X8a", rc == 0 and p8.get("provider") == "rules" and p8.get("fallback_reason") and p8.get("model") is None, f"AUTO without model: {json.dumps(p8)[:200]}")
    if model:
        rc, o9, _ = analyze(p0, *margs)
        p9 = json.loads(o9)["provenance"] if rc == 0 else {}
        chk("X8b", rc == 0 and p9.get("provider") == "shenavasanj" and p9.get("model", {}).get("revision") == "c1f2c771b50e3febf38c095d2c2093063128e195" and not p9.get("fallback_reason"),
            f"AUTO with model: provider {p9.get('provider')}, runtime {p9.get('model', {}).get('runtime')}")
    words = json.loads(outs[0])["words"]; keys = set().union(*[w.keys() for w in words])
    vis = [k for k in keys if any(s in k for s in ("color", "colour", "font", "style", "layout", "anim", "position", "start_us", "end_us", "x", "y"))]
    chk("X9", not vis and keys == {"word_id", "importance", "confidence", "emphasis", "highlight", "break_after", "flags", "score_source", "emphasis_source", "highlight_source", "break_source", "uncertain", "approved"},
        f"per-word keys: {sorted(keys)}")
    json.dump({"checks": R, "pass": sum(r["result"] == "PASS" for r in R), "fail": sum(r["result"] == "FAIL" for r in R)}, open(out, "w", encoding="utf-8"), ensure_ascii=False, indent=1)
    print(f"qa_cli_checks: {sum(r['result'] == 'PASS' for r in R)} PASS, {sum(r['result'] == 'FAIL' for r in R)} FAIL")

if __name__ == "__main__":
    main()
