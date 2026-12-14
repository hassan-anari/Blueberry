# Copied unchanged from PR #8 @ 62cd866b592a4f49ebb7b83bdc9583dce03d8d0a spikes/subtitle_intelligence (reviewed feasibility source).
#!/usr/bin/env python3
"""Persian semantic evaluation (development-time scorer; numpy only, no model).

  sem_eval.py EVAL.jsonl FP32_REF.jsonl OUT_DIR name=path.jsonl [name=path.jsonl ...]

EVAL.jsonl     eval/semantic_eval_fa.jsonl (115 AI-authored sentences, ref_machine_assisted = AI-chosen emphasis words)
FP32_REF.jsonl shenavasanj/reference.py output (upstream PyTorch FP32 = parity reference)
name=path      per-provider word scores from `bbsi sem-eval` (rules, freq, native int8/fp32/int4 on tract, hybrid)

Writes OUT/semantic_results.json, OUT/semantic_results.md and OUT/owner_review_dataset.csv.
Labels: references are MACHINE-ASSISTED (no native human judgement); parity numbers vs FP32 are exact measurements.
"""
import csv, json, math, os, re, sys
import numpy as np

PUNCT = ".,!?:;\"'()[]«»…،؛؟٫٬"
def key(w):
    w = w.strip(PUNCT).strip("\u200c")
    w = w.replace("ي", "ی").replace("ك", "ک")
    w = re.sub("[\u064b-\u0652\u0670\u0640]", "", w)
    return w.lower()

def rankdata(a):
    a = np.asarray(a, float); o = np.argsort(a, kind="mergesort"); r = np.empty(len(a)); r[o] = np.arange(len(a))
    # average ties
    vals, inv, cnt = np.unique(a, return_inverse=True, return_counts=True)
    sums = np.zeros(len(vals)); np.add.at(sums, inv, r); return (sums / cnt)[inv]
def spearman(a, b):
    if len(a) < 2 or np.std(a) == 0 or np.std(b) == 0: return float("nan")
    return float(np.corrcoef(rankdata(a), rankdata(b))[0, 1])
def pearson(a, b):
    if len(a) < 2 or np.std(a) == 0 or np.std(b) == 0: return float("nan")
    return float(np.corrcoef(a, b)[0, 1])

FUNC = set("و در به از که این آن اون را رو با برای تا یا هم می اما ولی اگر اگه چون پس بر هر خود ما من تو شما او است هست بود شد شده کرد کند ها های نیز روی بین ای دارد باید شود یک یه همه همه‌ی وقتی چه آیا".split())
FILL = set("خب ام اوم امم اه آه اوه یعنی دیگه حالا مثلا ببین ببینید راستش بابا آره خلاصه".split())

def topk(scores, k):
    idx = sorted(range(len(scores)), key=lambda i: (-scores[i], i))
    return set(idx[:k])

def main():
    ev = [json.loads(l) for l in open(sys.argv[1], encoding="utf-8") if l.strip()]
    ref = {r["id"]: r for r in (json.loads(l) for l in open(sys.argv[2], encoding="utf-8") if l.strip())}
    out = sys.argv[3]; os.makedirs(out, exist_ok=True)
    prov = {}
    for a in sys.argv[4:]:
        n, p = a.split("=", 1)
        prov[n] = {r["id"]: r for r in (json.loads(l) for l in open(p, encoding="utf-8") if l.strip())}
    prov_all = dict(prov); prov_all["shenavasanj_fp32_pytorch"] = {i: {"words": r["words"], "scores": r["scores"]} for i, r in ref.items()}
    res = {"n_examples": len(ev), "categories": {}, "reference_kind": "machine-assisted (AI-authored sentences and AI-selected emphasis words; NOT native human judgement)",
           "providers": {}}
    for e in ev: res["categories"][e["category"]] = res["categories"].get(e["category"], 0) + 1
    # ---- parity of every provider vs FP32 PyTorch reference
    for name, P in prov_all.items():
        a_all, b_all, per_utt, top_agree, maxd, align_ok = [], [], [], [], 0.0, 0
        for e in ev:
            r = ref[e["id"]]; p = P[e["id"]]
            if p["words"] != r["words"]: continue
            align_ok += 1
            a = np.array(r["scores"], float); b = np.array(p["scores"], float)
            a_all += list(a); b_all += list(b)
            if len(a) >= 3: per_utt.append(spearman(a, b))
            k = max(1, math.ceil(0.3 * len(a)))
            ta, tb = topk(list(a), k), topk(list(b), k); top_agree.append(len(ta & tb) / k)
            maxd = max(maxd, float(np.max(np.abs(a - b))))
        a_all, b_all = np.array(a_all), np.array(b_all)
        pu = [x for x in per_utt if not math.isnan(x)]
        res["providers"].setdefault(name, {})["vs_fp32"] = {
            "word_alignment_identical": f"{align_ok}/{len(ev)}", "pearson_word": round(pearson(a_all, b_all), 4), "spearman_word": round(spearman(a_all, b_all), 4),
            "per_utterance_spearman_mean": round(float(np.mean(pu)), 4) if pu else None, "topk30_agreement_mean": round(float(np.mean(top_agree)), 4),
            "max_abs_diff": round(maxd, 4), "mean_abs_diff": round(float(np.mean(np.abs(a_all - b_all))), 5)}
    # ---- agreement with machine-assisted references
    for name, P in prov_all.items():
        tp = fp = fn = 0; false_emph = 0; sel_total = 0; words_total = 0; prec_k = []; corr = 0; by_cat = {}
        for e in ev:
            p = P[e["id"]]; words = p["words"]; sc = p["scores"]
            refset = set(key(w) for w in e["ref_machine_assisted"])
            k = len(e["ref_machine_assisted"])
            sel = topk(sc, k)
            selk = set(key(words[i]) for i in sel)
            hit = len(selk & refset)
            prec_k.append(hit / k)
            tp += hit; fp += k - hit; fn += len(refset) - hit
            for i in sel:
                if key(words[i]) in FUNC or key(words[i]) in FILL: false_emph += 1
            sel_total += k; words_total += len(words)
            corr += (k - hit) * 2  # one removal + one addition per wrong pick
            c = by_cat.setdefault(e["category"], [])
            c.append(hit / k)
        res["providers"][name]["vs_machine_ref"] = {
            "precision_at_k": round(float(np.mean(prec_k)), 4), "micro_precision": round(tp / (tp + fp), 4), "micro_recall": round(tp / (tp + fn), 4),
            "false_emphasis_function_or_filler_rate": round(false_emph / sel_total, 4),
            "reference_highlight_density": round(sel_total / words_total, 4),
            "correction_actions_per_100_words": round(100.0 * corr / words_total, 2),
            "precision_at_k_by_category": {c: round(float(np.mean(v)), 3) for c, v in sorted(by_cat.items())}}
    # ---- timing (native providers): mean ms per example from bbsi output
    for name, P in prov.items():
        ms = [P[e["id"]].get("ms", 0) for e in ev]
        res["providers"][name]["latency_ms_mean_per_example_local"] = round(float(np.mean(ms)), 3)
    json.dump(res, open(os.path.join(out, "semantic_results.json"), "w", encoding="utf-8"), ensure_ascii=False, indent=1)
    # ---- markdown
    L = ["| provider | word align | Pearson vs FP32 | Spearman vs FP32 | per-utt ρ | top-30% agree | max |Δ| | P@K vs machine ref | false emphasis | corrections /100 w |", "|---|---|---|---|---|---|---|---|---|---|"]
    for name, v in res["providers"].items():
        a, b = v["vs_fp32"], v["vs_machine_ref"]
        L.append(f"| {name} | {a['word_alignment_identical']} | {a['pearson_word']} | {a['spearman_word']} | {a['per_utterance_spearman_mean']} | {a['topk30_agreement_mean']} | {a['max_abs_diff']} | {b['precision_at_k']} | {b['false_emphasis_function_or_filler_rate']} | {b['correction_actions_per_100_words']} |")
    L.append("")
    cats = sorted(res["categories"])
    L.append("| provider | " + " | ".join(cats) + " |"); L.append("|---|" + "---|" * len(cats))
    for name, v in res["providers"].items():
        L.append(f"| {name} | " + " | ".join(str(v["vs_machine_ref"]["precision_at_k_by_category"].get(c, "")) for c in cats) + " |")
    open(os.path.join(out, "semantic_results.md"), "w", encoding="utf-8").write("\n".join(L) + "\n")
    # ---- owner review dataset (one row per word)
    with open(os.path.join(out, "owner_review_dataset.csv"), "w", encoding="utf-8-sig", newline="") as f:
        w = csv.writer(f)
        names = list(prov_all)
        w.writerow(["example_id", "category", "word_index", "word", "machine_assisted_reference"] + [f"score_{n}" for n in names] + ["owner_emphasis_yes_no", "owner_note"])
        for e in ev:
            r = ref[e["id"]]; refset = set(key(x) for x in e["ref_machine_assisted"])
            for i, word in enumerate(r["words"]):
                row = [e["id"], e["category"], i, word, "yes" if key(word) in refset else ""]
                for n in names:
                    p = prov_all[n][e["id"]]; row.append(round(p["scores"][i], 4) if i < len(p["scores"]) else "")
                w.writerow(row + ["", ""])
    print("\n".join(L))

if __name__ == "__main__":
    main()
