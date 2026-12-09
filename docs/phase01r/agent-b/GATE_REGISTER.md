# Gate Register — Phase 01R-B (3D Director feasibility)
Revision 0.3.0 | 2026-12-06 | Phase 01R-B, Agent B (renderer refinement final pass: G-3D-23 updated, G-3D-37 … G-3D-50 added)

Status values: **PASS (CI)** = demonstrated by automated evidence on Windows CI · **PASS (CI, simulated)** = demonstrated with deterministic fixtures,
no live AI · **PARTIAL** · **PENDING (owner)** = needs the owner's hands-on check (WINDOWS_VALIDATION_GUIDE.md) · **NOT RUN** · **N/A**.
Evidence paths are relative to this folder; G-3D-01…23 cite run 47570979367 (`evidence/README.md`); the final-validation gates cite run 47649776805 (`evidence_final/README.md`), which also re-ran every earlier test on the current code (selftest 44/44, AI sim 11/11, 22 Lab shots lab_00–lab_21, engines 18/18). Target IDs BB-3D-xxx are from PR #5
`docs/phase00/DIRECTOR_3D_EVALUATION.md` @ `f8d144a`.

| Gate | Requirement (assignment §) | Targets | Status | Evidence |
|---|---|---|---|---|
| G-3D-01 | Native Windows x64 build via GitHub Actions; portable artifact (exe, DLL, scenes, assets, checksums, tests, guide) without dev tools (§12) | — | **PASS (CI)** | workflow `phase01r-b-director-3d.yml`; `evidence/build.log`, `binary_sizes.txt`, `package_SHA256SUMS.txt`, `dll_dependencies.txt` (no non-system DLLs); artifact `BlueberryDirectorLab-phase01r-b-win64` |
| G-3D-02 | Blueberry-owned, versioned, provider-independent scene spec with all §4 fields; adapters translate it to engines (§4) | BB-3D-001, BB-3D-009 | **PASS (CI)** | SCENE_SPECIFICATION.md; `scene_valid[1-3]`, `json_roundtrip[1-3]` in `evidence/selftest.txt`; adapter outputs `evidence/engines/*/scene.forma`, `*.jolt`, `actor.bd` |
| G-3D-03 | Untrusted spec validation: schema, paths, numeric bounds, asset refs, resource limits; no shell/generated code (§4) | BB-3D-002 | **PASS (CI)** | `malformed_inputs_rejected` 18/18, `oversized_scene_file`, `oversized_geometry_rejected`, `oversized_file_rejected`, `engine_process_timeout_kill` |
| G-3D-04 | Real interactive 3D viewport: perspective/top/iso, orbit/pan/zoom, select, translate, rotate, camera & light selection, reset, grid, axes, frusta (§6) | BB-3D-005 | **PASS (CI)** with injected mouse input · **PENDING (owner)** for feel/DPI | `screenshots/lab_01`–`lab_08`; `lab_shots_log.txt` (drag changes scene hash `5e6297d0…`→`2b30e0c3…`, host x = 0.289 m) |
| G-3D-05 | Move a camera, actor or light and see the updated scene and preview (§6, §7) | BB-3D-006 | **PASS (CI)** | `lab_02_actor_dragged_preview_updates_en.png`, `lab_03_light_moved_shot2_pushin_end_en.png`, `lab_04_orbit_camera_selected_en.png` |
| G-3D-06 | Separate 9:16 camera preview (16:9 optional); FOV, height, distance, wide/medium/close-up; frustum; ≥ 3 shots; consistent updates (§7) | BB-3D-007 | **PASS (CI)** | `shots_frame_subject[1-3]` (subject fill 0.39–0.94, distance and ≈ mm per shot); `renders/talking_head_s3_16x9_t2.5.png`; screenshots |
| G-3D-07 | Storyboard frames correspond to the same scene + camera spec (§7, §11) | BB-3D-011 | **PASS (CI)** | `storyboard_matches_preview[1-3]` (preview pixel hash found in storyboard manifest), `deterministic_render[1-3]`; `storyboards/` |
| G-3D-08 | Lighting: key/fill/back, ring-light-only, light placement editing, illustrative direction, basic shadows (§8) | BB-3D-008 | **PASS (CI)** — illustrative, not photometric | scenes 01/02 (key/fill/rim), AI r2 ring-only (`lab_10`, `lab_11`), key-light shadow map; `lab_03` |
| G-3D-09 | Simulated AI: load approved script + structured spec, assemble, display, change an equipment constraint, regenerate only what changed, preserve unaffected objects, export revised storyboard (§9) | BB-3D-002, BB-3D-010 (partial) | **PASS (CI, simulated)** | `ai_sim.txt` 11/11: removed 2, added 1, modified 3, unchanged 15; 2 new meshes / 20 reused; 10 objects + 1 actor identical by hash; `ai/` r1/r2 storyboards; `lab_09`–`lab_11`. User approvals of revisions not implemented |
| G-3D-10 | Camera moves (static, push-in, pull-out, pan, orbit, dolly) and path visualisation; actor blocking (§8) | BB-3D-012 | **PASS (CI)** | `lab_03` (push-in end), `lab_06` (pan), `lab_07` (walk + dolly, t = 3 s), storyboards start/end frames |
| G-3D-11 | Licence and provenance of every component; distribution obligations recorded separately (§2, §5) | BB-3D-004 | **PARTIAL** | ASSET_INVENTORY.md, ENGINE_COMPARISON §5. Open: Rust crate dependency audit of the engines; ship Lucide/stb/Unicode licence texts |
| G-3D-12 | Forma: Windows build, geometry, composition, materials, GLB export, PNG preview, CPU-only, narrow boundary (§2) | — | **PASS (CI)** | `forma_scene_generation`, `forma_glb_into_blueberry_viewport` ×3; `engines/build_summary.json` |
| G-3D-13 | Jolteon: Windows build, import of Forma geometry, camera/FOV, lighting/shadows/materials, portrait render, CPU performance, Windows acceleration (§2) | — | **PASS (CI)** for CPU; **Windows acceleration: none exists** (GPU backend is Apple Metal only) | `jolteon_shot_render`, `forma_to_jolteon_render`, `jolteon_framing_agrees` (≤ 0.4 % of frame) ×3; `jolteon_help.txt` |
| G-3D-14 | BoneDry: Windows build, rig, procedural movement, animated GLB compatibility (§2, §8) | BB-3D-013, BB-3D-014 | **PASS (CI)** for evaluation; playback in our viewport **NOT RUN** (not implemented) | `bonedry_walk_clip` ×3 (cgltf: 1 skin, 1 animation) |
| G-3D-15 | Persistence & export: scene JSON save/load, GLB, storyboard PNG, camera PNG, multiple shot configurations, deterministic reconstruction, clear errors (§11) | BB-3D-011 | **PASS (CI)** | `json_roundtrip`, `glb_export_reimport`, `storyboard_export`, `missing_scene_file`, `import_glb_scene`; `glb/inspect.jsonl` |
| G-3D-16 | Robustness: malformed data, unsupported assets, oversized geometry, cancellation, repeated create/destroy (§11) | — | **PASS (CI)** | `storyboard_cancellation`, `repeated_create_destroy_150` (RSS 6.4 → 6.4 MB), `bad_missing_asset`, oversize tests |
| G-3D-17 | Modularity: 3D module separate from Core, on-demand load/unload, resource release, no rendering when unchanged/minimized (§10) | BB-3D-005 | **PASS (CI)** · owner check **PENDING** | `module_load_unload_30`; `lab_bench_ci.json`: idle 0.000 CPU-s / 0 renders, 0 renders minimized, 35.3 → 24.7 MB on close; `lab_00`, `lab_12` |
| G-3D-18 | Measurements without misleading benchmarks: sizes, startup, latencies, frame times, RAM, CPU/GPU, revisions (§10) | — | **PASS (CI)** for what is listed; GPU utilisation and CPU % while rendering **NOT RUN** | PERFORMANCE_REPORT.md (§7 lists unmeasured items) |
| G-3D-19 | Persian/English UI with Vazirmatn/Inter and Lucide icons (§5) | — | **PASS (CI)** screenshots · **PENDING (owner)** visual check | `lab_05`, `lab_06`, `lab_11`, `lab_12` (FA, RTL) |
| G-3D-20 | Owner judgement: usefulness for real shoots, framing vs. own phone, CPU speed on own PC (guide §4) | — | **PENDING (owner)** | WINDOWS_VALIDATION_GUIDE.md |
| G-3D-21 | Approximate location layout from photos/measurements (BB-3D-003) | BB-3D-003 | **PASS (CI)** for approximate layout from photos (no metric claims); measurement-based scale implemented, **not exercised with a real measurement** | G-3D-29…31; PHOTO_TO_SCENE_FEASIBILITY.md |
| G-3D-22 | Live AI provider producing scene specs | — | **NOT RUN** (third-party provider) by design; agent-model-generated location layers exist (G-3D-30) | ADR-B07, ADR-B10 |
| G-3D-23 | GPU rendering backend on Windows | — | **PASS (CI, software OpenGL)** functional + safe fallback; **PENDING (owner)** on physical GPUs | G-3D-40…44; R3D_INTEGRATION_REPORT.md; ADR-B12 |
| G-3D-24 | Visual fidelity: smooth normals with hard creases, rounded/bevelled furniture, better mannequin and equipment, AA, soft ambient, AO approximation, soft shadows, consistent clay materials (final §2) | — | **PASS (CI)** for implementation and before/after renders · **PENDING (owner)** look | VISUAL_FIDELITY_REPORT.md; `screenshots/final_validation/scenes/`, `abcd/` |
| G-3D-25 | Lightweight/deterministic/correct picking preserved after the visual work (final §2) | — | **PASS (CI)** | `deterministic_render[1-3]`, `quality_preview_deterministic`, Lab drag test in `evidence_final/lab_shots_log.txt`, idle 0 renders |
| G-3D-26 | A/B/C/D comparison with identical geometry/camera/framing, full-res, measured (final §3) | — | **PASS (CI)** | RENDERER_COMPARISON.md; `evidence_final/compare/abcd/*/abcd.json`; 12/12 Jolteon runs exit 0 |
| G-3D-27 | Normals/material/detail loss in GLB import/export determined (final §3) | — | **PASS (CI)** — loss found in our exporter (flat) and importer (ignored NORMAL), fixed; Forma keeps normals | `glb_normals_roundtrip`; `forma_glb_inspect.jsonl` |
| G-3D-28 | Forma as development-time baked asset library (final §3) | BB-3D-004 | **PASS (CI)** for 4 representative assets; library curation/licence review **OPEN** | `assets_forma/*.forma`; ADR-B09 |
| G-3D-29 | Rendering modes: interactive + quality preview on the same scene/camera; no continuous rendering (final §4) | — | **PASS (CI)** | quality vs interactive hashes in `quality_preview_deterministic`; `lab_bench_ci.json` idle/minimized 0 renders |
| G-3D-30 | ≥ 2 real-photo locations with provenance: single-photo + multi-photo; items 1–12 (final §5) | BB-3D-003 | **PASS (CI)** multi-photo (public domain, Cabinet Room 1946) · **PARTIAL** single-photo: 3 real owner photos, rights unverified → not redistributed (delivered privately) · owner multi-photo **NOT RUN** | PHOTO_TO_SCENE_FEASIBILITY.md; `refs/SOURCES.md` |
| G-3D-31 | AI boundary: strict JSON Schema, conventions, asset ids, materials, room geometry, confidence/provenance, limits, prompt, valid/invalid examples, clear errors; Import Location Scene (final §6) | BB-3D-002 | **PASS (CI)** | MULTIMODAL_SCENE_GENERATION_CONTRACT.md; `location_invalid_rejected` 17/17; `locations/import_invalid.txt`; `lab_18`, `lab_19` |
| G-3D-32 | Manual vs AI-generated kept distinct (final §6) | — | **PASS** | `generator.kind` in every layer; categories table in PHOTO_TO_SCENE_FEASIBILITY §2 |
| G-3D-33 | Cinematography on a reconstructed location: presenter, phone/camera tripod, ring/softbox, ≥ 3 shots W/M/CU, 9:16, move path, editable placement, storyboard; constraint change preserves the location (final §7) | BB-3D-010 | **PASS (CI)** | `location_import_starter_plan[1-2]`, `location_preserved_under_constraint`, `quality_storyboard`; `cabinet_room/` |
| G-3D-34 | Before/after performance (final §8) | — | **PASS (CI)** for listed metrics — interactive frames ≈ 3× slower than A; GPU/CPU % while rendering **unmeasured** · owner feel **PENDING** | UPDATED_PERFORMANCE_REPORT.md |
| G-3D-35 | Updated portable Windows deliverable with photo-derived scenes, import, modes, refs, checksums, guide (final §9) | — | **PASS (CI)** | artifact `BlueberryDirectorLab-phase01r-b-win64`; `evidence_final/package_SHA256SUMS.txt`; WINDOWS_VALIDATION_GUIDE.md |
| G-3D-36 | Owner photos with unverified rights never published (repo + public Actions artifacts) | — | **PASS** — SHA-256 scan of the tree before every push and of the CI artifacts: 0 matches; private shots only with `BB_LAB_PRIVATE_REF_SHOTS` (never set in CI) | `refs/README.txt`; PR description |

## Renderer refinement final pass (run 47685970156 @ `e765cad3ac41fe55da199e8140605508a00fee52`)

| Gate | Requirement | Status | Evidence (artifacts D-evidence-windows-cpu / -gpu) |
|---|---|---|---|
| G-3D-37 | Material system: packs, textures, UVs, bindings, fallback, CPU rendering, A0 compatibility | **PASS (CI)** | `materials_test.txt` 12/12; MATERIAL_SYSTEM_SPECIFICATION.md |
| G-3D-38 | Curated assets: integrity, provenance, metric size, UVs/normals, versioned references, gallery | **PASS (CI)** (12-asset evaluation scope) | `mat_asset_lookup`, `mat_pack_ref_scene`; CURATED_ASSET_LIBRARY.md; `compare/gallery/` |
| G-3D-39 | Pack installed after the build without rebuild; versions pinned; missing pack graceful; binaries unchanged | **PASS (CI)** | `pack_install/pack_install_test.txt` 8/8 |
| G-3D-40 | R3D backend builds on Windows x64 as an optional DLL with only system DLL dependencies | **PASS (CI)** | `gpu_stage_listing.txt`, `dll_dependencies.txt`; 4,002,006 B |
| G-3D-41 | R3D functional: 3 owner scenes, flat + materials, persp/iso/9:16 | **PASS (CI, Mesa llvmpipe)** | `views_*.txt`, `views_mat_*.txt` |
| G-3D-42 | Unsupported OpenGL refused before R3D init, no crash, documented exit 5, CPU renderer used — tool **and** real Lab | **PASS (CI)** — GDI Generic GL 1.1: "OpenGL 1.1 < 3.3" | `fallback_system_gl.txt`, `views_system_gl.txt`, `lab_fallback_system_gl/` |
| G-3D-43 | Missing GPU DLL does not prevent startup; incompatible DLL refused | **PASS (CI)** | `fallback_missing_dll.txt`, `fallback_incompatible_dll.txt`, `lab_fallback_incompatible_dll/`; CPU job `lab_gpu_check_no_backend/`, `clean_extract_lab/` |
| G-3D-44 | Persistent viewport + preview targets (Fix B): 0 recreations after warm-up | **PASS (CI)** | `bench_*.txt` (29 pairs), `lab_gpu_check_mesa/` (20 pairs) |
| G-3D-45 | GPU drag of the presenter in the Lab (Fix C): pick, move, scene, viewport, preview, CPU/GPU pick parity | **PASS (CI, Mesa)** | `lab_gpu_check_mesa/lab_gpu_check.txt`, `lab_shots_gpu/lab_gpu_checks.txt` |
| G-3D-46 | Resource lifecycle: resize, scene switch, CPU↔GPU cycles, module close/reopen, 10 DLL cycles | **PASS (CI, Mesa)** · physical GPU **PENDING (owner)** | RENDERER_RESOURCE_LIFECYCLE.md |
| G-3D-47 | Acceptance gate cannot pass on a crash or wrong exit code | **PASS** | workflow: explicit exit codes, both functional and fallback outcomes required in the gpu Gate |
| G-3D-48 | Controlled A0/A1/B0/B1 comparison on the final Windows source | **PASS (CI)** · owner visual verdict **PENDING** | `compare/sheets/`; VISUAL_QUALITY_COMPARISON.md |
| G-3D-49 | Performance of CPU flat / CPU materials / R3D flat / R3D materials | **PASS (CI)** for VM + software GL · hardware GPU **NOT RUN** · 30 FPS hardware target **NOT DEMONSTRATED** | UPDATED_PERFORMANCE_REPORT.md |
| G-3D-50 | Portable artifacts A (Lab), B (GPU backend), C (packs), D (evidence) + SHA-256; base Lab runs without B; clean-extract run | **PASS (CI)** | run artifacts; `clean_extract_selftest.txt` |
| G-3D-51 | Direct3D 11 backend | **NOT RUN** — deferred with reasons | DIRECT3D_COMPARISON.md |

## Completion criteria (assignment §14)
| Required reproducible evidence | Gate(s) | Status |
|---|---|---|
| Native Windows build | G-3D-01 | ✔ |
| Forma/Jolteon interoperability or documented failure | G-3D-12, G-3D-13 | ✔ interoperability (no failure to document); Jolteon has no Windows GPU path |
| Interactive viewport | G-3D-04 | ✔ (CI); owner feel pending |
| Editable camera and object positions | G-3D-05 | ✔ |
| Camera framing preview | G-3D-06 | ✔ |
| Lighting setup | G-3D-08 | ✔ illustrative |
| Storyboard generation | G-3D-07 | ✔ |
| Scene persistence | G-3D-15 | ✔ |

## Final-validation completion (owner brief §11)
| Required | Gate(s) | Status |
|---|---|---|
| Visually improved lightweight renderer, before/after | G-3D-24, G-3D-25, G-3D-34 | ✔ (CI); owner look/feel pending |
| A/B/C/D with Forma + Jolteon | G-3D-26, G-3D-27, G-3D-28 | ✔ |
| Real photo → AI scene JSON → editable 3D → cinematography | G-3D-30…33 | ✔ multi-photo public-domain; single-photo owner rooms privately; owner multi-photo NOT RUN |
| Regression tests + Windows CI, prior functionality preserved | all | ✔ selftest 44/44, AI sim 11/11, 22 Lab shots, engines 18/18 |
