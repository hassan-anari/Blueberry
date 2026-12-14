#!/usr/bin/env python3
"""PH05-M-QA01 objective image assertions over the PNGs `qa_dir_host suite` rendered with the reviewed bb_director.dll.

    python qa_images.py OUT_DIR          (reads OUT_DIR/img/*.png and OUT_DIR/geometry.json; writes OUT_DIR/qa_images.json)

Independent of the engine: a pure-Python PNG decoder (zlib + the five PNG filters) and an independent pinhole projection
of the frozen director.v1 conventions (metres, Z up, right-handed, +Y forward; fov_deg = vertical FOV of the output
frame; object pos = floor-contact centre). The green test box (product_box, 0.20 x 0.12 x 0.28 m at scale 1) is found
by colour, never through the engine's id buffer. Tolerances are fixed here, before any run.
"""
import json, math, os, struct, sys, zlib

OUT = sys.argv[1]
IMG = os.path.join(OUT, "img")
res = []


def rec(cid, ok, title, details=""):
    st = ok if isinstance(ok, str) else ("PASS" if ok else "FAIL")
    res.append({"id": cid, "status": st, "title": title, "details": details})
    print(f"{st:4} {cid:<5} {title} — {details}")


def png(path):
    b = open(path, "rb").read()
    assert b[:8] == b"\x89PNG\r\n\x1a\n", "not a PNG"
    pos, idat, w = 8, b"", None
    while pos < len(b):
        n, t = struct.unpack(">I4s", b[pos:pos + 8])
        d = b[pos + 8:pos + 8 + n]
        if t == b"IHDR":
            w, h, depth, ctype, _, _, inter = struct.unpack(">IIBBBBB", d)
            assert depth == 8 and ctype in (2, 6) and inter == 0, f"unsupported PNG {depth} {ctype} {inter}"
            bpp = 4 if ctype == 6 else 3
        elif t == b"IDAT":
            idat += d
        pos += 12 + n
    raw = zlib.decompress(idat)
    stride = w * bpp
    out = bytearray(h * stride)
    prev = bytearray(stride)
    i = 0
    for y in range(h):
        f = raw[i]; i += 1
        line = bytearray(raw[i:i + stride]); i += stride
        if f == 1:
            for x in range(bpp, stride): line[x] = (line[x] + line[x - bpp]) & 255
        elif f == 2:
            for x in range(stride): line[x] = (line[x] + prev[x]) & 255
        elif f == 3:
            for x in range(stride): line[x] = (line[x] + (((line[x - bpp] if x >= bpp else 0) + prev[x]) >> 1)) & 255
        elif f == 4:
            for x in range(stride):
                a = line[x - bpp] if x >= bpp else 0; c = prev[x - bpp] if x >= bpp else 0; bb = prev[x]
                p = a + bb - c; pa, pb, pc = abs(p - a), abs(p - bb), abs(p - c)
                line[x] = (line[x] + (a if pa <= pb and pa <= pc else bb if pb <= pc else c)) & 255
        out[y * stride:(y + 1) * stride] = line
        prev = line
    return w, h, bpp, out


def mask_stats(w, h, bpp, px, pred):
    n = sx = sy = 0; x0, y0, x1, y1 = w, h, -1, -1
    for y in range(h):
        row = y * w * bpp
        for x in range(w):
            o = row + x * bpp
            if pred(px[o], px[o + 1], px[o + 2]):
                n += 1; sx += x; sy += y
                x0 = min(x0, x); x1 = max(x1, x); y0 = min(y0, y); y1 = max(y1, y)
    if not n:
        return None
    return {"n": n, "cx": sx / n, "cy": sy / n, "bbox": [x0, y0, x1, y1], "bw": x1 - x0 + 1, "bh": y1 - y0 + 1}


green = lambda r, g, b: g > 90 and g > 1.8 * r and g > 1.8 * b
magenta = lambda r, g, b: r > 150 and b > 150 and g < 90


def project(p, cam, tgt, fov, w, h):
    f = [tgt[i] - cam[i] for i in range(3)]; L = math.sqrt(sum(v * v for v in f)); f = [v / L for v in f]
    up = (0, 0, 1)
    r = [f[1] * up[2] - f[2] * up[1], f[2] * up[0] - f[0] * up[2], f[0] * up[1] - f[1] * up[0]]
    L = math.sqrt(sum(v * v for v in r)); r = [v / L for v in r]
    u = [r[1] * f[2] - r[2] * f[1], r[2] * f[0] - r[0] * f[2], r[0] * f[1] - r[1] * f[0]]
    d = [p[i] - cam[i] for i in range(3)]
    xc, yc, zc = sum(d[i] * r[i] for i in range(3)), sum(d[i] * u[i] for i in range(3)), sum(d[i] * f[i] for i in range(3))
    t = math.tan(math.radians(fov) / 2)
    return ((xc / (zc * t * w / h)) + 1) / 2 * w, (1 - yc / (zc * t)) / 2 * h


# ---------------------------------------------------------------- dimensions of every successful render
dims_ok, dims_n = True, 0
for fn in sorted(os.listdir(IMG)):
    if fn.startswith("r_dims_"):
        a, b = fn[7:-4].split("x")
        hdr = open(os.path.join(IMG, fn), "rb").read(24)
        w, h = struct.unpack(">II", hdr[16:24])
        dims_n += 1
        if (w, h) != (int(a), int(b)):
            dims_ok = False; print("  dims", fn, w, h)
rec("V001", dims_ok and dims_n >= 7, "every render_preview PNG has exactly the requested width x height", f"{dims_n} files incl. 16x16, 8192x16, 16x8192, 1080x1920")

# ---------------------------------------------------------------- geometry
geo = {g["name"]: g for g in json.load(open(os.path.join(OUT, "geometry.json")))}
st = {}
for name, g in geo.items():
    w, h, bpp, px = png(os.path.join(IMG, name + ".png"))
    s = mask_stats(w, h, bpp, px, green)
    exp = project([g["obj"][0], g["obj"][1], g["obj"][2] + 0.14 * g["scale"][2]], g["cam"], g["target"], g["fov"], w, h)
    st[name] = (s, exp, w, h)
    if s:
        print(f"  {name}: green {s['n']} px centroid ({s['cx']:.1f},{s['cy']:.1f}) bbox {s['bw']}x{s['bh']}; projected centre ({exp[0]:.1f},{exp[1]:.1f})")
    else:
        print(f"  {name}: no green pixels")


def near(name, tx=0.04, ty=0.06):
    s, e, w, h = st[name]
    return s is not None and abs(s["cx"] - e[0]) <= tx * w and abs(s["cy"] - e[1]) <= ty * h, s, e


for cid, name, title in [("V010", "g_center", "box at the origin"), ("V011", "g_right", "box at x = +0.8 m"), ("V012", "g_left", "box at x = -0.8 m"),
                         ("V013", "g_far", "box at y = +2 m (further along +Y forward)"), ("V014", "g_up", "box raised to z = +0.6 m"),
                         ("V015", "g_fov30", "vertical FOV 30 deg"), ("V016", "g_vertical", "360 x 640 vertical frame"), ("V017", "g_side", "camera on +X looking -X")]:
    ok, s, e = near(name)
    rec(cid, ok, f"image centroid of the green box matches an independent pinhole projection: {title}",
        f"centroid ({s['cx']:.1f}, {s['cy']:.1f}) vs projected ({e[0]:.1f}, {e[1]:.1f}); tolerance 4 % W / 6 % H" if s else "box not visible")

c, r_, l_, far, up = (st[n][0] for n in ("g_center", "g_right", "g_left", "g_far", "g_up"))
rec("V020", bool(c and r_ and l_ and r_["cx"] > c["cx"] + 20 and l_["cx"] < c["cx"] - 20 and abs((r_["cx"] - c["cx"]) - (c["cx"] - l_["cx"])) < 8),
    "handedness: +X appears to the right, -X to the left, symmetric (camera looking +Y, Z up)", f"x: left {l_['cx']:.1f} centre {c['cx']:.1f} right {r_['cx']:.1f}" if c and r_ and l_ else "")
rec("V021", bool(c and up and up["cy"] < c["cy"] - 10), "Z up: raising the box moves it up in the image", f"y {c['cy']:.1f} -> {up['cy']:.1f}" if c and up else "")
rec("V022", bool(c and far and far["n"] < c["n"] * 0.7 and far["cy"] < c["cy"]), "+Y forward: a box further along +Y is smaller and higher (camera above)", f"area {c['n']} -> {far['n']} px, y {c['cy']:.1f} -> {far['cy']:.1f}" if c and far else "")
f30 = st["g_fov30"][0]
want = (math.tan(math.radians(25)) / math.tan(math.radians(15))) ** 2
rec("V023", bool(c and f30 and abs(f30["n"] / c["n"] / want - 1) < 0.25), "fov_deg is the vertical FOV: area ratio FOV 30 / FOV 50 = (tan 25 / tan 15)^2",
    f"measured {f30['n'] / c['n']:.2f}, expected {want:.2f} (±25 %)" if c and f30 else "")
v = st["g_vertical"][0]
rec("V024", bool(c and v and abs(v["bh"] / c["bh"] / (640 / 360) - 1) < 0.12), "vertical FOV fixed across aspect ratios: box height scales with frame height (640/360)",
    f"box height {c['bh']} px (640x360) -> {v['bh']} px (360x640), ratio {v['bh'] / c['bh']:.2f} vs {640 / 360:.2f} (±12 %)" if c and v else "")
l0, l90 = st["g_long0"][0], st["g_long90"][0]
rec("V025", bool(l0 and l90 and l0["bw"] > 3 * l90["bw"]), "rot about Z (yaw): a box elongated along X turned 90 deg is narrow in the image",
    f"bbox width {l0['bw']} px (0 deg) vs {l90['bw']} px (90 deg)" if l0 and l90 else "")

# ---------------------------------------------------------------- placeholders and packs
def count(name, pred):
    w, h, bpp, px = png(os.path.join(IMG, name + ".png"))
    s = mask_stats(w, h, bpp, px, pred)
    return s["n"] if s else 0


mp, md = count("r_placeholder", magenta), count("r_det_a", magenta)
rec("V030", mp > 200 and md < 20, "missing asset drawn as a marked (magenta) placeholder at its place", f"magenta px: {mp} with the unknown asset, {md} without")
pp, pn, pb, pv = (count(n, magenta) for n in ("p_pinned", "p_nopin", "p_badhash", "p_otherver"))
rec("V031", pp < 20 and pn > 200 and pb > 200 and pv > 200, "pinned pack assets render; unpinned / wrong-hash / other-version pins never substitute (placeholders)",
    f"magenta px: pinned {pp}, no pin {pn}, wrong hash {pb}, other version {pv}")
a, b = open(os.path.join(IMG, "r_det_a.png"), "rb").read(), open(os.path.join(IMG, "r_det_c.png"), "rb").read()
rec("V032", a == b, "repeated render (fresh instance) is byte-identical on disk", f"{len(a)} bytes")

json.dump(res, open(os.path.join(OUT, "qa_images.json"), "w"), indent=1)
nf = sum(r["status"] == "FAIL" for r in res)
print(f"qa_images: {sum(r['status'] == 'PASS' for r in res)} PASS, {nf} FAIL")
sys.exit(1 if nf else 0)
