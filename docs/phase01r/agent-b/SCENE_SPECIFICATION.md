# Blueberry Director 3D — Scene Specification v1 (`blueberry.director3d.scene`)
Revision 0.1.0 | 2026-12-05 | Phase 01R-B, Agent B | Status: **PROPOSED** (implemented and tested in the spike; not frozen for the product)

Implementation: `spikes/director_3d/src/core/bb3d_scene.{h,c}` (model, strict parser, validation, canonical writer),
`bb3d_json.{h,c}` (bounded JSON reader). Examples: `spikes/director_3d/scenes/*.json`. Hostile/malformed cases: `spikes/director_3d/fixtures/invalid/`.

## 1. Principles
1. **Blueberry owns the format.** It is not Forma-Pipe, Jolteon-Pipe, BoneDry-Pipe, glTF or any provider's schema. Engines are reached only through
   adapters that read a *validated* scene (`bb3d_adapters.c`); GLB is an export, not the source of truth.
2. **Provider-independent and untrusted.** A scene produced by an AI provider is treated like a file from the internet: strict schema, closed set of
   fields, numeric bounds, reference checks, resource limits, safe relative paths with SHA-256 for any external asset, no code, no shell, no URLs.
3. **Deterministic.** The canonical writer emits fields in a fixed order with fixed rounding (4 decimals, i.e. 0.1 mm / 0.0001°), so equal scenes are equal
   bytes; `scene_hash` = FNV-1a-64 of the canonical JSON. Rendering the same scene with the same build gives the same pixels (tested, §8).
4. **Explicit uncertainty.** Room size, measurements and assumptions carry a certainty (`measured | estimated | unknown`) and bilingual notes.
5. **Bilingual text, Persian first.** Every human-readable string is `{ "fa": "...", "en": "..." }`. IDs are ASCII.

## 2. Units and coordinate conventions
| Item | Convention |
|---|---|
| Length | metres (`"units": "m"`, required) |
| Axes | right-handed, **Z up** (`"up_axis": "z"`, `"handedness": "right"`); floor is z = 0 |
| Forward | an asset's local front is **+Y** (`"forward_axis": "+y"`); actor `yaw` 0 faces +Y, 180 faces −Y |
| Room frame | room centred on the origin: x ∈ [−width/2, width/2], y ∈ [−depth/2, depth/2]; walls named north (+Y), south (−Y), east (+X), west (−X) |
| Rotation | `rot = [yaw, pitch, roll]` in degrees, applied R = Rz(yaw)·Rx(pitch)·Ry(roll) |
| Camera | `pos` + `target` (look-at) + `roll` (deg) + **vertical FOV** of the delivered frame (`fov_v_deg`) + `aspect` (`9:16` required, `16:9`, `4:5`, `1:1`) |
| Focal length | optional input `focal_equiv_mm`, converted to `fov_v_deg` under one declared convention: *the long edge of the frame maps to 36 mm* (full-frame-equivalent, long edge). The UI shows "≈ N mm FF-eq*" and never claims a phone-lens equivalence. |
| glTF export | Z-up scene under a root node rotated −90° about X (glTF is Y-up); cameras/lights use glTF's −Z forward |
| Compatibility | Forma, Jolteon and BoneDry are also Z-up metres; their GLB output converts to Y-up and back losslessly (Forma mug fixture bbox: Forma report `z 0.00..0.10` = Blueberry import `z 0.000..0.100`) |

## 3. Document structure
```jsonc
{
  "schema": "blueberry.director3d.scene", "schema_version": 1,
  "scene_id": "cafe-product-01", "content_id": "demo-content-002", "script_ref": "script-cafe-product-01",
  "revision": 2, "parent_revision": 1, "provenance": "simulated-ai-revision",
  "title": { "fa": "…", "en": "…" },
  "units": "m", "up_axis": "z", "handedness": "right", "forward_axis": "+y",
  "room":    { "type": "indoor|outdoor", "width": 6, "depth": 5, "height": 3, "certainty": "estimated",
               "walls": ["north","east","west"], "floor_color": [r,g,b], "wall_color": [r,g,b] },
  "objects": [ { "id", "asset", "pos": [x,y,z], "rot": [yaw,pitch,roll], "scale": [sx,sy,sz], "color"?, "label"?, "locked"? } ],
  "actors":  [ { "id", "asset": "mannequin", "pos", "yaw", "height", "pose": "standing|sitting|talking|pointing|walking", "color"?,
                 "path"?: [ { "t": seconds, "pos": [x,y,z] } ] } ],
  "lights":  [ { "id", "type": "softbox|ring|spot|point|sun|panel", "role": "key|fill|back|practical|ambient", "pos", "target",
                 "intensity": 0..10 (relative), "color_temp_k", "size": [w,h], "cone_deg", "enabled", "show_fixture" } ],
  "cameras": [ { "id", "body": "phone_on_tripod|camera_on_tripod|handheld_phone", "pos", "target", "roll", "fov_v_deg" | "focal_equiv_mm", "aspect" } ],
  "shots":   [ { "id", "name": {fa,en}, "camera", "subject", "framing": "custom|wide|medium|closeup", "duration_s",
                 "lights": [light ids on for this shot; empty = all enabled], "move": { "type": "static|push_in|pull_out|pan|orbit|dolly", "amount" },
                 "note"?: {fa,en} } ],
  "assumptions": [ { "id", "field", "certainty", "text": {fa,en} } ],
  "imports"?: [ { "id", "file": "relative/path.glb", "sha256": "…" } ]
}
```
Requirement coverage (assignment §4): scene ID ✔, content & shot IDs ✔ (`content_id`, `script_ref`, `shots[].id`), units & coordinates ✔, approximate room
dimensions with certainty ✔, floor & walls ✔, object IDs + asset refs + position/rotation/scale ✔, actor position/orientation ✔, poses ✔ (5 procedural poses),
camera position/rotation/target ✔ (look-at + roll), FOV ✔, focal-length representation ✔ (§2), aspect ✔, light type/position/direction/intensity ✔,
camera movement paths ✔ (`move`, evaluated parametrically, drawn as paths), actor blocking paths ✔ (`path` waypoints), shot duration ✔, revision ✔
(`revision`, `parent_revision`, `provenance`), explicit assumptions and uncertain dimensions ✔ (`assumptions[]`, `room.certainty`).

## 4. Semantics
* **Framing presets** are defined on the subject, not the lens: a frame covering head-top + headroom down to a body extent (close-up 0.45 m, medium 0.85 m,
  wide = full visible height + 0.25 m, scaled by actor height/1.75 m; objects use multiples of their height). `apply_framing` keeps the camera's horizontal
  direction to the subject, moves it to the distance that fills the vertical FOV, and (wide) raises it to the subject's eye line. The resulting `pos/target`
  are written back, so the stored scene stays explicit and reproducible; the preset is a label plus an operation, not hidden state.
* **Camera moves** are evaluated at time `t ∈ [0, duration]` with smoothstep easing: push-in/pull-out (fraction of distance, 0..0.9), pan (deg, target
  rotates about camera), orbit (deg, camera rotates about target), dolly (metres along camera-right). The same function feeds the preview, storyboard,
  overview path drawing, GLB export (t = 0) and the Jolteon adapter.
* **Actor blocking** is linear interpolation between waypoints; yaw follows the direction of travel; the renderer uses a procedural walking pose while
  the actor moves (BoneDry is evaluated separately for real rigs, see ENGINE_INTEROPERABILITY_REPORT.md).
* **Lights** are illustrative planning values (relative intensity, colour temperature, cone, size), never photometric quantities. A shot lists which
  lights are on; lights stay physically present (stands visible) when off.
* **Cameras are per-shot setups.** Shot renders hide camera bodies (another setup's tripod is not in frame); the overview shows all of them.

## 5. Validation of untrusted input (all enforced in code and tested)
| Rule | Limit / behaviour | Test fixture |
|---|---|---|
| Input size | ≤ 1 MiB scene file | `oversized_scene_file` (generated) |
| JSON grammar | RFC 8259 subset: no comments, trailing commas, NaN/Infinity; UTF-8 validated; duplicate keys rejected | `bad_json_syntax`, `bad_trailing_comma`, `bad_invalid_utf8`, `bad_duplicate_key`, `bad_nan_string` |
| Nesting / size | depth ≤ 32, ≤ 65 536 values, strings ≤ 4 KiB | `bad_deep_nesting` |
| Closed schema | unknown fields rejected at every level | `bad_unknown_field` (`"shell_command": "rm -rf /"`) |
| Versioning | `schema` must match; `schema_version` must be 1 | `bad_schema_version` |
| IDs | `[a-z0-9][a-z0-9_:-]{0,46}`, globally unique across entities | `bad_id_chars`, `bad_duplicate_id` |
| Counts | objects ≤ 128, actors ≤ 8, lights ≤ 12, cameras ≤ 8, shots ≤ 24, waypoints ≤ 32, imports ≤ 8 | `bad_too_many_objects` |
| Numeric bounds | coordinates ±100 m, room 1–60 m, height 2–20 m, scale 0.05–20, actor height 0.5–2.3 m, FOV 5–120°, intensity 0–10, colour temp 1800–12000 K, duration 0.5–600 s, push/pull 0–0.9, dolly ±10 m | `bad_out_of_range` |
| References | shot → camera / subject / lights must exist; assets must exist in the library; `import:<id>` must be declared | `bad_shot_camera`, `bad_missing_asset` |
| Geometry sanity | camera/light target ≥ 5 cm from position; people only in `actors` | `bad_camera_degenerate` |
| External assets | `file` must be a safe relative `.glb` path (no `..`, no absolute, no drive, `[A-Za-z0-9_./-]`), inside the scene folder, ≤ 16 MiB, SHA-256 must match, ≤ 200 000 triangles, embedded buffers only (no external/data URIs), cgltf validation | `bad_path_traversal`, `bad_absolute_path`, `bad_import_hash`, `oversized_geometry_rejected`, `oversized_file_rejected` |
| Execution | nothing in a scene is ever executed; engine scripts are generated by Blueberry from validated numbers and sanitised identifiers only; external engines run argv-only (no shell) with a timeout and `--no-fs` (Forma) | `engine_process_timeout_kill` |

Errors are collected (up to 32) with a JSON path and a plain message, e.g. `objects[1]: "pos"[1] = 1e+06 out of range [-100, 100]`.

## 6. Revisions and the AI loop
`revision` increases by one per accepted change; `parent_revision` links the chain; `provenance` records the source (`builtin`, `simulated-ai-fixture`,
`simulated-ai-revision`, later `user-edit`, `ai:<provider>`). Entity-level diffs use per-entity content hashes (`bb3d_object_hash` etc.), which also drive
"regenerate only what changed" in the renderer cache (§VIEWPORT_ARCHITECTURE). Approvals (BB-3D-010) are out of scope for this spike.

## 7. Open points for Phase 05
* Shot-relative time offsets for blocking (today an actor's path time = shot time).
* Lens model beyond FOV (sensor/crop, focus distance, depth of field) — deliberately absent; needs an owner decision on what creators need.
* Measured rooms from photos (BB-3D-003): the `certainty` fields are ready; reconstruction is not attempted.
* Schema migration policy (v1 → v2) and a JSON-Schema document for third parties.

## 8. Evidence
`selftest`: `scene_valid[1-3]`, `json_roundtrip[1-3]` (save → load → identical canonical bytes), `deterministic_render[1-3]` (two fresh worlds, same pixel hash),
`malformed_inputs_rejected` (18/18 with the expected message), `missing_scene_file`, `oversized_*`, `import_glb_scene`. Results: PERFORMANCE_REPORT.md §1 and the CI evidence artifact.
