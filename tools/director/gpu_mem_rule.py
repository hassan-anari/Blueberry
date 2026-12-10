#!/usr/bin/env python3
"""PH05-M02 F4 — applies the FROZEN GPU memory criterion
(docs/development/phase05/agents/M-DIRECTOR/GPU_MEMORY_ACCEPTANCE_M02.md) to the CSV series written by dir_gpu_mem.

    python gpu_mem_rule.py <dir with mem_<exp>.csv ...> [--report out.json] [--min-switch 500]

Port of the independent QA rule (qa/phase05/director/tools/qa_gpu_mem.py, PR #54): warm-up 2 iterations excluded, windows
of 25 iterations, CONTINUED GROWTH when the window-minimum or window-maximum envelope rises >= 8 MB first->last window AND
its least-squares slope across windows is >= 2 MB per 100 iterations. Applied to private bytes AND working set. Settled
private bytes (2 s after the last close) <= first-window max + 8 MB. OS resources at the end vs after warm-up: threads +0,
handles <= +8, GDI +0, USER +0, modules +0; after close opengl32 and the backend are unmapped (product path).
Exit 0 iff the acceptance series (switch, >= --min-switch iterations, and its first 150) passes every rule. Controls are
evaluated and reported with the same rule but never change the acceptance verdict.

PH05-M02 R1 — evidence validity (added after run 48365714262 emitted GO from 500 refused opens; the numerical rule above is
unchanged). A series is only measured if it is VALID:
  * its CSV, its validity record mem_<exp>.json (written by dir_gpu_mem) and its run log run_<exp>.txt with the real
    process exit code are present;
  * the process exit code is 0 (not a crash such as -1073741819 / 0xC0000005, not "invalid setup" 3, not failures 1);
  * every requested iteration was recorded and fully successful: operation_failures == 0 and ok_iterations ==
    iterations_requested == CSV cycle rows, with a baseline and an after_close row;
  * enough iterations: switch >= --min-switch, every other experiment >= 150 (the QA length);
  * GPU experiments ran on the expected renderer: the backend-reported renderer contains --expect-renderer (default
    "llvmpipe"), and the opengl32.dll mapped during the run is the pinned Mesa one (provenance_<exp>.txt
    "gl_dll_matches_mesa=1", written by the workflow from SHA-256 comparison);
  * the cpu control never mapped opengl32.dll.
Required series: switch (acceptance) and the controls raw, precheck, cpu. A missing or invalid required series makes the
verdict NO-GO (INVALID EVIDENCE), exit 2, whatever the numbers say. Diagnostics are reported, never required.
"""
import csv, glob, json, os, statistics, sys

W, WARM, GROW_MB, SLOPE = 25, 2, 8.0, 2.0
REQUIRED = ("switch", "raw", "precheck", "cpu")
ROLE = {"switch": "acceptance", "raw": "control", "precheck": "negative control", "cpu": "negative control",
        "switch_pinned": "diagnostic", "raw_threads": "diagnostic", "steady": "reference"}


def slope(xs, ys):
    mx, my = statistics.mean(xs), statistics.mean(ys)
    d = sum((x - mx) ** 2 for x in xs)
    return sum((x - mx) * (y - my) for x, y in zip(xs, ys)) / d if d else 0.0


def envelope(series):
    body = series[WARM:]
    wins = [body[i:i + W] for i in range(0, len(body) - W + 1, W)]
    if len(wins) < 2:
        return None
    mins, maxs = [min(w) for w in wins], [max(w) for w in wins]
    xs = [i * W for i in range(len(wins))]
    s_min, s_max = slope(xs, mins) * 100, slope(xs, maxs) * 100
    g_min, g_max = mins[-1] - mins[0], maxs[-1] - maxs[0]
    growth = (g_min >= GROW_MB and s_min >= SLOPE) or (g_max >= GROW_MB and s_max >= SLOPE)
    return {"windows": len(wins), "mins": [round(v, 2) for v in mins], "maxs": [round(v, 2) for v in maxs],
            "medians": [round(statistics.median(w), 2) for w in wins], "growth_min_mb": round(g_min, 2), "growth_max_mb": round(g_max, 2),
            "slope_min_mb_per_100": round(s_min, 3), "slope_max_mb_per_100": round(s_max, 3), "continued_growth": growth,
            "floor": round(min(body), 2), "peak": round(max(body), 2)}


def analyse(path):
    rows = list(csv.DictReader(open(path, encoding="utf-8")))
    exp = os.path.basename(path)[4:-4]
    meas = [r for r in rows if r["phase"] in ("cycle", "frame")]
    after = next((r for r in rows if r["phase"] == "after_close"), None)
    base = next((r for r in rows if r["phase"] == "baseline"), None)
    out = {"experiment": exp, "role": ROLE.get(exp, "other"), "iterations": len(meas)}
    if len(meas) < WARM + 2 * W:
        out["error"] = "too few iterations"; out["pass"] = False; return out
    priv = [float(r["private_mb"]) for r in meas]; ws = [float(r["ws_mb"]) for r in meas]
    out["private"] = envelope(priv); out["working_set"] = envelope(ws)
    out["private_first150"] = envelope(priv[:150]) if len(priv) >= 150 else None
    out["working_set_first150"] = envelope(ws[:150]) if len(ws) >= 150 else None
    first_max = max(priv[WARM:WARM + W])
    settled = float(after["private_mb"]) if after else None
    out["baseline_private_mb"] = float(base["private_mb"]) if base else None
    out["settled_private_mb"] = settled
    out["settled_limit_mb"] = round(first_max + GROW_MB, 2)
    out["settled_ok"] = settled is not None and settled <= first_max + GROW_MB
    t0, tN = meas[WARM], meas[-1]
    d = {k: int(tN[k]) - int(t0[k]) for k in ("threads", "handles", "gdi", "user", "modules")}
    out["os_delta"] = d
    out["os_ok"] = d["threads"] <= 0 and d["handles"] <= 8 and d["gdi"] <= 0 and d["user"] <= 0 and d["modules"] <= 0
    out["after_close"] = {k: after[k] for k in ("threads", "handles", "gdi", "user", "modules", "opengl32_mapped", "backend_mapped")} if after else None
    out["unmapped_ok"] = bool(after) and after["opengl32_mapped"] == "0" and after["backend_mapped"] == "0"
    growth = out["private"]["continued_growth"] or out["working_set"]["continued_growth"]
    if out["private_first150"]:
        growth = growth or out["private_first150"]["continued_growth"] or out["working_set_first150"]["continued_growth"]
    out["no_continued_growth"] = not growth
    out["pass"] = out["no_continued_growth"] and out["settled_ok"] and out["os_ok"] and (out["unmapped_ok"] if exp in ("switch", "cpu") else True)
    out["ms_median"] = round(statistics.median(float(r["ms"]) for r in meas), 1)
    return out


def _kv(path):
    out = {}
    try:
        for line in open(path, encoding="utf-8", errors="replace"):
            for tok in line.split():
                if "=" in tok:
                    k, _, v = tok.partition("=")
                    out[k] = v
    except OSError:
        pass
    return out


def validity(csv_path, exp, min_switch, expect_renderer):
    """Returns (valid, [reasons], record). The record is what the harness and the workflow wrote next to the CSV."""
    d = os.path.dirname(csv_path)
    why, rec, have_rec = [], {}, False
    jp, rp, pp = (os.path.join(d, f"{n}_{exp}.{x}") for n, x in (("mem", "json"), ("run", "txt"), ("provenance", "txt")))
    if not os.path.isfile(jp):
        why.append("no validity record (mem_%s.json)" % exp)
    else:
        try:
            rec = json.load(open(jp, encoding="utf-8")); have_rec = True
        except ValueError as e:
            why.append("unreadable validity record: %s" % e)
    run = _kv(rp) if os.path.isfile(rp) else None
    if run is None:
        why.append("no run log with the process exit code")
    else:
        ex = run.get("exit")
        try:
            exi = int(ex)
        except (TypeError, ValueError):
            exi = None
        rec["process_exit"] = exi
        if exi != 0:
            why.append("process exit %s%s" % (ex, " (access violation 0xC0000005)" if exi == -1073741819 else ""))
    rows = list(csv.DictReader(open(csv_path, encoding="utf-8")))
    cyc = [r for r in rows if r["phase"] in ("cycle", "frame")]
    if not any(r["phase"] == "baseline" for r in rows) or not any(r["phase"] == "after_close" for r in rows):
        why.append("series incomplete (baseline/after_close row missing)")
    if have_rec:
        req = rec.get("iterations_requested", -1)
        if rec.get("setup") != "ran":
            why.append("setup %s: %s" % (rec.get("setup"), rec.get("first_failure", "")))
        if rec.get("operation_failures", 1) != 0:
            why.append("%s operation failures (first: %s)" % (rec.get("operation_failures"), rec.get("first_failure", "")))
        if rec.get("ok_iterations") != req or rec.get("iterations_recorded") != req or len(cyc) != req:
            why.append("successful %s / recorded %s / csv rows %d of %s requested" % (rec.get("ok_iterations"), rec.get("iterations_recorded"), len(cyc), req))
        need = min_switch if exp == "switch" else 150
        if req < need:
            why.append("%s iterations < required %d" % (req, need))
        if exp == "cpu":
            if rec.get("opengl32_ever_mapped", 1) != 0:
                why.append("cpu control mapped opengl32.dll")
        else:
            if expect_renderer and expect_renderer not in rec.get("renderer", ""):
                why.append("renderer '%s' is not the expected '%s' (gl dll: %s)" % (rec.get("renderer", ""), expect_renderer, rec.get("gl_dll", "") or "none"))
            prov = _kv(pp) if os.path.isfile(pp) else {}
            rec["gl_dll_matches_mesa"] = prov.get("gl_dll_matches_mesa")
            if prov.get("gl_dll_matches_mesa") != "1":
                why.append("mapped opengl32.dll not proven to be the pinned Mesa build (gl_dll_matches_mesa=%s)" % prov.get("gl_dll_matches_mesa"))
    return not why, why, rec


def main():
    a = sys.argv[1:]
    rep = a[a.index("--report") + 1] if "--report" in a else None
    min_switch = int(a[a.index("--min-switch") + 1]) if "--min-switch" in a else 500
    expect_renderer = a[a.index("--expect-renderer") + 1] if "--expect-renderer" in a else "llvmpipe"
    d = a[0]
    paths = sorted(glob.glob(os.path.join(d, "**", "mem_*.csv"), recursive=True))
    res = []
    for p in paths:
        r = analyse(p)
        ok, why, rec = validity(p, r["experiment"], min_switch, expect_renderer)
        r["valid"], r["invalid_reasons"], r["validity_record"] = ok, why, rec
        r["required"] = r["experiment"] in REQUIRED
        res.append(r)
    for r in res:
        tag = "VALID  " if r["valid"] else "INVALID"
        print(f"{r['experiment']:<14} {r['role']:<17} {tag} {'; '.join(r['invalid_reasons']) if r['invalid_reasons'] else 'renderer ' + str(r['validity_record'].get('renderer', ''))}")
    for r in res:
        if "error" in r:
            print(f"{r['experiment']:<14} {r['role']:<17} ERROR {r['error']} ({r['iterations']})"); continue
        p, w = r["private"], r["working_set"]
        print(f"{r['experiment']:<14} {r['role']:<17} {'PASS' if r['pass'] else 'FAIL'} n={r['iterations']} "
              f"private floor/peak {p['floor']}/{p['peak']} MB, minima {p['mins'][0]}->{p['mins'][-1]} ({p['growth_min_mb']:+}, {p['slope_min_mb_per_100']:+}/100), "
              f"maxima {p['maxs'][0]}->{p['maxs'][-1]} ({p['growth_max_mb']:+}, {p['slope_max_mb_per_100']:+}/100); "
              f"WS maxima {w['maxs'][0]}->{w['maxs'][-1]} ({w['growth_max_mb']:+}, {w['slope_max_mb_per_100']:+}/100) minima {w['mins'][0]}->{w['mins'][-1]}; "
              f"settled {r['settled_private_mb']} (limit {r['settled_limit_mb']}); os delta {r['os_delta']}; after close {r['after_close']}; median {r['ms_median']} ms/iter")
    sw = next((r for r in res if r["experiment"] == "switch"), None)
    have = {r["experiment"]: r for r in res}
    bad = [e for e in REQUIRED if e not in have or not have[e]["valid"]]
    acc = not bad and bool(sw) and "error" not in sw and sw["iterations"] >= min_switch and sw["pass"]
    verdict = "GO" if acc else "NO-GO"
    if bad:
        why = "INVALID EVIDENCE: " + ", ".join(f"{e} {'missing' if e not in have else 'invalid'}" for e in bad) + " — the numbers are not a measurement"
    else:
        why = "switch series missing" if not sw else ("too few iterations" if sw.get("iterations", 0) < min_switch else ("all rules hold" if acc else "a rule failed"))
    print(f"GPU MEMORY ACCEPTANCE (frozen criterion, product switch path, >= {min_switch} iterations): {verdict} — {why}")
    if rep:
        json.dump({"criterion": "GPU_MEMORY_ACCEPTANCE_M02.md", "window": W, "warmup": WARM, "growth_mb": GROW_MB, "slope_mb_per_100": SLOPE,
                   "min_switch_iterations": min_switch, "expect_renderer": expect_renderer, "required": list(REQUIRED),
                   "invalid_required": bad, "verdict": verdict, "reason": why, "experiments": res}, open(rep, "w"), indent=1)
    return 0 if acc else (2 if bad else 1)


if __name__ == "__main__":
    sys.exit(main())
