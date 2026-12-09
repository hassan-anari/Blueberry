#!/usr/bin/env python3
"""PH06-J-QA01: compare native `bbsem tokenize` output with qa_tok_ref.py output, per case and category.
  qa_tok_diff.py CASES.jsonl REF.jsonl NATIVE.jsonl VOCAB.txt OUT.json
Classifies every mismatch: ids differ / word map differs / zero-token disagreement; prints the tokens for review.
Exit code 0 always (this is a measurement; REVIEW.md classifies the result)."""
import json, sys
cases = [json.loads(l) for l in open(sys.argv[1], encoding="utf-8") if l.strip()]
ref = {j["id"]: j for j in map(json.loads, open(sys.argv[2], encoding="utf-8"))}
nat = {j["id"]: j for j in map(json.loads, open(sys.argv[3], encoding="utf-8"))}
voc = [l.rstrip("\n").rstrip("\r") for l in open(sys.argv[4], encoding="utf-8")]
per_cat, rows = {}, []
for c in cases:
    r, n = ref.get(c["id"]), nat.get(c["id"])
    pc = per_cat.setdefault(c["cat"], {"cases": 0, "identical": 0, "mismatch": []})
    pc["cases"] += 1
    if n is None:
        pc["mismatch"].append(c["id"]); rows.append({"id": c["id"], "cat": c["cat"], "kind": "native missing"}); continue
    if r["input_ids"] == n["input_ids"] and r["word_ids"] == n["word_ids"]:
        pc["identical"] += 1; continue
    words = [w for w in c["text"].split(" ") if w]
    def wc(wids): return {i: sum(1 for x in wids if x == i) for i in range(len(words))}
    rz = [i for i, k in wc(r["word_ids"]).items() if k == 0]; nz = [i for i, k in wc(n["word_ids"]).items() if k == 0]
    kind = "ids differ" if r["input_ids"] != n["input_ids"] else "word map differs"
    pc["mismatch"].append(c["id"])
    rows.append({"id": c["id"], "cat": c["cat"], "kind": kind, "text": c["text"][:160],
                 "ref_tokens": [voc[i] for i in r["input_ids"][:40]], "native_tokens": [voc[i] for i in n["input_ids"][:40]],
                 "ref_zero_token_words": rz, "native_zero_token_words": nz,
                 "first_scored_token_changes": wc(r["word_ids"]) != wc(n["word_ids"])})
tot = sum(v["cases"] for v in per_cat.values()); ok = sum(v["identical"] for v in per_cat.values())
res = {"cases": tot, "identical": ok, "mismatched": tot - ok, "per_category": per_cat, "mismatches": rows}
json.dump(res, open(sys.argv[5], "w", encoding="utf-8"), ensure_ascii=False, indent=1)
print(json.dumps({"cases": tot, "identical": ok, "mismatched": tot - ok,
                  "per_category": {k: f"{v['identical']}/{v['cases']}" for k, v in per_cat.items()}}, ensure_ascii=False))
