#!/usr/bin/env python3
"""B-UI: build Blueberry's icon font from Hugeicons Stroke Rounded (free) - one icon set for the whole executable.

Owner decision 2026-12-08: Hugeicons Stroke Rounded Free supersedes Lucide 0.468.0. Input is the pinned npm package
@hugeicons/core-free-icons 4.4.0 (MIT; tarball SHA-256 in assets/ui/icons/HUGEICONS.lock) - every icon there is a
24 x 24 Stroke Rounded drawing (stroke width 1.5, round caps/joins as each element declares). This tool:
  1. reads assets/ui/icons/hugeicons-map.tsv (semantic id -> Hugeicons component, rtl policy);
  2. converts each element's stroke to an outline exactly as SVG defines it (width, caps, joins, miter limit 4) with
     picosvg + skia-pathops, unions everything into one nonzero outline, and converts cubic curves to TrueType
     quadratics (cu2qu, max error 0.5 font units = 0.012 px at 24 px);
  3. writes a TrueType font (1000 units/em, ascent 1000, descent 0: the same box CUI's icon role was built for, so
     icon sizes and positions are unchanged) where
       - every CUI_ICON_* code point of cui/include/cui/cui_icons.h maps to its Hugeicons glyph (CUI widgets);
       - every semantic id also gets a Blueberry code point (U+F500 + n) that CUI never swaps for RTL, and every
         rtl=mirror id a mirrored variant (U+F700 + n) - the shell picks physical glyphs itself (bb_icon_dir.c);
  4. writes the manifest (assets/ui/icons/hugeicons-glyphs.tsv): code points, source module and its SHA-256, glyph
     outline SHA-256, and the font SHA-256.
Deterministic: same inputs and tool versions give the same bytes (fixed timestamps, sorted tables). The font is
committed (assets/ui/icons/), the build verifies it (bb_iconfont_check.py) and embeds it; nothing is downloaded at
run time and no SVG renderer ships. Tool versions used: see HUGEICONS.lock.
usage: bb_hugeicons_font.py <hugeicons package dir> <cui_icons.h> <map.tsv> <out.ttf> <out manifest.tsv>
"""
import hashlib
import json
import re
import sys

import pathops
from fontTools.fontBuilder import FontBuilder
from fontTools.pens.cu2quPen import Cu2QuPen
from fontTools.pens.transformPen import TransformPen
from fontTools.pens.ttGlyphPen import TTGlyphPen
from fontTools.pens.recordingPen import RecordingPen
from fontTools.svgLib.path import parse_path
from picosvg.svg import SVG

UPM = 1000
SCALE = UPM / 24.0
BB_BASE, BB_MIRROR_BASE = 0xF500, 0xF700
CAMEL = re.compile(r"([a-z])([A-Z])")
ELEM = re.compile(r'\[\s*"(\w+)"\s*,\s*\{(.*?)\}\s*\]', re.S)
ATTR = re.compile(r'(\w+)\s*:\s*"([^"]*)"')


def die(msg):
    sys.exit("bb_hugeicons_font: " + msg)


def svg_for(js_text, name):
    els = ELEM.findall(js_text)
    if not els:
        die("no elements in %s" % name)
    parts = []
    for tag, body in els:
        attrs = dict(ATTR.findall(body))
        attrs.pop("key", None)
        if attrs.get("opacity") not in (None, "1"):
            die("%s has a partially transparent element (not Stroke Rounded)" % name)
        out = []
        for k, v in sorted(attrs.items()):
            k = CAMEL.sub(lambda m: m.group(1) + "-" + m.group(2).lower(), k)
            if v == "currentColor":
                v = "black"
            out.append('%s="%s"' % (k, v))
        if "fill" not in attrs:
            out.append('fill="none"')
        parts.append("<%s %s/>" % (tag, " ".join(out)))
    return ('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" width="24" height="24">%s</svg>'
            % "".join(parts))


def outline(svg_text, mirror):
    pico = SVG.fromstring(svg_text).topicosvg()
    path = pathops.Path()
    for shape in pico.shapes():
        p = pathops.Path()
        parse_path(shape.d, p.getPen())
        path = pathops.op(path, p, pathops.PathOp.UNION, fix_winding=True)
    path.simplify(fix_winding=True)
    rec = RecordingPen()
    if mirror:   # x -> 24 - x, y down -> font y up
        t = (-SCALE, 0, 0, -SCALE, UPM, UPM)
    else:
        t = (SCALE, 0, 0, -SCALE, 0, UPM)
    path.draw(TransformPen(rec, t))
    return rec


def glyph_from(rec):
    tt = TTGlyphPen(None)
    pen = Cu2QuPen(tt, max_err=0.5, reverse_direction=True)
    rec.replay(pen)
    g = tt.glyph()
    return g


def cui_codepoints(header):
    cps = {}
    for m in re.finditer(r'#define CUI_ICON_([A-Z0-9_]+)\s+"((?:\\x[0-9a-fA-F]{2})+)"', open(header, encoding="utf-8").read()):
        name = m.group(1).lower().replace("_", "-")
        b = bytes(int(h, 16) for h in re.findall(r"\\x([0-9a-fA-F]{2})", m.group(2)))
        s = b.decode("utf-8")
        if len(s) != 1:
            die("CUI icon %s is not one code point" % name)
        cps[name] = ord(s)
    return cps


def main():
    if len(sys.argv) != 6:
        sys.exit(__doc__)
    pkg, header, map_path, out_ttf, out_tsv = sys.argv[1:]
    pj = json.load(open(pkg + "/package.json", encoding="utf-8"))
    if pj.get("name") != "@hugeicons/core-free-icons" or pj.get("version") != "4.4.0" or pj.get("license") != "MIT":
        die("expected @hugeicons/core-free-icons 4.4.0 (MIT), got %r %r %r" % (pj.get("name"), pj.get("version"), pj.get("license")))
    rows = []
    for line in open(map_path, encoding="utf-8"):
        line = line.rstrip("\n")
        if not line or line.startswith("#"):
            continue
        sem, comp, rtl = line.split("\t")
        if rtl not in ("mirror", "fixed"):
            die("bad rtl policy for %s" % sem)
        rows.append((sem, comp, rtl))
    sems = [r[0] for r in rows]
    if len(set(sems)) != len(sems):
        die("duplicate semantic id")
    cui = cui_codepoints(header)
    missing = sorted(set(cui) - set(sems))
    if missing:
        die("CUI icons without a Hugeicons glyph: %s" % ", ".join(missing))

    glyph_order = [".notdef"]
    glyphs = {".notdef": TTGlyphPen(None).glyph()}
    metrics = {".notdef": (UPM, 0)}
    cmap = {}
    manifest = []
    for n, (sem, comp, rtl) in enumerate(rows):
        js_path = "%s/dist/esm/%sIcon.js" % (pkg, comp)
        try:
            js = open(js_path, "rb").read()
        except OSError:
            die("Hugeicons component %s (for %s) not in the package" % (comp, sem))
        svg = svg_for(js.decode("utf-8"), comp)
        for variant in (0, 1):
            if variant and rtl != "mirror":
                continue
            gname = "%s%s" % (sem.replace("-", "_"), ".rtl" if variant else "")
            g = glyph_from(outline(svg, variant))
            glyph_order.append(gname)
            glyphs[gname] = g
            metrics[gname] = (UPM, 0)
            bb_cp = (BB_MIRROR_BASE if variant else BB_BASE) + n
            cmap[bb_cp] = gname
            cps = ["U+%04X" % bb_cp]
            if not variant and sem in cui:
                cmap[cui[sem]] = gname
                cps.insert(0, "U+%04X" % cui[sem])
            manifest.append((sem + (" (rtl)" if variant else ""), comp + "Icon", ",".join(cps), rtl if not variant else "mirrored",
                             "dist/esm/%sIcon.js" % comp, hashlib.sha256(js).hexdigest(), gname))

    fb = FontBuilder(UPM, isTTF=True)
    fb.setupGlyphOrder(glyph_order)
    fb.setupCharacterMap(cmap)
    fb.setupGlyf(glyphs)
    fb.setupHorizontalMetrics(metrics)
    fb.setupHorizontalHeader(ascent=UPM, descent=0)
    fb.setupNameTable({"familyName": "Blueberry Hugeicons SR", "styleName": "Regular",
                       "copyright": "Hugeicons (MIT License) - @hugeicons/core-free-icons 4.4.0, Stroke Rounded",
                       "version": "Version 4.400", "uniqueFontIdentifier": "Blueberry-Hugeicons-SR-4.4.0",
                       "licenseDescription": "MIT License, see LICENSE-Hugeicons-MIT.txt"})
    fb.setupOS2(sTypoAscender=UPM, sTypoDescender=0, usWinAscent=UPM, usWinDescent=0, achVendID="BBUI")
    fb.setupPost()
    fb.font["head"].created = fb.font["head"].modified = 3786998400   # fixed: 2024-01-01, deterministic bytes
    fb.save(out_ttf)
    data = open(out_ttf, "rb").read()
    from fontTools.ttLib import TTFont
    f = TTFont(out_ttf)
    with open(out_tsv, "w", encoding="utf-8", newline="\n") as o:
        o.write("# Blueberry-Hugeicons-SR.ttf glyph manifest (generated by src/ui/tools/bb_hugeicons_font.py)\n")
        o.write("# source @hugeicons/core-free-icons 4.4.0 (MIT), Stroke Rounded; font sha256 %s; glyphs %d; "
                "semantic ids %d; CUI code points %d\n" % (hashlib.sha256(data).hexdigest(), len(glyph_order) - 1,
                                                           len(rows), len(cui)))
        o.write("# semantic\thugeicons_component\tcode_points\trtl\tsource_module\tsource_sha256\tglyf_sha256\n")
        for sem, comp, cps, rtl, src, sha, gname in manifest:
            gl = f["glyf"][gname]
            gbytes = gl.compile(f["glyf"]) if hasattr(gl, "compile") else b""
            o.write("%s\t%s\t%s\t%s\t%s\t%s\t%s\n" % (sem, comp, cps, rtl, src, sha, hashlib.sha256(gbytes).hexdigest()))
    print("bb_hugeicons_font: %d glyphs, %d bytes, sha256 %s" % (len(glyph_order) - 1, len(data), hashlib.sha256(data).hexdigest()))


if __name__ == "__main__":
    main()
