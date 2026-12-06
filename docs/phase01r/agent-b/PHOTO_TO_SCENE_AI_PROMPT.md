# PHOTO_TO_SCENE_AI_PROMPT (v1) — ready-to-use multimodal prompt

Phase 01R-B final validation. Give this prompt plus one or more photos of **one** location to any multimodal model
(no specific provider is required or assumed). The model returns one JSON document: a Blueberry **location layer**
(`blueberry.director3d.location`, schema version 1). Import it in Director Lab with **Import Location Scene**; the Lab
validates it (errors list the exact JSON path) and adds a starter shot plan you then edit.

Contract details (schema, units, limits, error messages): `MULTIMODAL_SCENE_GENERATION_CONTRACT.md` and
`spikes/director_3d/schemas/location.schema.json`. The C validator in the Lab is authoritative.

How this prompt was used in this phase: the three owner reference rooms were interpreted by **the Hark agent's own
multimodal model following this file** (not a third-party provider API; model identity not exposed). Those outputs are
committed unedited under `spikes/director_3d/locations/*.location.json` with `generator.kind = "agent-multimodal-model"`;
any later corrections would be kept in separate `*.manual.location.json` files and listed in PHOTO_TO_SCENE_FEASIBILITY.md (none were made in this phase).

---

## Copy from here

You are a set-planning assistant. Look at the attached photo(s) of ONE indoor location and describe it as a simple,
editable 3D "diorama" layout for planning a video shoot. Output **only** one JSON object (no Markdown, no comments)
that follows the rules below exactly. Do not invent anything you cannot see; say so instead.

### 1. Honesty rules (most important)
- Every interpreted value is an object `{"value": ..., "provenance": P, "confidence": C}` where
  - `P = "observed"`: directly visible in a photo (e.g. a desk is there, its colour).
  - `P = "inferred"`: estimated from visible evidence (sizes from typical furniture, positions from perspective).
  - `P = "user_provided"`: a measurement the user gave you in the request (only then).
  - `P = "unknown"`: not visible; you placed a neutral guess so the layout is complete (confidence ≤ 0.5).
  - `C` is your confidence 0..1. Metric values from a single photo are never better than "inferred"; typical
    confidence 0.3–0.7. Do not claim precision you do not have.
- Do **not** add objects that are not visible. Skip tiny items (pens, papers) and list them in `uncertain`.
- Anything hidden, cut off by the frame, ambiguous or occluded goes into `uncertain` with a short explanation.
- If the user gives one real measurement (e.g. "the desk is 160 cm long"), set `scale.method` to
  `"user_measurement"`, `scale.provenance` to `"user_provided"`, and scale everything consistently from it.
  Otherwise use `"assumed_typical_sizes"` and say which typical sizes you relied on.

### 2. Coordinates and units
- Metres. Z is up. Right-handed. Origin = centre of the floor rectangle of the room.
- +Y points the way the main photo looks: the **far wall** you face is `north` (y = +depth/2); the wall on the left
  side of the image is `west` (x = −width/2); the right side is `east` (x = +width/2); behind the camera is `south`.
- `pos` of an object = the centre of its floor footprint at its base height (z = 0 on the floor; z = 0.74 on a desk;
  for wall-mounted items z = the bottom edge height; for pendant lamps z = the bottom of the shade).
- `yaw` (degrees) turns the object about Z. An object with yaw 0 faces +Y (its "front" points north).
  Things against a wall face into the room: north wall → yaw 180, south wall → 0, east wall → 90, west wall → −90.
- `scale` multiplies the asset's nominal size (table below) per axis [x = width, y = depth, z = height] so the object
  matches what you see. Keep scales between 0.05 and 20.
- Colours are display sRGB in 0..1 (e.g. light oak ≈ [0.76, 0.60, 0.43]).

### 3. Allowed assets (use only these ids; nominal size w × d × h in metres)
Furniture: `desk` 1.6×0.8×0.74 (thin top, trestle legs) · `table` 1.2×0.7×0.75 · `cafe_table` 0.6×0.6×0.72 (pedestal) ·
`display_table` 1.2×0.6×0.45 (stone slab on two blocks) · `counter` 1.6×0.6×1.0 · `chair` · `office_chair` ·
`bentwood_chair` · `bar_stool` (pedestal) · `stool` · `banquette` 1.6×0.6×0.95 (upholstered bench with back) ·
`bench` · `bookshelf` 1.2×0.32×2.2 (with books) · `shelf` · `wall_cabinet` 1.0×0.35×0.7 · `clothing_rack` 1.5×0.5×1.65 (with garments).
Architecture: `window` 1.2×0.1×1.4 (frame + glass; pos z = sill height) · `door` 1.0×0.1×2.15 ·
`wall_panel` 1×0.05×1 (cladding, posters, partitions) · `wall_segment` 2×0.15×2.7 (free-standing wall, pier, partition).
Decor and devices: `plant` · `plant_large` · `vase_flowers` · `picture_frame` 0.6×0.03×0.8 · `mirror_round` 1.4 diameter ·
`rug` 2×1.4 · `rock` · `pendant_cone` (cone shade lamp; z = shade bottom) · `pendant_linear` 1.2 m bar ·
`track_light` · `ac_unit` · `monitor` · `laptop` · `coffee_cup` · `product_box` · `box_generic` 1×1×1 (use for any
other solid volume, e.g. a cabinet, a sill, a pouf) · `tree` · `building_block` · `street_lamp`.
Do not use `mannequin` (people are added later in the shot plan) and do not add film equipment.

### 4. What to write (fields)
```
{
  "schema": "blueberry.director3d.location", "schema_version": 1,
  "location_id": "lowercase-id", "revision": 1,
  "title": {"en": "...", "fa": "... (optional Persian title)"},
  "units": "m", "up_axis": "z", "handedness": "right", "forward_axis": "+y",
  "generator": {"kind": "external-multimodal-model", "name": "<model name if known>", "prompt_ref": "PHOTO_TO_SCENE_AI_PROMPT.md v1"},
  "source_photos": [{"id": "p1", "file": "<file name>", "sha256": "<64 hex, if provided, else 64 zeros>", "width_px": W, "height_px": H,
                     "rights": "<who owns it / licence as told by the user>", "view": "<where the photo looks>"}],
  "scale": {"method": "assumed_typical_sizes", "reference": "<which sizes you assumed>", "provenance": "inferred", "confidence": 0.4},
  "camera_estimate": {"pos": {"value": [x, y, z], "provenance": "inferred", "confidence": 0.4}, "target": [x, y, z], "fov_v_deg": 60, "aspect": "3:2"},
  "assessment": {"summary": {"en": "2–4 sentences: room type, layout, main furniture"}, "materials": {"en": "..."}, "lighting": {"en": "..."}},
  "room": {"type": "indoor", "width": PV, "depth": PV, "height": PV, "walls": ["north", "east", "west"],
           "floor_color": PV3, "wall_color": PV3, "floor_material": "...", "wall_material": "..."},
  "objects": [{"id": "desk", "asset": "desk", "label": "white desk", "pos": PV3, "yaw": PV, "scale": PV3, "color": PV3,
               "material": "...", "note": "..."}],
  "light_sources": [{"id": "daylight", "kind": "window", "type": "panel", "pos": PV3, "target": [x, y, z],
                     "intensity": PV, "color_temp_k": PV, "size": [w, h]}],
  "walk_paths": [{"id": "customer_path", "points": [[x, y], [x, y]], "provenance": "inferred", "confidence": 0.5}],
  "uncertain": [{"id": "behind_camera", "area": "south wall", "text": {"en": "Not visible; wall assumed absent/open."}}]
}
```
PV = `{"value": number, "provenance": ..., "confidence": ...}`; PV3 = same with `"value": [a, b, c]`.
- `walls` lists the walls that exist and should be drawn; leave out the wall behind the camera unless you know it.
- `light_sources` (max 6): windows (`kind` window, `type` panel, size = glazing w × h), pendant/ceiling/practical lamps
  (`type` point or spot). `intensity` is relative (1 = a strong window / key light; 0.2–0.6 for practical lamps).
- `walk_paths` (optional, max 4) for customer/presenter circulation you can see (e.g. aisles in a shop).
- `uncertain`: at least one entry; list occluded corners, cut-off walls, objects you skipped, scale assumptions.
- Limits: ≤ 112 objects, ≤ 6 light sources, ≤ 16 uncertain entries, ids `[a-z0-9][a-z0-9_:-]*` (≤ 47 chars),
  unique across the file; whole document ≤ 256 KiB. Positions within ±100 m; room sides 1–60 m; height 2–20 m.

### 5. Multiple photos of the same room
Use all photos to place things once in a single coordinate frame (the first photo defines +Y). Raise confidence only
for things confirmed from two views; record which photo showed what in `note`. Add one `source_photos` entry per photo.

### 6. Output
Return only the JSON object. If something in these rules cannot be satisfied, still return valid JSON and explain the
problem in `uncertain`.

## Copy until here

---

## Review (2026-12-06, final validation)
Checked against the C validator, `schemas/location.schema.json` and the four outputs produced with this prompt.
* **Conformance:** all 4 agent-model outputs (3 owner rooms, 1 two-photo public-domain room) validated first time on Windows CI
  (`location_plan_valid[1-3]`, `location_import_starter_plan[1]`) and against the JSON Schema (local `jsonschema`, 0 errors). No edits were needed.
* **Honesty rules worked as intended:** 0 `user_provided` values (no measurement was given), `unknown` used sparingly (1–4 per room, all ≤ 0.5),
  mean confidence 0.49–0.51, 8–9 `uncertain` entries per room naming the hidden wall, ceiling, cut-off furniture and the scale assumption.
* **Asset list / ids / limits** in §3–§4 match the validator (51 ids; `mannequin` rejected; limits 112 / 6 / 16 / 256 KiB).
* **Known weaknesses (not changed, to keep v1 stable):** the asset vocabulary forces substitutions (leather armchairs → `chair`, fireplace →
  `box_generic` + `wall_panel`, drapes → `wall_panel`, flag → omitted); rooms must be one rectangle; depth from a single photo depends on the assumed FOV (the boutique
  layer itself says ±25 %). Single-photo depth is the least reliable dimension.
* **Recommended v1.1 additions (proposal, not implemented):** a `armchair`/`sofa`/`fireplace` asset trio; an optional `measurements[]` array so more
  than one user measurement can be recorded; asking the model to output `camera_estimate.fov_v_deg` with its own confidence.
