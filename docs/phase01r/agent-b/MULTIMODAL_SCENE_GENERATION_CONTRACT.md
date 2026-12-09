# MULTIMODAL_SCENE_GENERATION_CONTRACT — photo → location layer → Director Lab
Revision 1.0.0 | 2026-12-06 | Phase 01R-B final validation, Agent B | Status: **PROPOSED** (owner approval required)

This is the boundary between *any* multimodal model (or a person) that looks at location photos and the Blueberry Director Lab.
No provider is required, contacted or assumed. The model returns one JSON document, a **location layer**; the Lab validates it as
untrusted input and adds a separate, editable **shot plan** on top. Everything below is implemented and tested in this branch.

| Artifact | Path |
|---|---|
| Machine-readable JSON Schema (draft 2020-12, `additionalProperties: false` everywhere) | `spikes/director_3d/schemas/location.schema.json` (also shipped in the package as `schemas\location.schema.json`) |
| Authoritative validator (C) | `spikes/director_3d/src/core/bb3d_scene.c` → `parse_location()`; import: `bb3d_location_import()` |
| Ready-to-use prompt | [PHOTO_TO_SCENE_AI_PROMPT.md](PHOTO_TO_SCENE_AI_PROMPT.md) (also shipped next to `director_lab.exe`) |
| Valid layers (real photos) | `spikes/director_3d/locations/*.location.json` (4) + plans `*.plan.json` |
| Invalid fixtures + expected messages | `spikes/director_3d/fixtures/invalid_location/` (17 files, `EXPECTED.tsv`) |
| CLI | `d3dtool import-location LOC.json [OUT.plan.json]`, `d3dtool validate X.plan.json` |
| UI | Director Lab → left panel → **Import location scene…** (file dialog, JSON only) |

## 1. Two layers, two owners
| Layer | Schema id | Written by | Contains | Never contains |
|---|---|---|---|---|
| Location layer | `blueberry.director3d.location` v1 | the multimodal model (or a person) from photos | room box, walls, observed objects, visible light sources, walk paths, estimated photo viewpoint, uncertainty, provenance/confidence per value, photo references (name + SHA-256 only) | people, film equipment, shots, the photo pixels |
| Shot plan | `blueberry.director3d.scene` v1 (SCENE_SPECIFICATION.md) with a `"location": {"file", "sha256"}` reference | the creator / Blueberry (a starter plan is generated on import) | presenter(s), phone/camera on tripod, ring light / softbox, shots (wide/medium/close-up), 9:16 framing, camera moves, blocking | location geometry |

The plan pins the layer by SHA-256 (`location: sha256 mismatch … (file changed since the shot plan referenced it)` otherwise).
Changing equipment edits only the plan: CI test `location_preserved_under_constraint` — 28 location objects identical by hash and the
layer JSON byte-identical after a "ring light only" constraint (r1 → r2: removed 1, added 1, modified 6 plan entities).

## 2. Units and coordinates
* Metres; **Z up**; right-handed; `units: "m"`, `up_axis: "z"`, optional `handedness: "right"`, `forward_axis: "+y"` (any other value is rejected).
* **Origin** = centre of the floor rectangle of the room; floor at z = 0.
* **+Y** = the viewing direction of the first photo. Far wall = `north` (y = +depth/2), image-left wall = `west` (x = −width/2),
  image-right = `east` (x = +width/2), behind the camera = `south` (y = −depth/2).
* Object `pos` = centre of its floor footprint at its base height (z = 0 on the floor, z ≈ 0.74 on a desk, bottom edge for wall-mounted
  items, bottom of the shade for pendants). |coordinate| ≤ 100 m.
* `yaw` in degrees about +Z, −360…360; yaw 0 = the object's front faces +Y. Against a wall facing into the room: north 180, south 0, east 90, west −90.
* `scale` = per-axis multiplier of the asset's nominal size [x = width, y = depth, z = height], 0.05…20.
* Colours = display sRGB 0…1. Colour temperature in kelvin 1800…12000. Light `intensity` is relative 0…10 (1 ≈ strong window/key).
* `camera_estimate`: estimated viewpoint of photo p1 (`pos` as PV3, `target` [x,y,z], `fov_v_deg` 5…120, `aspect` "W:H" with 1…32 each).
  It becomes the `photo_view` camera used for the photo-vs-scene comparison. It is never a calibrated pose.

## 3. Interpreted values: provenance and confidence
Every interpreted number or vector is a **PV** object `{"value": …, "provenance": P, "confidence": C, "note"?: "≤ 300 bytes"}`.

| `provenance` | Meaning | Rule enforced by the validator |
|---|---|---|
| `observed` | directly visible in a photo (the desk exists, its colour) | — |
| `inferred` | estimated from visible evidence (size from typical furniture, position from perspective) | — |
| `user_provided` | a measurement the user supplied | required for `scale.provenance` when `scale.method = "user_measurement"` |
| `unknown` | not visible; neutral placeholder so the layout is complete | `confidence` must be ≤ 0.5 |

`confidence` is 0…1. Room `width`/`depth` both `user_provided` → the room is marked *measured*, otherwise *estimated*.
`uncertain[]` entries (`id`, `area`, `text.en`/`text.fa`) become scene assumptions with certainty *unknown* and are shown in the Lab.
**Scale:** `scale.method` = `assumed_typical_sizes` (state which typical sizes in `reference`) or `user_measurement`
(one real measurement such as "the desk is 160 cm" sets the scale; everything else is scaled consistently). A single photo never yields
metric accuracy; the Lab labels such rooms *approximate*.

## 4. Room geometry supported (v1)
* One axis-aligned rectangular room: `room.type` `indoor` | `outdoor`; `width`, `depth` 1…60 m (PV); `height` 2…20 m (PV, required indoors).
* `walls`: subset of `north`, `south`, `east`, `west` (max 4) — only listed walls are drawn; leave out the wall behind the camera unless known.
* `floor_color`, `wall_color` (PV3), `floor_material`, `wall_material` (free text, ≤ 63 bytes).
* Not supported in v1 (use objects instead): L-shaped/irregular rooms, sloped ceilings, stairs, mezzanines, curved walls. Workarounds:
  `wall_segment` for piers/partitions/returns, `wall_panel` for cladding/posters, `box_generic` for any other volume.
* Openings: `window` and `door` objects placed on a wall (the wall is not cut; the frame and glass are drawn in front of it).

## 5. Allowed asset ids (closed list)
`mannequin` (people) is rejected in a location layer — people belong to the shot plan. Film equipment ids are accepted by the
validator (so a photographed light stand can be recorded) but the prompt tells the model not to add equipment.
Any id outside this table fails with `"asset" = "…" is not an allowed location asset`.

| asset id | category | description | nominal w × d × h (m) |
|---|---|---|---|
| `smartphone` | device | Smartphone | 0.075 × 0.009 × 0.16 |
| `camera` | device | Mirrorless camera | 0.13 × 0.18 × 0.09 |
| `laptop` | device | Laptop (open) | 0.32 × 0.24 × 0.22 |
| `tripod` | support | Tripod (1.4 m) | 0.7 × 0.7 × 1.4 |
| `phone_on_tripod` | support | Phone on tripod (portrait) | 0.7 × 0.7 × 1.55 |
| `camera_on_tripod` | support | Camera on tripod | 0.7 × 0.7 × 1.5 |
| `light_stand` | support | Light stand (1.8 m) | 0.6 × 0.6 × 1.8 |
| `ring_light` | light | Ring light 18in on stand | 0.6 × 0.6 × 1.7 |
| `softbox` | light | Softbox 60x90 on stand | 0.9 × 0.6 × 1.9 |
| `led_panel` | light | LED panel on stand | 0.4 × 0.6 × 1.8 |
| `microphone` | audio | Desk microphone on arm | 0.15 × 0.15 × 0.35 |
| `boom_mic` | audio | Boom microphone on stand | 0.3 × 1.2 × 2 |
| `table` | furniture | Table 120x70 | 1.2 × 0.7 × 0.75 |
| `counter` | furniture | Shop counter 160x60 | 1.6 × 0.6 × 1 |
| `chair` | furniture | Chair | 0.45 × 0.5 × 0.9 |
| `stool` | furniture | Bar stool | 0.4 × 0.4 × 0.75 |
| `shelf` | furniture | Wall shelf unit | 1.2 × 0.35 × 1.8 |
| `backdrop` | set | Paper backdrop 2.7 m | 2.7 × 0.8 × 2.4 |
| `plant` | prop | Potted plant | 0.45 × 0.45 × 1.1 |
| `product_box` | prop | Product box | 0.2 × 0.12 × 0.28 |
| `coffee_cup` | prop | Coffee cup | 0.09 × 0.09 × 0.1 |
| `tree` | environment | Tree (low-poly) | 2.4 × 2.4 × 4.5 |
| `bench` | environment | Park bench | 1.6 × 0.6 × 0.85 |
| `building_block` | environment | Building facade block | 6 × 4 × 7 |
| `wall_segment` | environment | Wall segment 2 m | 2 × 0.15 × 2.7 |
| `street_lamp` | environment | Street lamp | 0.4 × 0.4 × 4 |
| `bookshelf` | furniture | Bookshelf with books 1.2 x 2.2 m | 1.2 × 0.32 × 2.2 |
| `desk` | furniture | Desk, trestle legs 160x80 | 1.6 × 0.8 × 0.74 |
| `office_chair` | furniture | Office swivel chair | 0.66 × 0.66 × 1.05 |
| `monitor` | device | Desktop monitor 27in | 0.62 × 0.2 × 0.52 |
| `window` | set | Window (frame + glass) 1.2 x 1.4 m | 1.2 × 0.1 × 1.4 |
| `door` | set | Door with frame 0.9 x 2.1 m | 1 × 0.1 × 2.15 |
| `wall_panel` | set | Wall panel / cladding 1 x 1 m | 1 × 0.05 × 1 |
| `box_generic` | prop | Rounded block 1 m (generic volume) | 1 × 1 × 1 |
| `pendant_cone` | prop | Pendant lamp, cone shade | 0.36 × 0.36 × 1.1 |
| `pendant_linear` | prop | Pendant lamp, linear 1.2 m | 1.2 × 0.06 × 1.25 |
| `track_light` | prop | Ceiling track spots | 1.2 × 0.12 × 0.25 |
| `bar_stool` | furniture | Bar stool with back, pedestal | 0.4 × 0.42 × 0.95 |
| `cafe_table` | furniture | Cafe table, pedestal 60x60 | 0.6 × 0.6 × 0.72 |
| `bentwood_chair` | furniture | Bentwood cafe chair | 0.42 × 0.48 × 0.88 |
| `banquette` | furniture | Upholstered banquette 1.6 m | 1.6 × 0.6 × 0.95 |
| `wall_cabinet` | furniture | Wall cabinet, louvred doors | 1 × 0.35 × 0.7 |
| `picture_frame` | prop | Framed picture / poster | 0.6 × 0.03 × 0.8 |
| `vase_flowers` | prop | Vase with flowers | 0.4 × 0.4 × 0.75 |
| `clothing_rack` | furniture | Clothing rail with garments 1.5 m | 1.5 × 0.5 × 1.65 |
| `mirror_round` | set | Round mirror 1.4 m | 1.4 × 0.08 × 1.4 |
| `display_table` | furniture | Stone display table | 1.2 × 0.6 × 0.45 |
| `rock` | prop | Decorative rock | 0.45 × 0.35 × 0.35 |
| `plant_large` | prop | Large leafy plant in planter | 0.8 × 0.8 × 1.9 |
| `rug` | prop | Rug 2 x 1.4 m | 2 × 1.4 × 0.02 |
| `ac_unit` | prop | Floor-standing AC unit | 0.5 × 0.3 × 1.7 |

## 6. Objects, materials, light sources, walk paths
* `objects[]` (≤ 112): `id` (unique, `[a-z0-9][a-z0-9_:-]{0,46}`), `asset`, optional `label` (≤ 47), `pos` (PV3, required), `yaw` (PV),
  `scale` (PV3), `color` (PV3), `material` (free text, ≤ 63 bytes), object `note` (≤ 199 bytes; a PV `note` ≤ 300). Unknown fields are rejected.
* **Materials** are descriptive text (e.g. "oak laminate", "matte paint"); rendering uses the Lab's matte/clay preset with the given colour.
  There is no PBR, texture or photo projection in v1 (by design: lightweight diorama, no photorealism).
* `light_sources[]` (≤ 6): `id`, `kind` `window|pendant|ceiling_spot|lamp|practical`, `type` `softbox|ring|spot|point|sun|panel`,
  `pos` (PV3), `target` [x,y,z], `intensity` (PV 0…10), `color_temp_k` (PV 1800…12000), optional `size` [w,h] 0…3 m. Windows act as
  ambient/fill; the visible fixture itself should also be an object (e.g. `pendant_cone`). Illustrative, not photometric.
* `walk_paths[]` (≤ 4): `id`, `points` 2…16 `[x, y]` pairs, `provenance`, `confidence` — circulation visible in the photos (shop aisles).
* `source_photos[]` (1…8): `id`, `file` (bare file name `[A-Za-z0-9._-]{1,127}`, no folders), `sha256` (64 lowercase hex, or 64 zeros if unknown),
  optional `width_px`/`height_px` (1…20000), `rights` (required, free text), `view`. **The photo is never embedded and never needed to load the layer.**
* `generator` (required): `kind` `agent-multimodal-model | external-multimodal-model | manual-reference | human-measured`, `name`,
  optional `prompt_ref`, `note`. This is how AI-generated and manual layers stay distinguishable.

## 7. Limits (resource bounds for untrusted input)
| Limit | Value | Error text |
|---|---|---|
| file size | 256 KiB (262 144 bytes) | `location: file is N bytes, limit 262144` |
| JSON nesting / tokens | parser limits of `bb3d_json` (depth, node count, string length) | `location JSON: …` |
| objects / light sources / walk paths / points / uncertain / photos | 112 / 6 / 4 / 16 per path / 16 / 8 | `"objects" has N entries, limit 112` |
| strings | id ≤ 47 bytes, label ≤ 47, material ≤ 63, object note ≤ 199, PV note ≤ 300, text ≤ 639, generator name ≤ 95 | `"…" longer than N bytes` |
| numbers | positions ±100 m, room 1…60 m, height 2…20 m, scale 0.05…20, yaw ±360 | `"value" = X out of range [lo, hi]` |
| errors reported per file | first 32 | — |
| geometry after import | world triangle cap 200 000 (scene-wide) | `N triangles exceeds the limit of 200000` |
The layer is data only: no paths outside a bare file name, no scripts, no URLs are followed, nothing is executed.

## 8. Valid example (minimal, hand-written — category: manual reference)
Validated locally with the C validator (`d3dtool import-location` → `IMPORTED … objects=3 starter_shots=3`) and with Python
`jsonschema` (0 errors) on 2026-12-06 (local aarch64 Linux build, not CI).
```json
{
  "schema": "blueberry.director3d.location", "schema_version": 1,
  "location_id": "example-small-office", "revision": 1,
  "title": {"en": "Small office (contract example)"},
  "units": "m", "up_axis": "z", "handedness": "right", "forward_axis": "+y",
  "generator": {"kind": "manual-reference", "name": "contract example (hand-written)", "prompt_ref": "PHOTO_TO_SCENE_AI_PROMPT.md v1"},
  "source_photos": [{"id": "p1", "file": "office.jpg", "sha256": "0000000000000000000000000000000000000000000000000000000000000000",
                     "width_px": 4032, "height_px": 3024, "rights": "taken by the user", "view": "from the door toward the window wall"}],
  "scale": {"method": "user_measurement", "reference": "user: the desk is 160 cm long", "provenance": "user_provided", "confidence": 0.8},
  "camera_estimate": {"pos": {"value": [0.0, -1.6, 1.5], "provenance": "inferred", "confidence": 0.4}, "target": [0.0, 1.7, 1.1], "fov_v_deg": 55, "aspect": "4:3"},
  "assessment": {"summary": {"en": "Small office: desk under a window on the far wall, bookshelf on the left wall."}},
  "room": {"type": "indoor",
           "width":  {"value": 3.2, "provenance": "inferred", "confidence": 0.5},
           "depth":  {"value": 3.6, "provenance": "inferred", "confidence": 0.4},
           "height": {"value": 2.7, "provenance": "inferred", "confidence": 0.5},
           "walls": ["north", "west", "east"],
           "floor_color": {"value": [0.62, 0.48, 0.34], "provenance": "observed", "confidence": 0.7},
           "wall_color":  {"value": [0.92, 0.91, 0.88], "provenance": "observed", "confidence": 0.7},
           "floor_material": "oak laminate", "wall_material": "matte paint"},
  "objects": [
    {"id": "desk", "asset": "desk", "label": "white desk",
     "pos": {"value": [0.0, 1.35, 0.0], "provenance": "observed", "confidence": 0.6},
     "yaw": {"value": 180, "provenance": "inferred", "confidence": 0.7},
     "scale": {"value": [1.0, 0.9, 1.0], "provenance": "user_provided", "confidence": 0.8},
     "color": {"value": [0.93, 0.93, 0.92], "provenance": "observed", "confidence": 0.7}, "material": "painted MDF"},
    {"id": "window_n", "asset": "window",
     "pos": {"value": [0.0, 1.78, 0.9], "provenance": "observed", "confidence": 0.6},
     "yaw": {"value": 180, "provenance": "inferred", "confidence": 0.8}},
    {"id": "shelf_w", "asset": "bookshelf",
     "pos": {"value": [-1.44, 0.2, 0.0], "provenance": "observed", "confidence": 0.5},
     "yaw": {"value": -90, "provenance": "inferred", "confidence": 0.7}}
  ],
  "light_sources": [
    {"id": "daylight", "kind": "window", "type": "panel",
     "pos": {"value": [0.0, 1.75, 1.6], "provenance": "observed", "confidence": 0.6}, "target": [0.0, 0.0, 1.0],
     "intensity": {"value": 1.0, "provenance": "inferred", "confidence": 0.4},
     "color_temp_k": {"value": 6000, "provenance": "inferred", "confidence": 0.3}, "size": [1.2, 1.4]}
  ],
  "uncertain": [
    {"id": "behind_camera", "area": "south wall", "text": {"en": "Not visible; wall left open."}},
    {"id": "east_corner", "area": "east wall", "text": {"en": "Cut off by the frame; depth of the room beyond the desk is a guess."}}
  ]
}
```
Complete real examples (agent-model-generated from photos): `spikes/director_3d/locations/supp_cabinet_room_1946.location.json`
(2 public-domain photos, 41 objects) and the three owner rooms (photos not redistributed).

## 9. Invalid examples and the exact error messages
Messages are `<json path>: <problem>`; every problem in the file is listed (up to 32), the import changes nothing.
Taken verbatim from Windows CI (`evidence_final/locations/import_invalid.txt`, run cited in the PR) for the 17 committed fixtures:

| Fixture (`fixtures/invalid_location/`) | Message |
|---|---|
| `bad_unknown_asset` | `location.objects[0]: "asset" = "grand_piano" is not an allowed location asset (see the contract's asset list)` |
| `bad_person_in_location` | `location.objects[0]: "asset" = "mannequin" is not an allowed location asset (see the contract's asset list)` |
| `bad_provenance_value` | `location.objects[1].pos: "provenance" = "guessed" is not one of the allowed values` |
| `bad_unknown_high_confidence` | `location.objects[2].pos: a value with provenance "unknown" cannot have confidence above 0.5` |
| `bad_confidence_range` | `location.objects[3].pos: "confidence" = 1.5 out of range [0, 1]` |
| `bad_missing_generator` | `location.generator: missing generator object (who produced this interpretation)` |
| `bad_photo_path` | `location.source_photos[0]: "file" must be a bare file name (no folders)` |
| `bad_photo_sha` | `location.source_photos[0]: "sha256" must be 64 lowercase hex characters` (+ `must be lowercase hex`) |
| `bad_units` | `location: "units" must be "m"` |
| `bad_room_too_large` | `location.room.width: "value" = 500 out of range [1, 60]` |
| `bad_measurement_provenance` | `location.scale: method user_measurement needs provenance "user_provided"` |
| `bad_unknown_field` | `location.objects[0]: unknown field "height_m"` |
| `bad_schema_version` | `location: unsupported schema_version 7 (this build reads 1)` |
| `bad_wall_name` | `location.room: walls[1] must be north|south|east|west` |
| `bad_vector_arity` | `location.objects[4].pos: "value" must be an array of 3 numbers` |
| `bad_oversized` | `location: file is 276480 bytes, limit 262144` |
| `bad_json_syntax` | `location JSON: line 1: unterminated string` |

CI: `location_invalid_rejected` PASS — 17/17 rejected with the expected message. In the Lab the same list is shown under the import
button (screenshot `lab_18_import_location_invalid_en.png` is in the CI evidence artifact).
The JSON Schema rejects the same 17 files (16 by schema, 1 as invalid JSON; local `jsonschema` check) and accepts all 4 committed layers.

Multi-error example (the minimal file with six mistakes; local C validator output):
```
INVALID invalid.location.json
  - location.room.width: "value" = 75 out of range [1, 60]
  - location.objects[0]: "asset" = "sofa" is not an allowed location asset (see the contract's asset list)
  - location.objects[1].pos: "provenance" = "guess" is not one of the allowed values
  - location.objects[2]: unknown field "height"
  - location.objects[3]: "asset" = "mannequin" is not an allowed location asset (see the contract's asset list)
  - location.objects[3].pos: a value with provenance "unknown" cannot have confidence above 0.5
```

## 10. Import workflow ("Import Location Scene")
1. Owner gives photos + [PHOTO_TO_SCENE_AI_PROMPT.md](PHOTO_TO_SCENE_AI_PROMPT.md) (copy block) to any multimodal model; optionally one real measurement.
2. Save the reply as `something.location.json` (UTF-8). Optionally copy the photos into `refs\` next to `director_lab.exe` (same file names) for the reference panel.
3. Lab → **Import location scene…** → pick the file. On success: status `Imported location "<id>": N objects; starter plan added (presenter, phone on tripod, ring light, 3 shots)`.
   On failure: `Import failed: N problem(s) in <file>` plus the list above; the current scene is untouched.
4. Edit the plan (move presenter/phone/light, Wide/Medium/Close-up, camera moves, Quality toggle), compare with the photo
   (*Reference photo* toggle; the Lab checks the SHA-256 and warns on mismatch), export storyboard / GLB / scene JSON.
   Edits to location objects are written back to the layer with their provenance kept.
Headless equivalent: `d3dtool import-location LOC.json OUT.plan.json` (CI: Cabinet Room import + starter plan in 32–36 ms).

## 11. Versioning
`schema_version` is an integer; this build reads 1 and rejects others with a clear message. Additive changes (new asset ids,
optional fields) → v2 with a migration in Blueberry; the model contract (prompt) carries `prompt_ref` so outputs are traceable to the prompt revision.
