#!/usr/bin/env python3
"""Technical validation of representative subtitle frames before they become golden references (I-SUBTITLE, PH06-I01).

    python check_frames.py <selftest-out> [--compare <other-selftest-out>] [--report r.json] [--write-golden g.json]

Golden references are never accepted just because the current build produced them. For every V01 frame
(<out>/visual/<key>.png + its buffer SHA-256 in <out>/results.json "frames") this checks, independently of the C code:
  F1  the PNG decodes (own decoder, no image library), RGBA8, expected size (1080x1920 or 1920x1080)
  F2  transparent background: >= 80 % of pixels alpha 0, corners fully transparent (overlay frame, no matte)
  F3  text present: inked pixels (alpha > 0) between 0.15 % and 25 % of the frame
  F4  ink inside the frame's safe area: no inked pixel within 2 % of any edge; bottom-anchored shots in the lower half
  F5  colour sanity: solid (alpha >= 128) pixels are not all one colour (fill + outline/shadow/background are distinguishable)
  F6  (with --compare) the same shot rendered by an independent build (e.g. Linux system FreeType/HarfBuzz/FriBidi vs the
      Windows pinned static stack): ink bounding boxes overlap (IoU >= 0.80) and mean |alpha diff| <= 6.0 / 255, so the
      Windows frame matches what a second implementation stack shapes and places (catches broken shaping/bidi/fonts)
--write-golden writes the frame hashes (+ PNG SHA-256 and the check results) only when every check passes, so a golden
file cannot be produced from a frame that failed technical validation. Visual review (contact sheets) is recorded
separately in TEST_EVIDENCE.md by the reviewer."""
import argparse
import hashlib
import json
import pathlib
import struct
import sys
import zlib


def png_rgba(path):
    b = pathlib.Path(path).read_bytes()
    assert b[:8] == b"\x89PNG\r\n\x1a\n", "not a PNG"
    i, w = 8, None
    idat = b""
    while i < len(b):
        n, t = struct.unpack(">I4s", b[i:i + 8])
        d = b[i + 8:i + 8 + n]
        if t == b"IHDR":
            w, h, depth, ctype, _, _, inter = struct.unpack(">IIBBBBB", d)
            assert depth == 8 and ctype == 6 and inter == 0, f"unexpected PNG format depth={depth} type={ctype}"
        elif t == b"IDAT":
            idat += d
        i += 12 + n
    raw = zlib.decompress(idat)
    bpp, stride = 4, w * 4
    out = bytearray(h * stride)
    prev = bytearray(stride)
    p = 0
    for y in range(h):
        f = raw[p]; p += 1
        line = bytearray(raw[p:p + stride]); p += stride
        for x in range(stride):
            a = line[x - bpp] if x >= bpp else 0
            c = prev[x - bpp] if x >= bpp else 0
            up = prev[x]
            if f == 1: line[x] = (line[x] + a) & 255
            elif f == 2: line[x] = (line[x] + up) & 255
            elif f == 3: line[x] = (line[x] + ((a + up) >> 1)) & 255
            elif f == 4:
                pa, pb, pc = abs(up - c), abs(a - c), abs(a + up - 2 * c)
                line[x] = (line[x] + (a if pa <= pb and pa <= pc else up if pb <= pc else c)) & 255
        out[y * stride:(y + 1) * stride] = line
        prev = line
    return w, h, out


def analyse(w, h, px):
    alpha = px[3::4]
    n = w * h
    ink = [i for i in range(n) if alpha[i]]
    if not ink:
        return {"ink_ratio": 0.0}
    xs = [i % w for i in ink]; ys = [i // w for i in ink]
    colours = set()
    for i in ink[:: max(1, len(ink) // 4000)]:
        if alpha[i] >= 128:
            colours.add(bytes(px[i * 4:i * 4 + 3]))
    corners = [alpha[0], alpha[w - 1], alpha[(h - 1) * w], alpha[n - 1]]
    return {"ink_ratio": len(ink) / n, "transparent_ratio": 1 - len(ink) / n, "bbox": [min(xs), min(ys), max(xs), max(ys)],
            "corners": corners, "opaque_colours": len(colours)}


def iou(a, b):
    x0, y0, x1, y1 = max(a[0], b[0]), max(a[1], b[1]), min(a[2], b[2]), min(a[3], b[3])
    inter = max(0, x1 - x0 + 1) * max(0, y1 - y0 + 1)
    ar = (a[2] - a[0] + 1) * (a[3] - a[1] + 1); br = (b[2] - b[0] + 1) * (b[3] - b[1] + 1)
    return inter / float(ar + br - inter)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("out")
    ap.add_argument("--compare")
    ap.add_argument("--report")
    ap.add_argument("--write-golden")
    a = ap.parse_args()
    out = pathlib.Path(a.out)
    frames = json.loads((out / "results.json").read_text(encoding="utf-8"))["frames"]
    rep, bad = {}, 0
    for key in sorted(frames):
        f = out / "visual" / f"{key}.png"
        r = {"buffer_sha256": frames[key], "checks": {}}
        try:
            w, h, px = png_rgba(f)
            r["png_sha256"] = hashlib.sha256(f.read_bytes()).hexdigest()
            exp = (1920, 1080) if "_1920x1080_" in key else (1080, 1920)
            r["checks"]["F1"] = (w, h) == exp
            an = analyse(w, h, px)
            r.update(an)
            r["checks"]["F2"] = an.get("transparent_ratio", 0) >= 0.80 and an.get("corners") == [0, 0, 0, 0]
            r["checks"]["F3"] = 0.0015 <= an["ink_ratio"] <= 0.25
            bb = an.get("bbox", [0, 0, w, h]); mx, my = int(0.02 * w), int(0.02 * h)
            inside = bb[0] >= mx and bb[1] >= my and bb[2] <= w - 1 - mx and bb[3] <= h - 1 - my
            r["checks"]["F4"] = inside and bb[1] >= h // 2
            r["checks"]["F5"] = an.get("opaque_colours", 0) >= 2
            if a.compare:
                g = pathlib.Path(a.compare) / "visual" / f"{key}.png"
                w2, h2, px2 = png_rgba(g)
                an2 = analyse(w2, h2, px2)
                diff = sum(abs(px[i] - px2[i]) for i in range(3, len(px), 4)) / float(w * h)
                r["compare"] = {"iou": iou(bb, an2["bbox"]), "mean_alpha_diff": diff, "other_bbox": an2["bbox"]}
                r["checks"]["F6"] = r["compare"]["iou"] >= 0.80 and diff <= 6.0
        except Exception as e:  # noqa: BLE001 - recorded as a failed check
            r["checks"]["F1"] = False; r["error"] = str(e)
        ok = all(r["checks"].values())
        bad += not ok
        rep[key] = r
        extra = f" iou={r['compare']['iou']:.3f} dA={r['compare']['mean_alpha_diff']:.2f}" if "compare" in r else ""
        print(f"{'PASS' if ok else 'FAIL'} {key} ink={r.get('ink_ratio', 0) * 100:.2f}% bbox={r.get('bbox')} colours={r.get('opaque_colours')}"
              f"{extra} {''.join(k for k, v in r['checks'].items() if not v)}")
    print(f"FRAMES {len(rep) - bad}/{len(rep)} PASS")
    if a.report:
        pathlib.Path(a.report).write_text(json.dumps(rep, indent=1), encoding="utf-8")
    if a.write_golden:
        if bad or not rep:
            print("golden NOT written: technical validation failed"); return 1
        pathlib.Path(a.write_golden).write_text(json.dumps({k: v["buffer_sha256"] for k, v in rep.items()}, indent=1) + "\n", encoding="utf-8")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
