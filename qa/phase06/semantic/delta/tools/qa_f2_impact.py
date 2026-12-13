#!/usr/bin/env python3
"""PH06-J-QA02 (QA-owned) Q4: practical-impact classification of FP32 -> INT8 decision changes (decide outputs).
  qa_f2_impact.py FP32.jsonl INT8.jsonl OUT.json
For every strict top-1 change: the FP32 score gap between the FP32 top-1 and the INT8 top-1 word. For every case with a
highlight flip: flips paired as (on, off) within the case and the FP32 emphasis gap of each pair; flips not pairable are
threshold/count changes. Classification only; the QA3-C2 criteria are not changed."""
import json, sys
L = lambda p: {j["id"]: j for j in (json.loads(l) for l in open(p, encoding="utf-8") if l.strip()) if "error" not in j}
F, I = L(sys.argv[1]), L(sys.argv[2])
top, pairs, unpaired, cases = [], [], [], 0
for k in F:
    if k not in I: continue
    a, b = F[k]["importance"], I[k]["importance"]
    va = [x if x is not None else -1 for x in a]; vb = [y if y is not None else -1 for y in b]
    if va and max(va) >= 0:
        ia = max(range(len(va)), key=lambda i: (va[i], -i)); ib = max(range(len(vb)), key=lambda i: (vb[i], -i))
        if ia != ib: top.append({"id": k, "fp32_gap": round(va[ia] - va[ib], 5), "fp32_top": round(va[ia], 4), "int8_top_in_fp32": round(va[ib], 4)})
    ha, hb, ea = F[k]["highlight"], I[k]["highlight"], F[k]["emphasis"]
    on = [i for i, (x, y) in enumerate(zip(ha, hb)) if x == 0 and y == 1]; off = [i for i, (x, y) in enumerate(zip(ha, hb)) if x == 1 and y == 0]
    if on or off: cases += 1
    for p, q in zip(on, off): pairs.append({"id": k, "on": p, "off": q, "fp32_emphasis_gap": round(abs((ea[q] or 0) - (ea[p] or 0)), 5)})
    for r in on[len(off):] + off[len(on):]: unpaired.append({"id": k, "word": r, "fp32_emphasis": ea[r]})
g = sorted(t["fp32_gap"] for t in top); pg = sorted(p["fp32_emphasis_gap"] for p in pairs)
res = {"strict_top1_changes": len(top), "top1_fp32_gap_max": g[-1] if g else None, "top1_fp32_gap_median": g[len(g) // 2] if g else None,
       "highlight_cases_changed": cases, "swap_pairs": len(pairs), "swap_fp32_gap_max": pg[-1] if pg else None, "swap_fp32_gap_median": pg[len(pg) // 2] if pg else None,
       "swaps_within_0.02": sum(1 for x in pg if x <= 0.02), "unpaired_flips (threshold/count changes)": len(unpaired), "top1": top, "unpaired": unpaired}
json.dump(res, open(sys.argv[3], "w"), indent=1)
print(json.dumps({k: v for k, v in res.items() if k not in ("top1", "unpaired")}))
