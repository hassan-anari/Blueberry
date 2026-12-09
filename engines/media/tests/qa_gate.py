#!/usr/bin/env python3
"""PH06-G02: acceptance gate over the UNMODIFIED independent QA suite (qa/phase06/media @ cbf9703, PR #44) run against
this branch's freshly built engine. Reads OUT/results.json + OUT/qa_summary.json written by the QA driver
(tools/run_qa.py) and applies the QA report's remediation acceptance checks (QA_REPORT.md section 7):

  R1  cancel_read/cancel_seek: every run "ok" (BBF_CANCELLED, <= 250 ms, active_work 0, unload OK)   [QA: 16/16 ok]
  R2  Q12 PASS (100/100 exact-frame seeks incl. luma_hevc_ra.mp4 / luma_hevc_opengop_x265.mp4)
  R3  Q10 PASS (gap_12s.mkv: time end 20.0 s +- 0.1 s)
  R4  perf: auto within 10 % of off on every file where auto used no hardware frames
  R5  Q06 PASS without OBS; Q12 without "OBS" (1 us-before and 3 MHz cases exact)
  and no regression: every Q test PASS except Q22 (NOT_RUN by design: covered by perf), fuzz 0 crash / 0 timeout,
  reload: runtime-pinned slope far below full reload (retention isolated to runtime DLL reload).
Writes OUT/qa_gate.json; exit 1 when a criterion fails.
"""
import json, os, sys

out = sys.argv[1]
res = json.load(open(os.path.join(out, "results.json"), encoding="utf-8"))
summ = json.load(open(os.path.join(out, "qa_summary.json"), encoding="utf-8"))
tests = {t["id"]: t for t in res["tests"]}
crit = []


def c(name, ok, detail):
    crit.append({"criterion": name, "result": "PASS" if ok else "FAIL", "detail": detail})


runs = summ["steps"]["cancel"]["runs"]
okc = sum(1 for r in runs if r.get("outcome") == "ok")
c("R1 video cancellation", okc == len(runs) and len(runs) >= 16, f"{okc}/{len(runs)} ok; counts {summ['steps']['cancel']['counts']}")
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
others = {k: v["result"] for k, v in tests.items() if k != "Q22" and v["result"] != "PASS"}
c("no regression in Q01-Q21", not others, f"summary {res['summary']}; non-PASS: {others}")
fz = summ["steps"]["fuzz"]["counts"]
c("fuzz", fz.get("crash", 1) == 0 and fz.get("timeout", 1) == 0, f"{fz}, max {summ['steps']['fuzz']['max_seconds']} s")
rl = {r.get("mode"): r for r in summ["steps"]["reload"]}
c("reload retention isolated", rl.get("pinned", {}).get("slope_kib_per_cycle", 1e9) < 0.5 * rl.get("full", {}).get("slope_kib_per_cycle", 0),
  "; ".join(f"{k} slope {v.get('slope_kib_per_cycle')} KiB/cycle ({v.get('first_kib')} -> {v.get('last_kib')} KiB)" for k, v in rl.items()))
verdict = "PASS" if all(x["result"] == "PASS" for x in crit) else "FAIL"
json.dump({"verdict": verdict, "criteria": crit, "qa_suite_summary": res["summary"]}, open(os.path.join(out, "qa_gate.json"), "w"), indent=1)
for x in crit:
    print(f"{x['result']:5} {x['criterion']}: {x['detail']}")
print("QA GATE", verdict)
sys.exit(0 if verdict == "PASS" else 1)
