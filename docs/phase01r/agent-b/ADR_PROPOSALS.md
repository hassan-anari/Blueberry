# Phase 01R-B — Architecture Decision Record proposals (agent B, 3D Director)
Revision 0.2.0 | 2026-12-06 (final validation: B02/B05 amended, B09–B11 added) | Status of every ADR: **PROPOSED** — owner approval required; no 3D dependency is approved for shipping by this document
(OWNER_SCOPE_ADDENDUM: "No 3D dependency is approved for shipping until practical validation").

---
## ADR-B01 — Blueberry-owned scene specification is the source of truth
**Context.** AI providers, the user and future engines all need to read/write scenes; engine DSLs (Forma-Pipe, Jolteon-Pipe, BoneDry-Pipe) and glTF each
encode only part of a shot plan (no shots, framing, blocking, assumptions, revisions) and change on their own schedules.
**Decision.** `blueberry.director3d.scene` v1 (SCENE_SPECIFICATION.md): metres, Z-up, right-handed, +Y forward, look-at cameras with vertical FOV, explicit
shots, moves, blocking, relative lights, assumptions with certainty, revisions with provenance; strict parsing with closed schema and limits; canonical JSON +
content hashes. Engines are reached only through adapters that consume a validated scene.
**Consequences.** + engine swaps do not touch stored projects; + AI output is validated like any untrusted file; + deterministic diffs and caching.
− Blueberry maintains the schema and its migrations (v1 → v2 policy needed in Phase 05).
**Evidence.** G-3D-02, G-3D-03, G-3D-09 (GATE_REGISTER).

## ADR-B02 — Smallest viable rendering: own CPU rasteriser in an on-demand module (architecture "C — hybrid")
**Context.** The assignment compares A (Forma + Jolteon + viewport), B (shared GLB viewport + procedural primitives + low-poly library) and C (hybrid where
static assets and ordinary edits do not regenerate geometry). Forma/Jolteon/BoneDry are headless CLIs; none provides an interactive viewport; Jolteon's GPU
path is Apple Metal only; the CI VM and some creator PCs have weak or no GPUs.
**Decision.** C, concretely: procedural low-poly asset library + content-keyed mesh cache (moves/rotations never regenerate geometry) + one C99 CPU
rasteriser (~1 k lines) used identically by the interactive viewport, the 9:16 preview and storyboard export, displayed through CUI images, inside
`director_3d.dll`. GLB (glTF 2.0) is the interchange format (export always; bounded import via cgltf). Forma/Jolteon/BoneDry stay **optional external tools**
behind the process boundary (ADR-B04).
**Consequences.** + 0.42 MB module, no GPU/driver dependency, deterministic pixels, identical preview/export, works headless in CI;
− CPU cost scales with pixels (measured median 11.7–28.4 ms per 1280×720 viewport frame and 29.7–33.7 ms per 540×960 shadowed preview on the 2-core CI VM without GPU, PERFORMANCE_REPORT §3);
− ~~flat shading only~~ (superseded 2026-12-06: crease-smoothed per-vertex shading, hemi ambient, AO approximation, PCF shadows, edge AA and a 2×2 SSAA quality mode — VISUAL_FIDELITY_REPORT.md; interactive frames ≈ 3× the old cost, UPDATED_PERFORMANCE_REPORT.md). An optional GPU backend can be added behind the same `render()` call if owner hardware results require it (not assumed).
**Rejected.** A as the default (three external toolchains, ~6 MB of engines, no viewport, Rust build chain, GPL component for geometry, measured 145–192 ms wall
(97–138 ms engine-internal) per 270×480 Jolteon frame); B without the cache (would regenerate on every edit); Electron/Three.js/Unity/Unreal/Blender (excluded by scope).

## ADR-B03 — 3D Director ships as an optional module with a one-symbol C ABI
**Decision.** `director_3d.dll` exports only `bb3d_get_api()` returning a versioned function table (`include/director_3d_api.h`); the host shares only the
plain-data scene header. The host loads it when the user opens the 3D Director and frees it on close; text/shot-list planning remains available without it.
Fits MODULAR_RUNTIME_AND_LANGUAGE_PACKS.md ("Director 3D: optional on-demand engines and low-poly asset packs").
**Evidence.** `module_load_unload_30` (30 cycles, module not mapped after unload, no RSS growth); Lab bench: 35.3 MB with scene → 24.7 MB after close
(core-only 24.1 MB), 0 renders during 10 s idle and while minimized (PERFORMANCE_REPORT §4).
**Open.** Package-manager manifest, signing and version negotiation are Phase 02 contracts; `api_version` is the hook.

## ADR-B04 — External engines only through a narrow process boundary
**Decision.** If Forma/Jolteon/BoneDry are used, they run as separate executables via `bb3d_proc_run`: argv only (no shell), generated scripts contain only
numbers from the validated scene and sanitised identifiers, `--no-fs` for Forma, a job directory as cwd, stdout/stderr captured, hard timeout with kill;
results come back only as files that Blueberry validates (GLB through cgltf with size/triangle limits, PNG).
**Consequences.** + GPL-3.0 Forma is never linked into Blueberry (separate program; distribution obligations recorded separately, ENGINE_COMPARISON §5);
+ a crash or hang cannot take down the app; − process start + file I/O per call (Forma scene → GLB measured 45–69 ms wall on Windows CI).

## ADR-B05 — Procedural, original low-poly asset library
**Decision.** Assets are generated in code (`bb3d_assets.c`): no external model files, clear provenance (original Blueberry work, same licence as the code),
tiny footprint, deterministic, parametric colours/poses. External GLB props are allowed only via `imports` with SHA-256 and limits.
**Consequences.** + zero licence risk; − stylised look. A curated, licensed asset pack (BB-3D-004) can be added later as a separate package.
**Amendment (2026-12-06).** Library grown 27 → 52 assets with rounded/lathe/loft builders and remodelled equipment; procedural stays the default. Baked GLBs from Forma sources are the proposed route for a richer optional pack (ADR-B09).

## ADR-B06 — Camera and lens representation
**Decision.** Store vertical FOV of the delivered frame + aspect; derive a "≈ mm FF-equivalent" only for display under one documented convention (long edge = 36 mm).
Framing presets are subject-based operations that write explicit camera positions back to the scene. No claim of phone-lens equivalence, no depth of field.
**Evidence.** Jolteon renders the same camera from our GLB with subject top/sides within 0.4 % of the frame (`jolteon_framing_agrees`).

## ADR-B07 — Simulated AI first, provider later
**Decision.** The AI loop is specified with deterministic fixtures (approved script → scene proposal → creator constraint → rule-based revision →
re-render). A future provider produces the *same* JSON (scene or constraint update), which goes through the same validation. No provider call in Phase 01R-B.
**Evidence.** `ai_*` results: unaffected entities byte-identical, 2 new meshes generated and 20 reused for r2, storyboards r1/r2 exported.

## ADR-B08 — BoneDry deferred; procedural poses + linear blocking for V1
**Decision.** V1 static scenes use 5 procedural mannequin poses and waypoint blocking with a procedural walk pose. BoneDry builds and runs on Windows and
emits a skinned, animated GLB that cgltf parses, but evaluating skins/animation in our renderer is not implemented; revisit for BB-3D-013/014.

## ADR-B09 — Forma as a development-time asset baker, not a runtime dependency
**Context.** Owner asked whether Forma-quality geometry can replace the "primitive" look. CI baked four `.forma` sources (ring light, softbox,
camera on tripod, armchair) to GLB: 512–1 920 tris, 21–46 KiB, smooth normals, render correctly in Blueberry (RENDERER_COMPARISON.md).
**Decision.** Developers author `.forma` sources in the repo; CI bakes them with a pinned Forma commit (`--no-fs`) into GLBs with SHA-256; an
optional asset pack ships only GLBs + provenance. The Lab never runs Forma at run time for ordinary editing.
**Consequences.** + better-looking props without code; + no GPL executable in the core package; − licence position of Forma output and of any
Forma standard-library content used by a source must be confirmed before shipping a pack (open item); − a second asset path to maintain.

## ADR-B10 — Photo-derived location layer separate from the shot plan
**Decision.** `blueberry.director3d.location` v1 (MULTIMODAL_SCENE_GENERATION_CONTRACT.md) holds only the environment interpreted from photos,
with provenance (observed / inferred / user_provided / unknown) and confidence on every value, explicit `uncertain[]`, and photos referenced by
name + SHA-256 only. The scene/shot plan references it by SHA-256 and owns people, equipment, shots. Any multimodal model (or a person) can produce
the layer; Blueberry validates it as untrusted input (closed schema, limits, clear JSON-path errors).
**Consequences.** + equipment changes never touch the reconstructed room (CI `location_preserved_under_constraint`); + AI vs manual is
recorded in `generator.kind`; + photos never need to be redistributed; − rectangular rooms and a closed asset vocabulary in v1.

## ADR-B11 — Two render modes, one renderer
**Decision.** Interactive mode (1 sample/pixel + edge smoothing, 640 px shadow map) for editing; quality mode (2×2 SSAA, 1024 px map, wider PCF)
for storyboard export (default) and the explicit Quality toggle / `--quality` renders. Same scene, camera and framing; ids/depth resolved identically so picking is exact.
Jolteon stays an optional on-demand still renderer behind ADR-B04; no external renderer runs during interaction.
**Consequences.** + one code path, deterministic output; − quality stills cost ~4× an interactive frame (0.16–0.54 s on the CI VM).

## ADR-B12 — CPU renderer with materials is the default; R3D stays an optional, on-demand backend
**Context.** Controlled A0/A1/B0/B1 comparisons (Linux llvmpipe earlier, Windows CI in the final pass) show materials (A1) deliver most of the
visual improvement; R3D (B1) adds soft shadows and SSAO but no decisive gain and can look flatter. Hardware GPU performance is unmeasured.
**Decision.** Ship the CPU renderer + `bb.materials.core` as the dependable baseline. Keep `bb3d_gpu_r3d.dll` as an optional DLL loaded only when
the user switches it on, guarded by an API-version check and a WGL capability precheck, falling back to the CPU renderer on any failure.
Revisit after owner-hardware measurements (`gpu_diagnostics.cmd`).
**Consequences.** + no mandatory GPU runtime, Core footprint unchanged; + safe on GL 1.1/no-driver PCs; − a second renderer to keep visually
consistent; − GPU→CPU readback on every GPU frame.

## ADR-B13 — Director asset packs: immutable id@version folders, exact-version references, hash-verified files
**Decision.** Packs live in `packs/<id>/<version>/`, list every file with SHA-256, declare exact-version dependencies, and are activated by an
ordered list (`packs/INSTALLED`). Scenes reference curated models as `pack:<model>@x.y.z`; unresolved references render as a visible placeholder.
Distribution, signing and updates are Unified Foundation's (DIRECTOR_ASSET_PACK_SPECIFICATION.md §5).

## ADR-B14 — Direct3D 11 deferred
**Decision.** No D3D11 backend in Phase 01R-B; reconsider only under the conditions in DIRECT3D_COMPARISON.md.
