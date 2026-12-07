#!/usr/bin/env python3
"""Requirements and traceability validation against the frozen feature inventory (docs/freeze/FEATURE_INVENTORY.json).
Checks: 267 unique requirements (251 V1 / 9 V2 / 7 Future) unchanged; SCREEN_INVENTORY coverage == frozen ID set with the
same version per ID; no unknown or duplicate requirement IDs; no duplicate screen IDs or routes; every coverage surface
exists; every V1 requirement maps to >= 1 surface; cross-cutting/disabled/deferred surfaces still carry requirements;
deferred (V2/Future) requirements keep their frozen version; the frozen inventory incl. implementation statuses equals
the architecture freeze 349a0fd; TRACEABILITY.json in sync; APPROVAL_REGISTER covers exactly the
63 base design references (46 desktop + 11 shared + 2 libraries + 4 deferred) with consistent statuses in SCREEN_INVENTORY.
usage: python3 scripts/qa_requirements.py [--out out/requirements.json]   exit 1 on failure"""
import json, sys, pathlib, collections, subprocess
ROOT = pathlib.Path(__file__).resolve().parents[1]; DESIGN = ROOT.parent; REPO = DESIGN.parents[1]
F = json.loads((REPO / "docs/freeze/FEATURE_INVENTORY.json").read_text()); feats = {f["id"]: f for f in F["features"]}
inv = json.loads((DESIGN / "SCREEN_INVENTORY.json").read_text()); reg = json.loads((DESIGN / "APPROVAL_REGISTER.json").read_text())
tr = json.loads((DESIGN / "specifications/TRACEABILITY.json").read_text())
fails, checks = [], collections.Counter()
def ok(c, m, k):
    checks[k] += 1
    if not c: fails.append(f"[{k}] {m}")
ids = [f["id"] for f in F["features"]]; ver = collections.Counter(f["version"] for f in F["features"])
ok(len(ids) == 267 and len(set(ids)) == 267, f"frozen requirements {len(ids)} / unique {len(set(ids))}", "counts")
ok(ver == {"V1": 251, "V2": 9, "Future": 7}, f"versions {dict(ver)}", "counts")
cov = inv["coverage"]; cids = [c["feature_id"] for c in cov]
ok(len(cids) == len(set(cids)), "duplicate coverage rows", "unique-ids")
ok(set(cids) == set(ids), f"coverage vs frozen: missing {set(ids) - set(cids)} unknown {set(cids) - set(ids)}", "coverage")
surf = {}; dup = [s["id"] for s in inv["surfaces"] if s["id"] in surf or surf.setdefault(s["id"], s) is not s]
ok(not dup, f"duplicate screen ids {dup}", "unique-ids")
routes = [s["route"] for s in inv["surfaces"] if s.get("route")]
ok(len(routes) == len(set(routes)), "duplicate routes", "unique-ids")
kinds = collections.Counter(s["kind"] for s in inv["surfaces"])
ok(kinds["desktop"] == 46 and kinds["shared_surface"] == 11 and kinds["external_surface"] == 4, f"surface counts {dict(kinds)}", "scope")
for c in cov:
    ok(c["version"] == feats.get(c["feature_id"], {}).get("version"), f"{c['feature_id']}: version {c['version']} != frozen", "version")
    ok(bool(c["surface_ids"]), f"{c['feature_id']}: no surface", "mapping")
    for s in c["surface_ids"]: ok(s in surf, f"{c['feature_id']}: unknown surface {s}", "mapping")
for s in inv["surfaces"]:
    for f in s.get("features", []): ok(f in feats, f"{s['id']}: unknown requirement {f}", "unique-ids")
for k in ("cross_cutting", "disabled_placeholder", "deferred"):
    for s in [x for x in inv["surfaces"] if x["kind"] == k]: ok(any(s["id"] in c["surface_ids"] for c in cov), f"{s['id']} ({k}) lost its requirements", "cross-cutting")
# frozen inventory (IDs, versions, priorities, implementation statuses) byte-for-byte equal to the architecture freeze
base = subprocess.run(["git", "-C", str(REPO), "show", "349a0fdf213e6e9535d27131a058e67c04b7a68e:docs/freeze/FEATURE_INVENTORY.json"], capture_output=True, text=True)
ok(base.returncode == 0 and json.loads(base.stdout) == F, "docs/freeze/FEATURE_INVENTORY.json differs from the architecture freeze 349a0fd", "freeze-unchanged")
# traceability in sync with the inventory
rows = {r["feature_id"]: r for r in tr["rows"]}
ok(tr["total"] == 267 and set(rows) == set(ids), f"TRACEABILITY rows {tr['total']}", "traceability")
for c in cov: ok([x["id"] for x in rows[c["feature_id"]]["surfaces"]] == c["surface_ids"], f"{c['feature_id']}: traceability surfaces differ", "traceability")
for r in tr["rows"]:
    for x in r["surfaces"]:
        if x.get("image"): ok(x["status"] in ("approved", "deferred"), f"{r['feature_id']}/{x['id']}: status {x['status']}", "approval-consistency")
# approval register: exactly the 63 base references, statuses consistent with SCREEN_INVENTORY
s_reg = reg["surfaces"]; base_ids = {i for i, s in surf.items() if s["kind"] in ("desktop", "shared_surface", "external_surface")} | {"LIB-01-Dark", "LIB-01-Light"}
ok(set(s_reg) == base_ids and len(s_reg) == 63, f"register {len(s_reg)} vs base references: {set(s_reg) ^ base_ids}", "approval-consistency")
st = collections.Counter(v["status"] for v in s_reg.values())
ok(st == {"owner_approved": 59, "visually_acceptable_deferred": 4}, f"register statuses {dict(st)}", "approval-consistency")
MAP = {"owner_approved": "OWNER_APPROVED", "visually_acceptable_deferred": "VISUALLY_ACCEPTABLE_DEFERRED"}
for i, v in s_reg.items():
    if i in surf: ok(surf[i].get("design_status") == MAP[v["status"]], f"{i}: inventory {surf[i].get('design_status')} vs register {v['status']}", "approval-consistency")
ok(reg["counts"] == {"owner_approved_desktop": 46, "owner_approved_overlays": 11, "owner_approved_component_libraries": 2, "deferred_external": 4, "base_design_references": 63, "approved_regression_corrections": 8}, f"register counts {reg['counts']}", "approval-consistency")
ok(sum(1 for v in s_reg.values() if v.get("regression_correction")) == 8, "regression corrections != 8", "approval-consistency")
v1 = [r for r in tr["rows"] if r["version"] == "V1"]
summary = {"requirements": len(ids), "versions": dict(ver), "v1_with_visual": sum(r["visual"] for r in v1), "v1_cross_cutting_only": [r["feature_id"] for r in v1 if not r["visual"]], "with_visual": tr["with_visual"], "surfaces": dict(kinds)}
out = pathlib.Path(sys.argv[sys.argv.index("--out") + 1]) if "--out" in sys.argv else ROOT / "out/requirements.json"
out.write_text(json.dumps({"summary": summary, "checks": checks, "failures": fails}, indent=1))
for f in fails: print("FAIL", f)
print(json.dumps(summary)); print("checks", sum(checks.values()), dict(checks), "failures", len(fails)); sys.exit(1 if fails else 0)
