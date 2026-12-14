#!/usr/bin/env python3
"""PH06-G03: acceptance gate over the UNMODIFIED independent QA02 suite (qa/phase06/media @ 0593e26c, PR #44) run
against this branch's freshly built engine, plus the QA02 negative control on the previously accepted build.

    qa_gate.py OUT [--negative NEG_DELTA_JSONL]

OUT holds results.json + qa_summary.json written by the QA02 driver (tools/run_qa.py) for the CORRECTED build.
NEG_DELTA_JSONL holds the stdout of `qa_media delta` run against the PREVIOUS build (6ebd275, author run 48259113470).

Corrected build (all must hold):
  R1  cancel_read/cancel_seek: every run "ok" (BBF_CANCELLED, <= 250 ms, active_work 0, unload OK), >= 28 runs
  R2  Q12 PASS (100/100 exact-frame seeks incl. luma_hevc_ra.mp4 / luma_hevc_opengop_x265.mp4 / luma_bframes_x264.mp4)
  R3  Q10 PASS (gap_12s.mkv: time end 20.0 s +- 0.1 s)
  R4  perf: auto within 10 % of off on every file where auto used no hardware frames
  R5  Q06 PASS; Q12 without "OBS"
  N1  QA02 delta DA0-DA7: every check PASS (DA4 = overlap: index == media time, seek(4 s) -> 192000)
  no regression: every Q test PASS except Q22 (NOT_RUN by design: covered by perf) and Q21 under the N2 disposition
  N2  Q21 (300 reopen cycles, slope < 2 KiB/cycle) PASS, or - per QA02_DELTA_REPORT.md section 5/7 (N2: slope criterion
      noisy under threaded allocation) - FAIL only on the slope criterion while 0 open/read failures, active_work 0 and the
      NET private-bytes change over the 300 cycles stays within the same 2 KiB/cycle budget (<= 600 KiB); recorded as OBS-N2
  memory plateau: QA02 memprobe (200 1080p decode passes) auto and off: unload 0, private-bytes least-squares slope over
      passes 100-199 (the plateau window of QA02_DELTA_REPORT.md section 5) < 64 KiB/pass; QA02 measured +24/-21/+38
      KiB/pass there. (An author-added criterion; QA02 itself gates nothing on memprobe.)
  fuzz 0 crash / 0 timeout; reload: runtime-pinned slope < 0.5 x full reload (retention isolated to runtime DLL reload)
Previous build (negative control, only with --negative):
  DA4 FAIL (the N1 defect is detected by the unmodified QA02 check); DA0 PASS (the control itself ran cleanly)
Writes OUT/qa_gate.json; exit 1 when a criterion fails.
"""
import json, os, re, sys

out = sys.argv[1]
neg = sys.argv[sys.argv.index("--negative") + 1] if "--negative" in sys.argv else None
res = json.load(open(os.path.join(out, "results.json"), encoding="utf-8"))
summ = json.load(open(os.path.join(out, "qa_summary.json"), encoding="utf-8"))
tests = {t["id"]: t for t in res["tests"]}
crit = []


def c(name, ok, detail):
    crit.append({"criterion": name, "result": "PASS" if ok else "FAIL", "detail": detail})


runs = summ["steps"]["cancel"]["runs"]
okc = sum(1 for r in runs if r.get("outcome") == "ok")
c("R1 video cancellation", okc == len(runs) and len(runs) >= 28, f"{okc}/{len(runs)} ok; counts {summ['steps']['cancel']['counts']}")
q12 = tests["Q12"]["detail"]
need = ("luma_hevc_ra.mp4: 100/100", "luma_hevc_opengop_x265.mp4: 100/100", "luma_bframes_x264.mp4: 100/100")
c("R2 frame-exact seek (Q12)", tests["Q12"]["result"] == "PASS" and all(n in q12 for n in need), q12[:600])
c("R3 long gap timeline (Q10)", tests["Q10"]["result"] == "PASS", tests["Q10"]["detail"][:600])
perf = {}
for p in summ["steps"]["perf"]:
    perf.setdefault(p["file"], {})[p["mode"]] = p
pd, pok = [], True
for f, m in perf.items():
    a, o = m.get("auto", {}), m.get("off", {})
    hw = "hw=0 " not in a.get("log", "hw=0 ")
    ratio = a.get("fps", 0) / o["fps"] if o.get("fps") else 0
    if not hw:
        pok &= ratio >= 0.9
    pd.append(f"{f}: auto {a.get('fps')} fps / off {o.get('fps')} fps = {ratio:.2f}{' (hardware frames: not compared)' if hw else ''}")
c("R4 software fallback threading (perf)", pok and bool(perf), "; ".join(pd))
c("R5 rational seek (Q06, Q12 without OBS)", tests["Q06"]["result"] == "PASS" and "OBS" not in tests["Q12"]["detail"],
  "Q06 " + tests["Q06"]["result"] + " " + tests["Q06"]["detail"][:200])

delta = {d["id"]: d for d in summ["steps"].get("delta", {}).get("checks", [])}
want = [f"DA{i}" for i in range(8)]
c("N1 QA02 delta DA0-DA7 all PASS", all(delta.get(k, {}).get("result") == "PASS" for k in want),
  "; ".join(f"{k} {delta.get(k, {}).get('result', 'MISSING')}: {delta.get(k, {}).get('detail', '')[:260]}" for k in want))

# N2 disposition for Q21
q21 = tests.get("Q21", {"result": "MISSING", "detail": ""})
q21_disp = "PASS"
if q21["result"] != "PASS":
    d = q21["detail"]
    mm = re.search(r"private ([0-9.]+) -> ([0-9.]+) MiB", d)
    only_slope = q21["result"] == "FAIL" and "failures" not in d and "active_work" not in d and "private bytes slope" in d
    net_kib = (float(mm.group(2)) - float(mm.group(1))) * 1024 if mm else None
    q21_disp = "OBS-N2" if (only_slope and net_kib is not None and net_kib <= 600) else "FAIL"
    q21["n2_net_kib"] = net_kib
c("N2 Q21 reopen memory (disposition)", q21_disp in ("PASS", "OBS-N2"),
  f"{q21_disp}: {q21['detail'][:300]}" + (f" (net {q21.get('n2_net_kib'):.0f} KiB <= 600 KiB)" if q21_disp == "OBS-N2" else ""))
others = {k: v["result"] for k, v in tests.items() if k not in ("Q22", "Q21") and v["result"] != "PASS"}
c("no regression in Q01-Q20", not others and tests.get("Q22", {}).get("result") in ("NOT_RUN", "PASS"),
  f"summary {res['summary']}; non-PASS: {others}")

mem = summ["steps"].get("memprobe", [])


def slope(ys, a, b):   # least-squares KiB/pass over passes a..b-1
    xs = list(range(a, b)); ys = ys[a:b]
    if len(ys) < 2:
        return 1e9
    mx, my = sum(xs) / len(xs), sum(ys) / len(ys)
    return sum((x - mx) * (y - my) for x, y in zip(xs, ys)) / sum((x - mx) ** 2 for x in xs)


mok, md = len(mem) >= 2, []
for m in mem:
    pk = m.get("private_kib") or []
    s100 = slope(pk, 100, 200) if len(pk) >= 200 else 1e9   # QA02 section 5 analysis window (passes 100-199)
    mok &= m.get("unload") == 0 and abs(s100) < 64
    md.append(f"{m.get('mode')}: slope(100-199) {s100:.1f} KiB/pass, driver slope(last 2/3) {m.get('private_slope_kib_per_pass')} KiB/pass, "
              f"private KiB at pass 0/50/100/150/199 {[pk[i] for i in (0, 50, 100, 150, 199) if i < len(pk)]}, peak ws {m.get('peak_ws_kib')} KiB, unload {m.get('unload')}")
c("memory plateau (memprobe 200 passes, QA02 window 100-199)", mok, "; ".join(md))
fz = summ["steps"]["fuzz"]["counts"]
c("fuzz", fz.get("crash", 1) == 0 and fz.get("timeout", 1) == 0, f"{fz}, max {summ['steps']['fuzz']['max_seconds']} s")
rl = {r.get("mode"): r for r in summ["steps"]["reload"]}
c("reload retention isolated", rl.get("pinned", {}).get("slope_kib_per_cycle", 1e9) < 0.5 * rl.get("full", {}).get("slope_kib_per_cycle", 0),
  "; ".join(f"{k} slope {v.get('slope_kib_per_cycle')} KiB/cycle ({v.get('first_kib')} -> {v.get('last_kib')} KiB)" for k, v in rl.items()))

negres = None
if neg:
    nd = {}
    for line in open(neg, encoding="utf-8", errors="replace"):
        line = line.strip()
        if line.startswith("{"):
            try:
                j = json.loads(line)
                nd[j["id"]] = j
            except Exception:
                pass
    negres = {k: v.get("result") for k, v in nd.items()}
    c("negative control: DA4 FAILS on the previous build (6ebd275)", nd.get("DA4", {}).get("result") == "FAIL" and nd.get("DA0", {}).get("result") == "PASS",
      f"{negres}; DA4: {nd.get('DA4', {}).get('detail', 'MISSING')[:400]}")

verdict = "PASS" if all(x["result"] == "PASS" for x in crit) else "FAIL"
json.dump({"verdict": verdict, "criteria": crit, "qa_suite_summary": res["summary"], "q21_disposition": q21_disp,
           "negative_control_delta": negres}, open(os.path.join(out, "qa_gate.json"), "w"), indent=1)
for x in crit:
    print(f"{x['result']:5} {x['criterion']}: {x['detail']}")
# annotations (GitHub keeps at most 10 notices per step): one summary, the N1 / N2 / negative-control details, failures
notes = [("QA gate " + ("PASS" if all(x["result"] == "PASS" for x in crit) else "FAIL"),
          " | ".join(f"{x['result']} {x['criterion']}" for x in crit))]
for x in crit:
    if x["criterion"].startswith(("N1", "N2", "negative", "memory", "R1")) or x["result"] != "PASS":
        notes.append((f"{x['result']} {x['criterion'][:50]}", x["detail"]))
for t, d in notes[:10]:
    print(f"::notice title={t}::{d[:1800]}")
print("QA GATE", verdict)
sys.exit(0 if verdict == "PASS" else 1)
