# Asset Inventory and Provenance — Director 3D spike
Revision 0.1.0 | 2026-12-06 | Phase 01R-B, Agent B

## 1. Summary
* **27 procedural low-poly assets**, all original Blueberry work generated in C code (`spikes/director_3d/src/core/bb3d_assets.c`, 18,273 bytes of
  source). **No external model files**, no downloaded meshes, no scanned or AI-generated geometry → no third-party asset licence.
* Built on demand and cached by content key; all 27 together: **2,362 triangles, 56,248 bytes** of mesh data (`evidence/assets/asset_inventory.json`,
  produced by `d3dtool assets` on Windows CI). Build time per asset 0.0014–0.047 ms.
* Rooms (floor, walls, outdoor ground/sidewalk) are generated from the scene's `room` block, not from assets.
* Contact sheet of every asset (rendered by the spike's own renderer on CI): `evidence/assets/asset_library_contact_sheet.png`.

![Asset library](evidence/assets/asset_library_contact_sheet.png)

## 2. Required items (assignment §5) → assets
| Required | Asset(s) |
|---|---|
| Human mannequin | `mannequin` with 5 procedural poses (standing, sitting, talking, pointing, walking) and per-actor height/colour |
| Smartphone | `smartphone`, `phone_on_tripod` (camera body); `handheld_phone` camera body (drawn by the renderer, not an inventory entry; used in scene 03) |
| Camera | `camera`, `camera_on_tripod` |
| Tripod | `tripod` |
| Ring light | `ring_light` |
| Softbox | `softbox` |
| Microphone | `microphone` (desk, on arm), `boom_mic` |
| Table / counter | `table`, `counter` |
| Chair | `chair`, `stool` |
| Backdrop | `backdrop` |
| Basic environment geometry | `wall_segment`, `building_block`, `tree`, `bench`, `street_lamp` + generated room/ground |
| Extras used by the example scenes | `laptop`, `coffee_cup`, `plant`, `product_box`, `shelf`, `light_stand`, `led_panel` |

## 3. Full inventory (Windows CI output)
Scenes column: 01 talking head, 02 cafe product demo, 03 outdoor walk (objects, actors, camera bodies and light fixtures).

| id | category | English | فارسی | tris | verts | mesh bytes | bbox (m, x × y × z) | scenes |
|---|---|---|---|---:|---:|---:|---|---|
| `mannequin` | people | Human mannequin (posable) | آدمک انسان (قابل ژست) | 388 | 262 | 9,352 | 0.60 × 0.29 × 1.74 | 01, 02, 03 |
| `smartphone` | device | Smartphone | گوشی هوشمند | 12 | 8 | 288 | 0.07 × 0.01 × 0.16 | — |
| `camera` | device | Mirrorless camera | دوربین بدون آینه | 64 | 38 | 1,480 | 0.13 × 0.17 × 0.09 | — |
| `laptop` | device | Laptop (open) | لپ‌تاپ | 14 | 12 | 368 | 0.32 × 0.27 × 0.22 | 01 |
| `tripod` | support | Tripod (1.4 m) | سه‌پایه | 72 | 44 | 1,680 | 0.59 × 0.52 × 1.40 | — |
| `phone_on_tripod` | support | Phone on tripod (portrait) | گوشی روی سه‌پایه | 108 | 68 | 2,544 | 0.59 × 0.52 × 1.61 | 01, 02, 03 |
| `camera_on_tripod` | support | Camera on tripod | دوربین روی سه‌پایه | 136 | 82 | 3,160 | 0.59 × 0.52 × 1.58 | 01, 03 |
| `light_stand` | support | Light stand (1.8 m) | پایه نور | 72 | 44 | 1,680 | 0.57 × 0.50 × 1.81 | — |
| `ring_light` | light | Ring light 18in on stand | رینگ‌لایت روی پایه | 284 | 152 | 6,368 | 0.57 × 0.50 × 1.71 | 02 (AI revision r2) |
| `softbox` | light | Softbox 60x90 on stand | سافت‌باکس روی پایه | 82 | 64 | 2,080 | 0.60 × 0.68 × 2.06 | 01, 02 |
| `led_panel` | light | LED panel on stand | پنل LED روی پایه | 86 | 56 | 2,048 | 0.57 × 0.50 × 1.81 | 01, 03 |
| `microphone` | audio | Desk microphone on arm | میکروفون رومیزی | 92 | 52 | 2,096 | 0.14 × 0.18 × 0.34 | 01 |
| `boom_mic` | audio | Boom microphone on stand | میکروفون بوم | 124 | 74 | 2,872 | 0.57 × 1.27 × 2.02 | — |
| `table` | furniture | Table 120x70 | میز | 60 | 40 | 1,440 | 1.20 × 0.70 × 0.75 | 01, 02 |
| `counter` | furniture | Shop counter 160x60 | پیشخوان فروشگاه | 24 | 16 | 576 | 1.60 × 0.60 × 1.00 | 02 |
| `chair` | furniture | Chair | صندلی | 72 | 48 | 1,728 | 0.45 × 0.45 × 0.92 | 01, 02 |
| `stool` | furniture | Bar stool | چهارپایه | 60 | 40 | 1,440 | 0.38 × 0.38 × 0.74 | 02 |
| `shelf` | furniture | Wall shelf unit | قفسه | 84 | 56 | 2,016 | 1.23 × 0.35 × 1.80 | 01, 02 |
| `backdrop` | set | Paper backdrop 2.7 m | پس‌زمینه کاغذی | 188 | 130 | 4,568 | 3.27 × 1.12 × 2.43 | 01 |
| `plant` | prop | Potted plant | گلدان گیاه | 74 | 53 | 1,820 | 0.61 × 0.62 × 1.04 | 01, 02 |
| `product_box` | prop | Product box | جعبه محصول | 12 | 8 | 288 | 0.20 × 0.12 × 0.28 | 02 |
| `coffee_cup` | prop | Coffee cup | فنجان قهوه | 40 | 22 | 904 | 0.09 × 0.09 × 0.10 | 01, 02 |
| `tree` | environment | Tree (low-poly) | درخت | 94 | 75 | 2,404 | 2.28 × 2.34 × 4.20 | 03 |
| `bench` | environment | Park bench | نیمکت پارک | 48 | 32 | 1,152 | 1.60 × 0.47 × 0.85 | 03 |
| `building_block` | environment | Building facade block | بلوک ساختمان | 24 | 32 | 768 | 6.00 × 4.00 × 7.00 | 03 |
| `wall_segment` | environment | Wall segment 2 m | دیوار | 12 | 8 | 288 | 2.00 × 0.15 × 2.70 | 03 |
| `street_lamp` | environment | Street lamp | چراغ خیابان | 36 | 22 | 840 | 0.25 × 0.45 × 3.91 | 03 |

## 4. Third-party content in the package
| Item | Source | Licence | Pin |
|---|---|---|---|
| Vazirmatn Regular/Medium | https://github.com/rastikerdar/vazirmatn v33.003 | SIL OFL 1.1 | zip SHA-256 `0a9afd41…80854fdb` |
| Inter Regular/Medium | https://github.com/rsms/inter v4.1 | SIL OFL 1.1 | zip SHA-256 `9883fdd4…25756b11e` |
| Lucide icons (as bundled by CUI) | via CUI | ISC (per CUI's THIRD_PARTY.md) | CUI `0b8113f` |
| CUI | https://github.com/yappologistic/CUI | MIT | `0b8113f89134d5fc6771d4e97c1be76959261a81` |
| cgltf | https://github.com/jkuhlmann/cgltf | MIT | `85cd6238…`, SHA-256 `efb169de…` |
| stb_image_write | https://github.com/nothings/stb | MIT / public domain | `6b5799ba…`, SHA-256 `5d89edc8…` |
| `fixtures/import_ok.glb` (17,184 B mug) | modelled with Forma by this spike (`fixtures/mug.forma`) for the import test | test fixture from a Blueberry-written script; licence status of engine output not assessed (owner to confirm) | SHA-256 in `package_SHA256SUMS.txt` |

All pins are in `spikes/director_3d/cmake/D3Deps.cmake`; every download is SHA-256 verified at configure time.

**Gap before any distribution:** the package ships CUI's licence and `THIRD_PARTY.md`, the cgltf header and both OFL texts, but not the
separate licence texts for Lucide (ISC), stb_image_write and the Unicode data that CUI's `THIRD_PARTY.md` refers to. Add them to `licenses/`
(tracked as G-3D-11).

## 5. Limits and next steps
* Stylised flat-shaded look; no textures. Adequate for blocking and framing; not for client-facing renders (owner question, guide §4.4).
* Missing for typical creator shoots (candidates, owner to confirm): gimbal, phone clamp/selfie stick, desk lamp, monitor, sofa, kitchen counter,
  window with daylight, car interior. A curated, licensed external pack would come in as a separate optional package with recorded provenance
  (ADR-B05), imported through the bounded `imports` path (SHA-256 + size + triangle limits).
