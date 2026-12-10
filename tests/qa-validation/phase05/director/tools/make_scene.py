#!/usr/bin/env python3
"""PH05-M-QA01: the QA geometry scene for qa_dir_gpu (green product_box at the origin in a 20 x 20 x 6 m room)."""
import json, sys
s = {"schema": "blueberry.director_scene.v1", "scene_id": "5c0e1a2b-3c4d-4e5f-8a6b-7c8d9e0f1a2b", "content_id": "6d1f2b3c-4d5e-4f60-9b7c-8d9e0f1a2b3c",
     "revision": 1, "parent_revision": None, "script": None, "provenance": "user", "title": {"en": "QA GPU scene"}, "units": "m", "up_axis": "z",
     "handedness": "right", "forward_axis": "+y", "room": {"type": "indoor", "width": 20, "depth": 20, "height": 6, "certainty": "measured"},
     "objects": [{"id": "box", "asset": "product_box", "pos": [0, 0, 0], "rot": [0, 0, 0], "scale": [2, 2, 2], "color": [0.05, 0.85, 0.1]}],
     "shots": [{"id": "cam", "order": 0, "camera": {"pos": [0, -4, 1.2], "target": [0, 0, 0.3], "fov_deg": 50}}], "asset_packages": []}
open(sys.argv[1], "w").write(json.dumps(s))
