#!/usr/bin/env python3
"""PH06-MA-I02-CONT MA-08: scripted keyboard traversal check on the REAL product window (Win32, CUI input path).

The product writes ma_keyboard_<page>_<loc>-<theme>.tsv during the MA-KEY (MEDIA-01) and MA-KEYD (MEDIA-02) shots:
Tab from no focus until the focus wraps to the first stop (F rows), then Shift+Tab until it is back on the first stop
(B rows); each stop with its index in the accessibility tree (reading order), role, state, rectangle, whether the focus
ring is drawn (cui_focus_visible) and its accessible name; a '# summary' line closes a complete traversal.

A traversal passes when:
  K1 it is complete (forward wrapped, backward came back to the first stop) and has at least MIN_STOPS stops;
  K2 every stop has an accessible name;
  K3 the focus ring is visible on every stop;
  K4 Shift+Tab visits exactly the forward stops in reverse order (name and rectangle per stop; for a stop in the
     drawer's scrolling job list, name and tree index, since its rectangle follows the scroll offset - see K7);
  K5 Tab order is the reading order: the stops' accessibility-tree indices strictly increase;
  K6 no control is visited twice in one direction.
PH06-MA-I04 adds the open OV-03 Job Center drawer (MA-KEYJ1, 1280x720, the drawer's list scrolls):
  K5 for a traversal with the drawer open: the drawer is a floating root, so its nodes follow the page in the
     accessibility tree; the page stops and the drawer stops must each be in reading order, and the drawer stops must
     be one contiguous block of the Tab order (the drawer is entered once and left once);
  K8 every stop has its own accessible name (no two stops share a name in one traversal);
  K7 every stop inside the drawer's job list is inside the list's visible viewport when it is recorded (the focused
     row is scrolled into view; a stop is recorded once its rectangle is stable), and the drawer has at least one stop
     in its list.
Coverage against the focusable, enabled nodes of the same frame's accessibility tree is reported (informational: a
node scrolled out of the page is not in the focus order of that frame).
Writes ma_keyboard.json; exit 1 when a traversal fails or none was recorded."""
import glob, json, os, re, sys

MIN_STOPS = 8
PAGES = ("MEDIA-01", "MEDIA-02", "OV-03")


def read(p):
    rows, summary = [], None
    for ln in open(p, encoding="utf-8", errors="replace").read().split("\n"):
        if ln.startswith("# summary"):
            f = ln.split("\t")
            summary = {f[i]: f[i + 1] for i in range(1, len(f) - 1, 2)}
            continue
        if not ln or ln.startswith("#"):
            continue
        f = ln.split("\t")
        if len(f) < 11:
            continue
        view = tuple(float(v) for v in f[12].split(",")) if len(f) > 12 and f[12].count(",") == 3 else None
        rows.append({"dir": f[0], "step": int(f[1]), "idx": int(f[2]), "role": int(f[3]), "state": int(f[4]),
                     "rect": tuple(round(float(v)) for v in f[5:9]), "visible": f[9] == "1", "name": f[10],
                     "layer": f[11] if len(f) > 11 else "", "view": view})
    return rows, summary


def check(p):
    rows, summary = read(p)
    fwd = [r for r in rows if r["dir"] == "F"]
    bwd = [r for r in rows if r["dir"] == "B"]
    # a stop is identified by its name and rectangle; a stop inside the drawer's scrolling job list by its name and
    # accessibility-tree index, because its rectangle depends on the list's scroll offset, which legitimately differs
    # between Tab (the focused row is revealed at the bottom) and Shift+Tab (revealed at the top). K7 still requires
    # every such stop to be inside the list's visible viewport in both directions.
    key = lambda r: (r["name"], r["idx"]) if r["layer"] == "jcl" else (r["name"], r["rect"])
    res = {"file": os.path.basename(p), "forward": len(fwd), "backward": len(bwd), "checks": {}}
    c = res["checks"]
    c["K1_complete"] = bool(summary) and summary.get("complete") == "1" and len(fwd) >= MIN_STOPS
    c["K2_named"] = all(r["name"].strip() for r in rows)
    c["K3_ring_visible"] = all(r["visible"] for r in rows)
    c["K4_shift_tab_reverse"] = [key(r) for r in bwd] == [key(r) for r in reversed(fwd)]
    drawer = [r for r in fwd if r["layer"] in ("jc", "jcl")]
    if drawer:
        page = [r for r in fwd if r["layer"] not in ("jc", "jcl")]
        pos = [i for i, r in enumerate(fwd) if r["layer"] in ("jc", "jcl")]
        c["K5_reading_order"] = all(b["idx"] > a["idx"] >= 0 for a, b in zip(page, page[1:])) and \
            all(b["idx"] > a["idx"] >= 0 for a, b in zip(drawer, drawer[1:])) and pos == list(range(pos[0], pos[0] + len(pos)))
    else:
        c["K5_reading_order"] = all(b["idx"] > a["idx"] >= 0 for a, b in zip(fwd, fwd[1:])) and (not fwd or fwd[0]["idx"] >= 0)
    c["K6_no_repeat"] = len(set(map(key, fwd))) == len(fwd) and len(set(map(key, bwd))) == len(bwd)
    # I04 K8: every stop has its own accessible name (run 48684191228: three stops all named "Dismiss")
    names = [r["name"] for r in fwd]
    c["K8_unique_names"] = len(set(names)) == len(names)
    res["duplicate_names"] = sorted({n for n in names if names.count(n) > 1})
    if "OV-03" in os.path.basename(p):
        lst = [r for r in rows if r["layer"] == "jcl"]
        def in_view(r):
            v = r["view"]
            x, y, w, h = r["rect"]
            return v is not None and x >= v[0] - 1.5 and y >= v[1] - 1.5 and x + w <= v[0] + v[2] + 1.5 and y + h <= v[1] + v[3] + 1.5
        c["K7_drawer_list_in_view"] = bool(lst) and all(in_view(r) for r in lst)
        res["drawer_stops"] = len(drawer)
        res["drawer_list_stops"] = len([r for r in fwd if r["layer"] == "jcl"])
        res["not_in_view"] = [(r["dir"], r["name"], r["rect"], r["view"]) for r in lst if not in_view(r)][:10]
    res["pass"] = all(c.values())
    res["order"] = [r["name"] for r in fwd]
    # coverage against the accessibility tree of a capture of the same traversal (informational)
    m = re.match(r"ma_keyboard_(MEDIA-0[12]|OV-03)_(\w+-\w+)\.tsv", os.path.basename(p))
    if m:
        lab = {"MEDIA-01": "MA-KEY", "MEDIA-02": "MA-KEYD", "OV-03": "MA-KEYJ"}[m.group(1)]
        trees = sorted(glob.glob(os.path.join(os.path.dirname(p), "ma_a11y_%s1_%s_*.tsv" % (lab, m.group(2)))))
        if trees:
            names = set()
            for ln in open(trees[0], encoding="utf-8", errors="replace").read().split("\n")[2:]:
                f = ln.split("\t")
                if len(f) >= 7 and int(f[1]) & 1 and not int(f[1]) & 4:
                    names.add(f[6])
            seen = set(r["name"] for r in fwd)
            res["coverage"] = {"tree": os.path.basename(trees[0]), "focusable_enabled": len(names), "reached": len(names & seen),
                               "not_reached": sorted(names - seen)[:30]}
    return res


def main(d):
    files = sorted(glob.glob(os.path.join(d, "ma_keyboard_MEDIA-0*_*.tsv")) + glob.glob(os.path.join(d, "ma_keyboard_OV-03_*.tsv")))
    out = [check(p) for p in files]
    pages = {re.match(r"ma_keyboard_(MEDIA-0[12]|OV-03)_", r["file"]).group(1) for r in out}
    json.dump(out, open(os.path.join(d, "ma_keyboard.json"), "w", encoding="utf-8"), ensure_ascii=False, indent=1)
    for r in out:
        cov = r.get("coverage", {})
        print("ma_keyboard %s: Tab %d stops, Shift+Tab %d stops; %s; coverage %s/%s focusable enabled nodes; %s" % (
            r["file"], r["forward"], r["backward"], ", ".join("%s=%s" % (k, "ok" if v else "FAIL") for k, v in r["checks"].items()),
            cov.get("reached", "?"), cov.get("focusable_enabled", "?"), "PASS" if r["pass"] else "FAIL"))
        if r.get("duplicate_names"):
            print("   duplicate names: %s" % r["duplicate_names"])
        if "drawer_stops" in r:
            print("   drawer: %d stops, %d in the scrolling job list; not in view when focused: %s" % (r["drawer_stops"], r["drawer_list_stops"], r["not_in_view"] or "none"))
        if cov.get("not_reached"):
            print("   not reached (informational): %s" % cov["not_reached"])
    ok = bool(out) and all(r["pass"] for r in out) and all(p in pages for p in PAGES)
    print("ma_keyboard: %d traversals (%s), %s" % (len(out), ", ".join(sorted(pages)) or "none", "PASS" if ok else "FAIL"))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1]))
