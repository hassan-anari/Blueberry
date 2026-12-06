# R3D Integration Report — Phase 01R-B renderer refinement

Status (final pass, run 47685970156 @ `e765cad`): **Windows x64 build PASS; Windows functional run on CI software OpenGL (Mesa llvmpipe) PASS;
unsupported-OpenGL / missing / incompatible backend fallback PASS (required gates); integrated in the Director Lab PASS. Hardware-GPU
performance and visuals: NOT RUN (owner).** The interim sections below (§1 onward) are kept for history; §0 supersedes them.

## 0. Final-pass state

* Backend = `bb3d_gpu_r3d.dll` (`gpu/r3d/bb3d_gpu_r3d.c` + `bb3d_gpu_precheck.c`), interface `include/director_3d_gpu.h`, **API v2**.
  Host driver `d3dgpu.exe` (views / bench / lifecycle / fallback) and the Lab (`GPU (R3D)` switch, `--gpu-check`).
* **Defects found and fixed in this pass:** (1) the committed backend did not compile on Windows (`<windows.h>` + `raylib.h` in one TU) —
  the WGL precheck moved to its own file; (2) CI still ran the removed probe; (3) the fallback CI step ended with `exit 0` regardless
  of the crash (exit 139) and the gate ignored it; (4) a single render target shared by viewport and preview was recreated on every
  alternation (now two persistent targets, R3D internal buffers sized to cover both); (5) a GPU preview failure left the GPU active
  (now: backend dropped, CPU renders both panels).
* **Capability check** before any raylib/R3D call: hidden WGL window + legacy context, GL ≥ 3.3 and `GL_ARB_texture_cube_map_array`
  (or GL ≥ 4.0), software renderer flagged. Result on the CI VM without Mesa: `OpenGL 1.1 < 3.3 (GDI Generic)` → exit 5, CPU renderer.
* **Context:** raylib owns a hidden 64×64 GLFW window (`FLAG_WINDOW_HIDDEN`); no visible secondary window; context created and destroyed
  inside the DLL.
* **Results (llvmpipe):** see UPDATED_PERFORMANCE_REPORT.md, RENDERER_RESOURCE_LIFECYCLE.md, VISUAL_QUALITY_COMPARISON.md.
* **DLL loading:** absolute path next to the Lab (`<Lab dir>\bb3d_gpu_r3d.dll`), never a PATH search for the backend itself; its
  imports are only Windows system DLLs (`opengl32`, `gdi32`, `user32`, `kernel32`, `winmm`, `shell32`, `msvcrt`/UCRT api-sets) — checked
  in CI (`dll_dependencies.txt`; the build step fails on any non-system import). Mesa is never shipped.


## 1. Pinned inputs

| Component | Revision | Licence | Notes |
|---|---|---|---|
| R3D | tag `v0.11.0` = `86303391c92e32418181a8133848a15ba02f060d` | Zlib | master (`664128b1…`) warns of breaking API changes; the tag is used |
| raylib (R3D-vendored submodule) | `c1ab645ca298a2801097931d1079b10ff7eb9df8` | Zlib | GLFW backend, used only as GL context owner (hidden window) |
| glad, tinycthread, uthash | vendored in R3D | MIT/zlib-style | |
| Assimp | **not used** (`R3D_SUPPORT_ASSIMP=OFF`) | — | geometry comes from Blueberry's own procedural/GLB pipeline |

## 2. Verified facts about the selected version (not taken from the README)

1. **Build requirements**: CMake project declares `LANGUAGES C CXX` → a C++ compiler is needed at configure time even with Assimp off. Python 3 is used to preprocess shaders at build time (CI only; nothing shipped).
2. **v0.11.0 does not compile with `R3D_SUPPORT_ASSIMP=OFF`**: `src/r3d_model.c` uses `NULL`/`strncmp` without including `<stddef.h>`/`<string.h>` (they arrived transitively through Assimp headers). Two-line patch: `spikes/director_3d/gpu/r3d/patches/r3d_v0.11.0_no_assimp.patch`.
3. **Symbol clash with Blueberry core**: raylib's `rtextures.c` defines `stb_image_write` symbols; `bb3d_core` also did. Fixed on our side with `STB_IMAGE_WRITE_STATIC` in `bb3d_story.c` (CPU output verified byte-identical: A0 persp PNG SHA-256 unchanged; selftest 44/44). No cgltf clash observed at link.
4. **API pitfall**: `R3D_LoadMeshData(n, 0)` sets only the *capacity*; `vertexCount` must be set by the caller, otherwise `R3D_LoadMesh` returns an invalid mesh silently (blank render).
5. **Runtime GL requirement**: OpenGL 3.3 core + `GL_ARB_texture_cube_map_array`. Mesa llvmpipe 25.0.7 (GL 4.5) satisfies it. Owner iGPU support: NOT RUN.
6. **Colour handling**: vertex colours are consumed as linear; Blueberry's sRGB per-triangle colours are converted to linear on upload (otherwise washed-out output).
7. Static library sizes (aarch64 Linux, Release, unstripped): `libr3d.a` 2.41 MB, `libraylib.a` 2.72 MB. Windows DLL size: NOT RUN (M8).

## 3. Integration shape demonstrated (`gpu/r3d/bb3d_r3d_probe.c`)

```
canonical scene (bb3d_scene) ──bb3d_world_sync──▶ instance list (mesh*, transform, entity id)   [unchanged core]
        │                                                     │
        │                                     upload once per cached mesh (un-welded, smooth normals kept)
        ▼                                                     ▼
 bb3d_view (persp/iso/shot) ──camera_from──▶ R3D_Camera   R3D_DrawMeshPro(C · xf)  (C = Z-up → Y-up)
                                                              │
                                    R3D_BeginPro(view → offscreen RenderTexture) … R3D_End
                                                              │
                                     glFinish → LoadImageFromTexture (GPU→CPU readback) → bb3d_frame RGBA
                                                              │
                                                CUI blit path (same as the CPU renderer's frame)
```

* No visible window: raylib owns a hidden 64×64 GLFW window purely as the GL context owner; all rendering goes to an offscreen render texture.
* Cut-away rule shared with the CPU renderer through a new public core function `bb3d_entity_wall_hidden()` (wall-mounted objects on walls the camera is outside of are hidden the same way in both backends).
* Shot preview lighting: only the shot's enabled lights + low ambient (no presentation light). Overview: + one soft presentation daylight + ambient.
* Enabled R3D features: PBR default material (roughness 0.6–0.9), soft shadows for plan lights and presentation sun, SSAO (16 samples, r = 0.35 m), ACES tonemap, FXAA. Disabled: SSGI, SSIL, SSR, DoF, bloom, fog, auto-exposure, IBL (not yet evaluated, M7).

## 4. Results so far (software GL — functional only, NOT hardware performance)

Platform: agent sandbox, Linux aarch64, Xvfb + Mesa llvmpipe 25.0.7 (LLVM 19.1.7, 128-bit), GL 4.5 core.

| Scene | tris drawn (persp) | draws | persp 1280×720 first frame | iso 1280×720 | shot 540×960 | readback 1280×720 |
|---|---|---|---|---|---|---|
| Home office | 19 988 | 24 | 343 ms | 278 ms | 229 ms | 0.2–1.3 ms |
| Coffee shop | 30 048 | 52 | 326 ms | 242 ms | 178 ms | 1.2 ms |
| Boutique | 33 234 | 37 | 285 ms | 207 ms | 181 ms | 0.3–1.1 ms |

R3D init (hidden context + R3D_Init) 82–95 ms; scene sync 4.2 ms. Orbit benchmark 20 frames 1280×720 on llvmpipe: median 272.5 ms, p95 281.4 ms (includes per-frame render-target create/destroy; a persistent target is the next step). These numbers say nothing about a real GPU.

Evidence: `evidence_refine/B0/*.png`, `evidence_refine/sheets/*_A0_vs_B0.png`.

## 5. Visual finding so far (B0 vs A0)

With **identical geometry and flat per-triangle colours**, R3D gives correct, identically framed output (camera matrices agree; same layout, same cut-away), softer contact/AO and a more even exposure, but **no step change in realism**. The A0 CPU baseline already has AO, soft shadows and AA. The main remaining gap (flat untextured materials, primitive assets) is not closed by the renderer alone. This makes the A1/B1 stages (curated assets + textured PBR materials) the decisive comparison.

Note: A0 renders include editor overlays (grid, frusta, axes); B0 renders do not yet draw overlays. Overlay drawing for the GPU backend is a remaining item (raylib `DrawLine3D` after `R3D_End`, or CPU overlay compositing).

## 6. Open items

Windows CI build (MinGW UCRT64) + Mesa-on-Windows functional run; persistent render target; overlays; textured materials (B1); IBL evaluation; DLL packaging as `bb3d_gpu_r3d.dll` behind the backend interface; resource-lifecycle tests; footprint.
