#!/usr/bin/env python3
"""QA clip list: fleurs_core fixtures, primary clip = first (by id) 8-20 s clip whose reference contains a digit (QA choice,
not the author's first clip). Writes id<TAB>absolute wav path.   python make_clips.py FX OUT.tsv"""
import json, os, re, sys

fx, outp = sys.argv[1:3]
L = [json.loads(l) for l in open(os.path.join(fx, "fleurs_core.ref.jsonl"), encoding="utf-8")]
dur = lambda d: (os.path.getsize(os.path.join(fx, d["wav"])) - 44) / 32000
L.sort(key=lambda d: (0 if re.search(r"[0-9۰-۹]", d["ref"]) and 8 < dur(d) < 20 else 1, d["id"]))
with open(outp, "w", encoding="utf-8", newline="\n") as f:
    for d in L:
        f.write(d["id"] + "\t" + os.path.abspath(os.path.join(fx, d["wav"])) + "\n")
print("primary", L[0]["id"], f"{dur(L[0]):.2f}s", L[0]["ref"])
print("clips", len(L))
