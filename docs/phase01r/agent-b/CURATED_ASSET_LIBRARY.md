# Curated Asset Library — `bb.assets.interior@1.0.0` (Phase 01R-B)

**Scope decision (documented reduction):** the original 20–30 asset figure was an engineering evaluation target. This pass
keeps **12 curated CC0 models** (+ 16 materials in `bb.materials.core`) because they are sufficient to demonstrate the
functionality that matters — import with UVs/normals, metric size, material binding, CPU and GPU rendering, versioned
references, post-build installation and graceful absence. No further assets were generated merely to raise the count.

Package: 34 files, **2,617,414 bytes** (measured from the committed pack). Models gltfpack-optimised GLB, textures ≤ 512 px.
Source of every model: Poly Haven (CC0-1.0); per-model authors, source URLs and source-file MD5s in `ASSETS.json`.

| Model id | Category | Triangles | Size x × y(up) × z, m (glTF) | Model / texture bytes | Faithful substitution in an owner room |
|---|---|---|---|---|---|
| plant_potted_succulent | plant | 8,929 | 0.168 × 0.268 × 0.185 | 234,348 / 63,149 | **yes** — replaces procedural `plant`, `plant_large` |
| chair_lounge_midcentury | seating | 6,148 | 1.009 × 1.169 × 1.190 | 172,552 / 53,293 | no |
| chair_arm_modern | seating | 8,916 | 0.820 × 1.023 × 0.987 | 242,436 / 61,851 | no |
| ottoman_leather | seating | 4,240 | 0.885 × 0.624 × 0.621 | 116,348 / 34,018 | no |
| sofa_two_seat | seating | 2,728 | 1.807 × 0.710 × 0.818 | 76,588 / 30,326 | no |
| table_side_oak | table | 2,756 | 0.550 × 0.551 × 0.450 | 118,932 / 58,647 | no |
| table_coffee_round | table | 4,044 | 1.301 × 0.491 × 1.301 | 127,312 / 36,835 | no |
| shelves_display_oak | storage | 3,174 | 0.372 × 1.556 × 1.078 | 108,896 / 47,139 | no |
| shelves_steel_frame | storage | 8,396 | 2.351 × 2.312 × 0.721 | 262,980 / 93,478 | no |
| lamp_ceiling_dome | lighting | 5,602 | 0.432 × 0.952 × 0.432 | 149,068 / 85,068 | no |
| vase_ceramic_white | decor | 10,296 | 0.204 × 0.400 × 0.204 | 240,372 / 8,622 | no |
| frame_hanging_print | decor | 2,586 | 0.594 × 0.841 × 0.016 | 85,848 / 70,102 | no |

## Validation (CI `materials-test`, Windows)

* every model's file is listed and SHA-256-verified in `pack.json`; all 12 import through `bb3d_glb_import_ex` with UVs and
  normals, and their imported bounds match the recorded dimensions within 2 % (`mat_asset_lookup`);
* **correction made in this pass:** `shelves_steel_frame` was recorded as 2.351 × 2.362 × 0.976 m because the builder took raw
  accessor bounds and ignored the drawers' node translations. The model file is unchanged; `ASSETS.json` now records
  2.351 × 2.312 × 0.721 m, `pack.json` carries the new hash, and `tools/build_asset_pack.py` applies node translations (and
  refuses rotated/scaled nodes rather than mis-stating bounds);
* pivots: as authored; the renderer places a `pack:` model with its footprint centred on the object origin and its base on the
  floor; a procedural override is fitted into the procedural asset's footprint.

## Use

* Owner rooms: only the potted plant is substituted automatically. The other furniture does **not** faithfully match the
  objects in the owner reference rooms and is therefore not forced into them.
* All 12 models are demonstrated in `fixtures/asset_gallery/asset_gallery.json`, an **evaluation gallery scene that is not a
  reconstruction of any owner location**, through `pack:<id>@1.0.0` references, rendered by the CPU renderer (A1) and R3D (B1).
