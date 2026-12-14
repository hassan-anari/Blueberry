#!/usr/bin/env python3
"""PH06-J-MODEL01 F2 verdict. Evaluates ONLY the gates pre-declared in docs/.../J-MODEL/F2_CRITERIA.md (unchanged from
Issue #69 / QA #58: highlight decision agreement >= 99.0 %, strict top-1 agreement >= 97.0 %, FP32 reference = native
ORT FP32 on the same machine, frozen 321-case corpus, no tie band, no policy change). Measurement itself is QA's
unchanged qa_int8.py; this script only reads its JSON.

  per-CPU:   f2_verdict.py cpu  QA_INT8.json CPU.json CORPUS.jsonl OUT.json
  aggregate: f2_verdict.py all  OUT.json PER_CPU_1.json [PER_CPU_2.json ...]
A candidate PASSES only if it passes both gates on every recorded CPU family AND at least two distinct families were
recorded. Anything else is FAIL (a gate failed) or INSUFFICIENT-FAMILIES (fewer than two families recorded)."""
import json, sys

HL_MIN, TOP1_MIN, FAMILIES_MIN = 99.0, 97.0, 2
CANDS = ["int8w", "int8pc"]

def per_cpu(qa, cpu, corpus, out):
    q = json.load(open(qa, encoding="utf-8")); c = json.load(open(cpu, encoding="utf-8"))
    n_corpus = sum(1 for l in open(corpus, encoding="utf-8") if l.strip())
    res = {"cpu": c, "family_key": c["family_key"], "corpus_cases": n_corpus, "gates": {"highlight_agreement_pct_min": HL_MIN, "strict_top1_agreement_pct_min": TOP1_MIN}, "candidates": {}}
    for k in CANDS:
        r = q.get(f"fp32:{k}")
        if not r or "missing" in r:
            res["candidates"][k] = {"verdict": "NOT_RUN", "reason": "no measurement"}; continue
        ex = r["examples"]; top1 = 100.0 * (ex - r["strict_top1_changes"]) / ex if ex else 0.0
        hl = r["highlight_agreement_pct"]
        complete = ex == n_corpus and r["word_list_mismatch"] == 0
        ok_hl = hl is not None and hl >= HL_MIN; ok_t1 = top1 >= TOP1_MIN
        res["candidates"][k] = {"examples": ex, "complete_corpus": complete, "highlight_agreement_pct": hl, "highlight_flips": r["highlight_flips"],
                                "highlight_words": r["highlight_words"], "strict_top1_changes": r["strict_top1_changes"],
                                "strict_top1_agreement_pct": round(top1, 3), "null_mismatch": r["null_mismatch"], "max_abs_diff": r["max_abs_diff"],
                                "p99_abs_diff": r["p99_abs_diff"], "spearman_mean": r["spearman_mean"], "spearman_min": r["spearman_min"],
                                "threshold_0.62_crossings": r["threshold_0.62_crossings"], "examples_with_decision_change": r["examples_with_decision_change"],
                                "highlight_gate": "PASS" if ok_hl else "FAIL", "top1_gate": "PASS" if ok_t1 else "FAIL",
                                "verdict": "PASS" if (ok_hl and ok_t1 and complete) else ("FAIL" if complete else "INCOMPLETE")}
    json.dump(res, open(out, "w", encoding="utf-8"), indent=1, ensure_ascii=False)
    for k, v in res["candidates"].items():
        print(f"[{res['family_key']}] {k}: {v.get('verdict')} highlight {v.get('highlight_agreement_pct')} % (>= {HL_MIN}), strict top-1 {v.get('strict_top1_agreement_pct')} % (>= {TOP1_MIN}), examples {v.get('examples')}/{n_corpus}")

def aggregate(out, files):
    runs = [json.load(open(f, encoding="utf-8")) for f in files]
    fams = {}
    for r in runs:
        if r["family_key"] in fams: sys.exit(f"two recorded runs for family {r['family_key']}: the one-run-per-family rule is violated")
        fams[r["family_key"]] = r
    res = {"families": sorted(fams), "families_recorded": len(fams), "families_required": FAMILIES_MIN, "candidates": {}}
    for k in CANDS:
        per = {f: fams[f]["candidates"].get(k, {}) for f in fams}
        vs = [p.get("verdict") for p in per.values()]
        if any(v != "PASS" for v in vs): verdict = "FAIL" if "FAIL" in vs else "INCOMPLETE"
        elif len(fams) < FAMILIES_MIN: verdict = "INSUFFICIENT-FAMILIES"
        else: verdict = "PASS"
        res["candidates"][k] = {"verdict": verdict, "per_family": {f: {x: p.get(x) for x in ("highlight_agreement_pct", "strict_top1_agreement_pct", "highlight_flips", "strict_top1_changes", "verdict")} for f, p in per.items()}}
    passing = [k for k in CANDS if res["candidates"][k]["verdict"] == "PASS"]
    res["passing_int8_candidates"] = passing
    res["objective_quality_verdict"] = ("INT8 CANDIDATE PASSES: " + ", ".join(passing)) if passing else "NO INT8 CANDIDATE PASSES -> evaluate FP32 as the V1 model path"
    json.dump(res, open(out, "w", encoding="utf-8"), indent=1)
    print(json.dumps(res, indent=1))

if __name__ == "__main__":
    if sys.argv[1] == "cpu": per_cpu(*sys.argv[2:6])
    elif sys.argv[1] == "all": aggregate(sys.argv[2], sys.argv[3:])
    else: sys.exit(__doc__)
