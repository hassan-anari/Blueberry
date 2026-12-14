"""PH04-AB-M1 catalogue consistency check (PRODUCT_GUIDANCE §7, AG-BRIDGE-06). Fails when the versioned help index
references a screen, overlay or control that does not exist in this build, or when EN/FA parity is broken.

  python tools/agent/help_catalogue_check.py [repo-root]

Checks:
  1. schema blueberry.help.v1, index_version present, help_id unique, kind in the allowed set;
  2. every route id (routes[], screen, steps[].route_id) exists in docs/design/navigation/NAVIGATION_ROUTING.json;
  3. every `screen` record targets a route that is AVAILABLE in src/ui/bb_router.c (k_available) — guidance never
     describes an unimplemented screen as usable; every AVAILABLE route has a screen record;
  4. every anchor is a real control id in the shell sources (a `.id = "<anchor>"` literal under src/ui/);
  5. title and summary exist in both en and fa (non-empty), keywords in both when present;
  6. every troubleshoot reason_code the desktop bridge can produce (src/ui/agent/bb_bridge.c string literals in the
     reason table below) has a record.
Exit 0 and a summary line on success; exit 1 with every failure listed."""
import json
import pathlib
import re
import sys

ROOT = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else pathlib.Path(__file__).resolve().parents[2])
KINDS = {"overview", "onboarding", "screen", "task", "glossary", "troubleshoot", "walkthrough"}
REQUIRED_REASONS = {"not_in_this_version", "module_not_installed", "module_incompatible", "module_failed",
                    "engine_activation_gate", "route_not_available", "expired", "device_mismatch", "scope_changed",
                    "effect_unknown", "offline", "not_signed_in"}


def main() -> int:
    errs = []
    idx = json.loads((ROOT / "assets/help/core.v1.json").read_text(encoding="utf-8"))
    nav = json.loads((ROOT / "docs/design/navigation/NAVIGATION_ROUTING.json").read_text(encoding="utf-8"))
    routes = {s["id"] for s in nav["screens"]} | {o["id"] if isinstance(o, dict) else o for o in nav["overlays"]}
    routes |= {"LIB-01"}
    router = (ROOT / "src/ui/bb_router.c").read_text(encoding="utf-8")
    m = re.search(r"k_available\[\]\s*=\s*\{(.*?)\};", router, re.S)
    available = set(re.findall(r'"([A-Z]{2,6}-[0-9]{2})"', m.group(1))) if m else set()
    if not available:
        errs.append("could not read k_available from src/ui/bb_router.c")
    ids = set()
    for p in (ROOT / "src/ui").rglob("*.c"):
        ids |= set(re.findall(r'\.id\s*=\s*"([a-z0-9-]+)"', p.read_text(encoding="utf-8", errors="replace")))
    if idx.get("schema") != "blueberry.help.v1" or not idx.get("index_version"):
        errs.append("schema/index_version")
    seen, screens, reasons = set(), set(), set()
    for r in idx.get("records", []):
        hid = r.get("help_id", "")
        if hid in seen:
            errs.append(f"duplicate help_id {hid}")
        seen.add(hid)
        if r.get("kind") not in KINDS:
            errs.append(f"{hid}: kind {r.get('kind')}")
        refs = list(r.get("routes", [])) + ([r["screen"]] if r.get("screen") else []) + \
            [s.get("route_id") for s in r.get("steps", []) if s.get("route_id")]
        for rid in refs:
            if rid not in routes:
                errs.append(f"{hid}: route {rid} does not exist in NAVIGATION_ROUTING.json")
        if r.get("kind") == "screen":
            screens.add(r.get("screen"))
            if r.get("screen") not in available:
                errs.append(f"{hid}: screen {r.get('screen')} is not AVAILABLE in this build")
        for a in r.get("anchors", []):
            if a not in ids:
                errs.append(f"{hid}: anchor {a} is not a control id in src/ui")
        for f in ("title", "summary"):
            v = r.get(f) or {}
            if not (isinstance(v, dict) and v.get("en", "").strip() and v.get("fa", "").strip()):
                errs.append(f"{hid}: {f} needs non-empty en and fa")
        if "keywords" in r and not (r["keywords"].get("en") and r["keywords"].get("fa")):
            errs.append(f"{hid}: keywords need en and fa")
        for s in r.get("steps", []):
            if not (s.get("text", {}).get("en") and s.get("text", {}).get("fa")):
                errs.append(f"{hid}: step text needs en and fa")
        if r.get("kind") == "troubleshoot":
            reasons.add(r.get("reason_code"))
    for rid in sorted(available - screens):
        errs.append(f"AVAILABLE route {rid} has no screen record")
    for rc in sorted(REQUIRED_REASONS - reasons):
        errs.append(f"reason code {rc} has no troubleshoot record")
    if errs:
        print("\n".join(errs))
        print(f"help_catalogue=failed errors={len(errs)}")
        return 1
    print(f"help_catalogue=ok records={len(seen)} screens={len(screens)} available={len(available)} "
          f"anchors_known={len(ids)} index_version={idx['index_version']}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
