# RENDERER_COMPARISON — A / B / C / D on identical geometry, camera and framing
Revision 1.0.0 | 2026-12-06 | Phase 01R-B final validation, Agent B

**Evidence run:** Windows CI [47649776805](https://github.com/hassan-anari/Blueberry/actions/runs/47649776805) (commit `af4c247`, code = PR head),
step *Engines - Forma-baked cinematography assets + A/B/C/D comparison*. Engines built in the same job from pinned sources:
Forma `20fd619d`, Jolteon `b8679b90`, BoneDry `ce5cff72` (`evidence_final/engines/build_summary.json`, cargo exit 0 for all three).

| Variant | Geometry | Renderer | How produced |
|---|---|---|---|
| **A** | legacy Blueberry procedural asset | legacy Blueberry CPU renderer (`1bb1044`, the owner-tested build) | `d3dtool_legacy_A.exe render fixtures/compare/<asset>.json cmp 0 … 960` built from `1bb1044` in the same job |
| **B** | refined Blueberry procedural asset | new renderer, interactive and quality (2×2 SSAA) modes | `d3dtool abcd` |
| **C** | **Forma-generated GLB** (`assets_forma/<asset>.forma` → `forma eval --scene --no-strict --no-fs --out …glb`) | new Blueberry renderer (normals kept; also a run with NORMAL ignored) | `d3dtool abcd … <forma.glb>` |
| **D** | B's geometry exported as GLB, and the Forma GLB | **Jolteon** (CPU) through `bb3d_proc_run` | `d3dtool abcd … jolteon.exe`; also B geometry with the legacy flat-normal export |
Scene for every variant: `fixtures/compare/<asset>.json` — 4 × 4 m corner, one object at the origin, same key/fill lights, camera `cmp`,
960 × 540. Framing/placement are identical by construction (same JSON, same camera); shading differs by design.
Mapping of comparison slot → Forma source: `fixtures/compare/forma_sources.json` (`chair` → `armchair.forma`; the Forma chair is an armchair, so C/D-Forma
of that slot is a different object, not a like-for-like model).

![A/B/C/D contact sheet](screenshots/final_validation/abcd/abcd_contact_sheet.png)
*Columns: A legacy · B interactive · B quality · C Forma geometry in Blueberry (quality) · D Jolteon rendering B geometry · D Jolteon rendering Forma geometry. Rows: ring light, softbox, camera on tripod, chair/armchair. Full-resolution PNGs (960×540): `screenshots/final_validation/abcd/<asset>/`.*

## 1. Measurements (Windows CI, single thread, 2-core Xeon 8370C VM, no GPU)
| asset | B tris (world) | B interactive ms | B quality ms | C Forma tris | C Forma normal-vs-face | C GLB size | C interactive ms | C quality ms | D Jolteon (B geometry) ms | D Jolteon (Forma) ms |
|---|---|---|---|---|---|---|---|---|---|---|
| `ring_light` | 4942 | 55.9 | 206.8 | 1920 | 10.92° | 45.7 KiB | 41.6 | 171.4 | 528 (exit 0) | 524 (exit 0) |
| `softbox` | 3588 | 51.7 | 171.2 | 552 | 4.93° | 21.2 KiB | 42.5 | 176.4 | 467 (exit 0) | 462 (exit 0) |
| `camera_on_tripod` | 4110 | 42.9 | 176.2 | 924 | 4.52° | 33.2 KiB | 42.5 | 184.0 | 493 (exit 0) | 457 (exit 0) |
| `chair` | 3122 | 52.5 | 220.5 | 512 | 6.83° | 21.6 KiB | 52.0 | 212.8 | 498 (exit 0) | 482 (exit 0) |
* B/C times are renderer-internal (`bb3d_render_shot`); D times are **wall-clock per Jolteon process** (start, GLB load, render, PNG write), so they are not
  directly comparable with B/C but are what the user would wait for.
* All Jolteon runs exited 0 (12/12: B geometry, B geometry with the legacy flat-normal export, Forma geometry × 4 assets). The scene-level engine interop step also passed 18/18 (Forma scene → GLB → Blueberry viewport; Jolteon shot render;
  framing agreement; Forma → Jolteon; BoneDry walk clip) — `ENGINE_INTEROPERABILITY_REPORT.md` and the CI evidence artifact.

## 2. Review of the renders (visual judgement, by the agent; owner judgement PENDING)
| Asset | A → B | C (Forma in Blueberry) | D (Jolteon) |
|---|---|---|---|
| Ring light | coarse ring + stick → torus diffuser with housing, yoke and phone arm, two-section tripod legs; soft floor shadow | lighter (1 920 tris vs 4 942), clean ring, plain legs; reads equally well | same framing; harder, dithered/hatched shadow pattern on the floor; lighting flatter |
| Softbox | flat black slab → tapered box with speed ring; legs detailed | different design (wider, deeper box) — Forma model is not a copy of ours | similar; shadow aliasing visible |
| Camera on tripod | two boxes on a pole → recognisable mirrorless body + lens, pan head with handle, centre column; body now seated on the head (fix `af4c247`) | heavier video-style head and body, thick legs; also recognisable | same geometry, metal parts read darker |
| Chair | box chair → rounded seat/back, round legs | **armchair** (different object, dark upholstery) | shading similar to B, harder shadow |
Conclusions: (1) B removes the faceting and the "primitive" silhouettes at the same framing; (2) at equal geometry, Blueberry B quality and
Jolteon give comparable "clay" images — Jolteon's shadows are harder and show sampling patterns at this resolution; (3) Forma geometry is
smooth, compact (512–1 920 tris, 21–46 KiB GLB) and renders correctly in Blueberry with its own normals.

## 3. Are normals/materials/detail lost in GLB import/export?
| Path | Before (A code) | After (B code) | Evidence |
|---|---|---|---|
| Blueberry → GLB (export) | flat face normals written (mean vertex-vs-face **0.02°** on CI) | crease-smoothed normals written (**12.66°**; 51/51 primitives) | `selftest.txt` `glb_normals_roundtrip` |
| GLB → Blueberry (import) | NORMAL attribute **ignored** (`has_normals=0`), flat faces rebuilt | NORMAL kept when present | same test; `C_forma_quality.png` vs `C_forma_quality_normals_ignored.png` |
| Forma → GLB | Forma writes per-vertex normals (4.5–10.9° smooth), 2–4 materials per asset | unchanged | `compare/abcd/forma_glb_inspect.jsonl` |
| Blueberry GLB → Jolteon | legacy flat export makes Jolteon facet too (`D_jolteon_blueberry_flat_normals_legacy_export.png`) | smooth | abcd PNGs |
| Materials | base colour only (by design) both ways; no textures; Forma material names → one colour each | unchanged | — |
| Geometry detail | preserved (triangle counts equal after round trip: `glb_export_reimport[1-3]`) | preserved | `selftest.txt` |
So the main *loss* was ours (flat export + ignored NORMAL), now fixed; Forma itself does not lose normals.

## 4. Can Forma build a reusable cinematography asset library at development time?
**Yes, as a baked-asset source.** Four representative assets (`assets_forma/ring_light.forma`, `softbox.forma`, `camera_on_tripod.forma`,
`armchair.forma`) were written in Forma-Pipe, evaluated by the CI-built `forma.exe` (`--no-fs`, no network) and imported as GLB:
smooth normals, 512–1 920 triangles, 21–46 KiB each, rendering cost in Blueberry equal to or lower than our procedural versions.
Recommended use: developers author/curate `.forma` sources, CI bakes them to GLB with SHA-256, Blueberry ships only the GLBs in an optional
asset pack (BB-3D-004). **Not** recommended: running Forma at runtime on the user's PC (3.3 MB GPL-3.0 executable, process start per call,
no benefit for ordinary edits). Licence note: Forma is GPL-3.0-or-later; the *output* GLBs of our own `.forma` sources are our content, but the
licence position of generated output should be confirmed before shipping (recorded in ADR-B09).

## 5. Jolteon as an optional "quality still" renderer
Works on Windows CPU for every case (12/12 here, 18/18 scene-level), ~0.45–0.53 s wall per 960×540 still including process start.
It does not beat Blueberry's own quality mode visually at this scale (harder, patterned shadows) and has no Windows GPU path (Metal only upstream).
Keep it optional/on demand (never during interaction); it is not needed for the default workflow.

## 6. Decision
Keep the **hybrid** architecture (ADR-B02 unchanged): Blueberry's own CPU renderer for interactive + quality preview + storyboards;
Forma = development-time baked asset source; Jolteon = optional on-demand quality stills; BoneDry deferred. Evidence does not justify switching renderers.
