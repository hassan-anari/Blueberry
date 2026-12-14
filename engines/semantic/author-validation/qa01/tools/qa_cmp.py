#!/usr/bin/env python3
"""PH06-J-QA01: compare word scores of two runs (bbsem eval / qa_fp32_ref / qa decide outputs; keys "scores" or "importance").
  qa_cmp.py REF.jsonl RUN.jsonl TOL --label L [--tokdiff qa_tok_diff.json] [--json OUT] [--subset]
Reports max |d|, strict top-1 changes (any change of the arg-max word), null-alignment mismatches, word-list changes;
with --tokdiff, cases whose tokenisation differs from the upstream tokenizer are reported separately (expected to differ).
Exit 1 when a case with identical tokenisation exceeds TOL or has a null/word-list mismatch."""
import json, sys

def load(p):
    d = {}
    for l in open(p, encoding="utf-8"):
        if l.strip():
            j = json.loads(l)
            if j.get("skipped_multiwindow"): continue
            d[j["id"]] = j
    return d

def sc(j): return j.get("scores", j.get("importance"))

def main():
    ref, run, tol = load(sys.argv[1]), load(sys.argv[2]), float(sys.argv[3])
    label = sys.argv[sys.argv.index("--label") + 1] if "--label" in sys.argv else sys.argv[2]
    tokbad = set()
    if "--tokdiff" in sys.argv:
        td = json.load(open(sys.argv[sys.argv.index("--tokdiff") + 1], encoding="utf-8"))
        tokbad = {m["id"] for m in td["mismatches"]}
    res = {"label": label, "tolerance": tol, "cases": 0, "words": 0, "max_abs_diff": 0.0, "worst": None, "over_tol": [], "null_mismatch": [],
           "missing": [], "strict_top1_changes": [], "tokenizer_mismatch_cases": {"cases": 0, "max_abs_diff": 0.0, "null_mismatch": 0, "strict_top1_changes": 0}}
    subset = "--subset" in sys.argv  # compare only the cases present in RUN (RUN covers a subset of REF by design)
    for k, r in ref.items():
        n = run.get(k)
        if subset and n is None: continue
        if n is None or "error" in n: res["missing"].append(k); continue
        a, b = sc(r), sc(n)
        bucket = k in tokbad
        if bucket: res["tokenizer_mismatch_cases"]["cases"] += 1
        else: res["cases"] += 1
        if len(a) != len(b): res["null_mismatch" if not bucket else "missing"].append(f"{k}: word count {len(a)} vs {len(b)}"); continue
        for i, (x, y) in enumerate(zip(a, b)):
            if (x is None) != (y is None):
                if bucket: res["tokenizer_mismatch_cases"]["null_mismatch"] += 1
                else: res["null_mismatch"].append(f"{k}[{i}]")
                continue
            if x is None: continue
            d = abs(x - y)
            if bucket: res["tokenizer_mismatch_cases"]["max_abs_diff"] = max(res["tokenizer_mismatch_cases"]["max_abs_diff"], d); continue
            res["words"] += 1
            if d > res["max_abs_diff"]: res["max_abs_diff"], res["worst"] = d, f"{k}[{i}]"
            if d > tol: res["over_tol"].append(f"{k}[{i}] |d|={d:.6f}")
        va = [x if x is not None else -1 for x in a]; vb = [y if y is not None else -1 for y in b]
        if va and max(va) >= 0:
            ia = max(range(len(va)), key=lambda i: (va[i], -i)); ib = max(range(len(vb)), key=lambda i: (vb[i], -i))
            if ia != ib:
                if bucket: res["tokenizer_mismatch_cases"]["strict_top1_changes"] += 1
                else: res["strict_top1_changes"].append(f"{k}: {ia}->{ib} ref gap {va[ia]-va[ib]:.4f}")
    res["max_abs_diff"] = round(res["max_abs_diff"], 7)
    ok = not res["over_tol"] and not res["null_mismatch"] and not res["missing"]
    res["result"] = "PASS" if ok else "FAIL"
    short = {k: (v[:12] if isinstance(v, list) else v) for k, v in res.items()}
    short.update({f"n_{k}": len(res[k]) for k in ("over_tol", "null_mismatch", "missing", "strict_top1_changes")})
    print(json.dumps(short, ensure_ascii=False))
    if "--json" in sys.argv: json.dump(res, open(sys.argv[sys.argv.index("--json") + 1], "w", encoding="utf-8"), ensure_ascii=False, indent=1)
    sys.exit(0 if ok else 1)

if __name__ == "__main__":
    main()
