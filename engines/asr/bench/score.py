#!/usr/bin/env python3
"""Score bbasr run outputs against the prepared references (dev/CI tooling only).

  python score.py --fixtures FX_DIR --runs RUNS_DIR --out results.json [--md results.md]

RUNS_DIR holds files named <set>__<package>__<variant>.jsonl written by `bbasr run` (one JSON per file + a summary).
Metrics (identical procedure for every engine; see PERSIAN_BENCHMARK_REPORT.md):
  wer_raw        whitespace tokens of the untouched strings (punctuation and ZWNJ count)
  wer_norm       bb_norm base normalisation (no ITN)
  wer            norm + spoken-number ITN  <- primary
  cer            characters of norm+ITN text without spaces
  omission       deletions / reference words; insertion = insertions / reference words
  halluc_runs    clips with a run of >= 4 consecutive inserted words; empty = clips with no output at all
  punct_*        precision / recall of "punctuation mark after this word" on correctly recognised words
  zwnj_*         for reference words written with ZWNJ: hyp uses ZWNJ / a space / joins the parts / other
  num_recall     digit tokens (after ITN) of the reference found in the hypothesis (bag of tokens)
  latin_recall   Latin-script words of the reference found (case-insensitive) in the hypothesis
  hambam: skel_cer only (Latin-script reference; approximate, see bb_norm.rom_skeleton)
"""
import argparse, collections, glob, json, os, re, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bb_norm as N

PUNCT = set(".,،;؛:!?؟…")


def load_refs(fx, name):
    p = os.path.join(fx, name + ".ref.jsonl")
    return {json.loads(l)["id"]: json.loads(l) for l in open(p, encoding="utf-8")} if os.path.exists(p) else {}


def punct_tokens(raw):
    """[(norm_word, has_punct_after)] from a raw string"""
    out = []
    for tok in raw.split():
        core = tok.rstrip("".join(PUNCT) + "»\"')")
        has = len(core) < len(tok) and any(c in PUNCT for c in tok[len(core):])
        nw = N.norm(core, use_itn=False)
        for i, w in enumerate(nw.split()):
            out.append((w, has and i == len(nw.split()) - 1))
    return out


def punct_scores(ref_raw, hyp_raw):
    r, h = punct_tokens(ref_raw), punct_tokens(hyp_raw)
    a = N.align([w for w, _ in r], [w for w, _ in h])
    tp = fp = fn = 0
    for op, i, j in a["ops"]:
        if op != "C":
            continue
        pr, ph = r[i][1], h[j][1]
        tp += pr and ph
        fp += ph and not pr
        fn += pr and not ph
    return tp, fp, fn


def zwnj_stats(ref_raw, hyp_raw):
    st = collections.Counter()
    hyp_b = N.norm_base(hyp_raw.replace("\u200c", "\u0001"))  # keep ZWNJ visible through base normalisation
    hyp_tokens = set(hyp_raw.split())
    hyp_text = " " + hyp_raw + " "
    for w in ref_raw.split():
        w = w.strip("".join(PUNCT) + "«»\"'()")
        if "\u200c" not in w:
            continue
        parts = [p for p in w.split("\u200c") if p]
        if w in hyp_tokens or w in hyp_raw:
            st["zwnj"] += 1
        elif (" " + " ".join(parts) + " ") in hyp_text:
            st["space"] += 1
        elif "".join(parts) in hyp_raw:
            st["joined"] += 1
        else:
            st["other"] += 1
    return st


def num_latin(ref_raw, hyp_raw):
    rn, hn = N.norm(ref_raw).split(), N.norm(hyp_raw).split()
    rd = [t for t in rn if t.isdigit()]
    hd = collections.Counter(t for t in hn if t.isdigit())
    num_hit = 0
    for t in rd:
        if hd[t] > 0:
            num_hit += 1
            hd[t] -= 1
    rl = [t.lower() for t in re.findall(r"[A-Za-z][A-Za-z\-']*", ref_raw)]
    hl = collections.Counter(t.lower() for t in re.findall(r"[A-Za-z][A-Za-z\-']*", hyp_raw))
    lat_hit = 0
    for t in rl:
        if hl[t] > 0:
            lat_hit += 1
            hl[t] -= 1
    return len(rd), num_hit, len(rl), lat_hit


def halluc_run(ref_n, hyp_n):
    a = N.align(ref_n.split(), hyp_n.split())
    run = best = 0
    for op, _, _ in a["ops"]:
        run = run + 1 if op == "I" else 0
        best = max(best, run)
    return best


def score_file(path, refs, setname):
    items, summary = [], None
    for l in open(path, encoding="utf-8"):
        d = json.loads(l)
        if d.get("summary"):
            summary = d
        else:
            items.append(d)
    agg = collections.Counter()
    zw = collections.Counter()
    per = []
    is_hambam = setname.startswith("hambam")
    sub = {"numbers_or_latin": collections.Counter()}
    for d in items:
        ref = refs.get(d["id"])
        if not ref:
            continue
        hyp = d.get("result", {}).get("text", "") if "result" in d else ""
        agg["files"] += 1
        agg["errors"] += "error" in d
        agg["empty"] += not hyp.strip()
        if is_hambam:
            c = N.skeleton_cer_counts(ref["ref"], hyp)
            agg["sk_e"] += c["sub"] + c["del"] + c["ins"]
            agg["sk_n"] += c["ref"]
            per.append({"id": d["id"], "skel_cer": (c["sub"] + c["del"] + c["ins"]) / max(1, c["ref"]), "hyp": hyp})
            continue
        rr, hr = ref["ref"], hyp
        raw = N.wer_counts(rr, hr)
        rn0, hn0 = N.norm(rr, False), N.norm(hr, False)
        w0 = N.wer_counts(rn0, hn0)
        rn, hn = N.norm(rr), N.norm(hr)
        w = N.wer_counts(rn, hn)
        c = N.cer_counts(rn, hn)
        for k, x in (("raw", raw), ("n0", w0), ("w", w), ("c", c)):
            agg[k + "_e"] += x["sub"] + x["del"] + x["ins"]
            agg[k + "_n"] += x["ref"]
        agg["sub"] += w["sub"]; agg["del"] += w["del"]; agg["ins"] += w["ins"]
        hr_run = halluc_run(rn, hn)
        agg["halluc_runs"] += hr_run >= 4
        tp, fp, fn = punct_scores(rr, hr)
        agg["p_tp"] += tp; agg["p_fp"] += fp; agg["p_fn"] += fn
        zw.update(zwnj_stats(rr, hr))
        nd, nh, nl, lh = num_latin(rr, hr)
        agg["num_ref"] += nd; agg["num_hit"] += nh; agg["lat_ref"] += nl; agg["lat_hit"] += lh
        if ref.get("numbers_or_latin"):
            s = sub["numbers_or_latin"]
            s["e"] += w["sub"] + w["del"] + w["ins"]; s["n"] += w["ref"]; s["files"] += 1
        per.append({"id": d["id"], "wer": (w["sub"] + w["del"] + w["ins"]) / max(1, w["ref"]), "ref_words": w["ref"],
                    "S": w["sub"], "D": w["del"], "I": w["ins"], "max_insert_run": hr_run, "hyp": hyp})
    r = {"files": agg["files"], "errors": agg["errors"], "empty_outputs": agg["empty"]}
    if is_hambam:
        r["skel_cer"] = agg["sk_e"] / max(1, agg["sk_n"])
        r["skel_ref_chars"] = agg["sk_n"]
    else:
        r.update({
            "wer": agg["w_e"] / max(1, agg["w_n"]), "cer": agg["c_e"] / max(1, agg["c_n"]),
            "wer_norm_no_itn": agg["n0_e"] / max(1, agg["n0_n"]), "wer_raw": agg["raw_e"] / max(1, agg["raw_n"]),
            "ref_words": agg["w_n"], "sub": agg["sub"], "del": agg["del"], "ins": agg["ins"],
            "omission_rate": agg["del"] / max(1, agg["w_n"]), "insertion_rate": agg["ins"] / max(1, agg["w_n"]),
            "clips_with_insert_run_ge4": agg["halluc_runs"],
            "punct_precision": agg["p_tp"] / max(1, agg["p_tp"] + agg["p_fp"]) if agg["p_tp"] + agg["p_fp"] else None,
            "punct_recall": agg["p_tp"] / max(1, agg["p_tp"] + agg["p_fn"]) if agg["p_tp"] + agg["p_fn"] else None,
            "zwnj": dict(zw), "num_ref_tokens": agg["num_ref"],
            "num_recall": agg["num_hit"] / agg["num_ref"] if agg["num_ref"] else None,
            "latin_ref_words": agg["lat_ref"], "latin_recall": agg["lat_hit"] / agg["lat_ref"] if agg["lat_ref"] else None,
        })
        s = sub["numbers_or_latin"]
        if s["n"]:
            r["wer_numbers_or_latin_clips"] = s["e"] / s["n"]
            r["numbers_or_latin_clips"] = s["files"]
    if summary:
        for k in ("package_id", "engine", "engine_version", "engine_library_bytes", "threads", "beam", "audio_s", "infer_s", "rtf",
                  "model_load_s", "process_ready_s", "first_file_infer_s", "process_first_result_s", "peak_working_set",
                  "peak_private", "ws_after_load", "private_after_load", "model_info", "failed"):
            r[k] = summary.get(k)
    return r, per


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--fixtures", required=True)
    ap.add_argument("--runs", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--md", default=None)
    ap.add_argument("--env", default="")
    a = ap.parse_args()
    res, refs_cache = [], {}
    perdir = os.path.join(os.path.dirname(os.path.abspath(a.out)), "per_utterance")
    os.makedirs(perdir, exist_ok=True)
    for p in sorted(glob.glob(os.path.join(a.runs, "*__*__*.jsonl"))):
        setname, pkg, variant = os.path.basename(p)[:-6].split("__")
        if setname not in refs_cache:
            refs_cache[setname] = load_refs(a.fixtures, setname)
        r, per = score_file(p, refs_cache[setname], setname)
        r.update({"set": setname, "package": pkg, "variant": variant, "environment": a.env})
        res.append(r)
        with open(os.path.join(perdir, os.path.basename(p)), "w", encoding="utf-8") as f:
            for x in per:
                f.write(json.dumps(x, ensure_ascii=False) + "\n")
    json.dump({"schema": "blueberry.phase01r.bench/1", "results": res}, open(a.out, "w", encoding="utf-8"), ensure_ascii=False, indent=1)
    if a.md:
        with open(a.md, "w", encoding="utf-8") as f:
            f.write("| set | package | variant | files | WER | CER | WER raw | WER no-ITN | del | ins | RTF | load s | peak WS MB | peak priv MB |\n|---|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|\n")
            for r in res:
                f.write("| {set} | {package} | {variant} | {files} | {w} | {c} | {wr} | {wn} | {d} | {i} | {rtf} | {ls} | {ws} | {pv} |\n".format(
                    set=r["set"], package=r["package"], variant=r["variant"], files=r["files"],
                    w=f"{r['wer']:.3f}" if "wer" in r else (f"skel CER {r['skel_cer']:.3f}" if "skel_cer" in r else "-"),
                    c=f"{r['cer']:.3f}" if "cer" in r else "-", wr=f"{r['wer_raw']:.3f}" if "wer_raw" in r else "-",
                    wn=f"{r['wer_norm_no_itn']:.3f}" if "wer_norm_no_itn" in r else "-",
                    d=f"{r['omission_rate']:.3f}" if "omission_rate" in r else "-", i=f"{r['insertion_rate']:.3f}" if "insertion_rate" in r else "-",
                    rtf=f"{r['rtf']:.4f}" if r.get("rtf") is not None else "-", ls=f"{r['model_load_s']:.2f}" if r.get("model_load_s") is not None else "-",
                    ws=f"{r['peak_working_set'] / 1e6:.0f}" if r.get("peak_working_set") else "-", pv=f"{r['peak_private'] / 1e6:.0f}" if r.get("peak_private") else "-"))
    print(f"scored {len(res)} runs -> {a.out}")


if __name__ == "__main__":
    main()
