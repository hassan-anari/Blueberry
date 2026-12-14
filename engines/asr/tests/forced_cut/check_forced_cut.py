#!/usr/bin/env python3
"""PH06-H02 R3 (QA finding F6): analysis of `bbasr_harness forcedcut` on the pause-free fixture (make_fixture.py).

    python check_forced_cut.py --run DIR --fixture DIR/fc_fixture.json --fixtures FX [--report report.json]

Windowed decodes (product 120 s windows = w120; 30 s windows = w30, test knob) are compared with the single-window
reference (w600) of IDENTICAL audio from the same DLL, and with the FLEURS reference text of the clips (informational).

  FC00  fixture provenance: the decoded WAV is the generated one (SHA-256 = fc_fixture.json)
  FC01  forced-cut branch executed: the module's own cut log marks >= 1 product cut (w120) and >= 3 30 s cuts as forced
        (F = quietest point inside speech; P would be a pause); the reference decoded one window
  FC02  contract: every result validates as engine_result.v1 / transcript.v1 (contracts/v1, unmodified); transcript
        invariants and Persian text checks of check_outputs.py
  FC03  transcript identity: 160-frame pulls + unknown length + start_us 1 h, random pulls + start_us near 2^53-1, and
        the call after two cancellations reproduce w120 exactly (text, segments; every time = w120 + start_us)
  FC04  bounds + monotonicity: every time inside [start_us, start_us + delivered duration] (<= 2^53-1), word and
        segment starts non-decreasing, ends >= starts
  FC05  seams (every cut of w120 and w30 against w600): no word spanning a cut and no token duplicated across a cut
  FC05b omissions at forced cuts are not systematic: in the product decode (w120) a run of >= 2 reference tokens
        missing within +-1 s of the cut occurs at no more than half of the forced cuts. Reported with the same measure
        at points >= 3 s away from any cut (the recogniser's own window-context variation on this audio) and for w30
        (informational: many short windows)
  FC06  timing at seams: matched tokens within +-2 s of a cut differ from the reference by <= 300 ms (the model-derived
        window re-estimation bound independent QA established, Q174/C07; not widened here); overall |dt| reported
  FC07  (INFO) recognition vs the FLEURS reference text per clip: WER of w600 / w120 / w30 (PR #7 normaliser), and the
        clips that contain a cut. Degraded audio (quiet frames removed) - NOT a speech-recognition quality claim.
  FC08  harness records F01-F09 (branch, reference, identity runs, cancellation mid-forced-window and in the last
        window with worker drain, identical call after cancel, clean unload) all PASS
"""
import argparse, difflib, hashlib, json, os, sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))
sys.path.insert(0, os.path.join(HERE, "..", "..", "bench"))
import check_outputs as co  # noqa: E402  (schema registry, invariants; unmodified accepted checks)
import bb_norm  # noqa: E402  (PR #7 normaliser, unmodified)

MAX_US = 9_007_199_254_740_991
SR = 16000
TOL_US = 300_000
results = []


def rec(cid, title, status, details=""):
    if status is True:
        status = "PASS"
    elif status is False:
        status = "FAIL"
    results.append({"id": cid, "title": title, "status": status, "details": details})
    print(f"{status} {cid:<4} {title} — {details}")


def toks(r):
    return [(w["text"], w["start_us"], w["end_us"]) for w in r["output"]["words"]]


def seam(win, ref, cuts_us):
    """per cut: straddling words, duplicated tokens, omitted reference runs, |dt| of matched tokens near the cut"""
    a, b = [t for t, _, _ in win], [t for t, _, _ in ref]
    sm = difflib.SequenceMatcher(None, a, b, autojunk=False)
    match = {}
    for blk in sm.get_matching_blocks():
        for k in range(blk.size):
            match[blk.b + k] = blk.a + k
    out = []
    for c in cuts_us:
        straddle = [t for t, s, e in win if s < c < e]
        before = [t for t, s, _ in win if c - 1_500_000 <= s < c]
        after = [t for t, s, _ in win if c <= s < c + 1_500_000]
        rb = [t for t, s, _ in ref if c - 1_500_000 <= s < c + 1_500_000]
        dup = []
        for n in (1, 2, 3):
            if len(before) >= n and len(after) >= n and before[-n:] == after[:n]:
                seq = before[-n:] * 2
                if not any(rb[i:i + 2 * n] == seq for i in range(len(rb))):
                    dup.append(" ".join(before[-n:]))
        # omitted: reference tokens starting within +-1 s of the cut with no same-text token within 300 ms
        near = [j for j, (t, s, _) in enumerate(ref) if abs(s - c) <= 1_000_000]
        miss = [j for j in near if not any(t == ref[j][0] and abs(s - ref[j][1]) <= TOL_US for t, s, _ in win)]
        runs, cur = 0, 0
        for j in near:
            cur = cur + 1 if j in miss else 0
            runs = max(runs, cur)
        dts = [abs(win[match[j]][1] - ref[j][1]) for j in match if abs(ref[j][1] - c) <= 2_000_000]
        out.append({"cut_s": c / 1e6, "straddle": straddle, "duplicated": dup, "omitted": [ref[j][0] for j in miss],
                    "max_omitted_run": runs, "matched_near": len(dts), "max_dt_us": max(dts) if dts else 0,
                    "before": before[-4:], "after": after[:4], "ref": rb})
    all_dt = sorted(abs(win[i][1] - ref[j][1]) for j, i in match.items())
    agree = 2 * sum(x.size for x in sm.get_matching_blocks()) / max(1, len(a) + len(b))
    return out, all_dt, agree


def pct(v, q):
    return v[min(len(v) - 1, int(q * len(v)))] if v else 0


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--run", required=True, help="bbasr_harness forcedcut --out DIR")
    ap.add_argument("--fixture", required=True, help="fc_fixture.json written by make_fixture.py")
    ap.add_argument("--fixtures", required=True, help="prepared FLEURS fixtures (reference text)")
    ap.add_argument("--contracts", default=os.path.join(co.ROOT, "contracts", "v1"))
    ap.add_argument("--report")
    a = ap.parse_args()
    meta = json.load(open(a.fixture, encoding="utf-8"))
    wav = os.path.join(os.path.dirname(os.path.abspath(a.fixture)), meta["fixture"])
    sha = hashlib.sha256(open(wav, "rb").read()).hexdigest()
    rec("FC00", "fixture provenance (generated WAV decoded)", sha == meta["sha256"],
        f"{meta['fixture']} {meta['seconds']:.1f} s from {len(meta['clips'])} FLEURS clips, sha256 {sha}")
    runs = {r["name"]: r for r in json.load(open(os.path.join(a.run, "fc_runs.json"), encoding="utf-8"))["runs"]}
    frames = meta["frames"]
    dur_us = (frames * 1_000_000 + SR - 1) // SR

    def cuts(name):
        return [(int(x[:-1]), x[-1]) for x in runs[name]["cuts"].split()] if runs.get(name) and runs[name]["cuts"] else []

    c120, c30 = cuts("w120"), cuts("w30")
    f120, f30 = sum(k == "F" for _, k in c120), sum(k == "F" for _, k in c30)
    rec("FC01", "forced-cut branch executed (module cut log)", f120 >= 1 and f30 >= 3 and runs["w600"]["windows"] == 1,
        f"w120 cuts {runs['w120']['cuts']} ({f120} forced of {len(c120)}); w30 {f30} forced of {len(c30)}; w600 {runs['w600']['windows']} window")

    od = os.path.join(a.run, "out")
    outs = {n[:-5]: json.load(open(os.path.join(od, n), encoding="utf-8")) for n in sorted(os.listdir(od)) if n.startswith("fc_") and n.endswith(".json")}
    reg = co.registry(a.contracts)
    v = co.validator(reg, "file:///native/engine.v1.json#/$defs/EngineResult")
    bad = {}
    for n, r in outs.items():
        e = [x.message[:120] for x in v.iter_errors(r)]
        if r.get("status") == "BBF_OK":
            e += co.transcript_structure(r["output"])
            for s in r["output"]["segments"]:
                e += co.persian_text_issues(s["text"])
        else:
            e.append(f"status {r.get('status')}")
        if e:
            bad[n] = e[:3]
    rec("FC02", "contract validation + transcript invariants + Persian text checks", not bad and len(outs) >= 6,
        f"{len(outs)} results: " + (json.dumps(bad, ensure_ascii=False)[:400] if bad else "all valid, 0 invariant issues"))

    base = outs["fc_w120"]
    bw, bs = toks(base), co.segs(base)
    ident = {}
    for n in ("fc_w120_tiny_unknown_start1h", "fc_w120_random_nearmax", "fc_w120_after_cancel"):
        r = outs.get(n)
        if not r or not toks(r) or not bw:
            ident[n] = False
            continue
        off = toks(r)[0][1] - bw[0][1]
        ident[n] = [(t, s - off, e - off) for t, s, e in toks(r)] == bw and [(t, s - off, e - off) for t, s, e in co.segs(r)] == bs
        ident[n + "@offset"] = off
    rec("FC03", "transcript identity across pull patterns / unknown length / offsets / after cancellation",
        all(v for k, v in ident.items() if not k.endswith("@offset")), json.dumps(ident))

    bnd = {}
    for n, r in outs.items():
        if r.get("status") != "BBF_OK":
            continue
        w = toks(r)
        off = (w[0][1] - bw[0][1]) if (n.startswith("fc_w120") and w and bw) else 0
        lo, hi = off, off + dur_us
        ws = [s for _, s, _ in w]
        ss = [s for _, s, _ in co.segs(r)]
        ok = all(lo <= s <= e <= hi and e <= MAX_US for _, s, e in w + co.segs(r)) and ws == sorted(ws) and ss == sorted(ss)
        last = max((e for _, _, e in w), default=lo)
        bnd[n] = f"{'ok' if ok else 'OUT'} (last end {(last - lo) / 1e6:.3f} s of {dur_us / 1e6:.3f} s)"
    rec("FC04", "times inside [start_us, start_us + delivered duration] and monotonic", all(x.startswith("ok") for x in bnd.values()),
        "; ".join(f"{k[3:]} {v}" for k, v in bnd.items()))

    ref = toks(outs["fc_w600"])
    rep = {}
    seam_ok, time_ok = True, True
    for name, cl in (("w120", c120), ("w30", c30)):
        res, dts, agree = seam(toks(outs[f"fc_{name}"]), ref, [f * 1_000_000 // SR for f, _ in cl])
        for x, (_, kind) in zip(res, cl):
            x["kind"] = kind
        rep[name] = {"cuts": res, "token_agreement_vs_w600": round(agree, 4), "all_matched_dt_us": {"p50": pct(dts, 0.5), "p95": pct(dts, 0.95), "max": dts[-1] if dts else 0, "n": len(dts)}}
        seam_ok &= all(not x["straddle"] and not x["duplicated"] for x in res)
        time_ok &= all(x["max_dt_us"] <= TOL_US for x in res)
        # same omission measure away from cuts: every 7.3 s, >= 3 s from any cut of this decode
        cs = [f / SR for f, _ in cl]
        pts = [t for t in (5 + 7.3 * k for k in range(1000)) if t < dur_us / 1e6 - 2 and all(abs(t - x) > 3 for x in cs)]
        base_res, _, _ = seam(toks(outs[f"fc_{name}"]), ref, [int(t * 1e6) for t in pts])
        rep[name]["baseline"] = {"points": len(pts), "omission_runs_ge2": sum(x["max_omitted_run"] >= 2 for x in base_res),
                                 "omitted_tokens": sum(len(x["omitted"]) for x in base_res)}
        fc = [x for x in res if x["kind"] == "F"]
        rep[name]["forced"] = {"cuts": len(fc), "omission_runs_ge2": sum(x["max_omitted_run"] >= 2 for x in fc),
                               "omitted_tokens": sum(len(x["omitted"]) for x in fc)}
        pc = [x for x in res if x["kind"] == "P"]
        rep[name]["pause"] = {"cuts": len(pc), "omission_runs_ge2": sum(x["max_omitted_run"] >= 2 for x in pc),
                              "omitted_tokens": sum(len(x["omitted"]) for x in pc)}
    summ = lambda n: ", ".join(f"{x['cut_s']:.2f}s{x['kind']}: dup {len(x['duplicated'])} omit {len(x['omitted'])} (run {x['max_omitted_run']}) span {len(x['straddle'])}" for x in rep[n]["cuts"])
    rec("FC05", "seams vs single-window reference: no word spanning a cut, no token duplicated across a cut", seam_ok,
        f"w120 [{summ('w120')}]; w30 [{summ('w30')}]")
    rate = lambda d, k: f"{d[k]['omission_runs_ge2']}/{d[k].get('cuts', d[k].get('points'))} (tokens {d[k]['omitted_tokens']})"
    f120 = rep["w120"]["forced"]
    rec("FC05b", "omissions at forced cuts not systematic (product windows: run >= 2 at <= half of the forced cuts)",
        f120["cuts"] >= 1 and 2 * f120["omission_runs_ge2"] <= f120["cuts"],
        "; ".join(f"{n}: forced cuts {rate(rep[n], 'forced')}, pause cuts {rate(rep[n], 'pause')}, away from cuts {rate(rep[n], 'baseline')}" for n in ("w120", "w30")))
    rec("FC06", f"seam timing: matched tokens within +-2 s of a cut differ from the reference by <= {TOL_US // 1000} ms", time_ok,
        "; ".join(f"{n}: near-cut max " + ", ".join(f"{x['max_dt_us'] // 1000} ms" for x in rep[n]["cuts"]) +
                  f"; all matched p50 {rep[n]['all_matched_dt_us']['p50'] // 1000} p95 {rep[n]['all_matched_dt_us']['p95'] // 1000} max {rep[n]['all_matched_dt_us']['max'] // 1000} ms, agreement {rep[n]['token_agreement_vs_w600']}"
                  for n in ("w120", "w30")))

    refs = {json.loads(l)["id"]: json.loads(l)["ref"] for l in open(os.path.join(a.fixtures, "fleurs_core.ref.jsonl"), encoding="utf-8")}
    clips = meta["clips"]
    per = {}
    for name in ("w600", "w120", "w30"):
        w = toks(outs[f"fc_{name}"])
        tot_e, tot_n, rows = 0, 0, []
        for k, c in enumerate(clips):
            a0 = c["at_frame"] * 1_000_000 // SR
            a1 = clips[k + 1]["at_frame"] * 1_000_000 // SR if k + 1 < len(clips) else dur_us + 1
            hyp = " ".join(t for t, s, _ in w if a0 <= (s - (w[0][1] - bw[0][1] if name == "w120" else 0)) < a1)
            wc = bb_norm.wer_counts(bb_norm.norm(refs[c["id"]]), bb_norm.norm(hyp))
            e, n = wc["sub"] + wc["del"] + wc["ins"], wc["ref"]
            tot_e += e
            tot_n += n
            rows.append((c["id"], round(e / max(1, n), 3)))
        per[name] = {"wer": round(tot_e / max(1, tot_n), 4), "clips": rows}
    cut_clips = {}
    for name, cl in (("w120", c120),):
        for f, kind in cl:
            for k, c in enumerate(clips):
                end = clips[k + 1]["at_frame"] if k + 1 < len(clips) else frames
                if c["at_frame"] <= f < end:
                    cut_clips[f"{f / SR:.2f}s{kind}"] = {n: per[n]["clips"][k][1] for n in per} | {"clip": c["id"]}
    rec("FC07", "recognition vs FLEURS reference text (degraded audio; informational, not a quality claim)", "INFO",
        f"WER w600 {per['w600']['wer']}, w120 {per['w120']['wer']}, w30 {per['w30']['wer']}; clips containing a w120 cut: {json.dumps(cut_clips)}")

    hr = json.load(open(os.path.join(a.run, "results.json"), encoding="utf-8"))
    st = {t["id"]: t["status"] for t in hr["tests"]}
    rec("FC08", "harness F01-F09 (branch, reference, identity, cancellation, drain, cleanup)", len(st) == 9 and all(x == "PASS" for x in st.values()),
        ", ".join(f"{k}={v}" for k, v in st.items()))

    fails = [r for r in results if r["status"] == "FAIL"]
    print(f"check_forced_cut: {sum(r['status'] == 'PASS' for r in results)} PASS, {len(fails)} FAIL, {sum(r['status'] == 'INFO' for r in results)} INFO")
    if a.report:
        json.dump({"checks": results, "seams": rep, "fleurs_text": per, "runs": runs, "fixture": {k: meta[k] for k in ("sha256", "frames", "seconds", "method", "source")}},
                  open(a.report, "w", encoding="utf-8"), ensure_ascii=False, indent=1)
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
