#!/usr/bin/env python3
"""Controlled A/B/C/D asset comparison scenes (synthetic, committable): one library asset on a neutral floor, one key light,
one 16:9 camera framing the asset's bounds. The same JSON is rendered by the legacy renderer (A, built from 1bb1044), the
improved renderer (B), with the Forma GLB swapped in (C) and by Jolteon (D). Writes fixtures/compare/<asset>.json."""
import json, math, os
HERE = os.path.dirname(os.path.abspath(__file__)); OUT = os.path.join(HERE, "..", "fixtures", "compare"); os.makedirs(OUT, exist_ok=True)
ASSETS = {  # asset id: (bounds w, d, h), yaw so the front faces the camera, forma source
    "ring_light": ((0.6, 0.6, 1.7), 0, "ring_light.forma"),
    "softbox": ((0.9, 0.6, 1.9), 0, "softbox.forma"),
    "camera_on_tripod": ((0.7, 0.7, 1.5), 180, "camera_on_tripod.forma"),
    "chair": ((0.45, 0.5, 0.9), 0, "armchair.forma"),
}
for a, ((w, d, h), yaw, src) in ASSETS.items():
    fov = 40.0; r = max(w, d, h) * 0.62; dist = r / math.tan(math.radians(fov / 2)) * 1.05
    az = math.radians(-30); el = math.radians(14); tz = h * 0.5
    cam = [round(math.sin(az) * math.cos(el) * dist * -1, 4), round(-math.cos(az) * math.cos(el) * dist, 4), round(tz + math.sin(el) * dist, 4)]
    scene = {"schema": "blueberry.director3d.scene", "schema_version": 1, "scene_id": "compare-" + a.replace("_", "-"), "content_id": "renderer-comparison", "revision": 1, "parent_revision": 0,
             "provenance": "builtin", "title": {"fa": "مقایسه رندر", "en": "Renderer comparison: " + a + " (Forma source: assets_forma/" + src + ")"},
             "units": "m", "up_axis": "z", "handedness": "right", "forward_axis": "+y",
             "room": {"type": "indoor", "width": 4, "depth": 4, "height": 2.7, "certainty": "estimated", "walls": ["north"], "floor_color": [0.62, 0.60, 0.57], "wall_color": [0.80, 0.80, 0.78]},
             "objects": [{"id": "subject_asset", "asset": a, "pos": [0, 0, 0], "rot": [yaw, 0, 0], "scale": [1, 1, 1]}],
             "actors": [],
             "lights": [{"id": "key", "type": "softbox", "role": "key", "pos": [-1.6, -1.4, 2.2], "target": [0, 0, tz], "intensity": 1.1, "color_temp_k": 5600, "size": [0.6, 0.9], "cone_deg": 80, "enabled": True, "show_fixture": False},
                        {"id": "fill", "type": "panel", "role": "fill", "pos": [1.8, -1.0, 1.4], "target": [0, 0, tz], "intensity": 0.45, "color_temp_k": 5600, "size": [0.4, 0.6], "cone_deg": 90, "enabled": True, "show_fixture": False}],
             "cameras": [{"id": "cmp_cam", "body": "camera_on_tripod", "pos": cam, "target": [0, 0, tz], "roll": 0, "fov_v_deg": fov, "aspect": "16:9"}],
             "shots": [{"id": "cmp", "name": {"fa": "مقایسه", "en": "comparison"}, "camera": "cmp_cam", "framing": "custom", "duration_s": 2, "lights": ["key", "fill"], "move": {"type": "static", "amount": 0}}],
             "assumptions": []}
    json.dump(scene, open(os.path.join(OUT, a + ".json"), "w"), indent=1, ensure_ascii=False)
json.dump({k: v[2] for k, v in ASSETS.items()}, open(os.path.join(OUT, "forma_sources.json"), "w"), indent=1)
print("wrote", len(ASSETS), "comparison scenes to", OUT)
