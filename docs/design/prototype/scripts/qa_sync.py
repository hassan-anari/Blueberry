#!/usr/bin/env python3
"""Source/render consistency: every canonical PNG in docs/design/layouts must equal a fresh render of the current source
(render.py --all --outroot DIR) within the documented rasterization threshold: per-channel difference > 24 counts as a
changed pixel; a page passes with <= 200 changed pixels (VISUAL_QA_REPORT convention). Requires Pillow.
usage: python3 scripts/qa_sync.py --render DIR [--out FILE]   exit 1 on failure"""
import json, sys, pathlib
from PIL import Image, ImageChops
ROOT = pathlib.Path(__file__).resolve().parents[1]; L = ROOT.parent / "layouts"
arg = lambda k: sys.argv[sys.argv.index(k) + 1] if k in sys.argv else None
R = pathlib.Path(arg("--render")); man = json.loads((ROOT / "out/manifest.json").read_text())
def name(m): return f'{m["id"]}-{m["slug"]}.png' if m["kind"] != "library" else f'{m["id"]}-{m["slug"]}-{m["variant"].split("-")[1].title()}.png'
def rel(m, canon):
    v, k = m["variant"], m["kind"]; n = name(m)
    if k == "library": return "components/" + n
    sub = {"shared_surface": "shared/", "external_surface": ("deferred/external/" if canon else "external/")}.get(k, "")
    if v == "en-dark": return sub + n
    if v.endswith("-min"): return f"min-size/{v[:-4]}/{sub}{n}"
    return f"variants/{v}/{sub}{n}"
res, bad = [], 0
for m in man:
    a, b = Image.open(L / rel(m, True)).convert("RGB"), Image.open(R / rel(m, False)).convert("RGB")
    if a.size != b.size: px = -1
    else: px = sum(ImageChops.difference(a, b).convert("L").point(lambda x: 255 if x > 24 else 0).histogram()[255:])
    ok = 0 <= px <= 200; bad += not ok; res.append({"path": rel(m, True), "changed_px": px, "pass": ok})
out = arg("--out") or str(ROOT / "out/sync.json"); pathlib.Path(out).write_text(json.dumps(res, indent=1))
for r in res:
    if not r["pass"]: print("FAIL", r)
print("canonical PNGs", len(res), "identical", sum(r["changed_px"] == 0 for r in res), "within threshold", sum(r["pass"] for r in res), "failures", bad); sys.exit(1 if bad else 0)
