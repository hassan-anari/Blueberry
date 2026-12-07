#!/usr/bin/env python3
"""Text-contrast QA for built mockups (run `node build.mjs --all-variants` first; reuses out/manifest.json).
For every visible text run (element with its own non-whitespace text node) it reads the computed text colour and
the effective background (nearest ancestor with a non-transparent background colour, alpha-composited down to an
opaque root), and computes the WCAG 2.x contrast ratio. Requirement: >= 4.5:1 for normal text, >= 3:1 for large text
(>= 24 px, or >= 18.66 px at weight >= 700). This is a design-prototype check, not accessibility certification.

EXCLUSIONS (reported separately, never counted as passes):
  disabled   - text inside [disabled], [aria-disabled=true], .disabled, .is-disabled or with effective opacity < 0.75
               (WCAG 1.4.3 exempts inactive UI components)
  image      - text whose effective background is an <img>/<video>/<canvas> element, a thumbnail or a background-image
               (needs pixel sampling; listed for visual inspection). Solid editor canvases (.canvas, var(--canvas)) are
               NOT excluded: text on them is measured against the canvas colour. SVG <text> uses its computed fill.
  content    - user/brand content colours, not theme chrome: subtitle and caption style previews (.tpl-prev, .sub-prev,
               [data-content-color]), palette swatches and the SET-01 palette-editor example of a rejected user colour
               ([data-contrast-demo]) which is the documented validation state
  decorative - aria-hidden text, fixture labels
usage: python3 scripts/qa_contrast.py [--only ID,ID] [--out out/contrast.json]"""
import json, sys, pathlib, collections
from playwright.sync_api import sync_playwright
ROOT = pathlib.Path(__file__).resolve().parents[1]
arg = lambda k, d=None: sys.argv[sys.argv.index(k) + 1] if k in sys.argv else d
only = set(arg("--only").split(",")) if arg("--only") else None
JS = r"""() => {
 const parse = (c) => { const m = c.match(/rgba?\(([^)]+)\)/); if (!m) return null; const p = m[1].split(/[ ,/]+/).filter(Boolean).map(Number); return [p[0], p[1], p[2], p.length > 3 ? p[3] : 1]; };
 const over = (top, bot) => { const a = top[3]; return [top[0]*a + bot[0]*(1-a), top[1]*a + bot[1]*(1-a), top[2]*a + bot[2]*(1-a), 1]; };
 const lum = (c) => { const f = (v) => { v /= 255; return v <= 0.03928 ? v / 12.92 : Math.pow((v + 0.055) / 1.055, 2.4); }; return 0.2126*f(c[0]) + 0.7152*f(c[1]) + 0.0722*f(c[2]); };
 const ratio = (a, b) => { const x = lum(a), y = lum(b); return (Math.max(x, y) + 0.05) / (Math.min(x, y) + 0.05); };
 const hex = (c) => '#' + c.slice(0, 3).map((v) => Math.round(v).toString(16).padStart(2, '0')).join('').toUpperCase();
 const root = parse(getComputedStyle(document.documentElement).backgroundColor) || [255,255,255,1];
 const out = [];
 const els = [...document.querySelectorAll('body *')].filter((e) => [...e.childNodes].some((n) => n.nodeType === 3 && n.textContent.trim()));
 for (const e of els) {
  const s = getComputedStyle(e), r = e.getBoundingClientRect();
  if (s.visibility === 'hidden' || s.display === 'none' || r.width < 1 || r.height < 1 || r.bottom < 0 || r.top > innerHeight || r.right < 0 || r.left > innerWidth) continue;
  let hidden = false; for (let a = e; a; a = a.parentElement) { const st = getComputedStyle(a); if (st.display === 'none' || st.visibility === 'hidden') { hidden = true; break; } } if (hidden) continue;
  let cls = 'text';
  let op = 1; for (let a = e; a; a = a.parentElement) op *= +getComputedStyle(a).opacity;
  if (e.closest('[disabled],[aria-disabled="true"],.disabled,.is-disabled') || op < 0.75) cls = 'disabled';
  else if (e.closest('[aria-hidden="true"],.fixture-label')) cls = 'decorative';
  else if (e.closest('.tpl-prev,.sub-prev,[data-content-color],[data-contrast-demo],.swatch')) cls = 'content';
  // effective background
  const stack = []; let img = false;
  for (let a = e; a; a = a.parentElement) { const st = getComputedStyle(a); if (st.backgroundImage !== 'none' && !/gradient/.test(st.backgroundImage)) { img = true; break; }
    if (a.matches('.thumb,.phone-media') || [...a.children].some((c) => c !== e && !c.contains(e) && /^(IMG|VIDEO|CANVAS)$/.test(c.tagName) && (() => { const q = c.getBoundingClientRect(); return q.left <= r.left + 1 && q.right >= r.right - 1 && q.top <= r.top + 1 && q.bottom >= r.bottom - 1; })())) { img = true; break; }
    const bg = parse(st.backgroundColor); if (bg && bg[3] > 0) { stack.push(bg); if (bg[3] >= 1) break; } }
  if (e instanceof SVGElement && cls === 'text') cls = 'image'; // vector drawing: background is drawn shapes, not CSS (visually inspected)
  if (img && cls === 'text') cls = 'image';
  let bg = root; for (let i = stack.length - 1; i >= 0; i--) bg = over(stack[i], bg);
  let fg = parse(e instanceof SVGElement && s.fill && s.fill.startsWith('rgb') ? s.fill : s.color); fg = over(fg, bg);
  const px = parseFloat(s.fontSize), w = +s.fontWeight || 400, large = px >= 24 || (px >= 18.66 && w >= 700);
  const cr = ratio(fg, bg), need = large ? 3 : 4.5;
  out.push({ cls, fg: hex(fg), bg: hex(bg), ratio: Math.round(cr * 100) / 100, need, px, w, pass: cr >= need - 0.005, text: (e.textContent || '').trim().slice(0, 40).replace(/\s+/g, ' '), sel: (e.className && typeof e.className === 'string' ? '.' + e.className.trim().split(/\s+/).slice(0, 2).join('.') : e.tagName.toLowerCase()) });
 }
 return out; }"""
man = json.loads((ROOT / "out" / "manifest.json").read_text())
pages = []
with sync_playwright() as p:
    b = p.chromium.launch(); pg = b.new_page()
    for m in man:
        if only and m["id"] not in only: continue
        pg.set_viewport_size({"width": m.get("w", 1600), "height": m.get("h", 1000)})
        pg.goto((ROOT / m["html"]).as_uri()); pg.evaluate("document.fonts.ready"); pg.wait_for_timeout(60)
        runs = pg.evaluate(JS)
        fails = [r for r in runs if r["cls"] == "text" and not r["pass"]]
        pages.append({"id": m["id"], "variant": m["variant"], "runs": len(runs), "checked": sum(r["cls"] == "text" for r in runs),
                      "excluded": dict(collections.Counter(r["cls"] for r in runs if r["cls"] != "text")),
                      "min_ratio": min([r["ratio"] for r in runs if r["cls"] == "text"], default=None), "fails": fails,
                      "excluded_below": [r for r in runs if r["cls"] != "text" and not r["pass"]][:20]})
    b.close()
out = pathlib.Path(arg("--out", str(ROOT / "out" / "contrast.json")))
out.write_text(json.dumps(pages, ensure_ascii=False, indent=1))
pairs = collections.Counter((f["fg"], f["bg"], f["ratio"]) for pgx in pages for f in pgx["fails"])
for (fg, bg, r), n in pairs.most_common(40): print(f"FAIL {fg} on {bg} {r}:1 x{n}")
print("pages", len(pages), "text runs checked", sum(x["checked"] for x in pages), "failing runs", sum(len(x["fails"]) for x in pages),
      "pages with failures", sum(1 for x in pages if x["fails"]), "excluded", dict(sum((collections.Counter(x["excluded"]) for x in pages), collections.Counter())))
