# VISUAL_FIDELITY_REPORT — from "blocky primitives" to a soft clay diorama
Revision 1.0.0 | 2026-12-06 | Phase 01R-B final validation, Agent B

**Evidence run:** Windows CI run [47649776805](https://github.com/hassan-anari/Blueberry/actions/runs/47649776805) on commit `af4c247`
(code identical to the PR head; later commits are documents only). Text evidence: `evidence_final/`; images: `screenshots/final_validation/`.
"A" = the renderer + assets of the owner-tested build (`1bb1044`), rebuilt from source **in the same CI job** and run on the same JSON.
"B" = this branch. Same scene JSON, same camera, same resolution; only renderer and asset code differ.

## 1. Verdict
The owner's "blocky / angular / primitive" impression had five concrete causes, each in a different stage. All five are addressed in B
without photorealism, without textures and without a GPU. The look is now a soft, matte "clay diorama": smooth curved surfaces, rounded
furniture edges, recognisable equipment, soft ambient light with contact darkening, soft-edged shadows and anti-aliased edges.
The price is CPU time: interactive frames are ~3.2× slower than A on the same CI VM (still interactive: 19 ms per orbit frame in the
Lab window), see §5 and UPDATED_PERFORMANCE_REPORT.md. Owner check of the look is **PENDING (owner)**.

![A vs B on the three built-in scenes](screenshots/final_validation/scenes/scenes_A_vs_B_sheet.png)
*Rows: talking head, cafe product demo, outdoor walk. Columns: A legacy, B interactive, B quality. Windows CI, 1280×720 each (full-res files in `screenshots/final_validation/scenes/`).*

## 2. Where the blockiness came from (diagnosis on the A code: `bb3d_mesh.c`, `bb3d_assets.c`, `bb3d_render.c`, `bb3d_glb.c`)
| # | Stage | Cause in A | Visible symptom |
|---|---|---|---|
| 1 | Normals | every triangle shaded with its **face normal** (flat shading); meshes had no per-vertex normals | cylinders, spheres, heads and trees look faceted; every polygon boundary is a hard brightness step |
| 2 | Geometry | curved parts built with **4–8 segment cylinders** and plain boxes; no bevels; boxy mannequin (box torso, box limbs); generic equipment silhouettes | "primitive" silhouettes, sharp 90° furniture edges, camera = two boxes, ring light = coarse polygon |
| 3 | Lighting | lights evaluated per face + a **constant ambient term** | unlit sides flat grey/black, no sense of the room bouncing light, no grounding |
| 4 | Shadows | single key-light shadow map, **hard 2×2 lookup**, small map | stair-stepped, hard shadow edges; objects look pasted onto the floor (no contact darkening) |
| 5 | Rasterisation | **1 sample per pixel**, no anti-aliasing | jagged edges on thin stands, tripod legs, frame lines |
| 6 | GLB export/import | exporter wrote **flat face normals**; importer **ignored the NORMAL attribute** | Forma/Jolteon round trips also looked faceted; smooth Forma geometry was flattened on import |

## 3. What changed (B) — all in `spikes/director_3d/src/core/`
| Area | Change | Hard edges kept? |
|---|---|---|
| Normals (`bb3d_mesh.c`) | per-vertex normals generated with a **50° crease angle**: faces meeting at < 50° are smoothed, sharper edges stay split | yes — box corners, table edges, wall/floor seams stay crisp |
| Builders (`bb3d_mesh.c`) | `rbox` (rounded/bevelled box, k segments per radius), `lathe` (profile revolve), `loft`/`capsule`, `torus`, `sphere`; 10–40 segments chosen per part size instead of a global 4–8 | — |
| Assets (`bb3d_assets.c`) | equipment remodelled: mirrorless camera (body, grip, hump, dial, lens barrel, front element, screen), tripod (spider, centre column, pan head + handle, two-section legs, rubber feet), ring light (torus diffuser + housing + yoke + phone arm), softbox (tapered box + speed ring), light stand; mannequin re-proportioned with capsule limbs, rounded torso, neck, head; **25 new clay assets** for photo-derived rooms, library 27 → 52 (`evidence_final/assets/asset_inventory.json`): bookshelf with books, desk, office chair, monitor, window, door, wall panel, generic rounded block, cone and linear pendants, track light, bar stool, cafe table, bentwood chair, banquette, wall cabinet, picture frame, vase with flowers, clothing rack, round mirror, display table, rock, large plant, rug, AC unit | — |
| Fix in this round | `camera_on_tripod`: the camera body floated 3.7–4.7 cm above the pan head (visible in the first A/B/C/D renders) → now seated (`bb3d_assets.c`, `bb3d_render.c`, commit `af4c247`) | — |
| Shading (`bb3d_render.c`) | lighting per vertex with interpolated (Gouraud, perspective-correct) results; **hemispheric ambient** (sky/ground tint by normal.z); **wrapped diffuse** for a soft terminator; soft highlight shoulder in the tone curve | — |
| Ambient occlusion | cheap analytic approximation: floor AO from a depth-only height map rendered from below (contact darkening under furniture and people), wall/corner AO by distance to walls/floor, object base darkening | — |
| Shadows | deferred, one bilinear **PCF** lookup per visible pixel (2×2 taps interactive / 3×3 wider taps quality), 640 px map interactive / 1024 px quality | — |
| Anti-aliasing | interactive: light luma-edge smoothing post pass (does not touch ids/depth); **quality mode** (`BB3D_DRAW_QUALITY`): 2×2 supersampling in horizontal strips (bounded memory) | — |
| Materials | one consistent matte/clay preset; colour per object/material; no textures, no PBR (by design) | — |
| GLB (`bb3d_glb.c`) | exporter writes the crease-smoothed normals; importer keeps `NORMAL` when present (falls back to crease smoothing when absent) | — |
| Picking/determinism | ids and depth resolved on the output grid in both modes → picking exact; single-threaded fixed order → identical pixels for identical input | — |

## 4. Measured on Windows CI (run 47649776805)
| Check | Result | Source |
|---|---|---|
| Smooth normals survive GLB export → re-import | 51/51 primitives carry NORMAL; re-imported normals deviate **12.66°** from faces (smooth); legacy export **0.02°** (flat); legacy importer `has_normals=0` | `selftest.txt` `glb_normals_roundtrip` |
| Exported scene 01 (fixed normals) | 48/48 primitives with NORMAL, mean vertex-vs-face 12.50° | `compare/abcd/blueberry_glb_inspect.jsonl` |
| Forma GLBs carry smooth normals | ring light 10.92°, softbox 4.93°, camera on tripod 4.52°, armchair 6.83° (all primitives have NORMAL) | `compare/abcd/forma_glb_inspect.jsonl` |
| Determinism | interactive and quality renders bit-identical across runs (`deterministic_render[1-3]`, `quality_preview_deterministic` 5e53dc63… == 5e53dc63…) | `selftest.txt` |
| Picking / editing unchanged | Lab drag test: scene hash 5e6297d0… → 0c418190…, host x = 0.289 m, selected id correct | `lab_shots_log.txt` |
| Storyboard = preview | `storyboard_matches_preview[1-3]`, `quality_storyboard` (quality frame hash found in manifest) | `selftest.txt` |
| Triangles (built-in scenes) | A 1 482–1 634 → B 15 030–16 122 world triangles (≈ 10×; still small); photo rooms 20 930–33 862 | `bench_ci.json`, `compare/bench_A_legacy.json` |

Locally (aarch64 Linux sandbox, labelled local): the legacy exporter's mean vertex-vs-face angle was 0.55° vs 13.1° fixed — same conclusion as CI.

## 5. Cost (Windows CI, same VM, same JSON; medians)
| | A legacy | B interactive | B quality |
|---|---|---|---|
| Viewport 1280×720, built-in scenes | 11.8–28.7 ms | 40.3–90.6 ms | 159.9–411.4 ms |
| 9:16 preview 540×960 | 29.8–33.7 ms | 83.3–88.2 ms | 385.4–389.4 ms |
| Lab orbit frame (388×457 viewport, 120 frames) | 4.96 ms avg (baseline run 47572901306, 388×485) | 19.17 ms avg, p95 20.68 | — (quality is for stills) |
Quality mode is used for storyboard export and on demand ("Quality" toggle); interactive editing uses the interactive path and never
renders when nothing changed (0 renders in 10 s idle, 0 while minimized). Mitigations if the owner finds dragging sluggish on a large
window (not implemented; proposal): render at half resolution while a drag is in progress, then refine; split the raster into 2–4 threads.

## 6. Before/after images (all public: synthetic scenes)
| What | File |
|---|---|
| A/B/C/D, four assets, contact sheet | `screenshots/final_validation/abcd/abcd_contact_sheet.png` (full-res per asset in `abcd/<asset>/`) |
| Built-in scenes A vs B (persp + shot frames) | `screenshots/final_validation/scenes/*_A_legacy*.png`, `*_B_interactive*.png`, `*_B_quality*.png` |
| Director Lab UI with the new renderer | `screenshots/final_validation/lab/lab_00…12, 19–21` |
| Public-domain photo room (Cabinet Room 1946) | `screenshots/final_validation/cabinet_room/` |

## 7. Remaining visual limitations
* Still a stylised low-poly look by design: no textures, no reflections, no depth of field, no global illumination; AO is an approximation.
* Mannequin is improved but generic: no face, simplified hands; in 9:16 medium/close-ups the head still reads angular (low segment count on the jaw), the shoulder joints show small seams and the shirt hem a zig-zag edge (`cabinet_room/s2_medium_9x16_quality.png`). Raising the head/torso segment count is the cheapest next visual win.
* Asset vocabulary is finite: photographed furniture is mapped to the nearest library asset (e.g. leather armchairs → `chair`).
* Shadows only from the key light; fill/back/practical lights do not cast shadows.
* Interactive mode uses an edge-smoothing pass, not true multisampling; thin lines can still shimmer slightly while orbiting (quality mode does not).
