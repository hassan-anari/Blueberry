#!/usr/bin/env python3
"""Offline (development-time) builder of the curated Director asset pack `bb.assets.interior`.

For each selected CC0 Poly Haven model: download the 1k glTF (pinned by the md5 the Poly Haven file API publishes),
optimise it with gltfpack (meshoptimizer; float attributes kept, optional simplification), drop embedded image
references, rename glTF materials to stable pack material ids, resize base-colour textures to <= 512 px and write
pack.json / materials.json / bindings.json / ASSETS.json (id, version, provenance, licence, dimensions, pivot,
bounding box, triangles, textures, sizes, SHA-256). Never runs inside the application.
usage: build_asset_pack.py <out_pack_dir> <gltfpack> [--cache DIR]
"""
import hashlib, json, os, struct, subprocess, sys, urllib.request
from PIL import Image
_op = urllib.request.build_opener(); _op.addheaders = [("User-Agent", "blueberry-director-pack-builder/1.0")]; urllib.request.install_opener(_op)

# asset id, Poly Haven id, category, replaces procedural kind (only where faithful to the real rooms), simplify ratio
MODELS = [
    ("plant_potted_succulent", "potted_plant_04",          "plant",      ["plant", "plant_large"], 1.0),
    ("chair_lounge_midcentury", "mid_century_lounge_chair", "seating",    [], 1.0),
    ("chair_arm_modern",        "modern_arm_chair_01",      "seating",    [], 1.0),
    ("ottoman_leather",         "Ottoman_01",               "seating",    [], 1.0),
    ("sofa_two_seat",           "sofa_02",                  "seating",    [], 1.0),
    ("table_side_oak",          "side_table_01",            "table",      [], 1.0),
    ("table_coffee_round",      "coffee_table_round_01",    "table",      [], 1.0),
    ("shelves_display_oak",     "wooden_display_shelves_01","storage",    [], 1.0),
    ("shelves_steel_frame",     "steel_frame_shelves_03",   "storage",    [], 1.0),
    ("lamp_ceiling_dome",       "modern_ceiling_lamp_01",   "lighting",   [], 1.0),
    ("vase_ceramic_white",      "ceramic_vase_01",          "decor",      [], 1.0),
    ("frame_hanging_print",     "hanging_picture_frame_01", "decor",      [], 1.0),
]

def fetch(url, cache, name):
    os.makedirs(os.path.dirname(os.path.join(cache, name)), exist_ok=True)
    p = os.path.join(cache, name)
    if not os.path.exists(p):
        with urllib.request.urlopen(url) as r, open(p + ".part", "wb") as f: f.write(r.read())
        os.replace(p + ".part", p)
    return p
md5 = lambda p: hashlib.md5(open(p, "rb").read()).hexdigest()
sha = lambda b: hashlib.sha256(b).hexdigest()

def glb_read(path):
    b = open(path, "rb").read(); assert b[:4] == b"glTF"
    jl = struct.unpack_from("<I", b, 12)[0]; js = json.loads(b[20:20 + jl]); rest = b[20 + jl:]
    binc = b""
    if rest:
        bl, bt = struct.unpack_from("<II", rest, 0); binc = rest[8:8 + bl]
    return js, binc
def glb_write(path, js, binc):
    j = json.dumps(js, separators=(",", ":")).encode(); j += b" " * ((4 - len(j) % 4) % 4)
    binc += b"\0" * ((4 - len(binc) % 4) % 4)
    total = 12 + 8 + len(j) + (8 + len(binc) if binc else 0)
    out = struct.pack("<III", 0x46546C67, 2, total) + struct.pack("<II", len(j), 0x4E4F534A) + j
    if binc: out += struct.pack("<II", len(binc), 0x004E4942) + binc
    open(path, "wb").write(out)

def stats(js, binc):
    # bounds per mesh instance with the node translation applied (01R-B final pass fix: the first version used raw
    # accessor bounds, which mis-stated shelves_steel_frame whose drawers are translated child nodes). The curated
    # models use translation-only nodes; rotation/scale nodes are rejected so the bounds can never be silently wrong.
    tris = 0; lo = [1e9] * 3; hi = [-1e9] * 3
    for m in js.get("meshes", []):
        for p in m["primitives"]:
            if "indices" in p: tris += js["accessors"][p["indices"]]["count"] // 3
    for n in js.get("nodes", []):
        if "mesh" not in n: continue
        if "matrix" in n or "rotation" in n or "scale" in n: raise SystemExit("node with rotation/scale/matrix: extend stats()")
        t = n.get("translation", [0, 0, 0])
        for p in js["meshes"][n["mesh"]]["primitives"]:
            a = js["accessors"][p["attributes"]["POSITION"]]
            if "min" in a:
                for k in range(3): lo[k] = min(lo[k], a["min"][k] + t[k]); hi[k] = max(hi[k], a["max"][k] + t[k])
    return tris, lo, hi

def main():
    out, gltfpack = sys.argv[1], sys.argv[2]; cache = sys.argv[sys.argv.index("--cache") + 1] if "--cache" in sys.argv else "/tmp/bb_ph_models"
    os.makedirs(os.path.join(out, "models"), exist_ok=True); os.makedirs(os.path.join(out, "textures"), exist_ok=True)
    mats, assets, models = [], [], {}
    for aid, ph, cat, replaces, si in MODELS:
        files = json.load(urllib.request.urlopen("https://api.polyhaven.com/files/" + ph))
        info = json.load(urllib.request.urlopen("https://api.polyhaven.com/info/" + ph))
        g = files["gltf"]["1k"]["gltf"]; d = os.path.join(cache, ph)
        gp = fetch(g["url"], d, os.path.basename(g["url"])); assert md5(gp) == g["md5"], ph
        srcs = [{"url": g["url"], "md5": g["md5"]}]
        for rel, inc in g["include"].items():
            p = fetch(inc["url"], d, rel); assert md5(p) == inc["md5"], rel; srcs.append({"url": inc["url"], "md5": inc["md5"]})
        tmp = os.path.join(d, "opt.glb")
        cmd = [gltfpack, "-i", gp, "-o", tmp, "-noq", "-tr", "-kn", "-km"] + (["-si", str(si)] if si < 1 else [])
        subprocess.run(cmd, check=True, capture_output=True)
        js, binc = glb_read(tmp)
        uri_of = lambda ti: js["images"][js["textures"][ti]["source"]].get("uri")
        tex_meta = []
        for k, m in enumerate(js.get("materials", [])):
            mid = f"{aid}_m{k}"; pbr = m.get("pbrMetallicRoughness", {}); entry = {"id": mid, "version": 1, "label": f"{aid} material {k} ({m.get('name','')})",
                     "base_color": None, "texture_mode": "albedo", "tile_m": [1, 1], "roughness": pbr.get("roughnessFactor", 0.7),
                     "metallic": pbr.get("metallicFactor", 0.0), "ao": 1.0, "emissive": [0, 0, 0], "opacity": 1.0}
            bct = pbr.get("baseColorTexture")
            if bct is not None:
                src = os.path.join(d, uri_of(bct["index"]))
                im = Image.open(src).convert("RGB"); w0 = im.size[0]
                if max(im.size) > 512: im = im.resize((512, 512 * im.size[1] // im.size[0]), Image.LANCZOS)
                fn = f"textures/{mid}_albedo.jpg"; im.save(os.path.join(out, fn), quality=88, optimize=True)
                entry["base_color_texture"] = fn; tex_meta.append({"file": fn, "px": list(im.size), "source_px": w0})
            m.clear(); m["name"] = mid
            if "baseColorFactor" in pbr: m["pbrMetallicRoughness"] = {"baseColorFactor": pbr["baseColorFactor"]}
            mats.append(entry)
        for key in ("images", "textures", "samplers"): js.pop(key, None)
        js.setdefault("asset", {})["generator"] = "gltfpack 1.3 + blueberry build_asset_pack.py"
        mf = f"models/{aid}.glb"; glb_write(os.path.join(out, mf), js, binc)
        tris, lo, hi = stats(js, binc); raw = open(os.path.join(out, mf), "rb").read()
        tex_bytes = sum(os.path.getsize(os.path.join(out, t["file"])) for t in tex_meta)
        assets.append({"id": aid, "version": "1.0.0", "category": cat, "file": mf, "replaces_procedural": replaces,
                       "source": f"https://polyhaven.com/a/{ph}", "license": "CC0-1.0", "authors": info.get("authors"), "source_files": srcs,
                       "units": "metre", "axes": "glTF Y-up (imported as Blueberry Z-up)", "pivot": "as authored; fitted to the procedural asset's footprint, base on the floor",
                       "bbox_min_m": [round(x, 4) for x in lo], "bbox_max_m": [round(x, 4) for x in hi], "dimensions_m": [round(hi[k] - lo[k], 4) for k in range(3)],
                       "triangles": tris, "materials": [m["id"] for m in mats if m["id"].startswith(aid + "_m")], "textures": tex_meta,
                       "model_bytes": len(raw), "texture_bytes": tex_bytes, "sha256": sha(raw)})
        for r in replaces: models[r] = {"file": mf, "id": aid}
        print(aid, tris, "tris", len(raw), "B model", tex_bytes, "B textures")
    json.dump({"schema": "blueberry.director.materials/1", "materials": mats}, open(os.path.join(out, "materials.json"), "w"), indent=1)
    json.dump({"schema": "blueberry.director.material-bindings/1", "models": models}, open(os.path.join(out, "bindings.json"), "w"), indent=1)
    json.dump({"schema": "blueberry.director.asset-inventory/1", "assets": assets}, open(os.path.join(out, "ASSETS.json"), "w"), indent=1)

if __name__ == "__main__":
    main()
