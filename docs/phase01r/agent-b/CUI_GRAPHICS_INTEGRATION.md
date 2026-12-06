# CUI Graphics Integration (Phase 01R-B)

How the 3D renderers reach the screen in the Director Lab (CUI host, pinned CUI `0b8113f8`) and what that means for
Blueberry Core. Source: `apps/director_lab.c`, `include/director_3d_gpu.h`, `gpu/r3d/`.

## Frame path

```
director_lab.exe (CUI, no 3D code linked)
  └─ LoadLibrary director_3d.dll  (bb3d_get_api v2 + additive bb3d_get_api_ext)   on "Open 3D Director"
       CPU renderer → bb3d_frame (RGBA8 + depth + ids)  ──┐
  └─ LoadLibrary bb3d_gpu_r3d.dll (bb3d_gpu_get_backend, API v2)   only when "GPU (R3D)" is switched on
       hidden 64×64 raylib/GLFW window = GL context owner (never shown)
       R3D → persistent RenderTexture (slot 0 viewport, slot 1 9:16 preview)
       glReadPixels → bb3d_frame RGBA8; overlays drawn by the shared CPU overlay pass  ──┤
                                                                                     ▼
  cui_image_update(texture, RGBA)  → CUI draws it in the viewport / preview panel (same path for CPU and GPU)
```

* **One presentation path.** Both renderers produce the same `bb3d_frame`; CUI never sees GL objects. The GPU backend is a
  frame producer, not a second UI. No visible secondary window is created (the GLFW window is created with
  `FLAG_WINDOW_HIDDEN`; the WGL precheck window is never shown).
* **Context ownership.** The GPU DLL owns its GL context entirely (create → render → destroy inside the DLL). The Lab's own
  CUI renderer is unaffected; no context is shared or made current on the UI thread outside the backend calls.
* **Picking.** GPU frames carry no ids. On a click in GPU mode the Lab runs one CPU id pass of the same view, on demand
  and only when the view changed, so picking semantics are identical (verified by `lab_gpu_presenter_drag`: CPU-renderer
  pick and GPU-mode pick at the same pixel resolve the same entity).
* **Overlays** (grid, axes, frusta, selection, safe guides) are drawn by `bb3d_render_overlays` on top of either frame.
* **Readback cost.** The GPU path pays a GPU→CPU copy per frame (CI software GL: ~1 ms at 1280×720, see
  UPDATED_PERFORMANCE_REPORT.md). Hardware readback cost: NOT RUN.
* **Idle.** Frames are rendered only when the viewport/preview is dirty (edit, orbit, time change); an idle Lab renders
  nothing (interactive bench: idle renders counted in `lab_bench_ci.json`).

## Failure handling (consistent backend state)

| Event | Lab state afterwards |
|---|---|
| DLL missing / not loadable | "GPU backend not installed", CPU renderer, module not loaded |
| API version mismatch (incompatible DLL) | refused before any backend call, DLL unloaded, CPU renderer |
| WGL precheck fails (no GL 3.3 / extension) | refused before raylib/R3D initialise, DLL unloaded, CPU renderer |
| R3D init fails | backend destroyed, DLL unloaded, CPU renderer |
| viewport **or** preview render fails | backend destroyed + unloaded, switch turned off, both panels re-rendered on the CPU |
| Director closed | backend destroyed (all GPU objects + context), DLL unloaded, then `director_3d.dll` unloaded |

Verified in CI by `director_lab --gpu-check` (system GL, incompatible DLL, missing DLL → exit 5 with `lab_cpu_fallback PASS`;
Mesa → exit 0 with drag, targets, resize, scene switching, switch cycles and close/reopen).

## Implications for Blueberry Core / Unified Foundation

* The shared host only needs "give me an RGBA frame for this view" plus `cui_image_update` — no GPU API in Core.
* The GPU runtime stays an optional DLL; Core's footprint is unchanged and no GPU runtime becomes mandatory.
* A future zero-copy path would require Core's UI renderer and the 3D backend to share a device (see DIRECT3D_COMPARISON.md);
  not needed for the current evidence.
