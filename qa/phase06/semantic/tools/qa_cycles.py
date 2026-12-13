#!/usr/bin/env python3
"""PH06-J-QA01 QA5: classify private-memory behaviour over repeated load/analyse/unload cycles (bbsem cycles JSON).
Pre-declared criteria (REVIEW.md section 5, fixed before the run):
  second half = cycles N/2+1..N; slope = least-squares private-bytes slope over the second half;
  STABLE RETENTION  : slope < 32 KiB/cycle AND P(N) - P(N/2) < 1 MiB
  CONTINUING ACCUMULATION : slope >= 32 KiB/cycle AND P(N) - P(N/2) >= 1 MiB
  otherwise INCONCLUSIVE.  Also reported: first-half slope, retained = median(last 10) - baseline, behaviour checks.
  qa_cycles.py OUT.json NAME=cycles.json ..."""
import json, statistics, sys
KIB, MIB = 1024.0, 1048576.0

def slope(xs, ys):
    n = len(xs); mx, my = sum(xs) / n, sum(ys) / n
    d = sum((x - mx) ** 2 for x in xs)
    return sum((x - mx) * (y - my) for x, y in zip(xs, ys)) / d if d else 0.0

res = {}
for a in sys.argv[2:]:
    name, p = a.split("=", 1); j = json.load(open(p, encoding="utf-8")); A = j["after"]; N = len(A)
    P = [c["private"] for c in A]; X = [c["cycle"] for c in A]; h = N // 2
    s2 = slope(X[h:], P[h:]); s1 = slope(X[:h], P[:h]); growth2 = P[-1] - P[h - 1]
    cls = "STABLE RETENTION" if s2 < 32 * KIB and growth2 < MIB else ("CONTINUING ACCUMULATION" if s2 >= 32 * KIB and growth2 >= MIB else "INCONCLUSIVE")
    beh = all(c["unload_with_result"] == "E_BUSY" and c["unload_after_release"] == "OK" for c in A)
    res[name] = {"cycles": N, "baseline_private_mib": round(j["baseline_private"] / MIB, 3), "after_cycle1_mib": round(P[0] / MIB, 3),
                 "after_half_mib": round(P[h - 1] / MIB, 3), "after_last_mib": round(P[-1] / MIB, 3),
                 "first_half_slope_kib_per_cycle": round(s1 / KIB, 2), "second_half_slope_kib_per_cycle": round(s2 / KIB, 2),
                 "second_half_growth_mib": round(growth2 / MIB, 3), "retained_vs_baseline_mib": round((statistics.median(P[-10:]) - j["baseline_private"]) / MIB, 3),
                 "max_private_mib": round(max(P) / MIB, 3), "peak_ws_mib": round(j.get("peak_ws", 0) / MIB, 1),
                 "unload_refused_with_result_and_ok_after_release_every_cycle": beh, "classification": cls}
json.dump(res, open(sys.argv[1], "w"), indent=1)
print(json.dumps(res, indent=1))
