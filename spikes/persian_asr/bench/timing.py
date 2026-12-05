#!/usr/bin/env python3
"""Timestamp validation (dev/CI tooling only).

  python timing.py --fixtures FX --runs RUNS --align data/align/fleurs_core.mms.jsonl --out timing.json

1. Word boundaries vs forced-alignment reference (fleurs_core, fleurs_long): hypothesis and reference words are
   normalised (bb_norm base), Levenshtein-aligned, and only exactly matching words are timed. Reported: onset and
   offset absolute error (median / mean / p90) and share within 100 / 200 ms. The reference is MMS-FA machine
   alignment, not human annotation.
2. Utterance boundaries vs HUMAN annotation (hambam_long, HamBam ELAN utterance tiers): for every reference utterance,
   hypothesis words whose midpoint falls inside it; onset error = first word start - utterance start, offset error =
   last word end - utterance end. Utterances with no hypothesis word count as missed.
3. Sanity on every run with words: monotonic order, start <= end, inside the audio, overlaps, zero-length words.
"""
import argparse, glob, json, os, statistics, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bb_norm as N


def stats(xs):
    if not xs:
        return None
    xs = sorted(abs(x) for x in xs)
    p90 = xs[min(len(xs) - 1, int(0.9 * len(xs)))]
    return {"n": len(xs), "median_ms": round(1000 * statistics.median(xs), 1), "mean_ms": round(1000 * statistics.mean(xs), 1),
            "p90_ms": round(1000 * p90, 1), "within_100ms": round(sum(x <= 0.1 for x in xs) / len(xs), 3),
            "within_200ms": round(sum(x <= 0.2 for x in xs) / len(xs), 3)}


def signed_median(xs):
    return round(1000 * statistics.median(xs), 1) if xs else None


def hyp_words(result):
    ws = []
    for s in result.get("segments", []):
        for w in s.get("words", []) or []:
            for k, part in enumerate(N.norm_base(w["w"]).split()):
                ws.append((part, w["s"], w["e"]))
    return ws


def sanity(result, audio_s):
    prev_s, bad_order, bad_len, outside, overlap, zero = -1, 0, 0, 0, 0, 0
    n = 0
    prev_e = -1
    for s in result.get("segments", []):
        for w in s.get("words", []) or []:
            n += 1
            bad_order += w["s"] + 1e-6 < prev_s
            bad_len += w["e"] + 1e-6 < w["s"]
            zero += abs(w["e"] - w["s"]) < 1e-6
            outside += w["e"] > audio_s + 0.25 or w["s"] < -1e-6
            overlap += prev_e - w["s"] > 0.05
            prev_s, prev_e = w["s"], max(prev_e, w["e"])
    return {"words": n, "non_monotonic": bad_order, "end_before_start": bad_len, "outside_audio": outside, "overlap_gt_50ms": overlap, "zero_length": zero}


def match(ref_words, hw):
    a = N.align([w for w, _, _ in ref_words], [w for w, _, _ in hw])
    on, off = [], []
    for op, i, j in a["ops"]:
        if op == "C":
            on.append(hw[j][1] - ref_words[i][1])
            off.append(hw[j][2] - ref_words[i][2])
    return on, off


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--fixtures", required=True)
    ap.add_argument("--runs", required=True)
    ap.add_argument("--align", required=True)
    ap.add_argument("--out", required=True)
    a = ap.parse_args()
    align = {}
    if os.path.exists(a.align):
        for l in open(a.align, encoding="utf-8"):
            d = json.loads(l)
            if "words" in d:
                align[d["id"]] = [(w["w"], w["s"], w["e"]) for w in d["words"]]
    refs = {}
    for s in ("fleurs_core", "fleurs_long", "hambam_long"):
        p = os.path.join(a.fixtures, s + ".ref.jsonl")
        if os.path.exists(p):
            refs[s] = {json.loads(l)["id"]: json.loads(l) for l in open(p, encoding="utf-8")}
    out = []
    for p in sorted(glob.glob(os.path.join(a.runs, "*__*__*.jsonl"))):
        setname, pkg, variant = os.path.basename(p)[:-6].split("__")
        items = [json.loads(l) for l in open(p, encoding="utf-8")]
        items = [d for d in items if "result" in d]
        if not items:
            continue
        rec = {"set": setname, "package": pkg, "variant": variant, "word_ts": items[0]["result"].get("word_timestamps")}
        san = {}
        for d in items:
            for k, v in sanity(d["result"], d["result"].get("audio_s", 0)).items():
                san[k] = san.get(k, 0) + v
        rec["sanity"] = san
        if rec["word_ts"] == "none" or san.get("words", 0) == 0:
            rec["status"] = "NO WORD TIMESTAMPS"
            out.append(rec)
            continue
        if setname in ("fleurs_core", "fleurs_long") and align:
            on, off = [], []
            for d in items:
                hw = hyp_words(d["result"])
                if setname == "fleurs_core":
                    rw = align.get(d["id"])
                    if not rw:
                        continue
                else:
                    ref = refs.get("fleurs_long", {}).get(d["id"])
                    if not ref:
                        continue
                    rw = []
                    for c in ref["clips"]:
                        rw += [(w, s + c["start"], e + c["start"]) for w, s, e in align.get(c["id"], [])]
                o1, o2 = match(rw, hw)
                on += o1; off += o2
            rec["word_onset_vs_mms"] = stats(on)
            rec["word_offset_vs_mms"] = stats(off)
            rec["onset_signed_median_ms"] = signed_median(on)
            rec["offset_signed_median_ms"] = signed_median(off)
            # INDICATIVE ONLY: error left after removing this run's own constant bias (in-sample, not a held-out
            # calibration) - separates a fixed emission delay from timing jitter
            if on and off:
                bo, bf = statistics.median(on), statistics.median(off)
                rec["word_onset_bias_removed_in_sample"] = stats([x - bo for x in on])
                rec["word_offset_bias_removed_in_sample"] = stats([x - bf for x in off])
        if setname == "hambam_long":
            on, off, missed, n = [], [], 0, 0
            for d in items:
                ref = refs.get("hambam_long", {}).get(d["id"])
                if not ref:
                    continue
                ws = [w for s in d["result"].get("segments", []) for w in (s.get("words") or [])]
                for u in ref["clips"]:
                    n += 1
                    inside = [w for w in ws if u["start"] <= (w["s"] + w["e"]) / 2 <= u["end"]]
                    if not inside:
                        missed += 1
                        continue
                    on.append(inside[0]["s"] - u["start"])
                    off.append(inside[-1]["e"] - u["end"])
            rec["utterance_onset_vs_human"] = stats(on)
            rec["utterance_offset_vs_human"] = stats(off)
            rec["utterance_onset_signed_median_ms"] = signed_median(on)
            rec["utterance_offset_signed_median_ms"] = signed_median(off)
            rec["utterances"] = n
            rec["utterances_without_words"] = missed
        out.append(rec)
    json.dump({"schema": "blueberry.phase01r.timing/1", "results": out}, open(a.out, "w", encoding="utf-8"), ensure_ascii=False, indent=1)
    print(f"timing: {len(out)} runs -> {a.out}")


if __name__ == "__main__":
    main()
