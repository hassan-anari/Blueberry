# Final Renderer Recommendation (Phase 01R-B)

**Recommendation: CPU renderer + `bb.materials.core` materials as the default and dependable baseline; R3D kept as an optional,
on-demand backend (`bb3d_gpu_r3d.dll`) for owner evaluation on physical hardware. Direct3D 11 deferred.**
This is a feasibility recommendation. The final architecture decision is the owner's, after the physical Windows tests in
WINDOWS_VALIDATION_GUIDE.md §0.

## Evidence (final tested source `e765cad`, run 47685970156, both jobs GATE PASS)

| Criterion | CPU + materials | R3D + materials |
|---|---|---|
| Visual quality | most of the visible gain over A0 (VISUAL_QUALITY_COMPARISON.md) | comparable; better contact shadows, sometimes flatter/cooler; no decisive gain |
| Runs everywhere | yes, no driver requirements | needs OpenGL 3.3 + cube-map arrays; refused safely otherwise |
| Interaction speed, CI VM | Home Office 1280×720: 88.0 ms median (materials), Lab orbit 15–17 ms at 388×385 | 158.5 ms median on **software** GL; hardware **NOT RUN** |
| Footprint | in the Lab (6.6 MB folder) | +4.0 MB optional DLL; ~200 MB extra working set on llvmpipe (hardware: unknown) |
| Risk | known code, deterministic | driver variability, second renderer to keep consistent, per-frame readback |

## Why not choose R3D now
Investment already made is not a reason. On the measured evidence R3D is neither decisively better looking nor demonstrably faster;
its performance on real GPUs is unknown. Choosing it as the default would make a GPU driver a requirement without evidence that it pays off.

## What would change the recommendation
* Owner hardware shows R3D ≥ 30 FPS at Lab viewport sizes **and** clearly preferred visuals → offer R3D as the default when the precheck passes,
  CPU as fallback (no code change needed beyond the default switch).
* CPU + materials too slow on the owner's PC at real viewport sizes → R3D (or, under DIRECT3D_COMPARISON.md conditions, D3D11) becomes necessary.

## Remaining limitations
* Physical GPU performance, visuals, minimize/restore with the GPU backend, VRAM: NOT RUN / NOT MEASURED (estimates only).
* 12 curated assets: functionality demonstrated, coverage small; only the potted plant faithfully substitutes in owner rooms.
* Pack lifecycle is an evaluation contract (no signatures, updates, side-by-side versions) — Unified Foundation owns production.
* The Lab is an evaluation host, not the Director product UI. Artifacts are unsigned.
