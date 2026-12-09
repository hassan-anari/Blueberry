"""PH06-GH-QA01 A1: Q190 memory characterisation from run 48369778246 (2f42e1a) mc/mcprev evidence + the four
original-suite Q190 executions. Pure analysis of committed CI evidence; no threshold is changed."""
import re, statistics, sys, json
def runs(path):
    out, cur = [], None
    for line in open(path, encoding='utf-8', errors='replace'):
        m = re.match(r'MC_(\d+) private ([\d.]+) MB mapped (\d)', line.strip())
        if not m: continue
        i = int(m.group(1))
        if i == 0: cur = []; out.append(cur)
        cur.append((float(m.group(2)), int(m.group(3))))
    return out
res = {}
for tag, p in (('asr-1.0.1', sys.argv[1]), ('asr-1.0.0', sys.argv[2])):
    rr = runs(p); rows = []
    for k, r in enumerate(rr, 1):
        v = [x for x, _ in r]; hi = [i for i, x in enumerate(v) if x > 30]
        rows.append(dict(process=k, cycles=len(v), first=v[0], last=v[-1], min=min(v), max=max(v),
                         low_median=statistics.median([x for x in v if x <= 30]),
                         high_median=statistics.median([x for x in v if x > 30]) if hi else None,
                         high_cycles=hi, still_mapped=sum(m for _, m in r),
                         q190_rule_on_cycles_0_9=round(v[9] - v[0], 1), last10_minus_first10_low=round(max(v[10:]) - max(v[:10]), 1)))
    allv = [x for r in rr for x, _ in r]
    res[tag] = dict(processes=rows, all_low=[min(x for x in allv if x <= 30), max(x for x in allv if x <= 30)],
                    all_high=[min([x for x in allv if x > 30] or [0]), max([x for x in allv if x > 30] or [0])],
                    high_fraction=round(sum(x > 30 for x in allv) / len(allv), 3))
json.dump(res, sys.stdout, indent=1)
