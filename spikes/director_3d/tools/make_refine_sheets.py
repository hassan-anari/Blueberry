#!/usr/bin/env python3
"""Side-by-side comparison sheets for A0/A1/B0/B1 (full-resolution tiles, labelled). usage: make_refine_sheets.py <evidence_dir>"""
import os, sys
from PIL import Image, ImageDraw
E = sys.argv[1]; out = os.path.join(E, "sheets"); os.makedirs(out, exist_ok=True)
LAB = {"A0": "A0  current geometry + flat colours, CPU renderer", "A1": "A1  same geometry + materials (+ potted plant, the only faithful curated substitution), CPU",
       "B0": "B0  current geometry + flat colours, R3D GPU", "B1": "B1  same geometry + materials (+ potted plant), R3D GPU (PBR)"}
def tile(st, f):
    p = os.path.join(E, st, f); return Image.open(p).convert("RGB") if os.path.exists(p) else None
for L in ["owner_01_home_office", "owner_02_coffee_shop", "owner_03_clothing_boutique"]:
    for v in ["persp", "iso"]:
        ims = {s: tile(s, f"{L}_{v}.png") for s in LAB}; w, h = 1280, 720
        c = Image.new("RGB", (2 * w + 10, 2 * (h + 28) + 10), (245, 245, 245)); d = ImageDraw.Draw(c)
        for i, s in enumerate(["A0", "A1", "B0", "B1"]):
            x, y = (i % 2) * (w + 10), (i // 2) * (h + 38)
            d.text((x + 8, y + 8), LAB[s], fill=(0, 0, 0))
            if ims[s]: c.paste(ims[s], (x, y + 28))
            else: d.text((x + 20, y + 300), "NOT RUN", fill=(200, 0, 0))
        c.save(os.path.join(out, f"{L}_{v}_A0_A1_B0_B1.png"), optimize=True)
    ims = {s: tile(s, f"{L}_shot.png") for s in LAB}
    c = Image.new("RGB", (4 * 550, 960 + 60), (245, 245, 245)); d = ImageDraw.Draw(c)
    for i, s in enumerate(["A0", "A1", "B0", "B1"]):
        d.text((i * 550 + 6, 8), LAB[s][:2] + " 9:16 shot", fill=(0, 0, 0)); d.text((i * 550 + 6, 24), LAB[s][4:][:60], fill=(60, 60, 60))
        if ims[s]: c.paste(ims[s], (i * 550, 50))
    c.save(os.path.join(out, f"{L}_shot_A0_A1_B0_B1.png"), optimize=True)
    # close-up: centre crop of the perspective view, 2x nearest-free (LANCZOS) upscale
    crops = []
    for s in ["A0", "A1", "B0", "B1"]:
        im = tile(s, f"{L}_persp.png")
        if im: crops.append((s, im.crop((480, 200, 960, 470)).resize((960, 540), Image.LANCZOS)))
    c = Image.new("RGB", (2 * 970, 2 * 580), (245, 245, 245)); d = ImageDraw.Draw(c)
    for i, (s, im) in enumerate(crops):
        x, y = (i % 2) * 970, (i // 2) * 580; d.text((x + 6, y + 6), LAB[s] + "  (close-up, 2x)", fill=(0, 0, 0)); c.paste(im, (x, y + 30))
    c.save(os.path.join(out, f"{L}_closeup_A0_A1_B0_B1.png"), optimize=True)
print("sheets written to", out)
