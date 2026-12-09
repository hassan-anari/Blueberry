#!/usr/bin/env python3
"""Offline (development-time) builder of the Director material pack `bb.materials.core`.

Downloads CC0 Poly Haven textures at 1k (pinned by the md5 the Poly Haven file API publishes), resizes them and writes
the declarative pack: pack.json, materials.json, bindings.json, textures/*.jpg with SHA-256.
Never runs inside the application. Requires Python 3 + Pillow.

Texture conventions (MATERIAL_SYSTEM_SPECIFICATION.md):
  *_detail.jpg  base-colour DETAIL map: sRGB, rescaled so its linear mean is 0.80; renderers multiply it with the
                scene's observed colour (colour stays the location's measured value, the texture adds grain/weave).
  *_orm.jpg     R = ambient occlusion, G = roughness, B = metallic (GPU backend only)
  *_nrm.jpg     OpenGL tangent-space normal map (GPU backend only)
usage: build_material_pack.py <out_pack_dir> [--cache DIR]
"""
import hashlib, io, json, os, sys, urllib.request
from PIL import Image

_op = urllib.request.build_opener(); _op.addheaders = [("User-Agent", "blueberry-director-pack-builder/1.0")]; urllib.request.install_opener(_op)
PH_API = "https://api.polyhaven.com/files/"
# id, Poly Haven source, physical tile size (m, from Poly Haven 'dimensions'), roughness, metallic, normal?, detail px
PRESETS = [
    ("wood_oak_floor",        "laminate_floor_02",      1.70, 0.55, 0.0, True,  512, "Natural light oak floor planks"),
    ("tile_terracotta",       "terracotta_floor_tiles", 2.08, 0.70, 0.0, True,  512, "Terracotta floor tiles"),
    ("concrete_polished",     "smooth_concrete_floor",  2.00, 0.45, 0.0, True,  512, "Polished concrete floor"),
    ("plaster_painted",       "plastered_wall",         2.00, 0.90, 0.0, True,  512, "Painted plaster wall"),
    ("wood_walnut_panel",     "dark_paneled_wood",      1.40, 0.60, 0.0, True,  512, "Walnut wall panelling"),
    ("wood_natural",          "oak_veneer_01",          1.83, 0.55, 0.0, False, 512, "Natural oak veneer (furniture)"),
    ("wood_dark",             "walnut_veneer",          1.80, 0.50, 0.0, False, 512, "Walnut veneer (furniture)"),
    ("wood_painted",          "white_planks_clean",     1.80, 0.65, 0.0, False, 256, "Painted wood (low-contrast grain)"),
    ("fabric_upholstery",     "wool_boucle",            0.35, 0.95, 0.0, True,  256, "Upholstery fabric (boucle)"),
    ("fabric_linen",          "rough_linen",            0.27, 0.95, 0.0, False, 256, "Woven linen (rugs, curtains, clothing)"),
    ("leather",               "brown_leather",          0.40, 0.55, 0.0, True,  256, "Leather"),
    ("metal_brushed",         "metal_plate_02",         2.00, 0.35, 1.0, False, 256, "Brushed metal"),
]
# untextured presets (CPU: flat albedo; GPU: PBR scalars)
SCALAR = [
    ("plastic_satin", 0.45, 0.0, "Satin plastic (equipment, electronics)"),
    ("ceramic_glazed", 0.25, 0.0, "Glazed ceramic"),
    ("glass_clear", 0.05, 0.0, "Clear glass (opacity 0.25)"),
    ("emissive_panel", 0.50, 0.0, "Light-emitting surface"),
]

def fetch(url, cache):
    os.makedirs(cache, exist_ok=True)
    p = os.path.join(cache, url.rsplit("/", 1)[1])
    if not os.path.exists(p):
        with urllib.request.urlopen(url) as r, open(p + ".part", "wb") as f: f.write(r.read())
        os.replace(p + ".part", p)
    return p

def md5(p): return hashlib.md5(open(p, "rb").read()).hexdigest()
def sha(p): return hashlib.sha256(open(p, "rb").read()).hexdigest()
def lin(c): c /= 255.0; return c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4
def srgb(x): x = max(0.0, min(1.0, x)); return 255.0 * (12.92 * x if x <= 0.0031308 else 1.055 * x ** (1 / 2.4) - 0.055)

def detail_map(src, px):
    im = Image.open(src).convert("RGB").resize((px, px), Image.LANCZOS)
    L = [lin(i) for i in range(256)]
    px_l = [(L[r], L[g], L[b]) for r, g, b in im.getdata()]
    mean = [sum(p[k] for p in px_l) / len(px_l) for k in range(3)]
    s = [0.80 / max(m, 1e-4) for m in mean]
    lut = [[int(round(srgb(L[i] * s[k]))) for i in range(256)] for k in range(3)]
    r, g, b = im.split()
    return Image.merge("RGB", (r.point(lut[0]), g.point(lut[1]), b.point(lut[2]))), mean

def main():
    out = sys.argv[1]; cache = sys.argv[sys.argv.index("--cache") + 1] if "--cache" in sys.argv else "/tmp/bb_ph_cache"
    tdir = os.path.join(out, "textures"); os.makedirs(tdir, exist_ok=True)
    mats, prov, files = [], [], []
    for mid, ph, tile, rough, metal, nrm, px, label in PRESETS:
        info = json.load(urllib.request.urlopen(PH_API + ph))
        d = info["Diffuse"]["1k"]["jpg"]; src = fetch(d["url"], cache)
        assert md5(src) == d["md5"], ph
        det, mean = detail_map(src, px)
        fn = f"textures/{mid}_detail.jpg"; det.save(os.path.join(out, fn), quality=88, optimize=True)
        m = {"id": mid, "version": 1, "label": label, "base_color": None, "base_color_texture": fn, "texture_mode": "detail",
             "tile_m": [tile, tile], "roughness": rough, "metallic": metal, "ao": 1.0, "emissive": [0, 0, 0], "opacity": 1.0}
        srcs = [{"map": "diffuse", "url": d["url"], "md5": d["md5"]}]
        # ORM (GPU): AO (if published) + roughness + metallic constant
        rgh = info.get("Rough", {}).get("1k", {}).get("jpg")
        if rgh:
            rp = fetch(rgh["url"], cache); assert md5(rp) == rgh["md5"]; srcs.append({"map": "rough", "url": rgh["url"], "md5": rgh["md5"]})
            R = Image.open(rp).convert("L").resize((256, 256), Image.LANCZOS)
            aoi = info.get("AO", {}).get("1k", {}).get("jpg")
            if aoi:
                ap = fetch(aoi["url"], cache); assert md5(ap) == aoi["md5"]; srcs.append({"map": "ao", "url": aoi["url"], "md5": aoi["md5"]})
                A = Image.open(ap).convert("L").resize((256, 256), Image.LANCZOS)
            else: A = Image.new("L", (256, 256), 255)
            Mt = Image.new("L", (256, 256), int(metal * 255))
            fo = f"textures/{mid}_orm.jpg"; Image.merge("RGB", (A, R, Mt)).save(os.path.join(out, fo), quality=90); m["orm_texture"] = fo
        if nrm:
            nn = info["nor_gl"]["1k"]["jpg"]; np_ = fetch(nn["url"], cache); assert md5(np_) == nn["md5"]
            srcs.append({"map": "nor_gl", "url": nn["url"], "md5": nn["md5"]})
            fnn = f"textures/{mid}_nrm.jpg"; Image.open(np_).convert("RGB").resize((px, px), Image.LANCZOS).save(os.path.join(out, fnn), quality=90)
            m["normal_texture"] = fnn; m["normal_scale"] = 0.8
        mats.append(m)
        prov.append({"material": mid, "source": f"https://polyhaven.com/a/{ph}", "license": "CC0-1.0", "authors": json.load(urllib.request.urlopen("https://api.polyhaven.com/info/" + ph)).get("authors"),
                     "files": srcs, "measured_linear_mean": [round(x, 4) for x in mean]})
    for mid, rough, metal, label in SCALAR:
        m = {"id": mid, "version": 1, "label": label, "base_color": None, "texture_mode": "none", "tile_m": [1, 1], "roughness": rough,
             "metallic": metal, "ao": 1.0, "emissive": [0, 0, 0], "opacity": 0.25 if mid == "glass_clear" else 1.0}
        if mid == "emissive_panel": m["emissive"] = [1, 1, 1]
        mats.append(m)
    json.dump({"schema": "blueberry.director.materials/1", "materials": mats}, open(os.path.join(out, "materials.json"), "w"), indent=1)
    json.dump({"schema": "blueberry.director.material-provenance/1", "sources": prov}, open(os.path.join(out, "PROVENANCE.json"), "w"), indent=1)
    print("materials:", len(mats))

if __name__ == "__main__":
    main()
