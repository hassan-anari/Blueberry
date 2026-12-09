#!/usr/bin/env python3
"""Regenerates the committed test fixtures (developer tool; CI uses the committed files, not this script).

fixtures/invalid/*.json  malformed / hostile scene specs, each targeting one validation rule
fixtures/import_scene.json  a valid scene that references fixtures/import_ok.glb (a Forma-modelled mug) by sha256
fixtures/ai/cafe_scene_proposal_r1.json  the "AI proposal" fixture (copy of the built-in cafe scene, provenance changed)
"""
import copy, hashlib, json, os, sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
FX = os.path.join(ROOT, "fixtures")
base = json.load(open(os.path.join(ROOT, "scenes", "01_talking_head.json"), encoding="utf-8"))


def dump(path, obj):
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        json.dump(obj, f, ensure_ascii=False, indent=2)
        f.write("\n")


def variant(name, mutate):
    s = copy.deepcopy(base)
    mutate(s)
    dump(os.path.join(FX, "invalid", name), s)


os.makedirs(os.path.join(FX, "invalid"), exist_ok=True)
os.makedirs(os.path.join(FX, "ai"), exist_ok=True)

raw = json.dumps(base, ensure_ascii=False, indent=2)
open(os.path.join(FX, "invalid", "bad_json_syntax.json"), "w", encoding="utf-8").write(raw[: len(raw) // 2])
open(os.path.join(FX, "invalid", "bad_trailing_comma.json"), "w", encoding="utf-8").write(raw.replace('"revision": 1,', '"revision": 1,,', 1))
variant("bad_schema_version.json", lambda s: s.__setitem__("schema_version", 99))
variant("bad_unknown_field.json", lambda s: s["objects"][0].__setitem__("shell_command", "rm -rf /"))
variant("bad_out_of_range.json", lambda s: s["objects"][1].__setitem__("pos", [0, 1e6, 0]))
variant("bad_nan_string.json", lambda s: s["cameras"][0].__setitem__("fov_v_deg", "NaN"))
variant("bad_missing_asset.json", lambda s: s["objects"][0].__setitem__("asset", "spaceship"))
variant("bad_duplicate_id.json", lambda s: s["objects"][1].__setitem__("id", "backdrop"))
variant("bad_shot_camera.json", lambda s: s["shots"][0].__setitem__("camera", "cam_missing"))


def add_import(s, file, sha="0" * 64):
    s["imports"] = [{"id": "ext", "file": file, "sha256": sha}]
    s["objects"].append({"id": "ext_obj", "asset": "import:ext", "pos": [0, 0, 0]})


variant("bad_path_traversal.json", lambda s: add_import(s, "../../windows/system32/evil.glb"))
variant("bad_absolute_path.json", lambda s: add_import(s, "/etc/passwd.glb"))
variant("bad_import_hash.json", lambda s: add_import(s, "import_ok_copy.glb"))
variant("bad_too_many_objects.json", lambda s: s.__setitem__("objects", [{"id": "o%d" % i, "asset": "chair", "pos": [0, 0, 0]} for i in range(200)]))
deep = {"a": 1}
for _ in range(40):
    deep = {"n": deep}
b = copy.deepcopy(base); b["room"]["walls"] = ["north"]; s = json.dumps(b, ensure_ascii=False)
open(os.path.join(FX, "invalid", "bad_deep_nesting.json"), "w", encoding="utf-8").write(s[:-1] + ', "x": ' + json.dumps(deep) + "}")
open(os.path.join(FX, "invalid", "bad_duplicate_key.json"), "w", encoding="utf-8").write(raw.replace('"revision": 1,', '"revision": 1, "revision": 2,', 1))
open(os.path.join(FX, "invalid", "bad_invalid_utf8.json"), "wb").write(raw.encode("utf-8").replace("ضبط".encode("utf-8"), b"\xff\xfe\xfd", 1))
variant("bad_id_chars.json", lambda s: s["objects"][0].__setitem__("id", "Back Drop; DROP TABLE"))
variant("bad_camera_degenerate.json", lambda s: s["cameras"][0].__setitem__("target", list(s["cameras"][0]["pos"])))

# a copy of the import fixture for the hash-mismatch case (same bytes, wrong declared hash)
glb = open(os.path.join(FX, "import_ok.glb"), "rb").read()
open(os.path.join(FX, "invalid", "import_ok_copy.glb"), "wb").write(glb)

imp = copy.deepcopy(base)
imp["scene_id"] = "import-test-01"
imp["imports"] = [{"id": "mug", "file": "import_ok.glb", "sha256": hashlib.sha256(glb).hexdigest()}]
imp["objects"].append({"id": "forma_mug", "asset": "import:mug", "pos": [0.42, 0.3, 0.75], "rot": [200, 0, 0], "scale": [1, 1, 1]})
dump(os.path.join(FX, "import_scene.json"), imp)

cafe = json.load(open(os.path.join(ROOT, "scenes", "02_cafe_product_demo.json"), encoding="utf-8"))
cafe["provenance"] = "simulated-ai-fixture"
dump(os.path.join(FX, "ai", "cafe_scene_proposal_r1.json"), cafe)
print("fixtures written")
