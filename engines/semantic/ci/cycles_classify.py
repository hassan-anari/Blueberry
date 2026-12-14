#!/usr/bin/env python3
"""PH06-J02 R6: classify `bbsem cycles` memory results with the ORIGINAL independent QA criteria, unchanged
(qa/phase06/semantic/REVIEW.md "QA5", fixed at QA checkpoint 3b73742; same formula as QA's tools/qa_cycles.py):
  second half = cycles N/2+1..N; slope = least-squares private-bytes slope over the second half;
  STABLE RETENTION         slope < 32 KiB/cycle AND P(N) - P(N/2) < 1 MiB
  CONTINUING ACCUMULATION  slope >= 32 KiB/cycle AND P(N) - P(N/2) >= 1 MiB
  otherwise INCONCLUSIVE (reported as such, never re-labelled).
Additionally requires every cycle's call accounting to be ok (QA F12). Exit 0 always for the classification (it is a
measurement); exit 1 only when a cycle's calls failed.
  cycles_classify.py OUT.json NAME=cycles.json ..."""
import json, sys
KIB, MIB = 1024.0, 1048576.0

def slope(xs, ys):
    n = len(xs); mx, my = sum(xs) / n, sum(ys) / n
    d = sum((x - mx) ** 2 for x in xs)
    return sum((x - mx) * (y - my) for x, y in zip(xs, ys)) / d if d else 0.0

res, bad = {}, 0
for arg in sys.argv[2:]:
    name, p = arg.split("=", 1); j = json.load(open(p, encoding="utf-8")); A = j["after"]; N = len(A); h = N // 2
    P = [c["private"] for c in A]; X = [c["cycle"] for c in A]
    s2 = slope(X[h:], P[h:]); g2 = P[-1] - P[h - 1]
    cls = "STABLE RETENTION" if s2 < 32 * KIB and g2 < MIB else ("CONTINUING ACCUMULATION" if s2 >= 32 * KIB and g2 >= MIB else "INCONCLUSIVE")
    calls_ok = all(c.get("ok", c["unload_with_result"] == "E_BUSY" and c["unload_after_release"] == "OK") for c in A) and not j.get("failed_cycles", 0)
    bad += not calls_ok
    res[name] = {"cycles": N, "P1_mib": round(P[0] / MIB, 3), "P_half_mib": round(P[h - 1] / MIB, 3), "P_last_mib": round(P[-1] / MIB, 3),
                 "second_half_slope_kib_per_cycle": round(s2 / KIB, 2), "second_half_growth_mib": round(g2 / MIB, 3),
                 "max_private_mib": round(max(P) / MIB, 3), "calls_ok_every_cycle": calls_ok, "classification": cls}
json.dump(res, open(sys.argv[1], "w"), indent=1)
print(json.dumps(res, indent=1))
sys.exit(1 if bad else 0)
