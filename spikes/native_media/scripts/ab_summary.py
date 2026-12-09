#!/usr/bin/env python3
"""Before/after summary table from evidence/ab/*.json (Phase 01R-C). Only measured values are printed;
anything missing is shown as 'n/a' (not measured / step failed)."""
import json, os, sys, glob

d, out = sys.argv[1], sys.argv[2]


def load(name):
    p = os.path.join(d, name)
    try:
        with open(p, encoding="utf-8-sig") as f:
            return json.load(f)
    except Exception:
        return None


def g(obj, *keys):
    for k in keys:
        if obj is None:
            return None
        obj = obj.get(k) if isinstance(obj, dict) else None
    return obj


def fmt(v, unit=""):
    if v is None:
        return "n/a"
    if isinstance(v, float):
        return f"{v:,.1f}{unit}"
    if isinstance(v, int):
        return f"{v:,}{unit}"
    return f"{v}{unit}"


rows = []
ms = lambda v: None if v is None or v < 0 else round(v * 1000.0, 1)
ib, ia = load("inventory_before.json"), load("inventory_after_runtime.json")
iall = load("inventory_after_all.json")
mb = lambda b: None if b is None else b / 1048576.0
rows.append(("Package ZIP (user download)", fmt(mb(g(ib, "zips")[0]["bytes"]) if ib else None, " MB"), fmt(mb(g(ia, "zips")[0]["bytes"]) if ia else None, " MB")))
rows.append(("Package extracted (no ASR weights)", fmt(mb(g(ib, "extracted_bytes")), " MB"), fmt(mb(g(ia, "extracted_bytes")), " MB")))
if iall:
    rows.append(("Runtime + QA + ASR zips (all components)", "-", fmt(mb(sum(z["bytes"] for z in iall["zips"])), " MB")))
for side in ("before", "after"):
    pass
ub, ua = load("before-ui_bench.json"), load("after-ui_bench.json")
rows.append(("Startup: main() -> first frame (ms, in-app)", fmt(ms(g(ub, "startup_to_first_frame_s"))), fmt(ms(g(ua, "startup_to_first_frame_s")))))
import statistics
sb, sa = load("before-startup.json"), load("after-startup.json")
med = lambda j: None if not j or not j.get("window_ms") else round(statistics.median(j["window_ms"]), 1)
rows.append(("Startup: process start -> main window, median of 5 (ms, external)", fmt(med(sb)), fmt(med(sa))))
rows.append(("Startup: OS process creation -> first frame (ms, in-app; the 01A binary sampled this field at exit)", "n/a", fmt(ms(g(ua, "process_age_at_first_frame_s")) if g(ua, "process_age_at_exit_s") is not None else None)))
rows.append(("Idle working set after 15 s (MB)", fmt(g(ub, "working_set_mb")), fmt(g(ua, "working_set_mb"))))
rows.append(("Idle CPU % of one core", fmt(g(ub, "idle_cpu_percent_of_one_core")), fmt(g(ua, "idle_cpu_percent_of_one_core"))))
pb, pa = load("before-ui_bench_proc.json"), load("after-ui_bench_proc.json")
rows.append(("bb_lab --bench peak WS, process (MB)", fmt(g(pb, "peak_ws_mb")), fmt(g(pa, "peak_ws_mb"))))
for lab, f in (("Export 1080x1920 + ASS, h264_mf (CPU MFT)", "export_cpumft"), ("Export 1080x1920 + ASS, default encoder", "export_default"), ("Export 4K h264_mf (CPU MFT)", "export_4k")):
    b, a = load(f"before-{f}.json"), load(f"after-{f}.json")
    rows.append((f"{lab}: peak WS (MB)", fmt(g(b, "peak_ws_mb")), fmt(g(a, "peak_ws_mb"))))
    rows.append((f"{lab}: max private (MB)", fmt(g(b, "sampled_max_private_mb")), fmt(g(a, "sampled_max_private_mb"))))
    rows.append((f"{lab}: wall (s)", fmt(g(b, "wall_s")), fmt(g(a, "wall_s"))))
for fx in ("h264_1080x1920_30.mp4", "hevc_1080x1920_30.mp4", "h264_2160x3840_30.mp4", "vp9_720x1280.webm"):
    b, a = load(f"before-decode_{fx}.json"), load(f"after-decode_{fx}.json")
    def fps(x):
        try:
            return json.loads(x["stdout_tail"].split(" | ")[0])["fps"]
        except Exception:
            return None
    rows.append((f"Decode+scale {fx} (fps, software)", fmt(fps(b) if b else None), fmt(fps(a) if a else None)))
    rows.append((f"Decode {fx}: peak WS (MB)", fmt(g(b, "peak_ws_mb")), fmt(g(a, "peak_ws_mb"))))
with open(out, "w", encoding="utf-8") as o:
    o.write("# Before/after (CI VM, same job, same fixtures, same commands)\n\n| Metric | Phase 01A artifact | Phase 01R-C |\n|---|---:|---:|\n")
    for r in rows:
        o.write(f"| {r[0]} | {r[1]} | {r[2]} |\n")
    for f in sorted(glob.glob(os.path.join(d, "*psnr*.json"))):
        o.write(f"\n`{os.path.basename(f)}`: {open(f, encoding='utf-8-sig').read().strip()}\n")
    for name in ("labA_refffmpeg_legacypreview.json", "labA_refffmpeg_newpreview.json"):
        j = load(name)
        if j:
            o.write(f"\n## {name}\n\n| Phase | frames/s | uploads/s | CPU % | WS end MB | WS max MB | private max MB |\n|---|---:|---:|---:|---:|---:|---:|\n")
            for p in j.get("phases", []):
                o.write(f"| {p['phase']} | {p['frames_per_s']} | {p['uploads_per_s']} | {p['cpu_percent_of_one_core']} | {p['ws_end_mb']} | {p['ws_max_mb']} | {p['private_max_mb']} |\n")
print(open(out, encoding="utf-8").read())
