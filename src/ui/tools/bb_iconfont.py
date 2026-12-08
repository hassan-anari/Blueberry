#!/usr/bin/env python3
"""B-UI: build CUI's icon-role font from the pinned Lucide 0.468.0 font (one shipped icon version, PH02-DEC-005).

CUI widgets draw their built-in icons (checkbox tick, select chevron, close X, search, ...) from the font set as
CUI_FONT_ICONS, addressed by the private-use code points in cui/include/cui/cui_icons.h. CUI's own embedded font is a
newer Lucide (1.x) with different code points. This tool writes a small TrueType font whose glyph outlines are copied
byte for byte from lucide-static 0.468.0 `font/lucide.ttf` (no outline is modified, re-encoded or hinted) and whose cmap
maps every CUI_ICON_* code point to the 0.468.0 glyph of the same Lucide name. CUI's embedded fonts are then disabled
(CUI_DEFAULT_FONTS=OFF), so the executable carries exactly one icon version.

Standard library only (runs on the CI toolchain's python). Deterministic: same inputs give the same bytes.
usage: bb_iconfont.py <lucide package dir> <cui_icons.h> <out.ttf> <out manifest.tsv>
"""
import hashlib
import json
import re
import struct
import sys

# Lucide renamed these between 0.468.0 and the CUI header's naming; the old name is an alias of the new one.
ALIASES = {"unlock": "lock-open", "plus-circle": "circle-plus"}


def tables(data):
    num = struct.unpack(">H", data[4:6])[0]
    out = {}
    for i in range(num):
        tag, _cs, off, ln = struct.unpack(">4sIII", data[12 + 16 * i: 28 + 16 * i])
        out[tag.decode("latin-1")] = data[off: off + ln]
    return out


def cmap_lookup(cmap):
    """code point -> glyph id from a (3,1) format 4 or (3,10) format 12 subtable."""
    n = struct.unpack(">H", cmap[2:4])[0]
    best = None
    for i in range(n):
        pid, eid, off = struct.unpack(">HHI", cmap[4 + 8 * i: 12 + 8 * i])
        fmt = struct.unpack(">H", cmap[off: off + 2])[0]
        if (pid, eid, fmt) in ((3, 10, 12), (0, 4, 12)):
            best = (off, 12)
            break
        if (pid, eid, fmt) in ((3, 1, 4), (0, 3, 4)) and best is None:
            best = (off, 4)
    if best is None:
        sys.exit("bb_iconfont: no usable cmap subtable")
    off, fmt = best
    m = {}
    if fmt == 12:
        ngroups = struct.unpack(">I", cmap[off + 12: off + 16])[0]
        for g in range(ngroups):
            s, e, gid = struct.unpack(">III", cmap[off + 16 + 12 * g: off + 28 + 12 * g])
            for c in range(s, e + 1):
                m[c] = gid + (c - s)
        return m
    segx2 = struct.unpack(">H", cmap[off + 6: off + 8])[0]
    seg = segx2 // 2
    ends = struct.unpack(">%dH" % seg, cmap[off + 14: off + 14 + segx2])
    starts = struct.unpack(">%dH" % seg, cmap[off + 16 + segx2: off + 16 + 2 * segx2])
    deltas = struct.unpack(">%dh" % seg, cmap[off + 16 + 2 * segx2: off + 16 + 3 * segx2])
    ro_at = off + 16 + 3 * segx2
    ros = struct.unpack(">%dH" % seg, cmap[ro_at: ro_at + segx2])
    for i in range(seg):
        for c in range(starts[i], ends[i] + 1):
            if c == 0xFFFF:
                continue
            if ros[i] == 0:
                gid = (c + deltas[i]) & 0xFFFF
            else:
                at = ro_at + 2 * i + ros[i] + 2 * (c - starts[i])
                gid = struct.unpack(">H", cmap[at: at + 2])[0]
                if gid:
                    gid = (gid + deltas[i]) & 0xFFFF
            if gid:
                m[c] = gid
    return m


def checksum(b):
    b = b + b"\0" * ((4 - len(b) % 4) % 4)
    return sum(struct.unpack(">%dI" % (len(b) // 4), b)) & 0xFFFFFFFF


def name_table(records):
    strs = b""
    recs = b""
    for nid, text in records:
        enc = text.encode("utf-16-be")
        recs += struct.pack(">HHHHHH", 3, 1, 0x409, nid, len(enc), len(strs))
        strs += enc
    return struct.pack(">HHH", 0, len(records), 6 + 12 * len(records)) + recs + strs


def cmap_format4(mapping):
    cps = sorted(mapping)
    segs = [(c, c, (mapping[c] - c) & 0xFFFF) for c in cps] + [(0xFFFF, 0xFFFF, 1)]
    n = len(segs)
    p2 = 1
    while p2 * 2 <= n:
        p2 *= 2
    sr, es, rs = 2 * p2, p2.bit_length() - 1, 2 * n - 2 * p2
    body = struct.pack(">%dH" % n, *[s[1] for s in segs]) + b"\0\0"
    body += struct.pack(">%dH" % n, *[s[0] for s in segs])
    body += struct.pack(">%dH" % n, *[s[2] for s in segs])
    body += struct.pack(">%dH" % n, *([0] * n))
    sub = struct.pack(">HHHHHHH", 4, 14 + len(body), 0, 2 * n, sr, es, rs) + body
    return struct.pack(">HHHHI", 0, 1, 3, 1, 12) + sub


def main():
    if len(sys.argv) != 5:
        sys.exit(__doc__)
    pkg, header, out_ttf, out_tsv = sys.argv[1:]
    pj = json.load(open(pkg + "/package.json", encoding="utf-8"))
    if pj.get("version") != "0.468.0":
        sys.exit("bb_iconfont: expected lucide-static 0.468.0, got %r" % pj.get("version"))
    src = open(pkg + "/font/lucide.ttf", "rb").read()
    info = json.load(open(pkg + "/font/info.json", encoding="utf-8"))
    t = tables(src)
    head, hhea, maxp, os2 = t["head"], t["hhea"], t["maxp"], t["OS/2"]
    loc_long = struct.unpack(">h", head[50:52])[0] == 1
    nglyphs = struct.unpack(">H", maxp[4:6])[0]
    loca = (struct.unpack(">%dI" % (nglyphs + 1), t["loca"][: 4 * (nglyphs + 1)]) if loc_long
            else [2 * v for v in struct.unpack(">%dH" % (nglyphs + 1), t["loca"][: 2 * (nglyphs + 1)])])
    nhm = struct.unpack(">H", hhea[34:36])[0]
    hmtx = t["hmtx"]

    def metric(gid):
        k = min(gid, nhm - 1)
        aw = struct.unpack(">H", hmtx[4 * k: 4 * k + 2])[0]
        lsb = struct.unpack(">h", hmtx[4 * gid + 2: 4 * gid + 4] if gid < nhm
                            else hmtx[4 * nhm + 2 * (gid - nhm): 4 * nhm + 2 * (gid - nhm) + 2])[0]
        return aw, lsb

    cmap = cmap_lookup(t["cmap"])
    icons = []
    for line in open(header, encoding="utf-8"):
        m = re.match(r'#define CUI_ICON_(\w+)\s+"((?:\\x[0-9a-fA-F]{2})+)"', line)
        if m:
            b = bytes(int(x, 16) for x in re.findall(r"\\x([0-9a-fA-F]{2})", m.group(2)))
            icons.append((m.group(1).lower().replace("_", "-"), ord(b.decode("utf-8"))))
    if not icons:
        sys.exit("bb_iconfont: no CUI_ICON_* in " + header)

    glyphs = [b""]                      # .notdef: empty
    metrics = [(1000, 0)]
    mapping, rows = {}, []
    for name, cui_cp in icons:
        lname = ALIASES.get(name, name)
        if lname not in info:
            sys.exit("bb_iconfont: CUI icon %s has no Lucide 0.468.0 glyph" % name)
        luc_cp = int(info[lname]["encodedCode"].lstrip("\\"), 16)
        gid = cmap.get(luc_cp)
        if gid is None:
            sys.exit("bb_iconfont: %s U+%04X missing from lucide.ttf cmap" % (lname, luc_cp))
        g = src[0:0] + t["glyf"][loca[gid]: loca[gid + 1]]
        if len(g) >= 2 and struct.unpack(">h", g[:2])[0] < 0:
            sys.exit("bb_iconfont: composite glyph %s not supported" % lname)
        mapping[cui_cp] = len(glyphs)
        glyphs.append(g)
        metrics.append(metric(gid))
        rows.append("%s\t%s\tU+%04X\tU+%04X\t%s" % (name, lname, cui_cp, luc_cp, hashlib.sha256(g).hexdigest()))

    glyf, loca_out = b"", []
    for g in glyphs:
        loca_out.append(len(glyf))
        glyf += g + b"\0" * ((4 - len(g) % 4) % 4)
    loca_out.append(len(glyf))
    n = len(glyphs)
    new_head = bytearray(head)
    new_head[8:12] = b"\0\0\0\0"        # checkSumAdjustment, set below
    new_head[50:52] = struct.pack(">h", 1)
    new_hhea = bytearray(hhea)
    new_hhea[34:36] = struct.pack(">H", n)
    new_maxp = bytearray(maxp)
    new_maxp[4:6] = struct.pack(">H", n)
    out_tables = {
        "OS/2": bytes(os2),
        "cmap": cmap_format4(mapping),
        "glyf": glyf,
        "head": bytes(new_head),
        "hhea": bytes(new_hhea),
        "hmtx": b"".join(struct.pack(">Hh", aw, lsb) for aw, lsb in metrics),
        "loca": struct.pack(">%dI" % len(loca_out), *loca_out),
        "maxp": bytes(new_maxp),
        "name": name_table([
            (0, "Lucide icons 0.468.0, ISC License, Copyright (c) for portions of Lucide are held by Cole Bemis "
                "2013-2022 as part of Feather (MIT). All other copyright (c) for Lucide are held by Lucide "
                "Contributors 2022."),
            (1, "Blueberry Lucide 0468"), (2, "Regular"), (3, "Blueberry Lucide 0468 CUI subset"),
            (4, "Blueberry Lucide 0468"), (5, "Version 0.468.0"), (6, "BlueberryLucide0468")]),
        "post": struct.pack(">IIhhIIIII", 0x00030000, 0, 0, 0, 0, 0, 0, 0, 0),
    }
    tags = sorted(out_tables)
    num = len(tags)
    p2 = 1
    while p2 * 2 <= num:
        p2 *= 2
    hdr = struct.pack(">IHHHH", 0x00010000, num, 16 * p2, p2.bit_length() - 1, 16 * num - 16 * p2)
    off = 12 + 16 * num
    dirs, body = b"", b""
    for tag in tags:
        d = out_tables[tag]
        dirs += struct.pack(">4sIII", tag.encode("latin-1"), checksum(d), off + len(body), len(d))
        body += d + b"\0" * ((4 - len(d) % 4) % 4)
    font = bytearray(hdr + dirs + body)
    adj = (0xB1B0AFBA - checksum(bytes(font))) & 0xFFFFFFFF
    head_off = struct.unpack(">I", dirs[16 * tags.index("head") + 8: 16 * tags.index("head") + 12])[0]
    font[head_off + 8: head_off + 12] = struct.pack(">I", adj)
    open(out_ttf, "wb").write(bytes(font))
    with open(out_tsv, "w", encoding="utf-8", newline="\n") as f:
        f.write("# cui_name\tlucide_0.468.0_name\tcui_codepoint\tlucide_codepoint\tglyf_sha256\n")
        f.write("\n".join(rows) + "\n")
        f.write("# source lucide.ttf sha256 %s; output sha256 %s; glyphs %d\n"
                % (hashlib.sha256(src).hexdigest(), hashlib.sha256(bytes(font)).hexdigest(), len(rows)))


if __name__ == "__main__":
    main()
