#!/usr/bin/env python3
"""B-UI: configure-time gate and glyph table for the committed Hugeicons icon font (standard library only).

Checks (any failure stops the build):
  - assets/ui/icons/HUGEICONS.lock: font, map and license SHA-256 match the committed files; package 4.4.0, MIT;
  - the font's cmap has a glyph for EVERY CUI_ICON_* code point in the pinned CUI header (CUI widget icons) and for
    every semantic id in the map (Blueberry code point U+F500+n, mirrored variant U+F700+n for rtl=mirror);
  - every icon name the shell uses (bb_icon / bb_status_line / bb_panel_begin / job rows / the generated sidebar
    NAV table) is a semantic id of the map: no missing glyph can reach the screen.
Writes <out.c>: the sorted name -> UTF-8 table bb_icon_glyph() reads (bb_icon_glyphs.h).
usage: bb_iconfont_check.py <icons dir> <cui_icons.h> <src/ui dir> <generated bb_ui_gen.c> <out.c>
"""
import hashlib
import os
import re
import struct
import sys

BB_BASE, BB_MIRROR_BASE = 0xF500, 0xF700


def die(msg):
    sys.exit("bb_iconfont_check: " + msg)


def sha(path):
    return hashlib.sha256(open(path, "rb").read()).hexdigest()


def cmap_of(data):
    num = struct.unpack(">H", data[4:6])[0]
    tabs = {}
    for i in range(num):
        tag, _cs, off, ln = struct.unpack(">4sIII", data[12 + 16 * i: 28 + 16 * i])
        tabs[tag.decode("latin-1")] = data[off: off + ln]
    cmap = tabs["cmap"]
    n = struct.unpack(">H", cmap[2:4])[0]
    out = {}
    for i in range(n):
        pid, eid, off = struct.unpack(">HHI", cmap[4 + 8 * i: 12 + 8 * i])
        fmt = struct.unpack(">H", cmap[off: off + 2])[0]
        if fmt != 4:
            continue
        segx2 = struct.unpack(">H", cmap[off + 6: off + 8])[0]
        seg = segx2 // 2
        ends = struct.unpack(">%dH" % seg, cmap[off + 14: off + 14 + segx2])
        starts = struct.unpack(">%dH" % seg, cmap[off + 16 + segx2: off + 16 + 2 * segx2])
        deltas = struct.unpack(">%dh" % seg, cmap[off + 16 + 2 * segx2: off + 16 + 3 * segx2])
        ro_at = off + 16 + 3 * segx2
        ros = struct.unpack(">%dH" % seg, cmap[ro_at: ro_at + segx2])
        for s in range(seg):
            for c in range(starts[s], ends[s] + 1):
                if c == 0xFFFF:
                    continue
                if ros[s] == 0:
                    gid = (c + deltas[s]) & 0xFFFF
                else:
                    at = ro_at + 2 * s + ros[s] + 2 * (c - starts[s])
                    gid = struct.unpack(">H", cmap[at: at + 2])[0]
                    gid = (gid + deltas[s]) & 0xFFFF if gid else 0
                if gid:
                    out[c] = gid
    if not out:
        die("font has no format 4 cmap")
    return out


def utf8_c(cp):
    return "".join("\\x%02x" % b for b in chr(cp).encode("utf-8"))


def main():
    if len(sys.argv) != 6:
        sys.exit(__doc__)
    icons, header, srcdir, gen_c, out_c = sys.argv[1:]
    lock = {}
    for line in open(os.path.join(icons, "HUGEICONS.lock"), encoding="utf-8"):
        if "=" in line and not line.startswith("#"):
            k, v = line.rstrip("\n").split("=", 1)
            lock[k] = v
    if lock.get("package") != "@hugeicons/core-free-icons" or lock.get("version") != "4.4.0" or lock.get("license") != "MIT":
        die("HUGEICONS.lock does not pin @hugeicons/core-free-icons 4.4.0 (MIT)")
    for key, fname in (("font_sha256", lock["font"]), ("map_sha256", lock["map"]), ("license_sha256", lock["license_file"])):
        got = sha(os.path.join(icons, fname))
        if got != lock[key]:
            die("%s sha256 %s != lock %s" % (fname, got, lock[key]))
    font = open(os.path.join(icons, lock["font"]), "rb").read()
    cmap = cmap_of(font)

    rows = []
    for line in open(os.path.join(icons, lock["map"]), encoding="utf-8"):
        line = line.rstrip("\n")
        if line and not line.startswith("#"):
            rows.append(line.split("\t"))
    names = {}
    for n, (sem, comp, rtl) in enumerate(rows):
        if BB_BASE + n not in cmap:
            die("glyph for %s (U+%04X) missing" % (sem, BB_BASE + n))
        if rtl == "mirror" and BB_MIRROR_BASE + n not in cmap:
            die("mirrored glyph for %s missing" % sem)
        names[sem] = (BB_BASE + n, BB_MIRROR_BASE + n if rtl == "mirror" else 0, comp)

    hdr = open(header, encoding="utf-8").read()
    cui = re.findall(r'#define CUI_ICON_([A-Z0-9_]+)\s+"((?:\\x[0-9a-fA-F]{2})+)"', hdr)
    if len(cui) < 100:
        die("too few CUI icons parsed from %s" % header)
    for nm, esc in cui:
        cp = ord(bytes(int(h, 16) for h in re.findall(r"\\x([0-9a-fA-F]{2})", esc)).decode("utf-8"))
        if cp not in cmap:
            die("CUI_ICON_%s (U+%04X) has no glyph" % (nm, cp))
        sem = nm.lower().replace("_", "-")
        if sem not in names or cmap[cp] != cmap[names[sem][0]]:
            die("CUI_ICON_%s is not the glyph of semantic id %s" % (nm, sem))

    used = set()
    pat = re.compile(r'\b(?:bb_icon|bb_status_line|bb_panel_begin)\s*\([^;]*?"([a-z0-9-]+)"')
    for fn in sorted(os.listdir(srcdir)):
        if fn.endswith(".c"):
            text = open(os.path.join(srcdir, fn), encoding="utf-8").read()
            for m in pat.finditer(text):
                used.add(m.group(1))
            for m in re.finditer(r'\bicon\s*=\s*"([a-z0-9-]+)"', text):   # job rows: icon = "clock"
                used.add(m.group(1))
    gen = open(gen_c, encoding="utf-8").read()
    side = re.search(r"bb_gen_sidebar\[[^\]]*\]\s*=\s*\{(.*?)\};", gen, re.S)
    if not side:
        die("sidebar table not found in %s" % gen_c)
    for m in re.finditer(r'\{\s*"[^"]*"\s*,\s*"[^"]*"\s*,\s*"([a-z0-9-]+)"', side.group(1)):
        used.add(m.group(1))
    unknown = sorted(u for u in used if u not in names)
    if unknown:
        die("icon names used by the shell but not in the map: %s" % ", ".join(unknown))

    with open(out_c, "w", encoding="utf-8", newline="\n") as o:
        o.write("/* Generated by src/ui/tools/bb_iconfont_check.py from assets/ui/icons (Hugeicons 4.4.0, MIT). */\n")
        o.write('#include "bb_icon_glyphs.h"\n')
        o.write("const bb_icon_glyph_def bb_icon_glyphs[] = {\n")
        for sem in sorted(names):
            cp, mcp, comp = names[sem]
            o.write('    { "%s", "%s", %s },   /* %sIcon */\n' % (sem, utf8_c(cp), '"%s"' % utf8_c(mcp) if mcp else "NULL", comp))
        o.write("};\nconst int bb_icon_glyph_count = %d;\n" % len(names))
        o.write('const char bb_icon_font_sha256[] = "%s";\n' % lock["font_sha256"])
    print("bb_iconfont_check: font %s ok, %d semantic ids, %d CUI icons, %d names used by the shell"
          % (lock["font_sha256"][:12], len(names), len(cui), len(used)))


if __name__ == "__main__":
    main()
