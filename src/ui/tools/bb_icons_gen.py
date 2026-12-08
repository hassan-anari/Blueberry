#!/usr/bin/env python3
"""Lucide icons -> native vector stroke tables (owner: B-UI).

usage: bb_icons_gen.py <lucide-static-0.468.0 dir> <icons.txt> <out.c>

Source: lucide-static 0.468.0 (lock BB_LUCIDE_URL/SHA256, ISC; PH02-DEC-005: the approved 272-icon design subset is
byte-identical to this release). Each SVG (24x24 viewBox, stroke icons) is flattened at build time into polylines in
icon units; the shell strokes them with CUI's polyline renderer at 1.75 px (COMPONENT_SPECIFICATIONS "Lucide, stroke
1.75"). No SVG renderer, font tool or new dependency ships. Directional icons are marked so RTL mirrors them
(COMPONENT_SPECIFICATIONS: chevrons/arrows/send/undo mirror; media/time icons do not).
"""
import math
import os
import re
import sys
import xml.etree.ElementTree as ET

SRC, LIST, OUT = sys.argv[1], sys.argv[2], sys.argv[3]
FLIP = {"chevron-right", "chevron-left", "arrow-right", "arrow-left", "chevrons-left", "chevrons-right",
        "corner-down-right", "reply", "send", "log-out", "undo-2", "redo-2", "list-indent-increase", "move-right",
        "panel-right-close"}
NUM = re.compile(r"[-+]?(?:\d+\.\d*|\.\d+|\d+)(?:[eE][-+]?\d+)?")


def die(m):
    sys.stderr.write("bb_icons_gen: ERROR: " + m + "\n")
    sys.exit(1)


def cubic(p0, p1, p2, p3, n=10):
    out = []
    for i in range(1, n + 1):
        t = i / n
        a = (1 - t) ** 3
        b = 3 * (1 - t) ** 2 * t
        c = 3 * (1 - t) * t * t
        d = t ** 3
        out.append((a * p0[0] + b * p1[0] + c * p2[0] + d * p3[0], a * p0[1] + b * p1[1] + c * p2[1] + d * p3[1]))
    return out


def quad(p0, p1, p2, n=8):
    out = []
    for i in range(1, n + 1):
        t = i / n
        out.append(((1 - t) ** 2 * p0[0] + 2 * (1 - t) * t * p1[0] + t * t * p2[0],
                    (1 - t) ** 2 * p0[1] + 2 * (1 - t) * t * p1[1] + t * t * p2[1]))
    return out


def arc(p0, rx, ry, phi, large, sweep, p1):
    """SVG endpoint arc -> points (W3C SVG 1.1 F.6.5 conversion)."""
    if p0 == p1:
        return []
    if rx == 0 or ry == 0:
        return [p1]
    rx, ry = abs(rx), abs(ry)
    cp, sp = math.cos(math.radians(phi)), math.sin(math.radians(phi))
    dx, dy = (p0[0] - p1[0]) / 2, (p0[1] - p1[1]) / 2
    x1 = cp * dx + sp * dy
    y1 = -sp * dx + cp * dy
    lam = (x1 * x1) / (rx * rx) + (y1 * y1) / (ry * ry)
    if lam > 1:
        s = math.sqrt(lam)
        rx, ry = rx * s, ry * s
    num = rx * rx * ry * ry - rx * rx * y1 * y1 - ry * ry * x1 * x1
    den = rx * rx * y1 * y1 + ry * ry * x1 * x1
    co = math.sqrt(max(0.0, num / den)) if den else 0.0
    if large == sweep:
        co = -co
    cx1, cy1 = co * rx * y1 / ry, -co * ry * x1 / rx
    cx = cp * cx1 - sp * cy1 + (p0[0] + p1[0]) / 2
    cy = sp * cx1 + cp * cy1 + (p0[1] + p1[1]) / 2

    def ang(u, v):
        a = math.atan2(u[0] * v[1] - u[1] * v[0], u[0] * v[0] + u[1] * v[1])
        return a
    t1 = ang((1, 0), ((x1 - cx1) / rx, (y1 - cy1) / ry))
    dt = ang(((x1 - cx1) / rx, (y1 - cy1) / ry), ((-x1 - cx1) / rx, (-y1 - cy1) / ry))
    if not sweep and dt > 0:
        dt -= 2 * math.pi
    elif sweep and dt < 0:
        dt += 2 * math.pi
    n = max(4, int(abs(dt) * max(rx, ry) * 2.2))
    n = min(n, 48)
    out = []
    for i in range(1, n + 1):
        t = t1 + dt * i / n
        x, y = rx * math.cos(t), ry * math.sin(t)
        out.append((cp * x - sp * y + cx, sp * x + cp * y + cy))
    out[-1] = p1
    return out


def path_strokes(d):
    toks = re.findall(r"[A-Za-z]|" + NUM.pattern, d)
    i, cmd = 0, None
    cur, start = (0.0, 0.0), (0.0, 0.0)
    last_c = None
    strokes, pts = [], []

    def flush(closed=False):
        nonlocal pts
        if len(pts) > 1:
            strokes.append((pts, closed))
        pts = []

    def num():
        nonlocal i
        v = float(toks[i])
        i += 1
        return v
    while i < len(toks):
        if re.match(r"[A-Za-z]", toks[i]):
            cmd = toks[i]
            i += 1
            if cmd in "Zz":
                if pts and pts[0] != pts[-1]:
                    pts.append(pts[0])
                flush(True)
                cur = start
                pts = [cur]
                last_c = None
                continue
        rel = cmd.islower()
        C = cmd.upper()
        ox, oy = (cur if rel else (0.0, 0.0))
        if C == "M":
            flush()
            cur = (num() + ox, num() + oy)
            start = cur
            pts = [cur]
            cmd = "l" if rel else "L"
            last_c = None
        elif C == "L":
            cur = (num() + ox, num() + oy)
            pts.append(cur)
            last_c = None
        elif C == "H":
            cur = (num() + (cur[0] if rel else 0), cur[1])
            pts.append(cur)
            last_c = None
        elif C == "V":
            cur = (cur[0], num() + (cur[1] if rel else 0))
            pts.append(cur)
            last_c = None
        elif C == "C":
            p1 = (num() + ox, num() + oy); p2 = (num() + ox, num() + oy); p3 = (num() + ox, num() + oy)
            pts += cubic(cur, p1, p2, p3)
            last_c, cur = p2, p3
        elif C == "S":
            p1 = (2 * cur[0] - last_c[0], 2 * cur[1] - last_c[1]) if last_c else cur
            p2 = (num() + ox, num() + oy); p3 = (num() + ox, num() + oy)
            pts += cubic(cur, p1, p2, p3)
            last_c, cur = p2, p3
        elif C == "Q":
            p1 = (num() + ox, num() + oy); p2 = (num() + ox, num() + oy)
            pts += quad(cur, p1, p2)
            last_c, cur = None, p2
        elif C == "A":
            rx, ry, phi = num(), num(), num()
            large, sweep = int(num()), int(num())
            p1 = (num() + ox, num() + oy)
            pts += arc(cur, rx, ry, phi, large, sweep, p1)
            cur, last_c = p1, None
        else:
            die("unsupported path command " + cmd)
        if not pts:
            pts = [cur]
    flush()
    return strokes


def ellipse(cx, cy, rx, ry):
    n = max(12, int(max(rx, ry) * 5))
    pts = [(cx + rx * math.cos(2 * math.pi * k / n), cy + ry * math.sin(2 * math.pi * k / n)) for k in range(n)]
    return [(pts, True)]


def rect(x, y, w, h, rx, ry):
    if not rx and not ry:
        return [([(x, y), (x + w, y), (x + w, y + h), (x, y + h)], True)]
    rx = rx or ry
    ry = ry or rx
    rx, ry = min(rx, w / 2), min(ry, h / 2)
    d = "M%g %gH%gA%g %g 0 0 1 %g %gV%gA%g %g 0 0 1 %g %gH%gA%g %g 0 0 1 %g %gV%gA%g %g 0 0 1 %g %gZ" % (
        x + rx, y, x + w - rx, rx, ry, x + w, y + ry, y + h - ry, rx, ry, x + w - rx, y + h, x + rx, rx, ry, x, y + h - ry,
        y + ry, rx, ry, x + rx, y)
    return path_strokes(d)


def icon(name):
    path = os.path.join(SRC, "icons", name + ".svg")
    if not os.path.exists(path):
        die("icon %s missing in lucide-static" % name)
    root = ET.fromstring(open(path, encoding="utf-8").read())
    if root.get("viewBox") != "0 0 24 24":
        die(name + ": unexpected viewBox")
    strokes = []
    for el in root:
        tag = el.tag.split("}")[-1]
        g = lambda k, dv=0.0: float(el.get(k, dv))
        if tag == "path":
            strokes += path_strokes(el.get("d"))
        elif tag == "circle":
            strokes += ellipse(g("cx"), g("cy"), g("r"), g("r"))
        elif tag == "ellipse":
            strokes += ellipse(g("cx"), g("cy"), g("rx"), g("ry"))
        elif tag == "line":
            strokes.append(([(g("x1"), g("y1")), (g("x2"), g("y2"))], False))
        elif tag in ("polyline", "polygon"):
            v = [float(x) for x in NUM.findall(el.get("points"))]
            strokes.append((list(zip(v[0::2], v[1::2])), tag == "polygon"))
        elif tag == "rect":
            strokes += rect(g("x"), g("y"), g("width"), g("height"), g("rx"), g("ry"))
        else:
            die("%s: unsupported element %s" % (name, tag))
    return strokes


names = [l.strip() for l in open(LIST, encoding="utf-8") if l.strip() and not l.startswith("#")]
if len(set(names)) != len(names):
    die("duplicate icon names")
names = sorted(names)
P, S, I = [], [], []
for n in names:
    first = len(S)
    for pts, closed in icon(n):
        # drop consecutive duplicates
        q = [pts[0]]
        for p in pts[1:]:
            if abs(p[0] - q[-1][0]) > 1e-4 or abs(p[1] - q[-1][1]) > 1e-4:
                q.append(p)
        if closed and len(q) > 2 and abs(q[0][0] - q[-1][0]) < 1e-4 and abs(q[0][1] - q[-1][1]) < 1e-4:
            q.pop()
        if len(q) < 2:
            # a dot: lucide draws zero-length paths with round caps; keep a tiny segment
            q = [pts[0], (pts[0][0] + 0.01, pts[0][1])]
        S.append((len(P), len(q), 1 if closed else 0))
        P.extend(q)
    I.append((n, first, len(S) - first, 1 if n in FLIP else 0))
L = ["/* GENERATED by src/ui/tools/bb_icons_gen.py from lucide-static 0.468.0 (ISC) - do not edit. */",
     '#include "bb_icons.h"',
     "static const float bb_icon_pts[%d][2] = {" % len(P)]
for i in range(0, len(P), 6):
    L.append("    " + " ".join("{%.3ff,%.3ff}," % p for p in P[i:i + 6]))
L.append("};")
L.append("static const bb_icon_stroke bb_icon_strokes[%d] = {" % len(S))
for s in S:
    L.append("    { %d, %d, %d }," % s)
L.append("};")
L.append("const bb_icon_def bb_icons[BB_ICON_COUNT_MAX] = {")
for n, f, c, fl in I:
    L.append('    { "%s", %d, %d, %d },' % (n, f, c, fl))
L.append("};")
L.append("const int bb_icon_count = %d;" % len(I))
L.append("const float (*const bb_icon_points)[2] = bb_icon_pts;")
L.append("const bb_icon_stroke *const bb_icon_stroke_table = bb_icon_strokes;")
if len(I) > 128:
    die("raise BB_ICON_COUNT_MAX")
data = ("\n".join(L) + "\n").encode()
if not os.path.exists(OUT) or open(OUT, "rb").read() != data:
    open(OUT, "wb").write(data)
