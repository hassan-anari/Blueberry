# Direct3D 11 — Comparison and Deferral (Phase 01R-B)

**Verdict: deferred. Not implemented in this pass.** No verified, mandatory compatibility blocker was found that only
Direct3D 11 could remove; the current evidence says materials (A1), not a new graphics API, deliver most of the visual gain.

## Architectural advantages of a D3D11 backend

* Native on every supported Windows; no dependence on the vendor's OpenGL driver quality (historically weaker on some Intel iGPUs).
* WARP (`D3D_DRIVER_TYPE_WARP`) gives a Microsoft-supported software fallback on machines without a usable GPU, and a
  deterministic CI device without shipping Mesa.
* Feature level 10_0/11_0 covers far older hardware than R3D's OpenGL 3.3 + `GL_ARB_texture_cube_map_array` requirement.
* DXGI interop with a D3D11-based UI layer would allow zero-copy presentation (no GPU→CPU readback).

## Relevant limitations

* A new renderer: PBR shading, shadows, SSAO, tone mapping and material handling would have to be written and maintained
  (R3D provides these today); an HLSL shader toolchain and a second code path to keep visually consistent with the CPU renderer.
* The Director Lab host (CUI) presents a CPU RGBA frame; without changing the host, D3D11 would still read back like R3D does.
* Windows-only; no benefit for the Linux development path.

## Existing evidence (this phase)

| Evidence | Result |
|---|---|
| A0 → A1 (CPU, materials) | the largest visual improvement of the evaluation (VISUAL_QUALITY_COMPARISON.md) |
| A1 → B1 (CPU → R3D, same materials) | visually similar; R3D adds soft shadows/SSAO, lighting can look flatter; no decisive gain |
| R3D on CI software OpenGL (Mesa llvmpipe) | functional; performance numbers are software-GL only |
| Unsupported OpenGL (GDI 1.1 on the CI VM) | safely refused by the WGL precheck before R3D initialises; CPU renderer used |
| Hardware GPU | NOT RUN (owner hardware pending) |

## Direct3D measurements

| Measurement | Status |
|---|---|
| D3D11 hardware frame time | **NOT RUN** |
| D3D11 WARP frame time | **NOT RUN** |
| D3D11 module size / memory | **NOT RUN** |
| D3D11 visual comparison | **NOT RUN** |

## Conditions that would justify reconsidering

1. Owner-hardware testing shows the OpenGL 3.3 requirement excludes a material share of target PCs, or R3D renders
   incorrectly / crashes on a common driver despite the precheck.
2. The CPU renderer with materials cannot meet the interactive target on target hardware **and** R3D cannot either.
3. Blueberry Core adopts a D3D11-based UI/compositor, making zero-copy presentation available.
4. A production need for a supported software fallback (WARP) that the CPU renderer does not already satisfy.
