# Performance Report — Director 3D spike
Revision 0.1.0 | 2026-12-06 | Phase 01R-B, Agent B

Every number below is copied from CI evidence in `evidence/` (run 47570979367, commit `27f7221`, code identical to the PR head). Where something
was not measured it says **unmeasured**. Nothing here was measured on owner hardware.

## 0. Test machine and method
* GitHub-hosted `windows-2025` VM: AMD EPYC 7763, **2 cores / 4 logical**, *Microsoft Hyper-V Video* — **no GPU** (`evidence/ci_machine.txt`).
  Shared cloud hardware: expect run-to-run variation (see §8 for an earlier run of the same code family).
* Build: MinGW-w64 UCRT GCC 16.2.0, Release, C99. Renderer: **CPU rasteriser, single thread** (`bench_ci.json` → `renderer`).
* Scenes: the three built-in examples, 1,482–1,634 triangles, 19–24 instances each. Small, representative of a single set-up; **not** a stress test.
* Headless numbers: `d3dtool bench` (`bench_ci.json`). Window numbers: `director_lab --bench 10` with a real Win32 window (CUI software renderer,
  DPI 1.00) (`lab_bench_ci.json`). Screenshots run: `director_lab --shots` (`screenshots/lab_shots_log.txt`).

## 1. Sizes (`binary_sizes.txt`, `stage_listing.txt`)
| Item | Bytes | Note |
|---|---:|---|
| `director_lab.exe` (host, CUI, stand-in for Blueberry Core) | 657,908 | links CUI only; does **not** link the 3D core |
| `director_3d.dll` (the optional 3D module, incl. asset library, renderer, GLB, revision logic) | **420,860** | loaded on demand |
| `d3dtool.exe` (headless test/measurement tool, links the core statically) | 498,017 | test tool; not needed by end users |
| Built-in scenes (3 JSON) | 18,062 | |
| Fixtures (malformed scenes, import GLB, AI fixtures) | 201,580 | test data |
| Fonts (Vazirmatn + Inter, Regular/Medium) | 1,083,119 | shared with the rest of Blueberry in a product build |
| **Staged portable folder, total** | **1,793,913** | |
| **Portable zip** (`BlueberryDirectorLab-phase01r-b-win64.zip`) | **1,424,593** | SHA-256 `1d20aed1…4a86d46` |
| Asset library | 0 files | procedural, compiled into the DLL (`bb3d_assets.c`); 27 assets = 2,362 triangles = 56,248 bytes of mesh data when all are built (`assets/asset_inventory.json`) |
| Non-system DLL dependencies | none | `dll_dependencies.txt` (libgcc/winpthread linked statically) |
| *Optional* `forma.exe` | 3,321,856 | not in the Lab package |
| *Optional* `jolteon.exe` | 1,154,560 | not in the Lab package |
| *Optional* `bonedry.exe` | 1,609,728 | not in the Lab package |

Engine build from pinned source on the CI VM (`engines/build_summary.json`): Forma 54.1 s, Jolteon 25.3 s, BoneDry 30.9 s (cargo, release, cold).

## 2. Startup and module loading
| Metric | Value | Source |
|---|---:|---|
| Process start → first rendered window frame | **0.068 s** | `lab_bench_ci.json` `startup_to_first_frame_s` |
| Load `director_3d.dll` (LoadLibrary + `bb3d_get_api`) | 0.30 ms (window), 0.37 ms (headless); 0.17 ms average over 30 cycles | `lab_bench_ci.json`, `bench_ci.json` → `module`, selftest `module_load_unload_30` |
| Open module + scene | 0.6 ms | `open_3d_module_and_scene_ms` |
| First viewport + preview render after opening | 57.0 ms | `first_viewport_and_preview_ms` |

## 3. Scene pipeline latencies (headless, per scene: talking head / cafe / outdoor)
| Metric | talking-head-01 | cafe-product-01 | outdoor-walk-01 |
|---|---:|---:|---:|
| Triangles / instances / unique meshes | 1,622 / 23 / 21 | 1,482 / 24 / 19 | 1,634 / 19 / 16 |
| Scene load + validate (avg of 20) | 0.110 ms | 0.105 ms | 0.103 ms |
| Scene generation, cold (meshes built) | 0.217 ms | 0.098 ms | 0.065 ms |
| Scene sync, warm (nothing changed) | 0.039 ms | 0.005 ms | 0.004 ms |
| **9:16 camera preview 540×960** median / p95 / max | **33.7** / 38.9 / 45.4 ms | **30.5** / 32.5 / 32.9 ms | **29.7** / 32.0 / 32.2 ms |
| **Viewport 1280×720** median / p95 / max | **11.7** / 13.4 / 18.3 ms | **15.4** / 16.9 / 24.0 ms | **28.4** / 36.4 / 38.5 ms |
| Storyboard export (6 × 540×960 PNG + sheet + manifest) | 534 ms | 513 ms | 504 ms |
| GLB export | 1.38 ms (129,416 B) | 1.28 ms (105,280 B) | 1.19 ms (108,596 B) |
| Geometry cache | 65,792 B | 54,784 B | 58,624 B |
| RSS with scene open (headless) | 39.3 MB | 39.9 MB | 40.2 MB |

The preview includes the key-light shadow pass; the viewport cost is dominated by pixel fill (the outdoor scene fills most of the frame with large
facades/ground). Storyboard export time is dominated by PNG encoding (stb_image_write), not rendering.

**Interactive window** (`lab_bench_ci.json`): 120 orbit frames, viewport canvas **388×485 px** (the bench window is small; this is *not* the 1280×720
figure above): render avg **5.45 ms**, p50 5.66, p95 6.30, max 6.54 ms. The status line in the UI screenshots shows single-frame readouts at a
960×769 viewport (e.g. 19.3 ms in `lab_02`, 10.2 ms in `lab_11`) and 6.7–8.2 ms for the smaller in-window preview canvas; those are anecdotal,
one frame each, and not used as benchmarks.

## 4. Memory, idle behaviour and resource release
| Metric | Value | Source |
|---|---:|---|
| Headless RSS at start / peak (3 scenes + storyboards) / after all scenes closed | 3.3 / **64.7** / 4.1 MB | `bench_ci.json` |
| DLL: RSS before load / loaded / after unload (headless) | 4.11 / 4.16 / 4.13 MB | `bench_ci.json` → `module` |
| Window: core only (3D module not loaded) | 24.1 MB | `lab_bench_ci.json` `rss_core_only_mb` |
| Window: with scene open / before close / peak | 34.3 / 35.3 / 35.3 MB | `lab_bench_ci.json` |
| Window: **after "Close 3D Director" (scene freed + DLL unloaded)** | **24.7 MB** (≈ core-only baseline + 0.6 MB) | `lab_bench_ci.json` |
| Screenshots run: core only → before close → after close/unload | 11.8 → 41.7 → **13.2 MB** | `screenshots/lab_shots_log.txt` |
| **Idle CPU, 10 s, scene open, no input** | **0.000 CPU-s (0.00 % of one core)**, 0 UI frames, 0 viewport renders | `lab_bench_ci.json` |
| Renders while minimized (2 s) | **0** | `viewport_renders_while_minimized_2s` |
| 150 × scene create/destroy | RSS 6.4 → 6.4 MB (Δ −0.02), peak 43.6 MB | selftest `repeated_create_destroy_150` |
| 30 × DLL load/unload | module not mapped after unload (0), RSS 4.7 → 4.7 MB | selftest `module_load_unload_30` |

The two window runs start from different baselines (24.1 vs 11.8 MB core-only) because they exercise different UI paths before the measurement;
in both, closing the 3D Director returns RSS to within ~1.5 MB of the core-only figure.

## 5. Multiple revisions (simulated AI, `ai_sim.txt`)
* r1 cold build: 19 meshes, 24 instances, 1,482 tris in 0.12 ms.
* r1 → r2 (two softboxes → one ring light): revision diff 0.220 ms; removed 2, added 1, modified 3, unchanged 15 entities.
* Same session incremental regeneration: **2 new meshes, 20 reused, 3 evicted, 0.02 ms**; 10 objects + 1 actor byte-identical by content hash.
* UI run (`lab_shots_log.txt`): "2 new meshes, 20 reused (r1 had 24)".

## 6. External engines (process boundary, `engines/*/engine_interop.json`)
| Call (270×480 shot where applicable) | talking head | cafe | outdoor |
|---|---:|---:|---:|
| Forma: scene script → GLB, wall time (engine-internal eval) | 54 ms (16.3) | 45 ms (13.5) | 69 ms (28.7) |
| Forma GLB size / triangles | 94,784 B / 3,304 | 96,084 B / 3,316 | 136,172 B / 5,974 |
| Jolteon: Blueberry GLB → shot PNG, wall (engine-internal, `cpu:fast`) | 192 ms (137.8) | 182 ms (138.0) | 145 ms (97.4) |
| Jolteon: Forma GLB → shot PNG, wall | 169 ms | 162 ms | 135 ms |
| BoneDry: rig + walk clip → animated GLB + PNG, wall | 118 ms | 114 ms | 113 ms |

For comparison, Blueberry's own renderer produces a 540×960 preview (4× the pixels) in 30–34 ms median on the same VM (§3).

## 7. Not measured
| Item | Status |
|---|---|
| GPU utilisation | **unmeasured** — CI has no GPU; the 3D path is CPU-only by design, so it uses no GPU. CUI's own UI backend on a GPU machine was not measured. |
| CPU utilisation *while rendering/dragging* (as %) | **unmeasured**; the renderer is single-threaded, so it can use at most one core by construction (not a measurement) |
| Owner hardware (real GPU/driver, DPI > 1, laptop on battery) | **unmeasured** — WINDOWS_VALIDATION_GUIDE.md §2 runs the same benchmarks |
| Large imported meshes (allowed up to 200,000 triangles) | limit is enforced and tested; render performance at that size **unmeasured** |
| Cold start from a slow disk / first launch after reboot | **unmeasured** |
| Storyboard export with many shots (> 3 shots × 2 frames) | **unmeasured** |

## 8. Comparison with the first CI run (before the raster optimisation)
Run **47569967300** (commit `f045ecc7`, green, same VM type; evidence artifact 15954380815, not committed here) measured the code *before* commit
`f5b21c17` ("faster raster: incremental edges, deferred shadow test; … lab bench settle phase"):

| Metric | Run 47569967300 (`f045ecc7`) | Current evidence, run 47570979367 (`27f7221`) |
|---|---|---|
| Preview 540×960 median | 62.7–75.0 ms | **29.7–33.7 ms** |
| Viewport 1280×720 median | 17.9–51.0 ms | **11.7–28.4 ms** |
| Storyboard export | 693–873 ms | 504–534 ms |
| Orbit frame avg (window) | 8.93 ms (viewport size not recorded: `viewport_px` [0,0]) | 5.45 ms at 388×485 |
| Startup → first frame | 0.070 s | 0.068 s |
| Idle 10 s | 0.281 CPU-s (2.81 %), 15 UI frames, 2 viewport renders | 0.000 CPU-s, 0 frames, 0 renders |
| Close 3D (screenshots run) | 31.6 → 13.3 MB | 41.7 → 13.2 MB |
| Self-tests | 31/31 | 31/31 |

The idle difference is mainly a **measurement fix**, not a behaviour change: in the first run the 10 s idle window started before the scene's first
viewport + preview render had completed (layout needs one frame), so those two renders and their UI frames were counted as "idle". The bench now has
a settle phase that waits for the first render and then measures. Both runs show 0 renders while minimized. Timings on shared CI VMs also vary
between runs; treat differences below ~20 % as noise.

## 9. Reading of the numbers
* The 3D module is ~0.42 MB and costs nothing until opened; closing it returns memory to the baseline and stops all rendering.
* On a 2-core VM with no GPU, every interactive path is below one 60 Hz frame budget at the canvas sizes the Lab uses, except the 1280×720
  outdoor viewport (28 ms median, ~35 fps) and the shadowed 540×960 preview (~30 fps). Rendering happens only on change, so this is the latency of
  an edit, not a continuous load.
* External engines are 4–6× slower per call than the in-process renderer for a quarter of the pixels and add ~6 MB of executables; they are
  suitable for occasional high-quality stills or geometry generation, not for the interactive loop.
