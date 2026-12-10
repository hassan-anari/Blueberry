#!/usr/bin/env python3
"""PH05-M02 image check (pure Python, no dependencies): decodes 8-bit non-interlaced PNGs (as stb_image_write emits) and
counts placeholder-magenta pixels (the engine draws a missing asset as a magenta block, bb3d_render.c).

    png_stats.py a.png [b.png ...]                                  -> per image: size, sha256, magenta pixels, mean RGB
    png_stats.py --expect-no-placeholder a.png ... --expect-placeholder c.png ...   -> exit 1 unless every expectation holds
"""
import hashlib, struct, sys, zlib


def decode(path):
    b = open(path, "rb").read()
    if b[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError("not a PNG")
    i, idat, w = 8, b"", None
    while i < len(b):
        n, t = struct.unpack(">I4s", b[i:i + 8]); d = b[i + 8:i + 8 + n]; i += 12 + n
        if t == b"IHDR":
            w, h, depth, ctype, _, _, inter = struct.unpack(">IIBBBBB", d)
            if depth != 8 or inter or ctype not in (2, 6):
                raise ValueError("unsupported PNG")
            bpp = 4 if ctype == 6 else 3
        elif t == b"IDAT":
            idat += d
    raw = zlib.decompress(idat); stride = w * bpp; out = bytearray(h * stride); prev = bytearray(stride); p = 0
    for y in range(h):
        f = raw[p]; line = bytearray(raw[p + 1:p + 1 + stride]); p += 1 + stride
        for x in range(stride):
            a = line[x - bpp] if x >= bpp else 0; c = prev[x - bpp] if x >= bpp else 0; up = prev[x]
            if f == 1: line[x] = (line[x] + a) & 255
            elif f == 2: line[x] = (line[x] + up) & 255
            elif f == 3: line[x] = (line[x] + ((a + up) >> 1)) & 255
            elif f == 4:
                pa, pb, pc = abs(up - c), abs(a - c), abs(a + up - 2 * c)
                line[x] = (line[x] + (a if pa <= pb and pa <= pc else up if pb <= pc else c)) & 255
        out[y * stride:(y + 1) * stride] = line; prev = line
    return w, h, bpp, out


def stats(path):
    w, h, bpp, px = decode(path)
    mag, sr, sg, sb, n = 0, 0, 0, 0, w * h
    for k in range(0, len(px), bpp):
        r, g, bl = px[k], px[k + 1], px[k + 2]
        sr += r; sg += g; sb += bl
        if r > 120 and bl > 120 and g < 60 and abs(r - bl) < 50:
            mag += 1
    return {"path": path, "w": w, "h": h, "sha256": hashlib.sha256(open(path, "rb").read()).hexdigest(), "magenta": mag,
            "mean": (round(sr / n, 1), round(sg / n, 1), round(sb / n, 1))}


def main():
    args, mode, ok = sys.argv[1:], None, True
    for a in args:
        if a in ("--expect-no-placeholder", "--expect-placeholder"):
            mode = a; continue
        s = stats(a)
        verdict = ""
        if mode == "--expect-no-placeholder":
            good = s["magenta"] == 0; ok &= good; verdict = "PASS no placeholder pixels" if good else "FAIL placeholder pixels present"
        elif mode == "--expect-placeholder":
            good = s["magenta"] > 50; ok &= good; verdict = "PASS placeholder visible" if good else "FAIL no placeholder visible"
        print(f"{s['path']}: {s['w']}x{s['h']} sha256 {s['sha256'][:16]} magenta {s['magenta']} mean RGB {s['mean']} {verdict}")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
