# UPDATED_PERFORMANCE_REPORT — before / after the visual-fidelity work
Revision 1.0.0 | 2026-12-06 | Phase 01R-B final validation, Agent B · supersedes the numbers in PERFORMANCE_REPORT.md for the current code

**Sources (all Windows CI, GitHub-hosted `windows-2025`, Intel Xeon Platinum 8370C, 2 cores / 4 threads, Microsoft Hyper-V Video = no GPU, MinGW-w64 UCRT GCC Release):**
* **Before** = baseline run [47572901306](https://github.com/hassan-anari/Blueberry/actions/runs/47572901306) on `1bb1044` (the owner-tested build).
* **Legacy A (same VM)** = the `1bb1044` renderer rebuilt and benchmarked *inside* the final run, on the same JSON — removes VM-to-VM variance.
* **After** = run [47649776805](https://github.com/hassan-anari/Blueberry/actions/runs/47649776805) on `af4c247` (code = PR head), files in `evidence_final/`.
Numbers labelled *local* come from the aarch64 Linux sandbox and are not Windows measurements. Anything not listed is **unmeasured**.
CI VMs differ between runs (the final run's legacy-A numbers are 1.15–1.3× slower than the baseline run on identical code), so compare B with "Legacy A (same VM)".

## 1. Summary table (Windows)
| Metric | Before (run 47572901306) | Legacy A, same VM as after | **After** (run 47649776805) | Change vs same-VM A |
|---|---|---|---|---|
| Portable zip | 1 424 585 B | — | **2 131 207 B** | +0.69 MB (locations, refs (2 PD photos, 425 KB), fixtures, schema) |
| `director_3d.dll` (optional 3D module) | 420 860 B | — | **547 562 B** | +127 KB (new builders, 25 assets, location layer, quality mode) |
| `director_lab.exe` | 657 908 B | — | **742 608 B** | +85 KB |
| `d3dtool.exe` | 498 017 B | — | **641 564 B** | — |
| Package folder total | 1 793 913 B | — | 2 182 674 B | fonts 1 083 119 B unchanged |
| Triangles, built-in scenes | 1 482–1 634 | 1 482–1 634 | **15 030–16 122** | ≈ 10× |
| Scene generation (cold, geometry build) | 0.08–0.13 ms | 0.1 ms | **8.1–10.4 ms** | still one-off; warm sync 0.009–0.012 ms |
| Viewport 1280×720 median, interactive | 10.3–23.5 ms | 11.8–28.7 ms | **40.3–90.6 ms** | ×3.2–3.4 |
| Viewport 1280×720 median, quality (2×2 SSAA) | n/a | n/a | 159.9–411.4 ms | new mode, on demand |
| 9:16 preview 540×960 median, interactive | 23.5–26.7 ms | 29.8–33.7 ms | **83.3–88.2 ms** | ×2.6–2.9 |
| 9:16 preview 540×960 median, quality | n/a | n/a | 385.4–389.4 ms | new mode |
| Storyboard export (6 frames + sheet) | 0.43–0.45 s | 0.51–0.55 s | **2.75–2.77 s** (quality frames) | quality by default |
| GLB export size, built-in scenes | 105–129 KB | 105–129 KB | 907–1 019 KiB | normals + 10× tris |
| Lab: process start → first frame | 0.059 s | — | **0.070 s** | |
| Lab: first viewport + preview | 51.8 ms | — | 93.9 ms | |
| Lab: orbit frame, 120 frames (viewport px) | 4.96 ms avg, p95 6.03 (388×485) | — | **19.17 ms avg, p95 20.68, max 31.3** (388×457) | ≈ ×3.9 |
| Lab: idle 10 s — CPU s / renders | 0.000 / 0 | — | **0.000 / 0** | unchanged |
| Lab: renders while minimized 2 s | 0 | — | **0** | unchanged |
| Lab RSS core-only → with scene → after close+unload (peak) | 24.2 → 34.4 → 24.7 MB (35.2) | — | **24.2 → 41.3 → 24.9 MB (41.3)** | +7 MB with a scene open; fully released |
| Lab shots run: close 3D (before → after unload) | 41.6 → 13.4 MB | — | 52.3 → 13.8 MB | released |
| Module load (`LoadLibrary` + API) | 0.25 ms | — | 0.33 ms | |
| 30 load/unload cycles: mapped after unload | 0 (RSS 4.8 → 4.8 MB) | — | **0** (RSS 6.4 → 6.5 MB) | |
| 150 scene create/destroy: RSS delta | −0.03 MB (peak 43.6 MB) | — | **+0.05 MB** (peak 42.1 MB) | no leak |
| Headless bench RSS peak | 64.6 MB (3 scenes) | — | 83.5 MB (7 scenes incl. 4 photo rooms) | not like-for-like |
| GPU utilisation / CPU % while rendering | unmeasured | — | **unmeasured** | |

## 2. Per-scene detail (after; same-VM legacy A where it exists)
| scene | A tris | B tris | A viewport ms | B viewport ms | B quality viewport ms | A 9:16 preview ms | B 9:16 preview ms | B quality 9:16 ms | A gen ms | B gen ms | A storyboard | B storyboard (quality) | B GLB | B RSS MB |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| talking-head-01 | 1622 | 15614 | 11.8 | 40.3 | 159.9 | 33.7 | 84.9 | 389.4 | 0.1 | 10.4 | 0.55 s | 2.75 s | 1019 KiB | 48.8 |
| cafe-product-01 | 1482 | 15030 | 15.7 | 50.3 | 220.7 | 30.8 | 88.2 | 386.0 | 0.1 | 8.1 | 0.51 s | 2.75 s | 907 KiB | 49.0 |
| outdoor-walk-01 | 1634 | 16122 | 28.7 | 90.6 | 411.4 | 29.8 | 83.3 | 385.4 | 0.1 | 9.0 | 0.53 s | 2.77 s | 938 KiB | 48.7 |
| owner-home-office-plan | — | 20930 | — | 55.4 | 215.8 | — | 112.3 | 516.0 | — | 10.0 | — | 4.27 s | 1137 KiB | 48.6 |
| owner-coffee-shop-plan | — | 30676 | — | 85.4 | 337.2 | — | 76.8 | 399.6 | — | 11.4 | — | 3.59 s | 1290 KiB | 50.5 |
| owner-clothing-boutique-plan | — | 33862 | — | 117.0 | 540.4 | — | 69.4 | 349.6 | — | 19.4 | — | 2.73 s | 2211 KiB | 50.9 |
| supp-cabinet-room-plan | — | 29956 | — | 109.4 | 439.9 | — | 69.6 | 353.8 | — | 11.2 | — | 3.13 s | 1244 KiB | 49.3 |
Source: `evidence_final/bench_ci.json`, `evidence_final/compare/bench_A_legacy.json`. "gen" = cold geometry generation; "RSS" = headless process RSS with the scene open.

## 3. Photo-derived rooms and import
* Import + starter plan: Cabinet Room 35.5 ms (41 objects + plan), owner home office 14.3 ms (`selftest.txt`); CLI import of the Cabinet Room 35.8 ms (`locations/import.txt`).
* Photo rooms 20 930–33 862 triangles; interactive viewport 55–117 ms, quality viewport 216–540 ms, quality 9:16 350–516 ms, quality storyboard 2.7–4.3 s (table in PHOTO_TO_SCENE_FEASIBILITY §7).
* Local (aarch64 sandbox, *not Windows*): photo-room viewport 44–88 ms interactive / 157–407 ms quality; quality preview ~185–290 ms; storyboard 1.7–2.9 s; scene generation 3–6 ms.

## 4. Optional engines (outside the mandatory package)
| | Size | Build (CI) | Per call |
|---|---|---|---|
| `forma.exe` (GPL-3.0) | 3 321 856 B | 52.6 s | scene → GLB 45–73 ms wall; 4 cinematography assets baked to 512–1 920 tris, 21–46 KiB GLB each |
| `jolteon.exe` (MIT) | 1 154 560 B | 25.1 s | 270×480 shot 169–236 ms wall; 960×540 A/B/C/D still 455–528 ms wall |
| `bonedry.exe` (MIT/Apache-2.0) | 1 609 728 B | 30.6 s | walk clip 116–135 ms |
Shipped as a separate artifact `phase01r-b-optional-engines-win64`; never loaded by the Lab.

## 5. Interpretation
* The visual upgrade costs ~3× CPU per interactive frame. In the Lab window on the 2-core CI VM an orbit frame is ~19 ms (≈ 50 fps) at 388×457 px;
  on a larger viewport (e.g. 1280×720) expect 40–90 ms (11–25 fps) on similar hardware. The owner previously found A responsive; **B's feel on the
  owner's PC must be re-checked (PENDING owner, WINDOWS_VALIDATION_GUIDE H2/H4)**.
* Nothing renders when nothing changes (idle and minimized: 0 renders, 0.000 CPU-s), and the module still unloads cleanly — the "lightweight" properties hold.
* Quality mode (~4× interactive) is reserved for stills/storyboards and the explicit toggle, never for continuous interaction.
* If dragging feels slow on owner hardware, the proportionate fixes are (proposal, not implemented): half-resolution rendering during a drag with
  refinement on release, and splitting the raster across 2–4 threads. No GPU backend is needed to reach that.

---

## Renderer refinement final pass — run 47685970156 @ `e765cad` (Windows CI VM, no GPU)

**Read first.** Every GPU number below is **Mesa 26.3.1 llvmpipe software OpenGL on a 2-core VM** — functional evidence, not
hardware GPU performance. CI VM speed varies between runs by up to ~1.5× (compare run 47684848609: R3D viewport median 186.8 ms
vs 124.8 ms here). Hardware integrated / discrete GPU: **NOT RUN** — `gpu_diagnostics.cmd` (WINDOWS_VALIDATION_GUIDE.md §0).
The 30 FPS hardware target is **not demonstrated**.

### Headless renderer comparison, Home Office (`d3dgpu bench`, 30 orbit frames, 1280×720 viewport + 540×960 preview alternating)

| Variant | Viewport median / p95 | 9:16 preview median / p95 | Readback median |
|---|---|---|---|
| CPU flat (A0) | 57.8 / 63.9 ms | — | — |
| CPU materials (A1) | 88.0 / 97.3 ms | — | — |
| R3D flat (B0), llvmpipe | 124.8 / 137.9 ms | 162.0 / 175.1 ms | 0.50 ms |
| R3D materials (B1), llvmpipe | 158.5 / 177.1 ms | 195.9 / 211.7 ms | 0.53 ms |

First frame vs warm frame (R3D, `d3dgpu views`): first 1280×720 perspective frame 1,061.6 ms flat / 1,551.4 ms materials (shader
compile + uploads); following iso frame and 9:16 shot 198–218 ms. Backend create 43–91 ms (precheck ~40–57 ms).
CPU id pass for GPU picking: runs only on a click after the view changed; overlay pass on a GPU frame 1.9–2.7 ms.

### CPU renderer, all scenes (`d3dtool bench`, flat vs `--packs-file` materials)

| Scene | viewport median flat → materials | 9:16 preview median flat → materials |
|---|---|---|
| owner Home Office | 34.3 → 52.9 ms | 63.1 → 102.9 ms |
| owner Coffee Shop | 52.6 → 86.3 ms | 43.3 → 67.3 ms |
| owner Clothing Boutique | 73.5 → 119.6 ms | 40.3 → 63.8 ms |
Materials cost the CPU renderer ≈ 1.5–1.7× per frame (per-pixel detail-texture sampling).

### Persistent targets (Fix B)
Warm-up: 1 viewport + 1 preview target + 1 internal resize (→ 1280×960). After warm-up: **0 / 0 / 0** over 29 alternating pairs
(d3dgpu) and 20 pairs in the real Lab. Before Fix B every alternation recreated the target and reallocated R3D's buffers.

### Lab (interactive window bench, CPU renderer, 388×385 viewport)
Startup to first frame 0.061 s; open 3D module + scene 24.7 ms; orbit render p50 15.3 ms, p95 17.0 ms; idle 10 s: 0.000 CPU-s, 0 frames;
minimized: 0 renders; RSS 24.2 MB core only → 47.2 MB with scene → 25.3 MB after closing Director.
Headless Lab GPU check (960×725 viewport, 281×500 preview): CPU baseline viewport 111.0 ms; GPU backend init 90.7 ms (llvmpipe).

### Memory and footprint
| Item | Value |
|---|---|
| `bb3d_gpu_r3d.dll` | 4,002,006 B (optional artifact B zip 1,791,912 B) |
| Lab folder (artifact A, base, incl. core materials) | 6,624,648 B; zip 3,562,767 B — unchanged by the GPU backend |
| `bb.materials.core@1.0.0` | 1,099,880 B on disk, 6.2 MB decoded CPU textures |
| `bb.assets.interior@1.0.0` | 2,617,414 B; packs zip (artifact C) 5,281,279 B |
| R3D working set, llvmpipe | 24.2 MB before create → 242.9 MB during bench → 44.1 MB after destroy (llvmpipe allocates its own buffers in process memory) |
| GPU resources | 27 live objects (flat) / 67 (materials) incl. meshes, materials, textures, 2 targets, lights |
| VRAM | **estimate only**: 68.9 MB flat / 82.0 MB materials. Actual GPU memory: **NOT MEASURED** |
