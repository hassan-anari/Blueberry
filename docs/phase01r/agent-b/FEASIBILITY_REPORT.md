# Feasibility Report — 3D Director and Cinematic Previsualization
Revision 0.1.0 | 2026-12-06 | Phase 01R-B, Agent B | Branch `feasibility/phase01r-b-director-3d` · base `main` @ `04964720fe5229d01b0efa18bfacb961a6421e05`

## 1. Verdict
**Feasible, with a small native footprint.** A lightweight 3D Director that turns a structured shot plan into an editable 3D set, a 9:16 camera
preview and storyboard frames runs natively on Windows x64 as an optional **0.42 MB** module (`director_3d.dll`), needs no GPU, renders only on change,
and returns memory to baseline when closed. This is shown on Windows CI with a working prototype, 31/31 self-tests, 11/11 simulated-AI tests,
13 UI screenshots and 18/18 engine interoperability checks.

Forma, Jolteon and BoneDry all build and work on Windows and interoperate with Blueberry through GLB files and a process boundary, but none of them
is needed for the core experience; none provides an interactive viewport, and Jolteon has no Windows GPU path.

Not yet known, and only the owner can tell us: whether the 3D view is *useful enough* for real shoots compared with a 2D plan, whether the framing
matches the owner's phone, and how it performs on real creator PCs (GATE_REGISTER G-3D-20).

## 2. Recommendation — smallest viable combination
| Layer | Choice | Ships in V1? |
|---|---|---|
| Scene data | Blueberry-owned `blueberry.director3d.scene` v1 JSON (metres, Z-up, look-at cameras with vertical FOV, shots, moves, blocking, illustrative lights, assumptions with certainty, revisions with provenance); strictly validated | yes |
| Geometry | Procedural, original low-poly asset library (27 assets, 2,362 tris total) + content-keyed mesh cache; edits change transforms only | yes, inside the DLL |
| Rendering + viewport | One C99 CPU rasteriser for viewport, 9:16 preview and storyboard (identical pixels), displayed through CUI images; render-on-dirty | yes, inside the DLL |
| Exchange | GLB/glTF 2.0: export always; bounded import via cgltf (SHA-256, ≤ 16 MiB, ≤ 200 k tris) | yes |
| Module boundary | `director_3d.dll` loaded when the 3D Director opens, freed on close; one exported symbol returning a versioned function table | yes |
| Forma | optional external CLI for bespoke props (GPL-3.0, separate process) | no (optional tool) |
| Jolteon | optional external CLI for high-quality stills (MIT, CPU-only on Windows) | no (optional tool) |
| BoneDry | deferred until animated characters are a requirement; needs skinning in our renderer | no |

This is architecture **C (hybrid)** from the assignment; see ENGINE_COMPARISON.md for A vs B vs C and ADR_PROPOSALS.md (B01–B08) for the decisions
proposed to the owner. No 3D dependency is approved for shipping by this report.

## 3. What was built (`spikes/director_3d/`)
* `director_3d.dll` — scene model, strict JSON parser/validator, canonical writer and hashes; procedural assets; world cache + CPU rasteriser with
  key-light shadow map, overlays and picking; storyboard/PNG export; GLB export/import (cgltf); script/constraint revision engine; engine adapters and an
  argv-only process runner.
* `director_lab.exe` — CUI host standing in for Blueberry Core: scene/shot/entity lists, viewport + 9:16 preview canvases, editing tools, framing presets,
  camera moves with timeline, simulated-AI buttons, exports, English/Persian (RTL, Vazirmatn/Inter, Lucide icons), Open/Close 3D Director.
* `d3dtool.exe` — headless validate/render/storyboard/GLB/self-test/AI-simulation/benchmark/engine-interop tool used by CI.
* Three example scenes: indoor talking head, cafe product demo, outdoor walk-and-talk; AI fixtures; 18 hostile scene fixtures.
* CI workflow building everything on `windows-2025`, running all tests, capturing screenshots and measurements, building the three engines from pinned
  sources, and publishing the portable zip with SHA-256 sums.

| | |
|---|---|
| ![Talking head, perspective](screenshots/lab_01_talking_head_perspective_en.png) | ![Actor dragged, preview updates](screenshots/lab_02_actor_dragged_preview_updates_en.png) |
| `lab_01` talking-head scene: viewport + 9:16 preview | `lab_02` actor dragged with the mouse; preview follows |
| ![AI r1](screenshots/lab_09_ai_proposal_r1_two_softboxes_en.png) | ![AI r2 Persian](screenshots/lab_11_ai_revision_r2_fa.png) |
| `lab_09` simulated AI proposal r1 (two softboxes) | `lab_11` revision r2, ring light only, Persian UI |

## 4. What is proven, claimed, simulated, untested
### 4.1 Implemented and tested on Windows CI (run 47570979367, evidence committed under `evidence/` and `screenshots/`)
* Native x64 build (MinGW-w64 UCRT GCC, C99), portable 1.42 MB zip, no non-system DLL dependencies.
* Scene spec v1: validation of 3 scenes, canonical JSON round trip (identical bytes), deterministic re-render (identical pixel hash).
* Untrusted input: 18/18 malformed scenes rejected with precise messages; size, nesting, count, numeric, reference, path-traversal, hash and triangle limits.
* Interactive viewport and editing driven by injected mouse input: select, drag actor (0.289 m), drag light, orbit, view modes, camera selection.
* 9:16 preview for 9 shots across 3 scenes with subject fill, distance and ≈ mm readouts; 16:9 frame; wide/medium/close-up presets.
* Storyboards (6 frames per scene) whose first frame has the same pixel hash as the interactive preview.
* GLB export → cgltf re-import with exact triangle counts; GLB import of an external (Forma-modelled) prop.
* Lighting setups (key/fill/rim, ring-only), shadows from the key light; camera moves and actor blocking with path overlays.
* Module: 30 load/unload cycles with the DLL unmapped after unload; 150 scene create/destroy cycles without RSS growth; storyboard cancellation;
  engine process timeout + kill.
* Performance on a 2-core VM without GPU: first window frame 0.068 s; DLL load 0.17–0.37 ms; preview 540×960 29.7–33.7 ms median; viewport 1280×720
  11.7–28.4 ms median; storyboard ~0.5 s; 10 s idle = 0.000 CPU-s and 0 renders; 0 renders minimized; 35.3 → 24.7 MB on close (PERFORMANCE_REPORT.md).
* Forma, Jolteon, BoneDry built from pinned commits on Windows; Blueberry scene → Forma GLB → our viewport; Blueberry/Forma GLB → Jolteon portrait shot
  with framing agreement ≤ 0.4 % of the frame; BoneDry animated GLB parsed by cgltf (ENGINE_INTEROPERABILITY_REPORT.md).

### 4.2 Upstream claims (stated by the engines, not verified by us)
* Jolteon `realtime` and `pt` (path-tracer) modes, TAA/turntable benchmark, Apple Metal hardware BVH/upscaling (we tested `fast` mode on CPU only).
* Forma MCP server / agent features and importing external meshes into Forma; Forma's own size/RSS benchmarks quoted in PR #5.
* BoneDry robotics/physics features beyond the biped walk clip; WASM builds of all three engines.

### 4.3 Simulated AI (deterministic fixtures, no provider called)
* Approved script `script-cafe-product-01` (3 shots, Persian/English), scene proposal r1, and the creator constraint "one ring light, no softboxes" are
  **hand-written fixtures** marked `provenance: simulated-ai-*`. The revision step is **rule-based code** (`bb3d_revise.c`), not a model.
* What is real: the proposal is validated like untrusted input, the diff is computed by content hash, only changed meshes are regenerated
  (2 new, 20 reused), unaffected entities stay byte-identical, and r1/r2 storyboards are rendered.

### 4.4 Untested / not implemented
* Owner hardware: real GPU/driver, DPI scaling > 1, mouse feel, laptop performance; real-world usefulness (guide §3–§4).
* GPU utilisation (no GPU on CI); CPU % while dragging; very large imported meshes; storyboards with many shots.
* Skinned animation playback (BoneDry GLBs parse but are not animated in our viewport).
* Calling the external engines from the Lab UI (only the CLI tool does); Jolteon on GPU anywhere.
* Lens model beyond vertical FOV (no sensor/crop, focus or depth of field); "≈ mm" uses one declared convention (long edge = 36 mm) and is not a phone-lens claim.
* Location layout from photos/measurements, live AI, user approval workflow for revisions, schema migration, code signing/installer.
* Licence work before distribution: Rust crate audit of the engines; ship Lucide/stb/Unicode licence texts (G-3D-11).

## 5. Risks
| Risk | Impact | Mitigation |
|---|---|---|
| CPU renderer too slow on weak laptops at high DPI | laggy drags | render-on-dirty already; tile-parallel raster, half-res while dragging, optional GL backend behind `render()` — decide on owner numbers |
| Flat-shaded look judged too crude for sharing | lower value of storyboards | optional Jolteon stills (composition already matches); better materials later |
| Spec drift as AI providers are added | invalid or unsafe proposals | closed schema, strict validator, same path for AI and files (ADR-B01/B07) |
| Fast-moving upstream engines (all pushed to on 2026-12-05) | broken optional tools | keep them optional, pinned, re-validated by this workflow |
| GPL-3.0 Forma in distribution | licence obligations | separate optional executable with recorded corresponding source; owner/legal decision (ENGINE_COMPARISON §5) |

## 6. Next step proposed
Owner runs WINDOWS_VALIDATION_GUIDE.md (~30 min) on their own PC and answers the five judgement questions. With those answers, Phase 05 can
decide: adopt ADR-B01…B08 as proposed, add a GPU backend, or reduce scope to a 2D plan + preview. This spike stops here.

## 7. Documents
ENGINE_COMPARISON · ENGINE_INTEROPERABILITY_REPORT · SCENE_SPECIFICATION · VIEWPORT_ARCHITECTURE · PERFORMANCE_REPORT · ASSET_INVENTORY ·
WINDOWS_VALIDATION_GUIDE · ADR_PROPOSALS · GATE_REGISTER · `evidence/README.md`.
