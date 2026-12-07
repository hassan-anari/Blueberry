#!/usr/bin/env python3
"""Routing-contract validation (design contract — NOT runtime navigation testing). Run `node build.mjs` first.
Checks the matrix in ../navigation/routes.py against SCREEN_INVENTORY.json and the rendered EN Dark prototype:
  route uniqueness and 1:1 coverage of desktop screen routes; valid screen/overlay IDs in entry/outbound/overlay
  lists; active sidebar item; active module tab; Video Editor V2 disabled and never active; identity context for
  editor routes (content/scene/subtitle-project/post + revision); overlays and external surfaces defined.
usage: python3 scripts/qa_routes.py [--out out/routes.json]   exit 1 on failure"""
import json, re, sys, pathlib, importlib.util, collections
from playwright.sync_api import sync_playwright
ROOT = pathlib.Path(__file__).resolve().parents[1]; DESIGN = ROOT.parent
spec = importlib.util.spec_from_file_location("routes", DESIGN / "navigation/routes.py"); routes = importlib.util.module_from_spec(spec); spec.loader.exec_module(routes)
R, OV, EXT, DIS, SIDEBAR = routes.R, routes.OV, routes.EXT, routes.DIS, routes.SIDEBAR
inv = json.loads((DESIGN / "SCREEN_INVENTORY.json").read_text()); surf = {s["id"]: s for s in inv["surfaces"]}
ids = set(surf); desk = {i for i, s in surf.items() if s["kind"] == "desktop"}
fails, checks = [], collections.Counter()
def ok(cond, msg, cat):
    checks[cat] += 1
    if not cond: fails.append(f"[{cat}] {msg}")
rts = [v[0] for v in R.values()]
ok(len(rts) == len(set(rts)), f"duplicate routes {[r for r, n in collections.Counter(rts).items() if n > 1]}", "route-unique")
ok(set(R) == desk, f"matrix vs inventory desktop ids: missing {desk - set(R)} extra {set(R) - desk}", "coverage")
for sid, v in R.items():
    ok(v[0] == surf[sid].get("route"), f"{sid}: matrix route {v[0]} != inventory {surf[sid].get('route')}", "route-match")
    for txt in v[2] + v[3] + v[5]:
        for ref in re.findall(r"\b([A-Z]{2,6}-\d{2})\b", txt): ok(ref in ids, f"{sid}: unknown screen id {ref} in '{txt}'", "destination-ids")
    for o in v[5]: ok(o in OV, f"{sid}: overlay {o} not defined", "overlay-defined")
    ok(bool(v[1]) and v[1] != "—", f"{sid}: no parent module", "parent-module")
    side = v[6].split(" (")[0]; labels = [x.split("→")[0].strip() for x in SIDEBAR]
    ok(side == "—" or side in labels, f"{sid}: active sidebar '{side}' not a sidebar entry", "sidebar-entry")
for k in OV: ok(k in ids, f"overlay {k} not in inventory", "overlay-defined")
for k in EXT: ok(surf.get(k, {}).get("kind") == "external_surface", f"{k} not external", "external")
IDENT = {"HOME-01": ["ws"], "DIR-03": ["cnt", "scn", "scene rev", "script rev"], "SUB-02": ["sp", "transcript rev", "media rev"], "SOC-03": ["cnt", "post ID", "export rev", "caption rev"],
         "DIR-01": ["cnt", "script rev"], "SUB-04": ["sp", "transcript rev", "media rev"], "PLAN-04": ["cnt", "content revision"]}
for sid, keys in IDENT.items():
    for k in keys: ok(k in R[sid][4], f"{sid}: identity context lacks '{k}' ({R[sid][4]})", "identity-contract")
ok(R["HOME-01"][0] == "home" and R["DIR-03"][0] == "director/:id/scene/:scene" and R["SUB-02"][0] == "subtitles/:id" and R["SOC-03"][0] == "publish/:id", "key routes changed", "route-match")
JS = """() => ({ side: [...document.querySelectorAll('.sb .sb-item.active[title]')].map(e => e.getAttribute('title')),
  disabledActive: [...document.querySelectorAll('.sb .sb-item.disabled')].some(e => e.classList.contains('active')),
  disabled: [...document.querySelectorAll('.sb .sb-item.disabled')].map(e => e.getAttribute('title')),
  tabs: [...document.querySelectorAll('.tab.active,.utab.active,.subnav .active,.sb-item.active:not([title]),[aria-current]')].map(e => e.innerText.trim().split('\\n')[0]).filter(Boolean),
  hasSidebar: !!document.querySelector('.sb .sb-item[title]'), heading: [...document.querySelectorAll('.crumb,header .w6,h1,.topbar .title')].map(e => e.innerText.trim().replace(/\\s+/g, ' ')) })"""
rendered = {}
with sync_playwright() as p:
    b = p.chromium.launch(); pg = b.new_page(viewport={"width": 1600, "height": 1000})
    for sid in sorted(desk):
        f = next((ROOT / "out/en-dark").glob(f"{sid}-*.html"), None)
        ok(f is not None, f"{sid}: no rendered page", "rendered")
        if not f: continue
        pg.goto(f.as_uri()); r = pg.evaluate(JS); rendered[sid] = r
        exp = R[sid][6].split(" (")[0]
        ok((r["side"] == [] if exp == "—" else r["side"] == [exp]), f"{sid}: sidebar active {r['side']} expected {exp}", "sidebar-active")
        if r["hasSidebar"]:
            ok(not r["disabledActive"] and "Video Editor" in r["disabled"], f"{sid}: Video Editor V2 not disabled/inactive", "disabled-future")
        tab = R[sid][7].split(" (")[0]
        if "(detail" in R[sid][7]:  # detail screens show the module through the breadcrumb, not a tab strip
            ok(bool(r["heading"]) and "/" in r["heading"][0], f"{sid}: detail screen without breadcrumb ({r['heading'][:2]})", "module-tab")
        elif tab not in ("—", "Step rail"):
            # active tab, or — for detail/focus screens without a tab strip — the breadcrumb / page header names it
            hit = any(tab.lower() in t.lower() for t in r["tabs"]) or any(tab.lower() in h.lower() for h in r["heading"])
            ok(hit, f"{sid}: module tab '{tab}' not active (tabs {r['tabs'][:6]} heading {r['heading'][:3]})", "module-tab")
    b.close()
out = pathlib.Path(sys.argv[sys.argv.index("--out") + 1]) if "--out" in sys.argv else ROOT / "out/routes.json"
out.write_text(json.dumps({"checks": checks, "failures": fails, "rendered": rendered}, indent=1, ensure_ascii=False))
for f in fails: print("FAIL", f)
print("checks", dict(checks), "total", sum(checks.values()), "failures", len(fails)); sys.exit(1 if fails else 0)
