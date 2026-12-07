#!/usr/bin/env python3
"""Render built HTML mockups to PNG with headless Chromium (Playwright). Run `node build.mjs` first.

Since the 2026-12-08 design closure every surface in docs/design/APPROVAL_REGISTER.json is owner-approved (or
visually-acceptable-deferred), and the canonical PNGs are synchronized renders of this source. Canonical layout:
  layouts/<ID>-<Name>.png, layouts/shared/..., layouts/components/<LIB>-<Theme>.png   (EN Dark, primary)
  layouts/variants/<en-light|fa-dark|fa-light>/[shared/]...                            (validation variants)
  layouts/min-size/<en-dark|fa-dark>/...                                               (1280 x 800, collapsed sidebar)
  layouts/deferred/external/<ID>-<Name>.png                                            (deferred WEB/OPS)
usage:
  python3 scripts/render.py --canonical [--only ID,ID]        # (re)write canonical PNGs in docs/design/layouts
  python3 scripts/render.py --all --outroot DIR [--only ...]  # every surface into DIR with the QA layout (regression diffs)
"""
import json, sys, pathlib
from playwright.sync_api import sync_playwright
ROOT = pathlib.Path(__file__).resolve().parents[1]
DESIGN = ROOT.parent
arg = lambda k: sys.argv[sys.argv.index(k) + 1] if k in sys.argv else None
CANON = "--canonical" in sys.argv
if not CANON and not arg("--outroot"): sys.exit("pass --canonical or --all --outroot DIR (see docstring)")
OUT = DESIGN / "layouts" if CANON else pathlib.Path(arg("--outroot"))
only = set(arg("--only").split(",")) if arg("--only") else None
ALL = "--all" in sys.argv
reg = json.loads((DESIGN / "APPROVAL_REGISTER.json").read_text())["surfaces"]
status = lambda m: reg.get(m["id"] if m["kind"] != "library" else f'{m["id"]}-{m["variant"].split("-")[1].title()}', {}).get("status")
man = json.loads((ROOT / "out" / "manifest.json").read_text())
n = 0
with sync_playwright() as p:
    b = p.chromium.launch()
    pg = b.new_page(viewport={"width": 1600, "height": 1000}, device_scale_factor=1)
    for m in man:
        if only and m["id"] not in only: continue
        if not (ALL or CANON): continue
        if status(m) not in ("owner_approved", "visually_acceptable_deferred"): sys.exit(f"{m['id']}: no approved status in register")
        sub = {"shared_surface": "shared", "external_surface": "deferred/external" if CANON else "external", "library": "components"}.get(m["kind"], "")
        v = m["variant"]
        if v == "en-dark" or m["kind"] == "library": base = OUT / sub
        elif v.endswith("-min"): base = OUT / "min-size" / v.replace("-min", "") / sub
        else: base = OUT / "variants" / v / sub
        out = base / (f'{m["id"]}-{m["slug"]}.png' if m["kind"] != "library" else f'{m["id"]}-{m["slug"]}-{v.split("-")[1].title()}.png')
        out.parent.mkdir(parents=True, exist_ok=True)
        pg.set_viewport_size({"width": m.get("w", 1600), "height": m.get("h", 1000)})
        pg.goto((ROOT / m["html"]).as_uri()); pg.evaluate("document.fonts.ready"); pg.wait_for_timeout(150)
        pg.screenshot(path=str(out), full_page=(m["kind"] == "library"))
        n += 1
    b.close()
print("rendered", n, "->", OUT)
