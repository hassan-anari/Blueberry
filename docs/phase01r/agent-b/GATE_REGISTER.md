# Gate Register — Phase 01R-B (3D Director feasibility)
Revision 0.1.0 | 2026-12-06 | Phase 01R-B, Agent B

Status values: **PASS (CI)** = demonstrated by automated evidence on Windows CI · **PASS (CI, simulated)** = demonstrated with deterministic fixtures,
no live AI · **PARTIAL** · **PENDING (owner)** = needs the owner's hands-on check (WINDOWS_VALIDATION_GUIDE.md) · **NOT RUN** · **N/A**.
Evidence paths are relative to this folder; the source run is 47570979367 (`evidence/README.md`). Target IDs BB-3D-xxx are from PR #5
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
| G-3D-21 | Approximate location layout from photos/measurements (BB-3D-003) | BB-3D-003 | **NOT RUN** — out of scope here; spec has `certainty` fields; no photogrammetry claims | SCENE_SPECIFICATION §7 |
| G-3D-22 | Live AI provider producing scene specs | — | **NOT RUN** by design (assignment §9) | ADR-B07 |
| G-3D-23 | GPU rendering backend on Windows | — | **NOT RUN** — not needed on CI evidence; decide after owner hardware results | ADR-B02 |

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
