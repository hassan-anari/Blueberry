#!/usr/bin/env python3
"""PH06-SS-I01-R01: side-by-side design comparison images (approved reference | actual capture).

usage: make_design_compare.py REPO_ROOT CAPTURE_DIR OUT_DIR [PREFIX]
  REPO_ROOT    checkout (docs/design/layouts/... are the owner-approved references)
  CAPTURE_DIR  captures named <PREFIX>_<screen>_<en|fa>-<light|dark>_<W>x<H>[_collapsed].png
  OUT_DIR      receives compare_<screen>_<cfg>_<size>.png and compare_index.tsv
Each pair is drawn at the same viewport size; the label strip names both files. A reference that exists only in
EN/Dark (SUB-01, SUB-03, SUB-04) is used for every configuration and the strip says so."""
import os, sys
from PIL import Image, ImageDraw

L = "docs/design/layouts"
REF = {  # (screen, cfg, size) -> reference path
    ("studio", "en-dark", "1600x1000"): f"{L}/SUB-02-Subtitle-Studio.png",
    ("studio", "en-light", "1600x1000"): f"{L}/variants/en-light/SUB-02-Subtitle-Studio.png",
    ("studio", "fa-dark", "1600x1000"): f"{L}/variants/fa-dark/SUB-02-Subtitle-Studio.png",
    ("studio", "fa-light", "1600x1000"): f"{L}/variants/fa-light/SUB-02-Subtitle-Studio.png",
    ("studio", "en-dark", "1280x800_collapsed"): f"{L}/min-size/en-dark/SUB-02-Subtitle-Studio.png",
    ("studio", "fa-dark", "1280x800_collapsed"): f"{L}/min-size/fa-dark/SUB-02-Subtitle-Studio.png",
}
ONLY = {"projects": f"{L}/SUB-01-Subtitle-Project-Chooser.png", "templates": f"{L}/SUB-03-Template-Catalog.png", "export": f"{L}/SUB-04-Export-Review.png"}
CFGS = ["en-dark", "en-light", "fa-dark", "fa-light"]

def strip(w, text):
    im = Image.new("RGB", (w, 34), (24, 26, 30)); ImageDraw.Draw(im).text((10, 10), text, fill=(235, 235, 235)); return im

def pair(ref, act, out, note):
    a = Image.open(ref).convert("RGB"); b = Image.open(act).convert("RGB")
    if a.size != b.size: b2 = b.resize(a.size); note += f" (capture {b.size[0]}x{b.size[1]} scaled to {a.size[0]}x{a.size[1]})"
    else: b2 = b
    w, h = a.size
    im = Image.new("RGB", (w * 2 + 12, h + 34), (60, 60, 60))
    im.paste(strip(w, "APPROVED REFERENCE  " + os.path.relpath(ref, ROOT) + note), (0, 0)); im.paste(a, (0, 34))
    im.paste(strip(w, "ACTUAL CAPTURE  " + os.path.basename(act)), (w + 12, 0)); im.paste(b2, (w + 12, 34))
    im.save(out)
    return a.size, b.size

ROOT, CAP, OUT = sys.argv[1], sys.argv[2], sys.argv[3]
PREFIX = sys.argv[4] if len(sys.argv) > 4 else "SS-WIN"
os.makedirs(OUT, exist_ok=True)
rows, missing = [], []
jobs = [(k, v, "") for k, v in REF.items()]
for scr, ref in ONLY.items():
    for c in CFGS: jobs.append(((scr, c, "1600x1000"), ref, "" if c == "en-dark" else "  [reference exists in EN/Dark only]"))
for (scr, cfg, size), ref, note in jobs:
    act = os.path.join(CAP, f"{PREFIX}_{scr}_{cfg}_{size}.png")
    refp = os.path.join(ROOT, ref)
    if not os.path.exists(act) or not os.path.exists(refp): missing.append(f"{scr} {cfg} {size}"); continue
    out = os.path.join(OUT, f"compare_{scr}_{cfg}_{size}.png")
    rs, cs = pair(refp, act, out, note)
    rows.append(f"{scr}\t{cfg}\t{size}\t{ref}\t{os.path.basename(act)}\t{rs[0]}x{rs[1]}\t{cs[0]}x{cs[1]}\t{os.path.basename(out)}")
with open(os.path.join(OUT, "compare_index.tsv"), "w") as f:
    f.write("screen\tconfig\tsize\treference\tcapture\treference_px\tcapture_px\tcomparison\n" + "\n".join(rows) + "\n")
print(f"comparisons {len(rows)} missing {len(missing)}")
for m in missing: print("missing", m)
sys.exit(0 if not missing else 1)
