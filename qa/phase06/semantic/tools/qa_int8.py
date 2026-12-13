#!/usr/bin/env python3
"""PH06-J-QA01 QA3: INT8 parity assessed at score, ranking and DECISION level (not only max |d|).
  qa_int8.py OUT.json NAME=FILE.jsonl ...  --pairs A:B,A:B,...
Files: qa_sem_host decide outputs (importance + highlight/emphasis/break) or bbsem eval outputs (scores, 5 dp).
Per pair (A = reference): max/mean/p99 |d|, null-alignment mismatches, strict top-1 changes, top-1 changes beyond the
author's 0.05 rule, per-example Spearman (mean/min), 0.62-threshold crossings (all words, and words within +-0.05 of the
threshold in A), highlight decision flips and examples with any decision change (decide outputs only).
Criteria are the ones pre-declared in REVIEW.md section 3 (QA3-C1..C3); this script only measures and evaluates them."""
import json, sys

THR, BAND = 0.62, 0.05

def load(p):
    d = {}
    for l in open(p, encoding="utf-8"):
        if l.strip():
            j = json.loads(l)
            if "error" in j or j.get("skipped_multiwindow"): continue
            j["_s"] = j.get("importance", j.get("scores"))
            d[j["id"]] = j
    return d

def ranks(v):
    o = sorted(range(len(v)), key=lambda i: v[i]); r = [0.0] * len(v); i = 0
    while i < len(o):
        j = i
        while j + 1 < len(o) and v[o[j + 1]] == v[o[i]]: j += 1
        for k in range(i, j + 1): r[o[k]] = (i + j) / 2.0
        i = j + 1
    return r

def spearman(a, b):
    if len(a) < 3: return None
    ra, rb = ranks(a), ranks(b); n = len(a); ma, mb = sum(ra) / n, sum(rb) / n
    num = sum((x - ma) * (y - mb) for x, y in zip(ra, rb)); da = sum((x - ma) ** 2 for x in ra) ** .5; db = sum((y - mb) ** 2 for y in rb) ** .5
    return 1.0 if da == 0 or db == 0 else num / (da * db)

def pair(A, B):
    ids = [k for k in A if k in B]
    diffs, nullmm, top1, top1tol, sp, cross, band, bandcross = [], 0, [], 0, [], 0, 0, 0
    hl_words = hl_flip = 0; ex_dec = 0; flips = []; wl = 0
    for k in ids:
        a, b = A[k]["_s"], B[k]["_s"]
        if len(a) != len(b): wl += 1; continue
        pa, pb = [], []
        for i, (x, y) in enumerate(zip(a, b)):
            if (x is None) != (y is None): nullmm += 1; continue
            if x is None: continue
            diffs.append(abs(x - y)); pa.append(x); pb.append(y)
            if (x >= THR) != (y >= THR): cross += 1
            if abs(x - THR) < BAND:
                band += 1
                if (x >= THR) != (y >= THR): bandcross += 1
        va = [x if x is not None else -1 for x in a]; vb = [y if y is not None else -1 for y in b]
        if va and max(va) >= 0:
            ia = max(range(len(va)), key=lambda i: (va[i], -i)); ib = max(range(len(vb)), key=lambda i: (vb[i], -i))
            if ia != ib:
                top1.append(f"{k}: {ia}->{ib} (A gap {va[ia]-va[ib]:.4f})")
                if abs(va[ia] - va[ib]) > 0.05: top1tol += 1
        s = spearman(pa, pb)
        if s is not None: sp.append(s)
        if "highlight" in A[k] and "highlight" in B[k]:
            ha, hb = A[k]["highlight"], B[k]["highlight"]; changed = False
            for i, (x, y) in enumerate(zip(ha, hb)):
                hl_words += 1
                if x != y: hl_flip += 1; changed = True; flips.append(f"{k}[{i}] {x}->{y} ({a[i]}->{b[i]})")
            if A[k].get("break") != B[k].get("break") or A[k].get("emphasis") is None: changed = True
            ex_dec += changed
    diffs.sort(); n = len(diffs)
    return {"examples": len(ids), "words_scored": n, "word_list_mismatch": wl,
            "max_abs_diff": round(diffs[-1], 7) if n else 0, "mean_abs_diff": round(sum(diffs) / n, 7) if n else 0,
            "p99_abs_diff": round(diffs[int(0.99 * (n - 1))], 7) if n else 0, "null_mismatch": nullmm,
            "strict_top1_changes": len(top1), "strict_top1_change_pct": round(100.0 * len(top1) / max(1, len(ids)), 3),
            "top1_changes_beyond_0.05": top1tol, "top1_examples": top1[:20],
            "spearman_mean": round(sum(sp) / len(sp), 5) if sp else None, "spearman_min": round(min(sp), 5) if sp else None,
            "threshold_0.62_crossings": cross, "words_within_0.05_of_threshold": band, "crossings_within_band": bandcross,
            "highlight_words": hl_words, "highlight_flips": hl_flip,
            "highlight_agreement_pct": round(100.0 * (hl_words - hl_flip) / hl_words, 4) if hl_words else None,
            "examples_with_decision_change": ex_dec if hl_words else None, "highlight_flip_examples": flips[:25]}

def main():
    out = sys.argv[1]; files = {}; pairs = []
    for a in sys.argv[2:]:
        if a.startswith("--pairs"): continue
        if "=" in a: n, p = a.split("=", 1); files[n] = load(p)
    pairs = sys.argv[sys.argv.index("--pairs") + 1].split(",")
    res = {}
    for pr in pairs:
        a, b = pr.split(":")
        if a in files and b in files: res[pr] = pair(files[a], files[b])
        else: res[pr] = {"missing": [x for x in (a, b) if x not in files]}
    json.dump(res, open(out, "w", encoding="utf-8"), ensure_ascii=False, indent=1)
    for k, v in res.items():
        print(k, json.dumps({x: v.get(x) for x in ("examples", "max_abs_diff", "p99_abs_diff", "null_mismatch", "strict_top1_changes",
              "top1_changes_beyond_0.05", "spearman_mean", "spearman_min", "threshold_0.62_crossings", "crossings_within_band",
              "highlight_flips", "highlight_agreement_pct", "examples_with_decision_change")}))

if __name__ == "__main__":
    main()
