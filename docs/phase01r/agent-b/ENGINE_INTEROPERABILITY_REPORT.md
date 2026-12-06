# Engine Interoperability Report — Forma, Jolteon, BoneDry
Revision 0.1.0 | 2026-12-06 | Phase 01R-B, Agent B

**Result: all three engines build natively on Windows x64 from pinned sources and interoperate with Blueberry through files (GLB/PNG) and a
process boundary. 18/18 engine checks pass on Windows CI (6 per scene × 3 scenes).** Engine outcomes are recorded as evidence, not as CI gates.

Evidence: `evidence/engines/` (run 47570979367). Labels used below: **[tested]** = exercised on Windows CI with output committed;
**[upstream]** = stated by the engine's README/`--help`, not verified by us; **[untested]**.

## 1. Pinned revisions and Windows builds [tested]
| Engine | Repository | Pinned commit | Licence | Build (CI, cargo release, MSVC host) | Executable |
|---|---|---|---|---|---|
| Forma | https://github.com/wrong-nebula/forma | `20fd619dc243f4e904d3c71c2d15c256ec667dbd` | GPL-3.0(-or-later) | `cargo build --release -p forma-cli`, exit 0, 54.1 s | `forma.exe` 3,321,856 B |
| Jolteon | https://github.com/wrong-nebula/jolteon | `b8679b90ecd7f5b21568c15f00e3e0d1a99bb3a4` | MIT | `cargo build --release --bin jolteon`, exit 0, 25.3 s | `jolteon.exe` 1,154,560 B |
| BoneDry | https://github.com/wrong-nebula/bonedry | `ce5cff72703c77bb389bd628c36032445e6d1e75` | MIT (Cargo metadata also lists Apache-2.0) | `cargo build --release -p bonedry-cli`, exit 0, 30.9 s | `bonedry.exe` 1,609,728 B |

Toolchain: `rustc 1.100.1`, `cargo 1.100.1` on `windows-2025` (`evidence/engines/rust_version.txt`, `build_summary.json`). The commit hashes in
`build_summary.json` are read back from the checked-out trees. The binaries are published as the separate optional artifact
`phase01r-b-optional-engines-win64` with `SOURCE.txt` (repository + commit, licence) and `SHA256SUMS.txt`; they are **not** in the Director Lab package.

## 2. Boundary design [tested]
```
validated blueberry.director3d.scene  ──adapter (bb3d_adapters.c)──▶  scene.forma / shot_*.jolt / actor.bd   (text, generated)
                                                                       │
                       bb3d_proc_run(argv[], cwd=job dir, stdout/stderr files, timeout)  — no shell, CREATE_NO_WINDOW
                                                                       ▼
                       engine.exe eval …   ──▶  *.glb / *.png in the job dir  ──▶  Blueberry validates (cgltf + limits) / displays
```
* Adapters read only the validated in-memory scene; identifiers are sanitised to `p_[a-z0-9_]` (`bb3d_engine_ident`), numbers are re-printed with
  fixed precision. No user or AI text reaches an engine script.
* Process runner: argv array (no shell), job directory as cwd, captured stdout/stderr, hard timeout then kill (60 s Forma/BoneDry, 120 s Jolteon in the
  test tool). Kill-on-timeout is tested by `engine_process_timeout_kill` (400 ms limit, killed, elapsed 410 ms).
* Forma is called with `eval --scene --strict --no-fs` (filesystem access disabled by the engine's own flag [upstream semantics]).
* Results come back only as files. GLB is parsed by cgltf with file-size (16 MiB) and triangle (200,000) limits, both tested.
* GPL-3.0 Forma is a separate program invoked as a process; no Forma code is linked into Blueberry. Whether that boundary is sufficient for a
  given distribution model is a licensing decision for the owner (ENGINE_COMPARISON §5); this report records facts only.

## 3. Forma — geometry
| Capability (assignment §2) | Status | Evidence |
|---|---|---|
| Native Windows x64 compilation | **[tested]** builds, runs | `build_summary.json`, `forma_help.txt` |
| Geometry generation, primitives, transforms (box/cyl/sphere, `move`/`rot`/`scale`, boolean `add`/`cut`) | **[tested]** via generated Forma-Pipe scripts | `engines/*/scene.forma`, `forma_stdout.txt` (per-part V/F counts, watertight `WT=ok`) |
| Scene composition (13–17 parts per scene) | **[tested]** | `forma_stdout.txt`: `parts=16/17/13` |
| Material assignment (`mat(name, color, roughness)`) | **[tested]** | 13–15 materials in the output GLB (`engine_interop.json`) |
| GLB/glTF export | **[tested]** 94,784 / 96,084 / 136,172 B; 3,304 / 3,316 / 5,974 triangles | `engine_interop.json` |
| PNG preview rendering | **[tested]** iso preview PNG | `engines/02_cafe_product_demo/forma_preview.png` |
| CPU-only execution | **[tested]** (CI VM has no GPU) | wall 45–69 ms per scene, engine-internal 13.5–28.7 ms |
| Forma GLB → Blueberry viewport | **[tested]** imported 3,932 / 3,878 / 6,370 tris and rendered by our renderer | `forma_geometry_in_blueberry_viewport.png`, `engines.txt` |
| Units/axes | **[tested]** Z-up metres on both sides; bbox z −0.02..2.70 / −0.02..3.00 / −0.13..7.00 m matches room heights | `engine_interop.json` |
| Imported assets (Forma importing external meshes) | **[untested]** — we tested the opposite direction (a Forma-modelled mug GLB, `fixtures/import_ok.glb`, imported into a Blueberry scene: `import_glb_scene`, world tris 2,300) | `selftest.txt` |
| MCP server, agent features | **[upstream]** only; not used (assignment forbids unrestricted generated code; we generate scripts ourselves from validated data) | repository description |

Assessment: Forma works on Windows and produces clean, watertight, correctly-scaled GLB from Blueberry data in < 70 ms. It is a good *optional*
generator for bespoke props that the procedural library lacks. It is not needed for the three film-set scenes, and making it mandatory would add a
3.3 MB GPL-3.0 executable and a Rust build to the product.

## 4. Jolteon — rendering
| Capability | Status | Evidence |
|---|---|---|
| Native Windows x64 compilation | **[tested]** | `build_summary.json`, `jolteon_help.txt` |
| Import of Forma geometry | **[tested]** Forma GLB rendered with the shot camera: exit 0, 135–169 ms | `jolteon_forma_glb_shot.png` |
| Import of Blueberry GLB, scene composition, camera transforms, perspective FOV | **[tested]** 270×480 portrait shot, `engine="fast"`, `cpu:fast`, `strict=PASS`, 145–192 ms wall (97–138 ms internal) | `shot_bb.jolt`, `jolteon_bb_stdout.txt`, `jolteon_blueberry_glb_shot.png` |
| Lighting, shadows, materials | **[tested]** area lights (softboxes), point light (pendant), environment; per-light contribution and shadow coverage reported (e.g. cafe: `shadow_cov=77%`) | `jolteon_bb_stdout.txt` |
| Portrait camera rendering (9:16) | **[tested]** | as above |
| **Framing agreement with Blueberry's renderer** (same scene, same camera) | **[tested]** subject box top/sides differ by **0.4 % / 0.14 % / 0.32 %** of the frame (talking head / cafe / outdoor). Bottom edges are not compared: they can differ legitimately through occlusion (the desk in the talking-head shot) | `jolteon_framing_agrees`, `engine_interop.json` |
| CPU rendering performance | **[tested]** `fast` mode only: 97–138 ms internal for 270×480 (≈ 0.13 Mpx) | `jolteon_bb_stdout.txt` |
| `realtime` and `pt` (path tracer) modes, TAA/turntable bench | **[upstream]** listed in `--help`; **[untested]** | `jolteon_help.txt` |
| **Windows acceleration paths** | **None.** The only GPU backend is `crates/jolteon-gpu` (Metal FFI `metal_ffi.rs`, `shaders.metal`); `--help`: "Tier 2 Apple Metal GPU requires `--features gpu`". There is no D3D/Vulkan/OpenGL backend at the pinned commit, so **Apple Metal results do not apply to Windows**. Jolteon is CPU-only on Windows. | `jolteon_help.txt`; repository tree at `b8679b9` |

An issue found and fixed during interop: Jolteon (and other viewers) ignore glTF `COLOR_0` vertex colours, which is how the first Blueberry GLBs
carried object colours. Commit `27f7221` exports per-colour PBR materials instead; the committed Jolteon renders of Blueberry GLBs show the scene
colours (`jolteon_blueberry_glb_shot.png`). Colour fidelity in other glTF viewers (e.g. Windows 3D Viewer) is **[untested]** (guide H13).

Assessment: Jolteon produces nicer stills than our flat-shaded rasteriser (soft shadows, area lights, tone mapping) and agrees on composition, so a
storyboard frame previewed in Blueberry looks the same in Jolteon. It is a headless CLI at ~5 frames/s for a quarter-size frame on CPU, so it
cannot be the interactive viewport; it is a candidate for an optional "high-quality still" export.

## 5. BoneDry — movement and poses
| Capability | Status | Evidence |
|---|---|---|
| Native Windows compilation | **[tested]** | `build_summary.json`, `bonedry_help.txt` |
| Skeletal rig (biped: 16 links, 15 joints) | **[tested]** | `bonedry_stdout.txt` inside `engine_interop.json` |
| Procedural movement (walk cycle along the actor's blocking distance/duration) | **[tested]** 16–25 frame clips, 113–118 ms | `actor.bd`, `bonedry_walk.png` |
| Animated GLB compatibility | **[tested]** GLB with 1 skin, 1 animation, 18 nodes, 3,240 tris **parsed by cgltf** | `bonedry_walk_clip` |
| Motion quality lint | **[tested]** BoneDry itself warns of jerk spikes on shins/feet (`LDLJ_JERK_SPIKE`); clips are blocking-grade, not animation-grade | `engine_interop.json` |
| Playing the skinned animation in Blueberry's viewport | **Not implemented.** Our renderer draws static meshes; skin/animation evaluation is not written | — |
| Static human poses | Done **without BoneDry**: 5 procedural mannequin poses (standing, sitting, talking, pointing, walking) in the asset library | `asset_inventory.json`, screenshots |
| Blocking & motion paths | Done **without BoneDry**: linear waypoint blocking with a procedural walking pose (screenshot `lab_07`) | SCENE_SPECIFICATION §5 |

Assessment: BoneDry is viable as an optional source of animated character GLBs, but V1 static and simply-blocked scenes do not need it. Adopting it
later means adding skinning (≈ joint matrices + 4-weight blend) to the renderer.

## 6. Architecture A end to end (Forma geometry → Jolteon render) [tested]
Blueberry scene → Forma script → Forma GLB → Jolteon shot render succeeded for all three scenes (`forma_to_jolteon_render`). This demonstrates option
A is technically possible on Windows. It still lacks an interactive viewport and costs ~45–70 ms + ~135–170 ms of process work per shot, plus
three Rust toolchains to build and ~6 MB of executables to ship.

## 7. What is not covered
* The Director Lab UI does not call the engines; they are exercised by `d3dtool engines` on CI. A UI integration (button → background job → result)
  is straightforward with `bb3d_proc_run` but is **[untested]**.
* Engines were tested only on the CI VM (no GPU). Behaviour on owner hardware is **[untested]**.
* Engine versions move quickly (all three repositories were pushed to on 2026-12-05). Any adoption must re-pin and re-run this workflow.
* Sibling engines from the same organisation were not evaluated: no requirement emerged that the three above plus our renderer leave unsolved.
