#!/usr/bin/env python3
"""PH06-MA-I02 MA-08 / PH06-MA-I04: contrast and presentation checks MEASURED on the captured product pixels.

Pairing (unchanged since I02-CONT): every capture <label>_<loc>-<theme>_<w>x<h>[_OV-03].png is measured with the
accessibility tree the product wrote AT THE CAPTURE of that frame (ma_a11y_<png stem>.tsv); the tree's locale, theme,
direction and frame size must equal the capture's, else the run fails as a harness error (exit 2).

Text (WCAG 1.4.3): each named node whose role carries text is measured inside its rectangle: background = the most
frequent colour, foreground = the 95th percentile of contrast among the pixels that differ from it (anti-aliasing
excluded). 4.5:1, 3:1 for large headings (>= 24 px tall). A checkbox / radio node that is only its box (<= 24 px, no
rendered label) is a non-text UI component (WCAG 1.4.11, 3:1). Inactive (disabled) controls are reported and are not
gated: that is the WCAG 1.4.3 exception for inactive user interface components, applied per node, never per capture.

PH06-MA-I04 changes (B2/B3/B1/B4), stated plainly:
  * the blanket OV-03 exemption is REMOVED. Until I04 every node of an OV-03 capture (the Job Center drawer AND the page
    under it) was reported as an informational "shared overlay finding" and never gated, and the page nodes covered by
    the drawer were measured against the drawer's pixels. Now the product marks each node's layer (8th column of the
    tree: "jc" = the drawer, "jcl" = the drawer's scrolling job list, "" = page) and writes the drawer geometry
    (ma_geom_<stem>.tsv). The drawer's own visible nodes are measured and GATED like every other node; page nodes the
    drawer covers are not visible and are counted as occluded; job-list nodes scrolled out of the list's viewport are
    counted as clipped (the MA-JCEND captures show the end of the list, so every row is measured on some capture).
  * non-text indicators (WCAG 1.4.11, 3:1): every PROGRESS node (fill against its track), the timeline playhead line
    and handle against the panel surface, the waveform's played / remaining bars against the surface; the timeline's
    ruler labels are measured as text (4.5:1).
  * B1 geometry (OV-03 captures): the drawer lies inside the window, the job list viewport and the footer lie inside the
    drawer, the footer is below the list, the populated state has >= 5 jobs, and on MA-JCEND the list is scrolled to
    its end; every visible drawer node lies inside the drawer.
  * B4 (MA-LIB / MA-DET): the header actions Import / Relink / Transcribe are present at 1280 px and are not narrower
    than at 1600 px in the same locale (CUI shrinks a fitting button below its natural width and ellipsises its label).
PH06-MA-I05 (Q2-B1 closure, QA02 determinations), stated plainly:
  * occlusion is COVERAGE-based. Until I05 a page node was skipped as soon as its rectangle INTERSECTED the drawer (154
    fully covered + 110 partially, the page subtitle at 0 % overlap included). Now the drawer rectangle, grown by
    DRAWER_HALO px for its shadow and anti-aliased edge, is subtracted from the node: a node with nothing left is
    occluded; a node with a visible remainder is measured on the largest uncovered strip of it and gated like any node.
  * page nodes are clipped to the scroll viewport they live in. The product marks nodes inside the page's "content"
    scroll ("cv") and inside the sidebar's module list ("sv") and writes both viewports (content_view, sidebar_view);
    a node is measured on its part inside its viewport, and a node scrolled wholly out of it is counted, not measured
    (in a scrolled capture the nodes above the viewport would otherwise be read on the header's pixels).
  * B3 at 1280x720: MA-DETS captures (MEDIA-02 scrolled so the whole timeline is in the content viewport) must measure
    the playhead, the waveform and the ruler in all four locale x theme configurations at 1280x720 (gated), in
    addition to the four at 1600x1000. "Wholly visible" now means inside the window AND inside the content viewport.
Outputs ma_contrast.json + a summary; exit 1 when any gated check fails, 2 on a pairing error."""
import glob, json, math, os, re, sys
from PIL import Image

TEXT_ROLES = {3: "text", 4: "heading", 5: "button", 6: "link", 7: "checkbox", 9: "radio", 10: "tab", 12: "combobox", 16: "list_item", 17: "menu_item", 20: "status"}   # cui_a11y_role
PROGRESS = 19
NAME = re.compile(r"^(MA-[A-Z0-9]+)_(en|fa)-(light|dark)_(\d+)x(\d+)(_OV-03)?\.png$")
HERE = os.path.dirname(os.path.abspath(__file__))


def lum(c):
    def ch(v):
        v /= 255.0
        return v / 12.92 if v <= 0.03928 else ((v + 0.055) / 1.055) ** 2.4
    r, g, b = c[:3]
    return 0.2126 * ch(r) + 0.7152 * ch(g) + 0.0722 * ch(b)


def ratio(a, b):
    la, lb = lum(a), lum(b)
    hi, lo = max(la, lb), min(la, lb)
    return (hi + 0.05) / (lo + 0.05)


def box(img, x, y, w, h, scale):
    x0, y0 = max(0, int(x * scale)), max(0, int(y * scale))
    x1, y1 = min(img.width, int((x + w) * scale)), min(img.height, int((y + h) * scale))
    return x0, y0, x1, y1


def measure(img, x, y, w, h, scale):
    x0, y0, x1, y1 = box(img, x, y, w, h, scale)
    if x1 - x0 < 3 or y1 - y0 < 3:
        return None
    cols = img.crop((x0, y0, x1, y1)).convert("RGB").getcolors(maxcolors=1 << 20)
    if not cols:
        return None
    cols.sort(reverse=True)
    bg = cols[0][1]
    rs = sorted((ratio(c, bg), n) for n, c in cols[1:] if ratio(c, bg) > 1.15)
    if not rs:
        return None
    total = sum(n for _, n in rs)
    acc, p95 = 0, rs[-1][0]
    for r, n in rs:
        acc += n
        if acc >= 0.95 * total:
            p95 = r
            break
    return {"bg": "#%02x%02x%02x" % bg, "ratio": round(p95, 2), "max": round(rs[-1][0], 2)}


def measure_progress(img, x, y, w, h, scale):
    """fill against track: the two most frequent colours of the bar (a bar of 1-4 px is measured even when thin).
    Only pixel rows and columns the bar covers completely are read: at a fractional y (run 48760447252: 173.7) the edge
    rows are the track anti-aliased into the drawer, and on a bar with a short fill (9 %) such an edge row outnumbered
    the fill and was taken for it (1.17:1). A bar that covers no whole pixel row is read on the row through its middle."""
    x0, y0 = max(0, math.ceil(x * scale - 1e-3)), max(0, math.ceil(y * scale - 1e-3))
    x1, y1 = min(img.width, math.floor((x + w) * scale + 1e-3)), min(img.height, math.floor((y + h) * scale + 1e-3))
    if y1 <= y0:
        y0 = max(0, min(img.height - 1, int((y + h / 2.0) * scale))); y1 = y0 + 1
    if x1 - x0 < 3 or y1 - y0 < 1:
        return None
    cols = img.crop((x0, y0, x1, y1)).convert("RGB").getcolors(maxcolors=1 << 20) or []
    cols.sort(reverse=True)
    if len(cols) < 2:
        return None
    track = cols[0][1]
    # the fill: the most frequent colour that differs clearly from the track (anti-aliased end pixels are rarer)
    cand = [(n, c) for n, c in cols[1:] if ratio(c, track) > 1.15]
    if not cand:
        return None
    fill = cand[0][1]
    return {"bg": "#%02x%02x%02x" % track, "fg": "#%02x%02x%02x" % fill, "ratio": round(ratio(fill, track), 2)}


def px(img, x, y, scale):
    X, Y = int(x * scale), int(y * scale)
    if 0 <= X < img.width and 0 <= Y < img.height:
        return img.getpixel((X, Y))[:3]
    return None


def header(line):
    f = line.lstrip("# ").split("\t")
    return {f[i]: f[i + 1] for i in range(0, len(f) - 1, 2)}


def read_geom(path):
    g = []
    if not os.path.exists(path):
        return g
    for ln in open(path, encoding="utf-8", errors="replace").read().split("\n")[1:]:
        f = ln.split("\t")
        if len(f) >= 5:
            g.append({"kind": f[0], "rect": tuple(map(float, f[1:5])), "value": f[5] if len(f) > 5 else ""})
    return g


def inside(r, o, tol=1.0):
    return r[0] >= o[0] - tol and r[1] >= o[1] - tol and r[0] + r[2] <= o[0] + o[2] + tol and r[1] + r[3] <= o[1] + o[3] + tol


def intersects(r, o):
    return r[0] < o[0] + o[2] and o[0] < r[0] + r[2] and r[1] < o[1] + o[3] and o[1] < r[1] + r[3]


DRAWER_HALO = 12.0   # px around the drawer treated as covered (its shadow and anti-aliased edge are not the page's pixels)
PAGE_LAYERS = ("", "cv", "sv")


def clip(r, o):
    """intersection of two rectangles, or None"""
    x0, y0 = max(r[0], o[0]), max(r[1], o[1])
    x1, y1 = min(r[0] + r[2], o[0] + o[2]), min(r[1] + r[3], o[1] + o[3])
    return (x0, y0, x1 - x0, y1 - y0) if x1 > x0 and y1 > y0 else None


def uncovered(r, o):
    """the largest axis-aligned part of r outside o: r itself when they do not overlap, None when o covers r"""
    if not intersects(r, o):
        return r
    x, y, w, h = r
    parts = [(x, y, max(0.0, o[0] - x), h),                                      # left of o
             (o[0] + o[2], y, max(0.0, x + w - (o[0] + o[2])), h),               # right of o
             (x, y, w, max(0.0, o[1] - y)),                                      # above o
             (x, o[1] + o[3], w, max(0.0, y + h - (o[1] + o[3])))]               # below o
    parts = [p for p in parts if p[2] > 0 and p[3] > 0]
    return max(parts, key=lambda p: p[2] * p[3]) if parts else None


def labels():
    """header action labels per locale, from the product's own catalogs"""
    root = os.path.normpath(os.path.join(HERE, "..", ".."))
    out = {}
    for loc in ("en", "fa"):
        p = os.path.join(root, "assets", "i18n", loc + ".json")
        try:
            d = json.load(open(p, encoding="utf-8"))
            out[loc] = {k: d[k] for k in ("ma.import", "ma.relink", "ma.transcribe") if k in d}
        except Exception:
            out[loc] = {}
    return out


def main(d):
    out, fails, pairing = [], [], []
    stats = {"measured_text": 0, "measured_nontext": 0, "inactive_reported": 0, "occluded_by_drawer": 0, "clipped_in_list": 0,
             "progress_not_measurable": 0, "drawer_nodes_measured": 0,
             "partially_occluded_measured": 0, "partially_occluded_too_small": 0, "scrolled_out_of_page": 0, "clipped_to_page_view": 0,
             "scrolled_out_of_sidebar": 0}
    b1, b3, b4, b3_skipped = [], [], [], []
    hdr = {}   # (label, loc) -> {width: {name: w}}
    lab = labels()
    pngs = sorted(glob.glob(os.path.join(d, "MA-*.png")))
    for png in pngs:
        base = os.path.basename(png)
        m = NAME.match(base)
        if not m:
            pairing.append("%s: unexpected capture name" % base); continue
        stem = base[:-4]
        tsv = os.path.join(d, "ma_a11y_" + stem + ".tsv")
        if not os.path.exists(tsv):
            pairing.append("%s: no accessibility tree written at its capture" % base); continue
        img = Image.open(png).convert("RGB")
        lines = open(tsv, encoding="utf-8", errors="replace").read().split("\n")
        hd = header(lines[0])
        label, loc, theme, W, H, ov = m.group(1), m.group(2), m.group(3), int(m.group(4)), int(m.group(5)), bool(m.group(6))
        want = {"locale": loc, "theme": theme, "rtl": "1" if loc == "fa" else "0", "frame_px": "%dx%d" % img.size, "png": base}
        bad = ["%s=%s (capture %s)" % (k, hd.get(k), v) for k, v in want.items() if hd.get(k) != v]
        if bad:
            pairing.append("%s: tree does not belong to this capture: %s" % (base, ", ".join(bad))); continue
        scale = float(hd.get("scale", "1"))
        mf = int(hd.get("modal_from", "-1"))
        rows = [ln.split("\t") for ln in lines[2:] if len(ln.split("\t")) >= 7][mf if mf >= 0 else 0:]
        geom = read_geom(os.path.join(d, "ma_geom_" + stem + ".tsv"))
        G = {}
        for gg in geom:
            G.setdefault(gg["kind"], []).append(gg)
        layer_col = any(len(r) >= 8 for r in rows)
        panel = G["jc_panel"][0]["rect"] if ov and "jc_panel" in G else None
        if ov and panel is None:   # trees written before I04: the drawer is the bounding box of the nodes after the page
            pairing.append("%s: OV-03 capture without the drawer geometry (product older than I04)" % base) if layer_col else None
        listview = G["jc_rows"][0]["rect"] if ov and "jc_rows" in G else None
        cview = G["content_view"][0]["rect"] if "content_view" in G and G["content_view"][0]["rect"][3] > 0 else None
        sview = G["sidebar_view"][0]["rect"] if "sidebar_view" in G and G["sidebar_view"][0]["rect"][3] > 0 else None
        halo = (panel[0] - DRAWER_HALO, panel[1] - DRAWER_HALO, panel[2] + 2 * DRAWER_HALO, panel[3] + 2 * DRAWER_HALO) if panel is not None else None
        disabled = [tuple(map(float, r[2:6])) for r in rows if int(r[1]) & 4]

        def inside_disabled(x, y, w, h):   # text that belongs to an inactive control (WCAG 1.4.3 exception)
            cx, cy = x + w / 2, y + h / 2
            return any(dx <= cx <= dx + dw and dy <= cy <= dy + dh for dx, dy, dw, dh in disabled)

        for f in rows:
            role, state = int(f[0]), int(f[1])
            layer = f[7].strip() if len(f) >= 8 else ""
            x, y, w, h = map(float, f[2:6])
            r4 = (x, y, w, h)
            if role in (5, 16) and h > 60:
                continue   # composite cards (tiles, rows): their texts are measured as their own nodes
            if not f[6].strip():
                continue
            if role not in TEXT_ROLES and role != PROGRESS:
                continue
            # I05: a page node is measured on what is visible of it: its part inside its own scroll viewport, minus the drawer
            if layer == "cv" and cview is not None:
                v = clip(r4, cview)
                if v is None or v[2] < 3 or v[3] < 3:
                    stats["scrolled_out_of_page"] += 1; continue
                if v != r4:
                    stats["clipped_to_page_view"] += 1
                x, y, w, h = r4 = v
            if layer == "sv" and sview is not None:
                v = clip(r4, sview)
                if v is None or v[2] < 3 or v[3] < 3:
                    stats["scrolled_out_of_sidebar"] += 1; continue
                x, y, w, h = r4 = v
            if ov and panel is not None:
                if layer in PAGE_LAYERS and intersects(r4, halo):
                    v = uncovered(r4, halo)
                    if v is None:
                        stats["occluded_by_drawer"] += 1; continue   # wholly under the drawer: not visible
                    if v[2] < 3 or v[3] < 3:
                        stats["partially_occluded_too_small"] += 1; continue   # a sliver: fewer than 3 px to read
                    stats["partially_occluded_measured"] += 1   # the visible remainder is measured and gated
                    x, y, w, h = r4 = v
                if layer == "jcl" and listview is not None and not inside(r4, listview):
                    stats["clipped_in_list"] += 1; continue      # scrolled out of the list viewport (MA-JCEND shows the end)
                if layer in ("jc", "jcl") and not inside(r4, panel):
                    b1.append({"shot": base, "check": "drawer node outside the drawer", "name": f[6][:80], "rect": r4})
            if role == PROGRESS:
                r = measure_progress(img, x, y, w, h, scale)
                if not r:
                    stats["progress_not_measurable"] += 1
                    out.append({"shot": base, "role": "progress", "name": f[6][:80], "ratio": None, "need": 3.0, "wcag": "1.4.11 non-text (no fill rendered)", "layer": layer})
                    continue
                stats["measured_nontext"] += 1
                rec = {"shot": base, "role": "progress", "name": f[6][:80], "ratio": r["ratio"], "bg": r["bg"], "fg": r["fg"], "need": 3.0,
                       "wcag": "1.4.11 non-text (progress fill vs track)", "disabled": False, "layer": layer}
                out.append(rec)
                if rec["ratio"] < 3.0:
                    fails.append(rec)
                continue
            r = measure(img, x, y, w, h, scale)
            if not r:
                continue
            glyph_only = role in (7, 9) and w <= 24 and h <= 24
            need = 3.0 if (h >= 24 and role == 4) or glyph_only else 4.5
            dis = bool(state & 4) or inside_disabled(x, y, w, h)
            rec = {"shot": base, "role": TEXT_ROLES[role], "name": f[6][:80], "ratio": r["ratio"], "bg": r["bg"], "need": need,
                   "wcag": "1.4.11 non-text" if glyph_only else "1.4.3 text", "disabled": dis, "layer": layer}
            out.append(rec)
            if glyph_only:
                stats["measured_nontext"] += 1
            else:
                stats["measured_text"] += 1
            if layer in ("jc", "jcl"):
                stats["drawer_nodes_measured"] += 1
            if dis:
                stats["inactive_reported"] += 1
            elif r["ratio"] < need:
                fails.append(rec)

        # ---- B3: timeline playhead, waveform bars, ruler labels (geometry written by the product at this frame)
        view = cview if cview is not None else (0, 0, W, H)
        b3_visible = "playhead_handle" in G and "wave" in G and inside(G["wave"][0]["rect"], (0, 0, W, H), 0.5) \
            and inside(G["playhead_handle"][0]["rect"], (0, 0, W, H), 0.5) and not (panel is not None and intersects(G["wave"][0]["rect"], panel)) \
            and inside(G["wave"][0]["rect"], view, 0.5) and inside(G["playhead_handle"][0]["rect"], view, 0.5) \
            and all(inside(gg["rect"], view, 0.5) for gg in G.get("ruler", []))
        if "playhead_handle" in G and "wave" in G and not b3_visible:
            b3_skipped.append({"shot": base, "reason": "timeline not wholly visible in this capture (below the fold or under the drawer)"})
        elif "playhead_handle" in G and "wave" in G:
            hx, hy, hw, hh = G["playhead_handle"][0]["rect"]
            lx, ly, lw, lh = G["playhead_line"][0]["rect"]
            wx, wy, ww, wh = G["wave"][0]["rect"]
            surface = px(img, hx - 8 if hx - 8 > wx else hx + hw + 8, hy + hh / 2, scale)
            handle = px(img, hx + hw / 2, hy + hh / 2, scale)
            line_cols = {}
            for k in range(1, 20):
                c = px(img, lx + lw / 2, ly + lh * k / 20.0, scale)
                if c:
                    line_cols[c] = line_cols.get(c, 0) + 1
            line = max(line_cols.items(), key=lambda t: t[1])[0] if line_cols else None
            res = {"shot": base, "surface": "#%02x%02x%02x" % surface if surface else None, "size": "%dx%d" % (W, H),
                   "wave": G["wave"][0]["rect"], "handle": G["playhead_handle"][0]["rect"], "content_view": cview,
                   "content_offset": G["content_offset"][0]["value"] if "content_offset" in G else None}
            res["handle_ratio"] = round(ratio(handle, surface), 2) if handle and surface else None
            res["line_ratio"] = round(ratio(line, surface), 2) if line and surface else None
            # bars: the two most frequent non-surface colours of the waveform, the playhead column excluded
            x0, y0, x1, y1 = box(img, wx, wy, ww, wh, scale)
            crop = img.crop((x0, y0, x1, y1))
            pxl = crop.load()
            cnt = {}
            lc0, lc1 = int((lx - 4) * scale) - x0, int((lx + lw + 4) * scale) - x0
            for X in range(crop.width):
                if lc0 <= X <= lc1:
                    continue
                for Y in range(crop.height):
                    c = pxl[X, Y]
                    if surface and c != surface and ratio(c, surface) > 1.15:
                        cnt[c] = cnt.get(c, 0) + 1
            top = sorted(cnt.items(), key=lambda t: -t[1])[:2]
            res["bars"] = [{"color": "#%02x%02x%02x" % c, "pixels": n, "ratio": round(ratio(c, surface), 2)} for c, n in top]
            ok = res["handle_ratio"] is not None and res["handle_ratio"] >= 3.0 and res["line_ratio"] is not None and res["line_ratio"] >= 3.0 \
                 and len(res["bars"]) >= 1 and all(b["ratio"] >= 3.0 for b in res["bars"])
            res["pass"] = ok
            stats["measured_nontext"] += 2 + len(res["bars"])
            b3.append(res)
            if not ok:
                fails.append({"shot": base, "role": "timeline", "name": "playhead / waveform", "ratio": min([v for v in (res["handle_ratio"], res["line_ratio"]) if v] + [b["ratio"] for b in res["bars"]] or [0]),
                              "need": 3.0, "wcag": "1.4.11 non-text (timeline)", "disabled": False})
        elif (label in ("MA-DET", "MA-DETA") and layer_col and W >= 1600) or label == "MA-DETS":   # I05: a scrolled capture must show it
            b3.append({"shot": base, "pass": False, "error": "no playhead geometry on a MEDIA-02 capture with a waveform"})
            fails.append({"shot": base, "role": "timeline", "name": "no playhead", "ratio": 0, "need": 3.0, "wcag": "B3", "disabled": False})
        for gg in G.get("ruler", []):
            rv = clip(gg["rect"], cview) if cview is not None else gg["rect"]
            if rv is None:
                continue   # the ruler is scrolled out of the page in this capture
            r = measure(img, *rv, scale)
            if r:
                stats["measured_text"] += 1
                rec = {"shot": base, "role": "text", "name": "timeline ruler labels", "ratio": r["ratio"], "bg": r["bg"], "need": 4.5, "wcag": "1.4.3 text", "disabled": False, "layer": ""}
                out.append(rec)
                if r["ratio"] < 4.5:
                    fails.append(rec)

        # ---- B1: drawer containment and scrolling (OV-03 captures)
        if ov and panel is not None:
            fr = (0.0, 0.0, W / 1.0, H / 1.0)
            jobs = int(G["jc_jobs"][0]["value"]) if "jc_jobs" in G and G["jc_jobs"][0]["value"].isdigit() else -1
            foot = G["jc_footer"][0]["rect"] if "jc_footer" in G else None
            content = G["jc_rows_content"][0]["rect"] if "jc_rows_content" in G else None
            chk = {"drawer_in_window": inside(panel, fr, 0.5),
                   "list_in_drawer": listview is not None and inside(listview, panel),
                   "footer_in_drawer": foot is not None and foot[3] > 0 and inside(foot, panel),
                   "footer_below_list": foot is not None and listview is not None and foot[1] >= listview[1] + listview[3] - 0.5,
                   "five_jobs": jobs >= 5}
            scrolls = content is not None and listview is not None and content[3] > listview[3] + 1
            if label == "MA-JCEND":
                chk["scrolled_to_end"] = (not scrolls) or (content is not None and abs((content[1] + content[3]) - (listview[1] + listview[3])) <= 1.5)
            res = {"shot": base, "jobs": jobs, "list_scrolls": scrolls, "drawer": panel, "list": listview, "footer": foot, "checks": chk, "pass": all(chk.values())}
            b1.append(res)
        elif ov:
            b1.append({"shot": base, "pass": False, "checks": {"drawer_geometry": False}})

        # ---- B4 data: header actions (a11y nodes in the top bar named like the actions)
        if label in ("MA-LIB", "MA-DET") and not ov:
            names = set(lab.get(loc, {}).values())
            hw_ = {}
            for f in rows:
                if int(f[0]) == 5 and float(f[3]) < 74 and f[6] in names:
                    x, y, w, h = map(float, f[2:6])
                    hw_[f[6]] = (w, inside((x, y, w, h), (0, 0, W, H), 0.5))
            hdr.setdefault((label, loc), {})[W] = hw_

    # ---- B4 evaluation: 1280 vs 1600 per label and locale
    for (label, loc), by_w in sorted(hdr.items()):
        need = ["ma.import"] if label == "MA-LIB" else ["ma.relink", "ma.transcribe"]
        names = [lab.get(loc, {}).get(k) for k in need]
        if 1280 not in by_w or 1600 not in by_w:
            continue
        for nm in names:
            a, b = by_w[1280].get(nm), by_w[1600].get(nm)
            ok = a is not None and b is not None and a[0] >= b[0] - 0.5 and a[1]
            b4.append({"label": label, "locale": loc, "action": nm, "width_1280": a[0] if a else None, "width_1600": b[0] if b else None, "in_window": a[1] if a else None, "pass": ok})
    b1_ok = all(r["pass"] for r in b1) and any(r.get("checks", {}).get("five_jobs") for r in b1)
    b3_cover = {(NAME.match(r["shot"]).group(2), NAME.match(r["shot"]).group(3)) for r in b3 if r.get("pass")}
    b3_ok = bool(b3) and all(r["pass"] for r in b3) and len(b3_cover) == 4   # every locale x theme measured at least once
    # I05 Q2-B1: the timeline measured at 1280x720 in every locale x theme, on the scrolled MEDIA-02 captures
    b3_cover_1280 = {(NAME.match(r["shot"]).group(2), NAME.match(r["shot"]).group(3)) for r in b3
                     if r.get("pass") and NAME.match(r["shot"]).group(1) == "MA-DETS" and NAME.match(r["shot"]).group(4) == "1280"}
    b3_ok = b3_ok and len(b3_cover_1280) == 4
    b4_ok = bool(b4) and all(r["pass"] for r in b4)
    b1_need = {(w, l) for w in (1280, 1600) for l in ("en", "fa")}
    b1_have = {(int(NAME.match(r["shot"]).group(4)), NAME.match(r["shot"]).group(2)) for r in b1 if r.get("pass") and r.get("checks", {}).get("five_jobs")}
    b1_cover = b1_need <= b1_have
    json.dump({"measured": stats["measured_text"] + stats["measured_nontext"], "stats": stats, "exemptions": [], "pairing_errors": pairing,
               "failures": fails, "b1": b1, "b1_coverage": sorted(b1_have), "b3": b3, "b3_not_visible": b3_skipped, "b3_coverage_1280": sorted(b3_cover_1280),
               "drawer_halo_px": DRAWER_HALO, "b4": b4, "nodes": out},
              open(os.path.join(d, "ma_contrast.json"), "w", encoding="utf-8"), ensure_ascii=False, indent=1)
    shots = len(set(r["shot"] for r in out))
    worst = min((r["ratio"] for r in out if not r.get("disabled") and r.get("ratio") is not None and r["wcag"].startswith("1.4.3")), default=0)
    print("ma_contrast: %d captures, %d text nodes (4.5:1 / 3:1 large) and %d non-text measurements (3:1); %d below the minimum; "
          "lowest enabled text ratio %.2f; exemptions: none (OV-03 drawer gated like the page)" % (shots, stats["measured_text"], stats["measured_nontext"], len(fails), worst))
    print("ma_contrast: drawer nodes measured %d; page nodes occluded by the drawer %d (not visible, not measured); list rows scrolled out "
          "of view %d (measured on MA-JCEND); inactive controls %d (WCAG 1.4.3 exception, per node); progress bars without a fill %d"
          % (stats["drawer_nodes_measured"], stats["occluded_by_drawer"], stats["clipped_in_list"], stats["inactive_reported"], stats["progress_not_measurable"]))
    for f in fails[:60]:
        print("  FAIL %s < %.1f  %s  %s  %r  [%s]" % (f["ratio"], f["need"], f["shot"], f["role"], f["name"], f.get("wcag", "")))
    print("ma_contrast B1 (drawer containment/scroll): %d OV-03 captures, coverage %s, %s" % (len(b1), sorted(b1_have), "PASS" if b1_ok and b1_cover else "FAIL"))
    for r in b1:
        if not r["pass"]:
            print("  B1 FAIL %s %s" % (r["shot"], {k: v for k, v in r.get("checks", {}).items() if not v}))
    print("ma_contrast: occlusion is coverage-based (drawer + %.0f px halo subtracted): %d page nodes wholly covered (not measured), %d partially "
          "covered and measured on their visible remainder, %d partially covered with < 3 px visible; page viewport: %d nodes scrolled out, %d "
          "measured on their visible part; sidebar list: %d scrolled out"
          % (DRAWER_HALO, stats["occluded_by_drawer"], stats["partially_occluded_measured"], stats["partially_occluded_too_small"],
             stats["scrolled_out_of_page"], stats["clipped_to_page_view"], stats["scrolled_out_of_sidebar"]))
    print("ma_contrast B3 (playhead + waveform + timeline, 3:1): %d captures measured (%d where the timeline is not wholly visible); 1280x720 scrolled "
          "MEDIA-02 coverage %s (all four required), %s" % (len(b3), len(b3_skipped), sorted(b3_cover_1280), "PASS" if b3_ok else "FAIL"))
    for r in b3:
        print("  B3 %s handle %s line %s bars %s %s%s" % (r["shot"], r.get("handle_ratio"), r.get("line_ratio"), [b["ratio"] for b in r.get("bars", [])], "ok" if r["pass"] else "FAIL",
              " (content viewport %s, scrolled by %s px)" % (r.get("content_view"), r.get("content_offset")) if r.get("content_offset") is not None else ""))
    print("ma_contrast B4 (header actions at 1280 not narrower than at 1600): %d checks, %s" % (len(b4), "PASS" if b4_ok else "FAIL"))
    for r in b4:
        print("  B4 %s %s %r 1280:%s 1600:%s %s" % (r["label"], r["locale"], r["action"], r["width_1280"], r["width_1600"], "ok" if r["pass"] else "FAIL"))
    print("ma_contrast: pairing (capture <-> its own accessibility tree): %d captures, %d pairing errors" % (len(pngs), len(pairing)))
    for p in pairing[:20]:
        print("  PAIRING " + p)
    if pairing:
        return 2
    return 0 if not fails and b1_ok and b1_cover and b3_ok and b4_ok else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1]))
