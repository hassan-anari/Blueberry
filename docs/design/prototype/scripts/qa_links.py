#!/usr/bin/env python3
"""Asset and internal-link integrity for the design documentation (run `node build.mjs` first for the manifest).
Checks:
  1. every relative Markdown link/image in docs/design/**/*.md, docs/freeze/README.md and AGENTS.md resolves to an
     existing file (and, for #anchors into Markdown files, to an existing heading anchor); external http(s) and
     mailto links are not fetched; links inside fenced code blocks are ignored
  2. every path in SCREEN_INVENTORY.json (layout, layout_variants, historical_reference.path),
     APPROVAL_REGISTER.json (history) and specifications/TRACEABILITY.json (image) exists
  3. every manifest page (default build) has its canonical PNG, and its register status is approved/deferred
  4. inventory layout path == canonical path; every canonical PNG is referenced by the manifest (no stale canonical file)
  5. fonts referenced by src/base.css and every vendored icon in scripts/icons.txt exist
usage: python3 scripts/qa_links.py [--out out/links.json]   exit code 1 on any failure"""
import json, re, sys, pathlib
ROOT = pathlib.Path(__file__).resolve().parents[1]; DESIGN = ROOT.parent; REPO = DESIGN.parents[1]; L = DESIGN / "layouts"
fails, stats = [], {"md_files": 0, "links": 0, "anchors": 0, "json_paths": 0, "canonical_pngs": 0}
def slug(h):  # GitHub heading anchor
    h = re.sub(r"[`*_~]|<[^>]+>", "", h.strip().lower()); h = re.sub(r"\[([^\]]*)\]\([^)]*\)", r"\1", h)
    return re.sub(r"[^\w\- ]", "", h, flags=re.U).replace(" ", "-")
anchors = {}
def anchor_set(p):
    if p not in anchors:
        txt = re.sub(r"```.*?```", "", p.read_text(encoding="utf-8"), flags=re.S); seen = {}; out = set()
        for h in re.findall(r"^#{1,6}\s+(.+?)\s*#*$", txt, flags=re.M):
            s = slug(h); n = seen.get(s, 0); seen[s] = n + 1; out.add(s if n == 0 else f"{s}-{n}")
        out |= set(re.findall(r'<a\s+(?:name|id)="([^"]+)"', txt)); anchors[p] = out
    return anchors[p]
mds = sorted(DESIGN.rglob("*.md")) + [REPO / "AGENTS.md", REPO / "docs/freeze/README.md"]
mds = [m for m in mds if "prototype/out" not in str(m) and m.exists()]
for md in mds:
    stats["md_files"] += 1
    txt = re.sub(r"```.*?```", "", md.read_text(encoding="utf-8"), flags=re.S)
    for m in re.finditer(r"!?\[[^\]]*\]\(([^)\s]+)(?:\s+\"[^\"]*\")?\)", txt):
        t = m.group(1)
        if re.match(r"^[a-z]+:", t): continue
        stats["links"] += 1
        path, _, frag = t.partition("#")
        target = (md.parent / path).resolve() if path else md
        if not target.exists(): fails.append(f"{md.relative_to(REPO)}: missing {t}"); continue
        if frag and target.suffix == ".md":
            stats["anchors"] += 1
            if frag.lower() not in anchor_set(target): fails.append(f"{md.relative_to(REPO)}: missing anchor {t}")
def jpath(p, base, src):
    stats["json_paths"] += 1
    if not (base / p).exists(): fails.append(f"{src}: missing {p}")
inv = json.loads((DESIGN / "SCREEN_INVENTORY.json").read_text()); reg = json.loads((DESIGN / "APPROVAL_REGISTER.json").read_text())
for s in inv["surfaces"]:
    for p in [s.get("layout")] + s.get("layout_variants", []) + [s.get("historical_reference", {}).get("path")]:
        if p: jpath(p, DESIGN, "SCREEN_INVENTORY.json")
for grp in reg.get("history", {}).values():
    for p in grp.values(): jpath(p, DESIGN, "APPROVAL_REGISTER.json")
for r in json.loads((DESIGN / "specifications/TRACEABILITY.json").read_text())["rows"]:
    for x in r["surfaces"]:
        if x.get("image"): jpath(x["image"], REPO, "TRACEABILITY.json")
sys.path.insert(0, str(ROOT / "scripts"))
man = json.loads((ROOT / "out/manifest.json").read_text())
def canon(m):
    n = f'{m["id"]}-{m["slug"]}.png' if m["kind"] != "library" else f'{m["id"]}-{m["slug"]}-{m["variant"].split("-")[1].title()}.png'
    v, k = m["variant"], m["kind"]
    if k == "library": return "components/" + n
    if k == "external_surface": return "deferred/external/" + n
    sub = "shared/" if k == "shared_surface" else ""
    if v == "en-dark": return sub + n
    if v.endswith("-min"): return f"min-size/{v[:-4]}/{sub}{n}"
    return f"variants/{v}/{sub}{n}"
canon_set = set()
for m in man:
    c = canon(m); canon_set.add(c); stats["canonical_pngs"] += 1
    if not (L / c).exists(): fails.append(f"canonical PNG missing: layouts/{c}")
    key = m["id"] if m["kind"] != "library" else f'{m["id"]}-{m["variant"].split("-")[1].title()}'
    if reg["surfaces"].get(key, {}).get("status") not in ("owner_approved", "visually_acceptable_deferred"): fails.append(f"{key}: register status not approved/deferred")
    if m["variant"] == "en-dark" and m["kind"] != "library":
        s = next((x for x in inv["surfaces"] if x["id"] == m["id"]), {})
        if s.get("layout") != "layouts/" + c: fails.append(f"{m['id']}: inventory layout {s.get('layout')} != layouts/{c}")
for p in L.rglob("*.png"):
    r = p.relative_to(L).as_posix()
    if not r.startswith("history/") and r not in canon_set: fails.append(f"stale canonical PNG not produced by the source: layouts/{r}")
stats["history_pngs"] = sum(1 for _ in (L / "history").rglob("*.png"))
css = (ROOT / "src/base.css").read_text()
for f in re.findall(r"url\(['\"]?([^)'\"]+)['\"]?\)", css):
    if not f.startswith("data:") and not ((ROOT / "src" / f).exists() or (ROOT / f.lstrip("./")).exists() or (ROOT / "out" / f).exists()): fails.append(f"base.css: missing {f}")
for n in (ROOT / "scripts/icons.txt").read_text().split():
    if not (ROOT / "assets/icons" / f"{n}.svg").exists(): fails.append(f"icon not vendored: {n}")
stats["fonts"] = sorted(p.name for p in (ROOT / "assets/fonts").glob("*")); stats["icons"] = len(list((ROOT / "assets/icons").glob("*.svg")))
out = pathlib.Path(sys.argv[sys.argv.index("--out") + 1]) if "--out" in sys.argv else ROOT / "out/links.json"
out.write_text(json.dumps({"stats": stats, "failures": fails}, indent=1, ensure_ascii=False))
for f in fails: print("FAIL", f)
print(json.dumps(stats)); print("failures", len(fails)); sys.exit(1 if fails else 0)
