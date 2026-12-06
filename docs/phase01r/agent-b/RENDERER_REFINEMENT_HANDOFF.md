# Renderer Refinement — Continuation Handoff (Phase 01R-B final refinement)

Branch `feasibility/phase01r-b-director-3d` · Draft PR #6 (open, unmerged) · base `main @ 04964720fe5229d01b0efa18bfacb961a6421e05`

> Update this file after every milestone. Never leave completed work only in a sandbox. Never force-push.

## 0. State

| Item | Value |
|---|---|
| Verified starting revision | `bbb9a9d39c23a8c475bcda954ea9525401099512` (remote HEAD = PR #6 head, verified 2026-12-06 17:40 +0330) |
| Current remote commit | the commit that adds this file (see `git log -1 -- docs/phase01r/agent-b/RENDERER_REFINEMENT_HANDOFF.md`) |
| Milestone | **M5 (partial) — R3D offscreen integration functional on software GL; A0 + B0 evidence pushed** |
| Push mechanism (agent sandbox) | GitHub Git Data API (blob → tree → commit → non-force ref update), verified remote head after each push. `git push` over HTTPS is not available in this sandbox; the API path is equivalent and never forces. |

## 1. Execution plan (priority order, from assignment §25)

| # | Milestone | Acceptance | Status |
|---|---|---|---|
| M0 | Verify branch/HEAD, read reports + source, plan, push checkpoint | this file on remote | **DONE** |
| M1 | Controlled baseline A0: fixed perspective / iso / 9:16 shot views for Home Office, Coffee Shop, Boutique (+ Cabinet Room) rendered by current CPU renderer, full res, hashed | `evidence_refine/A0/*.png` + `views.json` | **DONE (local Linux)**; Windows CI regeneration TODO |
| M2 | Material contract + presets (`materials/*.json`), UV + diffuse-texture support in CPU renderer (narrow), missing-texture fallback, tests | selftest new cases pass; old 44/44 still pass | TODO |
| M3 | Curated asset collection (20–30, CC0 only: Poly Haven / ambientCG / Kenney-realistic subset / Forma-baked), meshoptimizer offline pipeline, per-asset manifest (id, provenance, version, dims, pivot, bbox, materials, tris, tex dims, sizes, sha256) | `assets_curated/` pack + CURATED_ASSET_LIBRARY.md | TODO |
| M4 | Director Asset Pack contract (`pack.json`, pinned versions, integrity, fallback); install a pack after build without rebuilding exe | `asset_pack_install` test | TODO |
| M5 | Minimal R3D Windows build: raylib + R3D pinned, `R3D_SUPPORT_ASSIMP=OFF` (meshes fed from Blueberry's own GLB loader), offscreen render texture, hidden GL context | CI job `r3d` green, `bb3d_gpu_r3d.dll` built | **PARTIAL**: builds + renders offscreen on Linux/llvmpipe (`gpu/r3d/`); Windows CI job TODO |
| M6 | Narrow renderer backend interface (`bb3d_backend`: init / sync / render-to-RGBA / release / caps); CPU = default + fallback; GPU loaded only when Director 3D opens; readback cost measured | renderer switching + CPU fallback tests | TODO |
| M7 | Home Office A0/A1/B0/B1 comparison (identical views), measurements | VISUAL_QUALITY_COMPARISON.md | **PARTIAL**: A0 vs B0 sheets for all 3 scenes (`evidence_refine/sheets/`) |
| M8 | Footprint + performance (WARP/llvmpipe = functional only; HW GPU = NOT RUN until owner) | UPDATED_PERFORMANCE_REPORT.md | TODO |
| M9 | Coffee Shop + Boutique comparisons | sheets | TODO |
| M10 | Direct3D 11 — evaluate on evidence; prototype only if M5/M6 show a blocker | DIRECT3D_COMPARISON.md | TODO |
| M11 | Regression (selftest, AI sim, Lab shots, engines) + new targeted tests | CI green | TODO |
| M12 | Windows artifacts A (Lab) / B (GPU runtime) / C (asset+material pack) / D (evidence) + SHA-256 | CI artifacts | TODO |
| M13 | Final reports (§23) + PR #6 body update | PR updated | TODO |

## 2. Findings so far (M0)

* **R3D** (`Bigfoot71/r3d`, Zlib): latest tag `v0.11.0` = `86303391c92e32418181a8133848a15ba02f060d`; master `664128b1…` warns of breaking API changes → pin the tag. Vendored submodules at v0.11.0: raylib `c1ab645ca298a2801097931d1079b10ff7eb9df8`, assimp `cf7b6521…`, glad, tinycthread, uthash.
  * Requires **OpenGL 3.3 + `GL_ARB_texture_cube_map_array`** (excludes some older Intel iGPUs and plain Windows GDI GL 1.1; WARP is D3D-only so CI functional runs must use Mesa llvmpipe `opengl32.dll`).
  * Requires **Python 3** at *build* time (shader processing) — acceptable for CI, not shipped.
  * Assimp is optional: `R3D_SUPPORT_ASSIMP=OFF` → avoids a multi-MB DLL. Plan: feed meshes from `bb3d_glb.c`.
  * Deferred + forward(transparency) pipeline, PBR (Burley/SchlickGGX), dir/spot/omni soft shadows, IBL + probes, SSAO/SSGI/SSR/DoF/bloom/fog/tonemap. Plan enables only: PBR, IBL (one small irradiance env), SSAO, soft dir/spot shadows, ACES/AgX tonemap, FXAA; SSGI/SSR/DoF/bloom off.
* **raylib** (Zlib) upstream master `c7cb7fb3…`, release 6.2; we use the R3D-vendored revision for API compatibility. raylib wants to own a window (GLFW): integration plan = hidden GLFW window (`FLAG_WINDOW_HIDDEN`) as GL context owner, render to `RenderTexture`, `glReadPixels` → RGBA → existing CUI blit path. Separate visible window: **not used**.
* **meshoptimizer** (MIT) latest `v1.3`, master `a225a577…` — offline tool only (gltfpack), no runtime dependency planned.
* Baseline numbers to compare against (UPDATED_PERFORMANCE_REPORT.md, CI VM, CPU renderer "B"): viewport 1280×720 interactive 40–91 ms median, quality 160–411 ms; 9:16 540×960 interactive 83–88 ms, quality 385–389 ms; Lab orbit 19.2 ms avg at 388×457.

## 2b. Findings M1–M5 (see R3D_INTEGRATION_REPORT.md)

* R3D v0.11.0 needs a C++ compiler at configure and a 2-line patch to build without Assimp (`gpu/r3d/patches/`).
* stb_image_write symbol clash with raylib → `STB_IMAGE_WRITE_STATIC` in `bb3d_story.c`; CPU output byte-identical, selftest 44/44.
* `R3D_LoadMeshData` sets capacity only → set `vertexCount` (else silent blank render).
* New core function `bb3d_entity_wall_hidden()` (shared cut-away rule). Additive; `director_3d.dll` ABI unchanged.
* B0 (same geometry, R3D) = identical framing, slightly softer/more even, **no step change** → assets + materials (A1/B1) are the decisive lever.

## 3. Build commands (current, unchanged)

```
cmake -S spikes/director_3d -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build -j4
build/stage/BlueberryDirectorLab/d3dtool.exe selftest scenes fixtures <out> director_3d.dll
```
CI: `.github/workflows/phase01r-b-director-3d.yml` (Windows 2025, MSYS2 UCRT64 GCC).

Optional R3D probe (local, Linux):
```
git clone --depth 1 --branch v0.11.0 https://github.com/Bigfoot71/r3d.git && cd r3d && git submodule update --init --depth 1 external/raylib
git apply <repo>/spikes/director_3d/gpu/r3d/patches/r3d_v0.11.0_no_assimp.patch
cmake -S spikes/director_3d -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DD3_BUILD_LAB=OFF -DD3_BUILD_R3D=ON -DD3_R3D_DIR=<r3d>
cmake --build build && cd build/stage/BlueberryDirectorLab
DISPLAY=:99 ../../gpu/r3d/bb3d_r3d_probe locations/owner_01_home_office.plan.json out [--frames 20]
```

## 4. Verified test outcomes

Last verified on CI (previous iteration, run 47649776805): selftest 44/44, AI sim 11/11, Lab shots 22, engines 18/18.
Local (Linux aarch64) after M5 core changes: selftest 44/44; A0 persp PNG byte-identical; R3D probe PASS on 3 scenes.

## 5. Known failures / risks

* GPU feature availability on owner's iGPU unknown (cube-map arrays).
* CI has no HW GPU: GPU timings from CI = software (llvmpipe) → functional only, never reported as HW performance.

## 6. Pending CI runs

None yet: all refinement commits so far are `[skip ci]`. The next CI-validated commit must add the Windows `r3d` job.

## 7. Artifact locations

Previous: `BlueberryDirectorLab-phase01r-b-win64` (run 47649776805). New artifacts: TBD (M12).

## 8. Exact next action

1. Add Windows CI job `r3d` (MSYS2 UCRT64 + mingw g++ + python; clone R3D v0.11.0, apply patch, build `bb3d_r3d_probe.exe`; run it with Mesa llvmpipe `opengl32.dll` from a pinned mesa-dist-win release for functional validation; upload PNGs + log).
2. M2/M3: material contract + CC0 texture set (ambientCG 512 px) + UVs in the probe and CPU renderer; curated asset pack (Poly Haven CC0 models via meshoptimizer/gltfpack) → A1/B1.
3. Persistent render target + overlays in the GPU path; then backend interface DLL.
