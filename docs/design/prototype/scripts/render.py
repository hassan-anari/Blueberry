#!/usr/bin/env python3
"""Render built HTML mockups to PNG with headless Chromium (Playwright). Run `node build.mjs` first.

Output routing follows docs/design/APPROVAL_REGISTER.json so approved images are never overwritten:
  corrected_pending_owner_rereview -> layouts/drafts/<ID>-<Name>.png, drafts/variants/<v>/..., drafts/min-size/<v>/...
  owner_approved / deferred        -> skipped by default (approved bytes stay as reviewed)
usage:
  python3 scripts/render.py [--only ID,ID]                       # pending corrections only
  python3 scripts/render.py --all --outroot DIR [--only ...]     # every surface into DIR (QA / regression diffs)
"""
import json, sys, pathlib
from playwright.sync_api import sync_playwright
ROOT = pathlib.Path(__file__).resolve().parents[1]
DESIGN = ROOT.parent
arg = lambda k: sys.argv[sys.argv.index(k) + 1] if k in sys.argv else None
OUT = pathlib.Path(arg("--outroot")) if arg("--outroot") else DESIGN / "layouts" / "drafts"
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
        if not ALL and status(m) != "corrected_pending_owner_rereview": continue
        sub = {"shared_surface": "shared", "external_surface": "external", "library": "components"}.get(m["kind"], "")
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
