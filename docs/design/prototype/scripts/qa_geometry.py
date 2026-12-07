#!/usr/bin/env python3
"""Browser-level layout QA for built mockups (run `node build.mjs --all-variants` first).
Checks per page: document overflow, toast placement (inside viewport/workspace, clear of sidebar and open Agent Dock), images larger than their box, broken images, content clipped by
overflow:hidden containers, text spilling out of controls, overlapping sibling panels, controls outside
the viewport, font availability. Intentional cases are excluded explicitly (see EXCLUDE notes in JS).
usage: python3 scripts/qa_geometry.py [--only ID,ID] [--viewport 1600x1000] [--out qa.json]"""
import json, sys, pathlib
from playwright.sync_api import sync_playwright
ROOT = pathlib.Path(__file__).resolve().parents[1]
arg = lambda k, d=None: sys.argv[sys.argv.index(k) + 1] if k in sys.argv else d
only = set(arg("--only").split(",")) if arg("--only") else None
vw, vh = map(int, arg("--viewport", "1600x1000").split("x"))
JS = r"""() => {
 const R = (e) => e.getBoundingClientRect();
 const vis = (e) => { const s = getComputedStyle(e); return s.display !== 'none' && s.visibility !== 'hidden' && R(e).width > 0 && R(e).height > 0; };
 const desc = (e) => (e.className && typeof e.className === 'string' ? '.' + e.className.trim().split(/\s+/).slice(0, 2).join('.') : e.tagName.toLowerCase()) + ' "' + (e.innerText || e.getAttribute('src') || '').trim().slice(0, 40).replace(/\s+/g, ' ') + '"';
 const res = { docOverflow: null, imgOversize: [], imgBroken: [], clipped: [], textSpill: [], overlap: [], offscreen: [], fonts: {} };
 const de = document.documentElement; if (de.scrollWidth > innerWidth + 1 || document.body.scrollHeight > innerHeight + 1) res.docOverflow = [de.scrollWidth, document.body.scrollHeight];
 // EXCLUDE: fixed overlays, scrims, fixture label are intentional layers
 const inFixed = (e) => { for (let a = e; a && a !== document.body; a = a.parentElement) { const p = getComputedStyle(a).position; if (p === 'fixed') return true; } return false; };
 document.querySelectorAll('img').forEach((i) => { if (!i.complete || i.naturalWidth === 0) res.imgBroken.push(desc(i));
   const p = i.parentElement, r = R(i), pr = R(p); if (vis(p) && (r.width > pr.width + 2 || r.height > pr.height + 2)) res.imgOversize.push(`${desc(i)} ${Math.round(r.width)}x${Math.round(r.height)} in ${desc(p)} ${Math.round(pr.width)}x${Math.round(pr.height)}`); });
 const clipAnc = (e) => { for (let a = e.parentElement; a && a !== document.body; a = a.parentElement) { const s = getComputedStyle(a); if (s.overflowX !== 'visible' || s.overflowY !== 'visible') return a; } return null; };
 // EXCLUDE: deliberate scroll regions (overflow auto/scroll) — content reachable by scrolling; counted separately.
 const isScroll = (a) => { const s = getComputedStyle(a); return /auto|scroll/.test(s.overflowY + s.overflowX); };
 res.scrollRegions = [...document.querySelectorAll('*')].filter((a) => isScroll(a) && vis(a) && (a.scrollHeight > a.clientHeight + 2 || a.scrollWidth > a.clientWidth + 2)).map((a) => desc(a).slice(0, 50));
 // EXCLUDE: media boxes (.thumb/.tpl-prev/.canvas/.wave/svg) crop by design; .ellipsis/.clamp2 truncate by design (checked separately as "truncated").
 const media = (a) => a.closest('.thumb,.tpl-prev,.canvas,.track,svg,.wave');
 const leaves = [...document.querySelectorAll('.btn,.input,.select,.chip,.badge,.tab,.utab,.li,.kcard,.node,.toggle,.check,.radio,.iconbtn,.ev,h3,.w6,.fs13,.fs12')].filter(vis);
 leaves.forEach((e) => { if (inFixed(e) && !e.closest('.dialog,.drawer')) return; const a = clipAnc(e); if (!a || media(e) || isScroll(a)) return; const r = R(e), ar = R(a);
   if (r.bottom > ar.bottom + 3 || r.right > ar.right + 3 || r.left < ar.left - 3 || r.top < ar.top - 3) { if (!e.closest('.ellipsis,.clamp2')) res.clipped.push(`${desc(e)} clipped by ${desc(a).slice(0, 40)}`); } });
 [...document.querySelectorAll('.btn,.badge,.chip,.tab,.utab,.sb-item,.input,.select,.kbd,.dur,.ov')].filter(vis).forEach((e) => { const s = getComputedStyle(e); if (s.overflow === 'visible' && e.scrollWidth > e.clientWidth + 2 && !e.classList.contains('ellipsis')) res.textSpill.push(`${desc(e)} ${e.scrollWidth}>${e.clientWidth}`); });
 // overlap between sibling layout blocks (not fixed overlays)
 document.querySelectorAll('.panel,.insp,.kcol,.tpl,.node').forEach((p) => { if (!vis(p) || inFixed(p) && !p.closest('.dialog,.drawer')) return; const sib = [...p.parentElement.children].filter((c) => c !== p && c.matches('.panel,.insp,.kcol,.tpl,.node,section,aside') && vis(c));
   sib.forEach((c) => { const a = R(p), b = R(c); const ix = Math.min(a.right, b.right) - Math.max(a.left, b.left), iy = Math.min(a.bottom, b.bottom) - Math.max(a.top, b.top); if (ix > 4 && iy > 4 && p.compareDocumentPosition(c) & 4) res.overlap.push(`${desc(p).slice(0, 40)} ∩ ${desc(c).slice(0, 40)} ${Math.round(ix)}x${Math.round(iy)}`); }); });
 [...document.querySelectorAll('.btn,.input,.select,.chip,.iconbtn')].filter(vis).forEach((e) => { for (let a = e.parentElement; a && a !== document.body; a = a.parentElement) if (isScroll(a)) return; const r = R(e); if (r.right > innerWidth + 1 || r.bottom > innerHeight + 1 || r.left < -1) res.offscreen.push(desc(e)); });
 res.truncated = [...document.querySelectorAll('.ellipsis,.clamp2')].filter((e) => vis(e) && (e.scrollWidth > e.clientWidth + 1 || e.scrollHeight > e.clientHeight + 2)).length;
 // spill: descendants escaping their panel/inspector/dialog without any clipping ancestor in between (layout overflow)
 res.spill = [];
 document.querySelectorAll('.panel,.insp,.dialog,.drawer,.kcol,.tpl').forEach((pn) => { if (!vis(pn)) return; const pr = R(pn);
   pn.querySelectorAll('img,.btn,.input,.select,.textarea,.chip,.badge,.thumb,.li,.panel,.composer').forEach((e) => { if (!vis(e) || e.closest('.thumb,.tpl-prev,.canvas') && e.tagName === 'IMG' && e.closest('.thumb,.tpl-prev,.canvas') !== null && pn.contains(e.closest('.thumb,.tpl-prev,.canvas')) && clipAnc(e) && pn.contains(clipAnc(e))) return;
     const a = clipAnc(e); if (a && pn.contains(a) && a !== pn) return; if (getComputedStyle(pn).overflow !== 'visible') return; const r = R(e);
     if (r.right > pr.right + 3 || r.bottom > pr.bottom + 3 || r.left < pr.left - 3) res.spill.push(`${desc(e).slice(0, 50)} escapes ${desc(pn).slice(0, 30)}`); }); });
 // inline width/height declared but not honoured (e.g. inline element ignoring width)
 res.sizeMismatch = [...document.querySelectorAll('[style*="width:"]')].filter((e) => { const m = /(?:^|;)\s*width:\s*(\d+)px/.exec(e.getAttribute('style')); if (!m || !vis(e)) return false; const w = R(e).width; return Math.abs(w - +m[1]) > 2 && w > +m[1] * 1.5; }).map((e) => `${desc(e).slice(0, 50)} declared ${/width:\s*(\d+)px/.exec(e.getAttribute('style'))[1]} got ${Math.round(R(e).width)}`);
 // notifications: an actionable toast must be fully inside the viewport and the workspace, and never under an open overlay dock
 res.toast = [];
 document.querySelectorAll('.toast').forEach((t) => { if (!vis(t)) return; const r = R(t);
   if (r.left < 0 || r.top < 0 || r.right > innerWidth || r.bottom > innerHeight) res.toast.push(`${desc(t).slice(0, 40)} off-screen`);
   const sb = document.querySelector('.sb'); if (sb) { const q = R(sb); if (Math.min(r.right, q.right) - Math.max(r.left, q.left) > 0 && Math.min(r.bottom, q.bottom) - Math.max(r.top, q.top) > 0) res.toast.push(`${desc(t).slice(0, 40)} under sidebar`); }
   [...document.querySelectorAll('aside.panel')].filter((d) => d.querySelector('.agent-ic') && inFixed(d)).forEach((d) => { const q = R(d); if (Math.min(r.right, q.right) - Math.max(r.left, q.left) > 0 && Math.min(r.bottom, q.bottom) - Math.max(r.top, q.top) > 0) res.toast.push(`${desc(t).slice(0, 40)} obscured by Agent Dock`); });
   t.querySelectorAll('.btn').forEach((b) => { const q = R(b); if (q.right > r.right + 1 || q.left < r.left - 1) res.toast.push('toast action clipped'); }); });
 res.fonts = { loaded: [...document.fonts].filter((f) => f.status === 'loaded').map((f) => f.family + ' ' + f.weight), failed: [...document.fonts].filter((f) => f.status === 'error').map((f) => f.family + ' ' + f.weight) };
 return res; }"""
man = json.loads((ROOT / "out" / "manifest.json").read_text())
report = []
with sync_playwright() as p:
    b = p.chromium.launch(); pg = b.new_page(viewport={"width": vw, "height": vh})
    for m in man:
        if only and m["id"] not in only: continue
        if m["kind"] == "library": continue
        pg.set_viewport_size({"width": m.get("w", vw), "height": m.get("h", vh)})
        pg.goto((ROOT / m["html"]).as_uri()); pg.evaluate("document.fonts.ready"); pg.wait_for_timeout(80)
        r = pg.evaluate(JS); r.update(id=m["id"], variant=m["variant"], viewport=f'{m.get("w", vw)}x{m.get("h", vh)}')
        r["issues"] = sum(len(r[k]) for k in ("imgOversize", "imgBroken", "clipped", "textSpill", "overlap", "offscreen", "spill", "sizeMismatch", "toast")) + len(r["fonts"]["failed"]) + (1 if r["docOverflow"] else 0)
        report.append(r)
    b.close()
out = pathlib.Path(arg("--out", str(ROOT / "out" / "qa.json")))
out.write_text(json.dumps(report, ensure_ascii=False, indent=1))
for r in report:
    if r["issues"]: print(f'{r["id"]:9} {r["variant"]:8} issues={r["issues"]} img={len(r["imgOversize"])} clip={len(r["clipped"])} spill={len(r["textSpill"])} ovl={len(r["overlap"])} off={len(r["offscreen"])} spillp={len(r["spill"])} size={len(r["sizeMismatch"])} toast={r["toast"]} doc={r["docOverflow"]}')
print("pages", len(report), "with issues", sum(1 for r in report if r["issues"]))
