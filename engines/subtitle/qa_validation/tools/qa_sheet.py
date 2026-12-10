"""PH06-I-QA01 (QA-owned): contact sheets for the visual Persian-typography review (stdlib only).

  qa_sheet.py OUT_PNG COLS TILE_W PNG [PNG ...]
Each frame is cropped to its ink bounding box (+ margin), composited over a grey/white checkerboard (so transparency,
outline and shadow are visible) and scaled to TILE_W (nearest neighbour, never up-scaled beyond 2x). Tiles are labelled
by order; the label index -> file list is printed and written beside the sheet as <OUT_PNG>.txt.
"""
import os
import struct
import sys
import zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qa_png import read_png  # noqa: E402


def write_png(path, w, h, rgb):
    raw = bytearray()
    for y in range(h):
        raw.append(0)
        raw += rgb[y * w * 3:(y + 1) * w * 3]

    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(bytes(raw), 6)) + chunk(b"IEND", b""))


def tile(path, tw, th):
    w, h, ch, px, _ = read_png(open(path, "rb").read())
    x0, y0, x1, y1 = w, h, -1, -1
    for y in range(h):
        row = px[y * w * ch + 3:(y + 1) * w * ch:ch]
        if any(row):
            y0 = min(y0, y); y1 = max(y1, y)
            xs = [i for i, a in enumerate(row) if a]
            x0 = min(x0, xs[0]); x1 = max(x1, xs[-1])
    if x1 < 0:
        x0, y0, x1, y1 = 0, 0, w - 1, h - 1
    m = 12
    x0, y0, x1, y1 = max(0, x0 - m), max(0, y0 - m), min(w - 1, x1 + m), min(h - 1, y1 + m)
    cw, chh = x1 - x0 + 1, y1 - y0 + 1
    s = min(tw / cw, th / chh, 2.0)
    out = bytearray(tw * th * 3)
    for ty in range(th):
        for tx in range(tw):
            sx, sy = int(tx / s) + x0, int(ty / s) + y0
            bg = 200 if ((tx // 8) + (ty // 8)) % 2 else 235
            o = (ty * tw + tx) * 3
            if sx <= x1 and sy <= y1:
                i = (sy * w + sx) * ch
                a = px[i + 3] / 255.0
                for k in range(3):
                    out[o + k] = int(px[i + k] * a + bg * (1 - a) + 0.5)
            else:
                out[o] = out[o + 1] = out[o + 2] = 120
    return out


def main():
    dst, cols, tw = sys.argv[1], int(sys.argv[2]), int(sys.argv[3])
    files = [f for f in sys.argv[4:] if os.path.exists(f)]
    th = tw // 3
    rows = (len(files) + cols - 1) // cols
    W, H = cols * (tw + 4) + 4, rows * (th + 4) + 4
    canvas = bytearray([40] * (W * H * 3))
    for n, f in enumerate(files):
        t = tile(f, tw, th)
        ox, oy = 4 + (n % cols) * (tw + 4), 4 + (n // cols) * (th + 4)
        for y in range(th):
            canvas[((oy + y) * W + ox) * 3:((oy + y) * W + ox + tw) * 3] = t[y * tw * 3:(y + 1) * tw * 3]
    write_png(dst, W, H, canvas)
    with open(dst + ".txt", "w", encoding="utf-8") as f:
        for n, p in enumerate(files):
            f.write("%d row %d col %d  %s\n" % (n, n // cols, n % cols, os.path.basename(p)))
    print("sheet", dst, len(files), "tiles")


if __name__ == "__main__":
    main()
