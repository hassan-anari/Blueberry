#!/usr/bin/env python3
"""Template collection acceptance + preview/export consistency (CI / owner tooling; needs Pillow + numpy, not the app).

  template_collection.py BBSI FONTS SOURCE_ROOT OUT_DIR [--encoder NAME] [--quick]

For every package in templates/initial and templates/post_build:
  schema/capability validation, save/load + version pinning (template applied to a caption document, saved, reloaded),
  parameter customisation (every declared parameter set to a bounded non-default value -> frame must change),
  Persian / mixed-script preview frames (render_previews.py: words drawn, 0 missing glyphs, safe area),
  animated MP4 preview clip on the portrait fixture, functional-family signature (layout mode + animation primitives +
  background/effect capabilities) and pixel distinctness against every other template, so cosmetic recolours are not
  counted as separate families.
Preview/export consistency (PREVIEW_EXPORT_VALIDATION.md): word geometry at 360x640 (Lab preview) vs 1080x1920 (export)
in normalised coordinates, pre-encode compositor frames (1080 render downscaled vs 360 render), and preview-path frame
(bbsi frame = decode + composite, same code as the Lab) vs the decoded exported MP4 at matched timestamps (codec effect).
Outputs OUT/collection.json, OUT/TEMPLATE_INVENTORY.generated.md, OUT/contact_sheet.png, OUT/clips/*.mp4."""
import hashlib, itertools, json, os, shutil, subprocess, sys
import numpy as np
from PIL import Image, ImageDraw, ImageFont

bbsi, fonts, root, out = sys.argv[1:5]
enc = sys.argv[sys.argv.index("--encoder") + 1] if "--encoder" in sys.argv else None
quick = "--quick" in sys.argv
os.makedirs(out, exist_ok=True); os.makedirs(os.path.join(out, "clips"), exist_ok=True)
fx = os.path.join(root, "fixtures"); media = os.path.join(fx, "media", "fx_main_portrait30.mp4")
def run(*a, **k):
    p = subprocess.run([bbsi, *a], capture_output=True, text=True, encoding="utf-8", errors="replace", **k); return p.returncode, p.stdout, p.stderr
def jl(s): return [json.loads(l) for l in s.splitlines() if l.startswith("{")]
docs = {}
for name, src in [("long", "long_fa.asr.json"), ("mixed", "mixed_fa.asr.json"), ("main", "media/fx_main.asr.json"), ("creator", "creator_fa.asr.json")]:
    p = os.path.join(out, f"doc_{name}.json"); run("import-asr", os.path.join(fx, src), p); run("analyze", p, p); docs[name] = p
def mid(docp, i):
    w = [x for x in json.load(open(docp, encoding="utf-8"))["words"] if not x["deleted"]]; i = min(i, len(w) - 1); return (w[i]["start_us"] + w[i]["end_us"]) // 2000
def img(p): return np.asarray(Image.open(p).convert("RGB"), dtype=np.float32)
def psnr(a, b):
    m = float(((a - b) ** 2).mean()); return 99.0 if m == 0 else 10 * np.log10(255 ** 2 / m)
encargs = ["--encoder", enc] if enc else []

pkgs = []
for group in ("initial", "post_build"):
    gd = os.path.join(root, "templates", group)
    for slug in sorted(os.listdir(gd)):
        tj = os.path.join(gd, slug, "template.json")
        if os.path.isfile(tj): pkgs.append((group, slug, tj))

# Persian / mixed-script previews + safe area via the existing factory preview tool (one run per group)
prev = {}
for group in ("initial", "post_build"):
    po = os.path.join(out, "previews", group)
    subprocess.run([sys.executable, os.path.join(root, "templates", "render_previews.py"), bbsi, fonts, os.path.join(root, "templates", group),
                    docs["long"], docs["mixed"], po], capture_output=True, text=True)
    pj = os.path.join(po, "previews.json")
    for r in (json.load(open(pj, encoding="utf-8")) if os.path.exists(pj) else []): prev[(group, r["slug"])] = r

recs = []; T = mid(docs["long"], 9)
NW = len([x for x in json.load(open(docs["long"], encoding="utf-8"))["words"] if not x["deleted"]])
PT = sorted({mid(docs["long"], i) for i in range(0, NW, 2)} | {T})   # parameter check frames across the whole document
NC = len([x for x in json.load(open(docs["creator"], encoding="utf-8"))["words"] if not x["deleted"]])
PC = sorted({mid(docs["creator"], i) for i in range(NC)})            # creator doc: prices, a question, a CTA
def frames_sha(prefix): return [hashlib.sha256(open(f"{prefix}_{x:06d}.png", "rb").read()).hexdigest() if os.path.exists(f"{prefix}_{x:06d}.png") else None for x in PT] + \
    [hashlib.sha256(open(f"{prefix}c_{x:06d}.png", "rb").read()).hexdigest() if os.path.exists(f"{prefix}c_{x:06d}.png") else None for x in PC]
def render_set(tj, prefix, *extra):
    a = run("render", docs["long"], tj, prefix, "--size", "360x640", "--times", ",".join(map(str, PT)), "--fonts", fonts, *extra)
    b = run("render", docs["creator"], tj, prefix + "c", "--size", "360x640", "--times", ",".join(map(str, PC)), "--fonts", fonts, *extra)
    return a[0] or b[0]
for group, slug, tj in pkgs:
    t = json.load(open(tj, encoding="utf-8")); r = {"group": group, "slug": slug, "id": t["id"], "version": t["version"], "category": t.get("category"),
        "name_fa": t["name"]["fa"], "name_en": t["name"]["en"], "experimental": "effect.behind_subject" in t.get("requires", []) or t.get("experimental", False),
        "provenance": t.get("provenance", {}).get("method"), "issues": []}
    rc, so, se = run("validate", tj, "--fonts", fonts); r["valid"] = rc == 0
    if rc: r["issues"].append("validate: " + (so + se).strip()[:200])
    # save/load + version pinning
    pd = os.path.join(out, "pin", slug + ".json"); os.makedirs(os.path.dirname(pd), exist_ok=True)
    rc, so, se = run("analyze", docs["long"], pd, "--template", tj)
    try: d2 = json.load(open(pd, encoding="utf-8")); s2 = json.dumps(d2)
    except Exception: s2 = ""
    r["pinned"] = rc == 0 and t["id"] in s2 and f'"{t["version"]}"' in s2
    rc2, so2, se2 = run("analyze", pd, pd + ".rt.json"); r["save_load"] = rc2 == 0 and os.path.exists(pd + ".rt.json")
    # parameters: each one changed -> rendered frame differs
    base = os.path.join(out, "param", slug); os.makedirs(base, exist_ok=True)
    render_set(tj, os.path.join(base, "def")); dsha = frames_sha(os.path.join(base, "def"))
    r["params"] = []
    for p in t.get("params", []):
        if p["type"] == "color": v = "#FF00FF" if p["default"].upper() != "#FF00FF" else "#00FF00"
        elif p["type"] == "number": v = str(p["max"] if abs(p["max"] - p["default"]) > abs(p["min"] - p["default"]) else p["min"])
        elif p["type"] == "bool": v = "false" if str(p["default"]).lower() == "true" else "true"
        else: v = (p.get("choices") or [p["default"]])[-1]
        pfx = os.path.join(base, "p_" + p["id"])
        rc = render_set(tj, pfx, "--set", f"{p['id']}={v}")
        changed = rc == 0 and frames_sha(pfx) != dsha
        r["params"].append({"id": p["id"], "value": v, "changes_frame": changed})
        if not changed: r["issues"].append(f"param {p['id']}={v} did not change any of {len(PT) + len(PC)} frames across two documents")
    pv = prev.get((group, slug)); r["preview_ok"] = bool(pv and pv.get("ok")); r["preview_sheet"] = pv.get("sheet") if pv else None
    if pv and pv.get("issues"): r["issues"] += pv["issues"]
    # functional signature
    req = t.get("requires", []); anim = sorted({(a.get("target"), a.get("primitive")) for a in t.get("animation", [])})
    r["signature"] = {"layout": t.get("layout", {}).get("mode"), "anim": anim, "caps": sorted(x for x in req if x.split(".")[0] in ("bg", "effect", "layout", "style"))}
    # animated preview clip (4 s)
    clip = os.path.join(out, "clips", f"{slug}.mp4")
    if not quick:
        rc, so, se = run("export-mp4", media, docs["main"], tj, clip, "--size", "360x640", "--fonts", fonts, *encargs)
        r["clip"] = os.path.basename(clip) if rc == 0 else None
        if rc: r["issues"].append("clip export failed: " + (so + se).strip()[:160])
    recs.append(r); print(("OK  " if not r["issues"] and r["valid"] else "FAIL"), group, slug, r["issues"][:2], flush=True)

# pixel distinctness (default frame, same time) + signature uniqueness
frames = {r["slug"]: img(os.path.join(out, "param", r["slug"], f"def_{T:06d}.png")) for r in recs if os.path.exists(os.path.join(out, "param", r["slug"], f"def_{T:06d}.png"))}
for r in recs:
    others = [(o["slug"], float(np.abs(frames[r["slug"]] - frames[o["slug"]]).mean())) for o in recs if o is not r and o["slug"] in frames and r["slug"] in frames]
    r["nearest"] = min(others, key=lambda x: x[1]) if others else None
sig = {}
for r in recs: sig.setdefault(json.dumps(r["signature"], sort_keys=True), []).append(r["slug"])
for r in recs:
    same = [s for s in sig[json.dumps(r["signature"], sort_keys=True)] if s != r["slug"]]
    r["same_signature_as"] = same
    r["functional"] = r["valid"] and r["preview_ok"] and r["pinned"] and r["save_load"] and not [i for i in r["issues"] if not i.startswith("param")]
families = {}
for r in recs:
    if r["functional"] and not r["experimental"]: families.setdefault(json.dumps(r["signature"], sort_keys=True), []).append(r["slug"])

# preview/export consistency on 3 representative templates
pe = []
for slug in ("karaoke", "mixed-size-editorial", "gradient-rise"):
    tj = next(x[2] for x in pkgs if x[1] == slug)
    a = json.loads(run("layout", docs["long"], tj, "--size", "360x640", "--fonts", fonts)[1]); b = json.loads(run("layout", docs["long"], tj, "--size", "1080x1920", "--fonts", fonts)[1])
    bw = {w["id"]: w for w in b["words"]}
    dx = [max(abs(w["x"] - bw[w["id"]]["x"]), abs(w["y"] - bw[w["id"]]["y"]), abs(w["w"] - bw[w["id"]]["w"])) for w in a["words"] if w["id"] in bw]
    lines_same = all(w["line"] == bw[w["id"]]["line"] and w["phrase"] == bw[w["id"]]["phrase"] for w in a["words"] if w["id"] in bw)
    times = [mid(docs["long"], i) for i in (2, 9, 15)]
    o = os.path.join(out, "pe", slug); os.makedirs(o, exist_ok=True)
    run("render", docs["long"], tj, os.path.join(o, "p"), "--size", "360x640", "--times", ",".join(map(str, times)), "--bg", "gradient", "--fonts", fonts)
    run("render", docs["long"], tj, os.path.join(o, "e"), "--size", "1080x1920", "--times", ",".join(map(str, times)), "--bg", "gradient", "--fonts", fonts)
    ps = []
    for t_ in times:
        A = img(os.path.join(o, f"p_{t_:06d}.png")); B = np.asarray(Image.open(os.path.join(o, f"e_{t_:06d}.png")).convert("RGB").resize((360, 640), Image.LANCZOS), dtype=np.float32)
        ps.append(round(psnr(A, B), 2))
    # preview path (decode+composite) vs decoded export, matched timestamps, same resolution
    ex = os.path.join(o, "export.mp4"); run("export-mp4", media, docs["main"], tj, ex, "--size", "540x960", "--fonts", fonts, *encargs)
    tl = [mid(docs["main"], i) for i in (1, 4, 7)]; tlx = [(k * 1000 // 30) for k in (int(x * 30 / 1000) for x in tl)]
    run("frame", media, os.path.join(o, "pv"), "--t", ",".join(map(str, tlx)), "--size", "540x960", "--doc", docs["main"], "--template", tj, "--fonts", fonts)
    run("frame", ex, os.path.join(o, "ev"), "--t", ",".join(map(str, tlx)), "--size", "540x960")
    cod = [round(psnr(img(os.path.join(o, f"pv_{x:06d}.png")), img(os.path.join(o, f"ev_{x:06d}.png"))), 2) for x in tlx if os.path.exists(os.path.join(o, f"ev_{x:06d}.png"))]
    pe.append({"template": slug, "max_norm_geom_diff": round(max(dx), 5) if dx else None, "lines_and_phrases_identical": lines_same,
               "precode_psnr_db_360_vs_1080_downscaled": ps, "preview_vs_decoded_export_psnr_db": cod, "times_ms": tlx})
    print("PE", pe[-1], flush=True)

# contact sheet: one tile per package (frame at T)
tiles = [r for r in recs if r["slug"] in frames]; cols = 6; tw, th = 180, 320
sheet = Image.new("RGB", (cols * tw, ((len(tiles) + cols - 1) // cols) * (th + 30)), (16, 16, 22)); dr = ImageDraw.Draw(sheet); f = ImageFont.load_default()
for i, r in enumerate(tiles):
    x, y = (i % cols) * tw, (i // cols) * (th + 30)
    im = Image.open(os.path.join(out, "previews", r["group"], "frames", r["slug"], f"default_{mid(docs['long'], 9):06d}.png")) if os.path.exists(os.path.join(out, "previews", r["group"], "frames", r["slug"], f"default_{mid(docs['long'], 9):06d}.png")) else Image.fromarray(frames[r["slug"]].astype(np.uint8))
    sheet.paste(im.convert("RGB").resize((tw, th)), (x, y + 30)); dr.text((x + 4, y + 4), f"{r['slug']}{' (exp)' if r['experimental'] else ''}", fill=(240, 220, 120), font=f)
    dr.text((x + 4, y + 16), f"{r['id']}@{r['version']}", fill=(200, 200, 200), font=f)
sheet.save(os.path.join(out, "contact_sheet.png"), optimize=True)

summary = {"packages": len(recs), "functional_non_experimental": sum(1 for r in recs if r["functional"] and not r["experimental"]),
           "distinct_functional_families": len(families), "experimental": [r["slug"] for r in recs if r["experimental"]],
           "families": list(families.values()), "preview_export": pe}
json.dump({"summary": summary, "templates": recs}, open(os.path.join(out, "collection.json"), "w", encoding="utf-8"), ensure_ascii=False, indent=1)
with open(os.path.join(out, "TEMPLATE_INVENTORY.generated.md"), "w", encoding="utf-8") as md:
    md.write("| # | Package | Version | Group | Category | Provenance | Functional | Experimental | Params (changes frame) | Nearest (mean abs px diff) | Preview | Clip |\n|---|---|---|---|---|---|---|---|---|---|---|---|\n")
    for i, r in enumerate(recs, 1):
        ps = ", ".join(f"{p['id']}{'' if p['changes_frame'] else ' (no change)'}" for p in r["params"])
        nr = f"{r['nearest'][0]} ({r['nearest'][1]:.1f})" if r.get("nearest") else ""
        md.write(f"| {i} | {r['id']} | {r['version']} | {r['group']} | {r['category']} | {r['provenance']} | {'yes' if r['functional'] else 'NO'} | {'yes' if r['experimental'] else ''} | {ps} | {nr} | previews/{r['group']}/{r['slug']}.png | clips/{r['slug']}.mp4 |\n")
print("SUMMARY", json.dumps({k: v for k, v in summary.items() if k != "preview_export"}))
sys.exit(0 if summary["distinct_functional_families"] >= 18 else 1)
