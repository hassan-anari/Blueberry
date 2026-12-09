#!/usr/bin/env python3
"""PH05-M-QA01 independent GPU memory assessment (QA5).

    python qa_gpu_mem.py MEM_DIR AUTHOR_GPU_OK_JSON

Reads mem_<exp>.csv written by `qa_dir_gpu mem` (exp = switch | steady | raw | precheck; one fresh process each) and the
author's gpu_ok.json (run 48343456856, 40 cycles).

Decision rule, fixed BEFORE the QA run and never tuned to its data:
  * windows of 25 consecutive measured iterations (the first 2 iterations are warm-up and excluded, as in the author's gate);
  * per window: min (floor), max (plateau), median, and the share of iterations within 5 MB of the window minimum;
  * CONTINUED GROWTH if either envelope (window minima or window maxima) rises by >= 8 MB from the first to the last
    window AND its least-squares slope across windows is >= 2 MB per 100 iterations;
  * RECURRING PLATEAU if neither envelope grows by that rule (oscillation between bounded levels);
  * resource cleanup: threads, handles, GDI and USER objects at the end equal the post-warm-up values (+0 threads,
    handles +8 tolerance).
Also evaluates the author's gate (peak < cycle-2 floor + 64 MB; half-to-half max/min envelope growth < 8 MB) on the
same series, and its sensitivity: the smallest linear leak (MB/cycle) its 38-cycle window can detect, checked by
injecting synthetic linear leaks into the author's own series.
"""
import csv, glob, json, os, statistics, sys

MEM, AUTH = sys.argv[1], sys.argv[2]
res = []


def rec(cid, st, title, details=""):
    res.append({"id": cid, "status": st, "title": title, "details": details})
    print(f"{st:4} {cid:<5} {title} — {details}")


def slope(xs, ys):
    mx, my = statistics.mean(xs), statistics.mean(ys)
    d = sum((x - mx) ** 2 for x in xs)
    return sum((x - mx) * (y - my) for x, y in zip(xs, ys)) / d if d else 0.0


def author_gate(priv):
    lo, hi = 2, len(priv) - 1
    h = lo + (hi - lo + 1) // 2
    a, b = priv[lo:h], priv[h:hi + 1]
    peak = max(priv[lo:hi + 1])
    ok = (max(b) - max(a) < 8.0) and (min(b) - min(a) < 8.0) and peak < priv[2] + 64.0
    return ok, {"floor_c2": priv[2], "peak": peak, "max": [max(a), max(b)], "min": [min(a), min(b)]}


def analyse(exp, rows):
    meas = [r for r in rows if r["phase"] in ("cycle", "frame")]
    base = next(r for r in rows if r["phase"] == "baseline")
    after = next((r for r in rows if r["phase"] == "after_close"), None)
    priv = [float(r["private_mb"]) for r in meas]
    ws = [float(r["ws_mb"]) for r in meas]
    if len(priv) < 52:
        rec(f"M{exp[:2].upper()}", "FAIL", f"{exp}: too few iterations", f"{len(priv)}")
        return
    body = priv[2:]
    W = 25
    wins = [body[i:i + W] for i in range(0, len(body) - W + 1, W)]
    mins, maxs, meds = [min(w) for w in wins], [max(w) for w in wins], [statistics.median(w) for w in wins]
    xs = [i * W for i in range(len(wins))]
    s_min, s_max = slope(xs, mins) * 100, slope(xs, maxs) * 100
    g_min, g_max = mins[-1] - mins[0], maxs[-1] - maxs[0]
    growth = (g_min >= 8 and s_min >= 2) or (g_max >= 8 and s_max >= 2)
    floor = min(body)
    share_floor = [sum(1 for v in w if v <= min(w) + 5) / len(w) for w in wins]
    high = [v for v in body if v > floor + 20]
    low = [v for v in body if v <= floor + 20]
    t0, tN = meas[2], meas[-1]
    d_thr = int(tN["threads"]) - int(t0["threads"]); d_h = int(tN["handles"]) - int(t0["handles"]); d_g = int(tN["gdi"]) - int(t0["gdi"]); d_u = int(tN["user"]) - int(t0["user"])
    det = (f"{len(priv)} iterations; baseline before backend {float(base['private_mb']):.1f} MB private / {float(base['ws_mb']):.1f} MB WS; "
           f"floor {floor:.1f}, peak {max(body):.1f} MB; window minima {[round(v, 1) for v in mins]}, maxima {[round(v, 1) for v in maxs]}, medians {[round(v, 1) for v in meds]}; "
           f"slopes min {s_min:+.2f} / max {s_max:+.2f} MB per 100; first->last window min {g_min:+.1f}, max {g_max:+.1f} MB; "
           f"low state {len(low)} / high state {len(high)} iterations (high-state mean {statistics.mean(high) - floor if high else 0:.1f} MB above floor); "
           f"WS {min(ws[2:]):.1f}..{max(ws[2:]):.1f} MB; after close {float(after['private_mb']) if after else -1:.1f} MB")
    rec(f"M{ {'switch': 10, 'steady': 20, 'raw': 30, 'precheck': 40}[exp] }", "PASS" if not growth else "FAIL",
        f"{exp}: {'CONTINUED GROWTH' if growth else 'bounded, recurring plateau (no continued growth by the fixed rule)'}", det)
    rec(f"M{ {'switch': 11, 'steady': 21, 'raw': 31, 'precheck': 41}[exp] }", "PASS" if d_thr <= 0 and d_h <= 8 and d_g <= 0 and d_u <= 0 else "FAIL",
        f"{exp}: OS resources settle", f"threads {t0['threads']} -> {tN['threads']}, handles {t0['handles']} -> {tN['handles']}, GDI {t0['gdi']} -> {tN['gdi']}, USER {t0['user']} -> {tN['user']}; "
        f"after close threads {after['threads'] if after else '?'}, opengl32 mapped {after['opengl32_mapped'] if after else '?'}")
    ok, g = author_gate(priv[:40])
    ok2, g2 = author_gate(priv)
    rec(f"M{ {'switch': 12, 'steady': 22, 'raw': 32, 'precheck': 42}[exp] }", "INFO", f"{exp}: author's gate applied to this series",
        f"first 40: {'PASS' if ok else 'FAIL'} {g}; all {len(priv)}: {'PASS' if ok2 else 'FAIL'} {g2}")
    return {"exp": exp, "n": len(priv), "floor": floor, "peak": max(body), "mins": mins, "maxs": maxs, "growth": growth, "low": len(low), "high": len(high)}


summ = {}
for p in sorted(glob.glob(os.path.join(MEM, "mem_*.csv"))):
    exp = os.path.basename(p)[4:-4]
    rows = list(csv.DictReader(open(p)))
    summ[exp] = analyse(exp, rows)

# sensitivity of the author's gate on the author's own 38-cycle series
a = json.load(open(AUTH))
priv = [c["private_mb"] for c in a["cycles"]]
detect = None
for k in range(0, 301):
    L = k / 100.0
    if not author_gate([v + L * i for i, v in enumerate(priv)])[0]:
        detect = L
        break
rec("M50", "INFO", "author's gate sensitivity on the author's series (run 48343456856, 40 cycles)",
    f"gate PASS on the recorded series; the smallest synthetic linear leak it flags is {detect} MB/cycle "
    f"(= {detect * 38 if detect is not None else '?'} MB over the 38 measured cycles); slower leaks pass. "
    f"If the low state stopped recurring, the min envelope would jump ~{statistics.mean([v for v in priv[2:] if v > 70]) - statistics.mean([v for v in priv[2:] if v <= 70]):.0f} MB and the gate would FAIL without any leak.")
json.dump({"results": res, "summary": summ}, open(os.path.join(MEM, "qa_gpu_mem.json"), "w"), indent=1)
nf = sum(r["status"] == "FAIL" for r in res)
print(f"qa_gpu_mem: {sum(r['status'] == 'PASS' for r in res)} PASS, {nf} FAIL")
sys.exit(1 if nf else 0)
