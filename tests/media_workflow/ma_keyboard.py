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
PH06-MA-I05 (Q2-B1) adds MEDIA-02 at 1280x720 (MA-KEYS1, ma_keyboard_MEDIA-02-1280_<loc>-<theme>.tsv, all four
locale x theme configurations), where the preview fills the fold and the timeline, Probe, Identity and the jobs panel
lie below it. The product marks a stop inside the page's "content" scroll as layer "cv" and records the content
viewport the user saw when the stop was recorded (a stop is recorded once its rectangle has been stable for three
frames, so a scroll into view has finished):
  K9 every MEDIA-02 page stop ("cv") is wholly inside the content viewport AND inside the window when it is focused
     (visible and not under the header or past the window edge: the page has no other overlay while no dialog or
     drawer is open), with its focus ring visible (K3); on the 1280x720 traversals the timeline slider, both transport
     buttons and the Identity "Copy fingerprint" stop must be reached (Probe has no focus stop: its facts are static
     text, shown on the scrolled MA-DETE captures).
  For K4 / K6 a "cv" stop is identified by name + tree index, like a drawer-list stop: its rectangle follows the page
  scroll, which legitimately differs between Tab (revealed at the bottom) and Shift+Tab (revealed at the top).
  BB-UX03-INT02: a stop in the shell sidebar's module list is layer "sv" and is identified the same way, because the
  accepted UX03 correction scrolls that list to reveal the keyboard focus at 1280x720 (direction-dependent offset).
  Stops outside the media page (shell sidebar list "sv", header) that are not wholly inside their viewport / the window
  are REPORTED (shell-owned, not part of the media delta), not gated.
Coverage against the focusable, enabled nodes of the same frame's accessibility tree is reported (informational: a
node scrolled out of the page is not in the focus order of that frame).
Writes ma_keyboard.json; exit 1 when a traversal fails or none was recorded."""
import glob, json, os, re, sys

MIN_STOPS = 8
PAGES = ("MEDIA-01", "MEDIA-02", "OV-03", "MEDIA-02-1280")
FILE = re.compile(r"ma_keyboard_(MEDIA-0[12]-1280|MEDIA-0[12]|OV-03)_(\w+-\w+)\.tsv")
NEED_1280 = ("ma.wave.position", "ma.transport.back", "ma.transport.fwd", "ma.identity.copy")
HERE = os.path.dirname(os.path.abspath(__file__))


def catalog(loc):
    try:
        return json.load(open(os.path.join(HERE, "..", "..", "assets", "i18n", loc + ".json"), encoding="utf-8"))
    except Exception:
        return {}


def in_rect(rect, v, tol=1.5):
    x, y, w, h = rect
    return v is not None and x >= v[0] - tol and y >= v[1] - tol and x + w <= v[0] + v[2] + tol and y + h <= v[1] + v[3] + tol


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
        off = float(f[13]) if len(f) > 13 and f[13].strip() else 0.0
        rows.append({"dir": f[0], "step": int(f[1]), "idx": int(f[2]), "role": int(f[3]), "state": int(f[4]),
                     "rect": tuple(round(float(v)) for v in f[5:9]), "visible": f[9] == "1", "name": f[10],
                     "layer": f[11] if len(f) > 11 else "", "view": view, "offset": off})
    return rows, summary


def check(p):
    rows, summary = read(p)
    fwd = [r for r in rows if r["dir"] == "F"]
    bwd = [r for r in rows if r["dir"] == "B"]
    # a stop is identified by its name and rectangle; a stop inside the drawer's scrolling job list by its name and
    # accessibility-tree index, because its rectangle depends on the list's scroll offset, which legitimately differs
    # between Tab (the focused row is revealed at the bottom) and Shift+Tab (revealed at the top). K7 still requires
    # every such stop to be inside the list's visible viewport in both directions.
    # BB-UX03-INT02: a stop in the shell sidebar's module list ("sv") likewise, since the accepted UX03 correction scrolls
    # that list to reveal the keyboard focus (Tab reveals at the bottom, Shift+Tab at the top); the ORDER check is unchanged.
    key = lambda r: (r["name"], r["idx"]) if r["layer"] in ("jcl", "cv", "sv") else (r["name"], r["rect"])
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
    fm = FILE.match(os.path.basename(p))
    page, cfg = (fm.group(1), fm.group(2)) if fm else ("", "")
    if page.startswith("MEDIA-02"):
        size = summary.get("window", "") if summary else ""
        ww, wh = (tuple(int(v) for v in size.split("x")) if "x" in size else (1280, 720) if page.endswith("1280") else (1600, 1000))
        win = (0.0, 0.0, float(ww), float(wh))
        pg = [r for r in rows if r["layer"] == "cv"]
        bad = [r for r in pg if not (in_rect(r["rect"], r["view"]) and in_rect(r["rect"], win))]
        c["K9_page_stops_in_view"] = bool(pg) and not bad
        res["page_stops"] = len([r for r in fwd if r["layer"] == "cv"])
        res["page_not_in_view"] = [(r["dir"], r["name"], r["rect"], r["view"]) for r in bad][:10]
        res["window"] = "%dx%d" % (ww, wh)
        if page.endswith("1280"):
            cat = catalog(cfg.split("-")[0])
            need = {k: cat.get(k, k) for k in NEED_1280}
            got = {r["name"] for r in pg if in_rect(r["rect"], r["view"]) and in_rect(r["rect"], win)}
            missing = [k for k, n in need.items() if not any(g == n or g.startswith(n) for g in got)]
            c["K9_required_stops_reached_in_view"] = not missing
            res["required_missing"] = missing
            # informational: how far the page scrolled to show the stops (the largest viewport offset seen)
            res["max_reveal_offset"] = max([r.get("offset", 0.0) for r in pg] or [0.0])
        other = [r for r in rows if r["layer"] not in ("cv", "jc", "jcl")]
        res["shell_stops_not_in_view"] = sorted({(r["name"], r["rect"]) for r in other
                                                 if not in_rect(r["rect"], win) or (r["layer"] == "sv" and r["view"] is not None and not in_rect(r["rect"], r["view"]))})[:20]
    res["pass"] = all(c.values())
    res["order"] = [r["name"] for r in fwd]
    # coverage against the accessibility tree of a capture of the same traversal (informational)
    m = FILE.match(os.path.basename(p))
    if m:
        lab = {"MEDIA-01": "MA-KEY", "MEDIA-02": "MA-KEYD", "OV-03": "MA-KEYJ", "MEDIA-02-1280": "MA-KEYS", "MEDIA-01-1280": "MA-KEYS"}[m.group(1)]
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
    pages = {FILE.match(r["file"]).group(1) for r in out if FILE.match(r["file"])}
    cfg1280 = {FILE.match(r["file"]).group(2) for r in out if FILE.match(r["file"]) and FILE.match(r["file"]).group(1) == "MEDIA-02-1280"}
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
        if "page_stops" in r:
            print("   page (content scroll) at %s: %d stops; not wholly in view when focused: %s%s" % (r["window"], r["page_stops"], r["page_not_in_view"] or "none",
                  "; required stops missing: %s" % (r["required_missing"] or "none") if "required_missing" in r else ""))
            if r.get("shell_stops_not_in_view"):
                print("   shell stops outside their viewport / the window (reported, shell-owned): %s" % r["shell_stops_not_in_view"])
        if cov.get("not_reached"):
            print("   not reached (informational): %s" % cov["not_reached"])
    ok = bool(out) and all(r["pass"] for r in out) and all(p in pages for p in PAGES) and len(cfg1280) == 4
    print("ma_keyboard: MEDIA-02 at 1280x720 traversed in %s (all four locale x theme required)" % (sorted(cfg1280) or "none"))
    print("ma_keyboard: %d traversals (%s), %s" % (len(out), ", ".join(sorted(pages)) or "none", "PASS" if ok else "FAIL"))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1]))
