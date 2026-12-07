#!/usr/bin/env python3
"""Render built HTML mockups to PNG with headless Chromium (Playwright).
usage: python3 scripts/render.py [--only ID,ID]   (run `node build.mjs` first)
en-dark -> docs/design/layouts/drafts/[shared|external/]<ID>-<Name>.png ; other variants -> drafts/variants/<variant>/[shared|external/]"""
import json, sys, pathlib
from playwright.sync_api import sync_playwright
ROOT = pathlib.Path(__file__).resolve().parents[1]
DRAFTS = ROOT.parent / "layouts" / "drafts"
only = set(sys.argv[sys.argv.index("--only") + 1].split(",")) if "--only" in sys.argv else None
man = json.loads((ROOT / "out" / "manifest.json").read_text())
with sync_playwright() as p:
    b = p.chromium.launch()
    pg = b.new_page(viewport={"width": 1600, "height": 1000}, device_scale_factor=1)
    for m in man:
        if only and m["id"] not in only: continue
        sub = {"shared_surface": "shared", "external_surface": "external", "library": "components"}.get(m["kind"], "")
        base = DRAFTS / sub if m["variant"] == "en-dark" or m["kind"] == "library" else DRAFTS / "variants" / m["variant"] / sub
        out = base / (f'{m["id"]}-{m["slug"]}.png' if m["kind"] != "library" else f'{m["id"]}-{m["slug"]}-{m["variant"].split("-")[1].title()}.png')
        out.parent.mkdir(parents=True, exist_ok=True)
        pg.goto((ROOT / m["html"]).as_uri()); pg.evaluate("document.fonts.ready"); pg.wait_for_timeout(150)
        pg.screenshot(path=str(out), full_page=(m["kind"] == "library"))
        print("rendered", out.relative_to(ROOT.parent.parent.parent))
    b.close()
