#!/usr/bin/env python3
"""Word-level score parity between a native bbsem eval output and a reference (PH06-J01 J4/J6).

  compare_scores.py REF.jsonl NATIVE.jsonl TOL [--label L] [--json OUT.json]

REF lines: {"id","words","scores"} (PR #8 / PyTorch / Python-ORT references); lines with "skipped_multiwindow" ignored.
Checks per example: identical word list (no word lost, merged or re-ordered), |native - ref| <= TOL for every word
both scored, null/unscored agreement, and the top-scoring word index identical (emphasis cannot move to a neighbour).
Exit 1 on any failure."""
import json, sys

def main():
    ref = {}
    for l in open(sys.argv[1], encoding="utf-8"):
        if l.strip():
            j = json.loads(l)
            if not j.get("skipped_multiwindow"): ref[j["id"]] = j
    nat = {j["id"]: j for j in map(json.loads, open(sys.argv[2], encoding="utf-8"))}
    tol = float(sys.argv[3]); label = sys.argv[sys.argv.index("--label") + 1] if "--label" in sys.argv else sys.argv[2]
    bad, mx, words, argmax_bad, null_bad, worst = [], 0.0, 0, 0, 0, None
    for k, r in ref.items():
        n = nat.get(k)
        if not n: bad.append(f"{k}: missing"); continue
        if n["words"] != r["words"]: bad.append(f"{k}: word list differs"); continue
        rs, ns = r["scores"], n["scores"]
        for i, (a, b) in enumerate(zip(rs, ns)):
            if (a is None) != (b is None): null_bad += 1; bad.append(f"{k}[{i}]: scored/unscored mismatch"); continue
            if a is None: continue
            words += 1; d = abs(a - b)
            if d > mx: mx, worst = d, f"{k}[{i}] {r['words'][i]}"
            if d > tol: bad.append(f"{k}[{i}] {r['words'][i]}: |{b}-{a}|={d:.6f} > {tol}")
        va = [(s if s is not None else -1) for s in rs]; vb = [(s if s is not None else -1) for s in ns]
        ia, ib = max(range(len(va)), key=lambda i: (va[i], -i)), max(range(len(vb)), key=lambda i: (vb[i], -i))
        if ia != ib and abs(va[ia] - va[ib]) > tol: argmax_bad += 1; bad.append(f"{k}: top word {ia} vs {ib}")
    res = {"label": label, "examples": len(ref), "words_compared": words, "max_abs_diff": round(mx, 7), "worst": worst,
           "tolerance": tol, "top_word_mismatch": argmax_bad, "null_mismatch": null_bad, "failures": len(bad), "first_failures": bad[:15]}
    print(json.dumps(res, ensure_ascii=False))
    if "--json" in sys.argv: json.dump(res, open(sys.argv[sys.argv.index("--json") + 1], "w", encoding="utf-8"), ensure_ascii=False, indent=1)
    sys.exit(1 if bad else 0)

if __name__ == "__main__":
    main()
