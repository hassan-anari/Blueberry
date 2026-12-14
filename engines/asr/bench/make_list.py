#!/usr/bin/env python3
"""Write the harness bench list (id<TAB>absolute wav path) for one prepared set from FX/<set>.ref.jsonl, so prepared
fixtures can move between machines (prepare.py's own .tsv holds the preparing machine's absolute paths).
    python make_list.py --fixtures FX --set SET --out LIST.tsv"""
import argparse, json, os

ap = argparse.ArgumentParser()
ap.add_argument("--fixtures", required=True)
ap.add_argument("--set", required=True)
ap.add_argument("--out", required=True)
a = ap.parse_args()
n = 0
with open(a.out, "w", encoding="utf-8", newline="\n") as f:
    for line in open(os.path.join(a.fixtures, a.set + ".ref.jsonl"), encoding="utf-8"):
        d = json.loads(line)
        f.write(f"{d['id']}\t{os.path.abspath(os.path.join(a.fixtures, d['wav']))}\n")
        n += 1
print(f"{a.out}: {n} files")
