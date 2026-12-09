#!/usr/bin/env python3
"""Summarise interleaved direct-tinyasr vs module RTF (ab.jsonl).   python ab_summary.py ab.jsonl"""
import collections, json, sys

R = [json.loads(l) for l in open(sys.argv[1], encoding="utf-8-sig") if l.strip()]
g = collections.defaultdict(lambda: collections.defaultdict(list))
for r in R:
    g[(r["set"], r["model"])][r["path"]].append(r["rtf"])
for k, v in g.items():
    d, m = v["direct"], v["module"]
    print(f"{k[0]:12} {k[1]:30} direct {d} module {m} module/direct (sum) {sum(m)/sum(d):.3f} per-round {[round(a/b,3) for a,b in zip(m,d)]}")
