# Renderer Resource Lifecycle (Phase 01R-B)

Measured on the Windows CI VM (windows-2025, no GPU) — GPU numbers on **Mesa 26.3.1 llvmpipe (CI-only software OpenGL)**.
Physical GPU lifecycle: **NOT RUN** (owner hardware pending; `gpu_diagnostics.cmd` collects it).
Source: run 47685970156 @ `e765cad` (final tested source); run 47684848609 @ `3688ac6` for comparison where noted.

## Ownership

| Resource | Owner | Created | Released |
|---|---|---|---|
| `director_3d.dll` | Lab | "Open 3D Director" | "Close 3D Director" (after the GPU backend) |
| material library (`bb3d_matlib`) | Lab via `bb3d_api_ext` | module open (packs/INSTALLED) | module close |
| CPU world cache (meshes, bindings) | `bb3d_world` | first sync per scene | scene switch / materials toggle / close |
| `bb3d_gpu_r3d.dll` | Lab | GPU switch on (after API + WGL precheck) | GPU switch off, any GPU failure, module close |
| hidden GL context (raylib/GLFW 64×64 hidden window) | GPU DLL | `create` | `destroy` |
| render targets: slot 0 viewport, slot 1 9:16 preview | GPU DLL | first frame of each slot | own size change (that slot only) / `destroy` |
| R3D internal buffers | R3D | `R3D_Init` | resized only when the covering size of both targets changes; `R3D_Close` |
| GPU meshes (per CPU mesh × material) | GPU DLL | first draw | mark & sweep (unused 120 frames), `trim` (scene switch), `destroy` |
| GPU materials + textures | GPU DLL | first use | `trim`, `destroy` |
| lights | GPU DLL | per frame | per frame / `destroy` |

## Measured lifecycle results (CI)

| Check | Result |
|---|---|
| alternating viewport/preview, unchanged sizes (`d3dgpu bench`, 29 pairs after warm-up) | viewport 0, preview 0, internal 0 recreations (warm-up: 1 + 1 + 1; internal 1280×960) |
| same in the real Lab (`--gpu-check`, 20 pairs) | 0 / 0 / 0 recreations |
| window resize (Lab) | exactly 1 viewport-target recreation, then stable |
| scene switching under GPU (Lab: coffee shop → boutique → home office) | PASS |
| 5 CPU→GPU switch cycles (Lab) | RSS after 1st cycle 240.1 MB, after 5 cycles 251.1 MB (+11.0 MB; the previous run measured −0.4 MB — llvmpipe allocator variance, bounded, re-check on hardware) |
| close Director with GPU active | RSS 251.1 → 50.8 MB, backend + module unloaded; reopen with GPU PASS |
| 10 DLL load/create/render×2 scenes/trim/destroy/unload cycles (`d3dgpu lifecycle`) | 0 failures; live objects after trim 6 (targets + lights of the last frame) |
| working set after close (`d3dgpu lifecycle`) | 44.7 MB after the first close, 83.8 MB after the last; in the previous run the value alternated 45 ↔ 83 MB between cycles (not cumulative) — consistent with llvmpipe thread/arena reuse; re-check on hardware drivers |
| `d3dgpu bench` memory | WS 24.2 MB before create → 242.9 MB during bench (llvmpipe) → 44.1 MB after destroy |
| CPU module load/unload ×30 (selftest) | 0 mapped after unload; RSS 6.6 → 6.7 MB |
| Lab close 3D (interactive bench, CPU) | RSS 44.8 → 25.3 MB after close + unload |

## Idle / minimized

* Interactive Lab bench (CPU renderer): 10 s idle → 0.000 s CPU, 0 UI frames, 0 viewport renders; 0 renders while minimized (2 s).
* The GPU backend renders only from the same dirty-flag path, so it inherits the idle behaviour; no timer or render loop runs
  inside the backend. Minimize/restore with the GPU backend on physical hardware: **NOT RUN**.

## VRAM

`vram_est_bytes` is an **estimate** (uploaded vertex bytes + texture texels × 4 × 4/3 + both targets + ~6 internal buffers at
the internal resolution). CI estimates: 68.9 MB (flat) / 82.0 MB (with materials) at 1280×720 + 540×960. No driver VRAM query
was made; actual GPU memory: **NOT MEASURED**.
