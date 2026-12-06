# Material System Specification (Phase 01R-B renderer refinement)

Status: implemented on the branch (`src/core/bb3d_material.[ch]`), validated by `d3dtool materials-test` (12 tests) in CI.
Scope: an optional, declarative material layer shared by the CPU renderer (default) and the optional R3D GPU backend.
With no pack installed every renderer produces byte-identical output to the A0 baseline (`mat_a0_compatibility`).

## 1. Files of a material pack

| File | Content |
|---|---|
| `pack.json` | descriptor (schema `blueberry.director.asset-pack/1`): id, version, kind, licence, dependencies, every file with size + SHA-256 — see DIRECTOR_ASSET_PACK_SPECIFICATION.md |
| `materials.json` | list of materials (below) |
| `bindings.json` | room rules (floor/wall keyword → material), per-asset bindings (primary / other / accent colours), model overrides |
| `textures/*.jpg|png` | ≤ 1024 px (decoder limit `BB3D_TEX_MAX_PX`, larger images are refused) |
| `PROVENANCE.json` / `ASSETS.json` | per-material / per-model source URL, licence, authors, source-file checksums |

## 2. Material record

| Field | Meaning |
|---|---|
| `id`, `version` | immutable id; the first pack that defines an id wins (later packs cannot redefine it) |
| `texture_mode` | `detail` — sRGB texture with linear mean 0.80; albedo = the scene's measured colour × texel / 0.80 (the location's observed colour stays the truth, the texture adds grain/weave/joints). `albedo` — texture is the colour (curated models). `none` — scalar only |
| `base_color_texture`, `orm_texture`, `normal_texture`, `normal_scale` | optional maps; ORM/normal are used by the GPU backend only |
| `tile_m` [u, v] | physical metres per texture repeat (min 0.01 m) |
| `roughness`, `metallic`, `opacity`, `emissive` | scalar PBR parameters (GPU); the CPU renderer uses colour + detail texture + its existing lighting |

## 3. UVs, binding, rendering

* Meshes without UVs (all procedural assets, room shells) get **box-projected UVs in object space × instance scale / tile**, so
  textures keep real-world scale and do not swim when an object moves (`mat_uv_mapping`: 1 m face / 0.5 m tile = 2.000 repeats, ×2 scale = 4.000).
* Imported GLB models keep their authored UVs and normals (`mat_asset_lookup`: 12/12 models with UVs and normals).
* Binding: room floor/wall triangles whose colour equals the room colour get the material chosen by the location's material words
  (fallback `floor_default` / `wall_default`); object triangles get the asset binding (primary-colour-proportional parts → `primary`,
  listed accent colours → their material, rest → `other`).
* CPU renderer: bilinear wrapped sampling of the detail texture per pixel. GPU (R3D): PBR material with albedo/ORM/normal maps,
  per-triangle tangents from UV derivatives.

## 4. Failure behaviour

| Situation | Result |
|---|---|
| no pack / pack unusable | flat colours (A0), message in the Lab's renderer panel |
| texture missing or hash mismatch | that texture disabled, material degrades to flat colour, counted (`missing_textures`) |
| texture larger than 1024 px | refused by the decoder, counted, flat colour (`mat_malformed_inputs`) |
| `materials.json` missing/tampered, unsupported schema, malformed JSON, unsafe id | pack refused with a reason (`mat_invalid_pack_rejected`) |

## 5. Shipped pack `bb.materials.core@1.0.0`

16 materials (12 with detail + ORM + normal textures at ≤ 512 px, 4 scalar: plastic_satin, ceramic_glazed, glass_clear,
emissive_panel), all CC0 (Poly Haven / ambientCG, see PROVENANCE.json). 35 files, **1,099,880 bytes** on disk; 6.2 MB decoded
CPU detail textures (measured by `mat_texture_load`).
