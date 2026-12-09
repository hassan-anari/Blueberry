# Visual Quality Comparison — A0 / A1 / B0 / B1 (Phase 01R-B final pass)

Final evidence: Windows CI run 47685970156 @ `e765cad` (gpu job, `tools/make_refine_evidence.sh` + `make_refine_sheets.py`).
Full-resolution renders and all sheets (persp, iso, 9:16 shot, 2× close-up): artifact **D-evidence-windows-gpu** → `compare/`.
Downscaled copies in the repo: `evidence_refine/windows_ci/sheets/*.jpg`, `evidence_refine/windows_ci/gallery/*.jpg`.
The earlier Linux llvmpipe sheets are preserved unchanged in `evidence_refine/linux_llvmpipe/`.
B0/B1 were rendered by R3D on **Mesa llvmpipe (CI software OpenGL)**; a hardware driver renders the same shaders, but owner-hardware
images are **NOT RUN**. No AI-generated concept images are used anywhere as renderer evidence.

## Controls

| Variant | Geometry | Materials | Renderer | Lighting |
|---|---|---|---|---|
| A0 | original procedural geometry of the owner-derived plan | flat colours | CPU | overview: CPU renderer's presentation light; shot: the plan's own lights |
| A1 | same + the one faithful curated substitution (potted plant) | `bb.materials.core` + `bb.assets.interior` | CPU | same as A0 |
| B0 | same as A0 | flat colours | R3D (PBR, SSAO, soft shadows, ACES) | overview: soft daylight + ambient (presentation); shot: only the plan's lights |
| B1 | same as A1 | same as A1 (PBR maps) | R3D | same as B0 |

Identical room layout, object transforms, camera (the same `bb3d_view` drives both renderers), resolution (1280×720 views,
540×960 shot) and overlay settings (`--clean` / `--no-guides`). Before rendering, the script verifies that both packs resolve
all 12 gallery references (`compare/packs_check.txt`) — the earlier run @ `3688ac6` silently ran A1/B1 without the asset pack
(MSYS path not translated), which was caught and fixed; only the `e765cad` sheets are evidence.

## What the comparison does and does not show

* **Geometry is essentially unchanged** between A0 and A1: only procedural plants are replaced by the curated potted plant.
  The other 11 curated models do not faithfully match objects in the owner rooms and were deliberately not forced in.
  The comparison therefore does **not** prove a complete replacement with realistic curated furniture. The 12 models are shown
  separately in the labelled evaluation gallery (`gallery_A1_cpu_persp`, `gallery_B1_gpu_persp`), which is not an owner location.
* **Overview lighting ≠ cinematography lighting.** Overviews add a presentation daylight; the 9:16 shot images use only the plan's
  key/fill/practical lights, which is what the camera would see.

## Findings (owner verdict PENDING)

| Difference | Source | Observation |
|---|---|---|
| A0 → A1 | texture + material | largest improvement: wood grain on floors/doors/shelves, plaster walls, terracotta tile and concrete floors read as real surfaces; scale is physical (tile in metres) |
| A0 → B0 | renderer + lighting | contact shadows and SSAO under furniture; overview lighting more even/whiter, walls lose some of the warm tone; no new detail |
| A1 → B1 | renderer + lighting + PBR maps | normal/ORM maps give slight surface relief; dark metal (desk legs) reads crisper; overall similar to A1, can look flatter and cooler; no decisive gain |
| shot (9:16) A1 vs B1 | renderer | framing identical; B1 has softer contact shadows, A1 slightly warmer; both carry the same material detail |
| Boutique | geometry | the small procedural plants on the shelf become the curated plant fitted into their footprint — smaller and darker than A0's green shapes, i.e. the substitution is faithful in type but not obviously "better" there |

Conclusion: **materials, not the GPU renderer, deliver most of the visible improvement.** R3D is visually comparable and
occasionally preferable for shadows; it is not decisively better on this evidence.
