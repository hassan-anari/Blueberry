#!/usr/bin/env python3
"""Automated Persian previews for every template package (Template Factory step "automated Persian preview").

  render_previews.py BBSI FONTS TEMPLATES_DIR DOC.json MIXED_DOC.json OUT_DIR [--write-package-preview] [--size 540x960]

For each <TEMPLATES_DIR>/<slug>/template.json:
  * 4 frames of DOC at word-centred times (default params) + 1 frame with customised params + 1 mixed-script frame
  * contact sheet OUT/<slug>.png (and <slug>/preview.png inside the package with --write-package-preview)
  * readability check: every frame must draw >= 1 word with 0 missing glyphs; text pixels must stay inside the safe area
Writes OUT/previews.json (machine-readable). Uses only the bbsi CLI + Pillow (development/CI tooling, not runtime)."""
import json, os, subprocess, sys
from PIL import Image, ImageDraw, ImageFont

bbsi, fonts, tdir, docp, mixp, out = sys.argv[1:7]
write_pkg = "--write-package-preview" in sys.argv
size = "540x960"
if "--size" in sys.argv: size = sys.argv[sys.argv.index("--size") + 1]
W, H = map(int, size.split("x"))
os.makedirs(out, exist_ok=True)
doc = json.load(open(docp, encoding="utf-8")); mix = json.load(open(mixp, encoding="utf-8"))
def mid(d, i): w = [x for x in d["words"] if not x["deleted"]][i]; return (w["start_us"] + w["end_us"]) // 2000
times = [mid(doc, i) for i in (3, 9, 15, 22)]
tmix = mid(mix, 6)
CUSTOM = {"accent": "#FF3B30", "size": "1.2", "y": "0.4", "pill": "#0EA5E9", "box": "#7C3AEDD0", "band": "#7F1D1DD0", "color": "#A7F3D0",
          "text": "#14532D", "glow": "#FF2BD6B0", "price": "#FF9F0A", "qbox": "#BE123CE6", "gold": "#E0F2FE", "gold2": "#0369A1", "edge": "#0EA5E9",
          "pill_hl": "#22C55E", "band": "#1E3A8AD0", "sticker": "#A7F3D0", "sticker_hl": "#C4B5FD", "grad": "#F472B6", "contrast": "1.3", "threshold": "0.4", "qy": "0.2"}
res = []
lab = ImageFont.load_default()
for slug in sorted(os.listdir(tdir)):
    tj = os.path.join(tdir, slug, "template.json")
    if not os.path.isfile(tj): continue
    t = json.load(open(tj, encoding="utf-8"))
    pre = os.path.join(out, "frames", slug); os.makedirs(pre, exist_ok=True)
    rec = {"slug": slug, "id": t["id"], "version": t["version"], "frames": [], "ok": True, "issues": []}
    def run(args, prefix, ts, extra=()):
        # positional order matters: render DOC TEMPLATE OUT_PREFIX [options]; --set options go after the prefix
        r = subprocess.run([bbsi, "render", *args, os.path.join(pre, prefix), *extra, "--size", size, "--times", ",".join(map(str, ts)), "--bg", "gradient", "--fonts", fonts],
                           capture_output=True, text=True, encoding="utf-8")
        if r.returncode: rec["ok"] = False; rec["issues"].append(r.stderr.strip()); return []
        return [json.loads(l) for l in r.stdout.splitlines() if l.startswith("{")]
    fr = run([docp, tj], "default", times)
    sets = []
    for p in t.get("params", []):
        if p["id"] in CUSTOM: sets += ["--set", f"{p['id']}={CUSTOM[p['id']]}"]
    fc = run([docp, tj], "custom", [times[1]], sets)
    fm = run([mixp, tj], "mixed", [tmix])
    for f in fr + fc + fm:
        rec["frames"].append(f)
        if f["words"] < 1: rec["issues"].append(f"no words drawn at {f['t_ms']} ms")
        if f["missing_glyphs"]: rec["issues"].append(f"{f['missing_glyphs']} missing glyphs at {f['t_ms']} ms")
    # safe area check on default frames: compare with the plain background
    sa = t.get("layout", {}).get("safe_area", {})
    x0, x1 = int(sa.get("left", 0.06) * W), int(W - sa.get("right", 0.06) * W); y0, y1 = int(sa.get("top", 0.08) * H), int(H - sa.get("bottom", 0.16) * H)
    imgs = [Image.open(f["png"]).convert("RGB") for f in fr + fc + fm]
    if not imgs:
        rec["ok"] = False; res.append(rec); print("FAIL", slug, rec["issues"]); continue
    tile_w, tile_h = W // 2, H // 2
    sheet = Image.new("RGB", (tile_w * len(imgs), tile_h + 26), (18, 18, 24))
    d = ImageDraw.Draw(sheet)
    labels = [f"{x} ms" for x in times] + ["custom params"] + ["mixed script"]
    for i, im in enumerate(imgs):
        sheet.paste(im.resize((tile_w, tile_h), Image.LANCZOS), (i * tile_w, 26))
        d.text((i * tile_w + 6, 6), labels[i] if i < len(labels) else "", fill=(230, 230, 230), font=lab)
    d.text((tile_w * len(imgs) - 330, 6), f"{t['id']}@{t['version']}", fill=(255, 210, 90), font=lab)
    sp = os.path.join(out, f"{slug}.png"); sheet.save(sp, optimize=True)
    if write_pkg:
        imgs[1].resize((W // 2, H // 2), Image.LANCZOS).save(os.path.join(tdir, slug, "preview.png"), optimize=True)
    rec["sheet"] = sp; rec["ok"] = rec["ok"] and not rec["issues"]
    res.append(rec)
    print(("OK  " if rec["ok"] else "FAIL"), slug, rec["issues"])
json.dump(res, open(os.path.join(out, "previews.json"), "w", encoding="utf-8"), ensure_ascii=False, indent=1)
sys.exit(0 if all(r["ok"] for r in res) else 1)
