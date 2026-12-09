# Windows Validation Guide — Director 3D spike (owner, ~30 minutes)
Revision 0.3.0 | 2026-12-06 | Phase 01R-B, Agent B (renderer refinement final pass: §0 added — materials, packs, optional GPU backend)

CI proves the build, the headless tests and window behaviour on a GitHub-hosted Windows Server 2025 VM (2 cores, Hyper-V video, no GPU).
It cannot prove what you will see on your own PC: real DPI, your GPU/driver, mouse feel, and whether the tool is *useful* for planning a shoot.
This guide is the part only you can do. Please report results as short notes plus the files listed in §6.

## 0. Renderer refinement — owner test (≈ 30 min). Start here.

Artifacts of run 47685970156 (PR #6 → Checks → *phase01r-b-director-3d* → that run → **Artifacts**). All unsigned (SmartScreen: More info → Run anyway).

| Artifact | File | Use |
|---|---|---|
| A | `A-BlueberryDirectorLab-win64` → `BlueberryDirectorLab-A-win64-phase01r-b-<sha>.zip` | the Lab (CPU renderer + core materials). Runs alone. |
| B | `B-BlueberryDirectorGPU-R3D-win64` → `BlueberryDirectorGPU-R3D-B-win64-…zip` | optional GPU backend `bb3d_gpu_r3d.dll` + `gpu_diagnostics.cmd` |
| C | `C-BlueberryDirectorPacks` → `BlueberryDirectorPacks-C-…zip` | `bb.materials.core` + `bb.assets.interior` packs, previews |
| D | `D-evidence-windows-cpu`, `D-evidence-windows-gpu` | CI evidence (sheets, logs) |

Check each zip: PowerShell `Get-FileHash <zip> -Algorithm SHA256` = the value in `SHA256SUMS-A-C.txt` / `SHA256SUMS-B.txt`.

1. **Base CPU Lab.** Unzip A to `D:\BlueberryDirectorLab`. Run `director_lab.exe`. Renderer panel: `renderer: CPU (fallback/default)`,
   `packs 1: bb.materials.core@1.0.0 | 16 materials …`.
2. **Materials on/off.** Open *Home Office* (left list). Toggle **Materials**: floor wood grain, wall plaster, fabric weave appear/disappear;
   layout and framing do not move.
3. **Install the asset pack (no rebuild).** Close the 3D Director. From C copy `packs\bb.assets.interior` into `D:\BlueberryDirectorLab\packs\`,
   add the line `packs/bb.assets.interior/1.0.0` at the end of `packs\INSTALLED`. Open the 3D Director: `packs 2: …`. The potted plant is now the
   curated model. Command check: `d3dtool.exe --packs-file=packs\INSTALLED pack-refs fixtures\asset_gallery\asset_gallery.json`
   → `12 references, 0 unresolved`, exit 0.
4. **Install the GPU backend.** Copy `bb3d_gpu_r3d.dll` and `gpu_diagnostics.cmd` from B next to `director_lab.exe`.
5. **Switch CPU ↔ R3D.** Renderer panel → **GPU (R3D)** on. Expected: `GPU r3d-0.11.0+raylib-c1ab645 on <your GPU> (<GL version>)` —
   or a reason such as `GPU unavailable: OpenGL 1.1 < 3.3` and the CPU renderer keeps working (that is a correct result, please report it).
6. **Same Home Office scene, both renderers.** Toggle GPU off/on with Materials on and off (A0 / A1 / B0 / B1). Note which you prefer and why.
7. **Repeat** with *Coffee Shop* and *Clothing Boutique*.
8. **Interact on each renderer:** right-drag orbit, wheel zoom, left-click the presenter, drag it; Q/E rotate. Selection must hit what is under the cursor.
9. **9:16 preview:** pick shots s1/s2/s3; compare the preview on CPU vs GPU (framing must be identical; lighting may differ).
10. **Fixed benchmark.** Double-click `gpu_diagnostics.cmd` (≈ 3–6 min). Output folder `gpu_diagnostics\`:
    `probe.txt` (driver, GL version), `views_*\gpu_*.png` + `cpu_*.png`, `bench_flat.txt`, `bench_materials.txt`
    (`gpu_viewport_median_ms`, `p95`, `cpu_viewport_median_ms`, `RESULT gpu_persistent_targets PASS`), `lifecycle.txt`, `lab\lab_gpu_check.txt`
    (exit 0 = GPU active and all Lab checks passed; 5 = GPU refused → CPU).
    CPU-only numbers on the same PC: `run_tests.cmd` → `test_output\bench.txt`.
11. **Diagnostics in the Lab:** the renderer line shows render / readback / overlay ms, draw calls, GPU objects and *VRAM est* (an estimate,
    not a driver measurement). Task Manager → Details → `director_lab.exe` for memory; Performance → GPU for GPU load.
12. **Close and reopen.** Click *Close 3D Director* (status line shows memory before/after; the GPU DLL is unloaded), then open it again and
    switch GPU on: it must work again. Memory should return close to the pre-open value.

**Integrated vs discrete GPU (laptops with two GPUs).** Settings → System → Display → Graphics → add `director_lab.exe` and `d3dgpu.exe` →
Options → *Power saving* (integrated), run step 10, rename `gpu_diagnostics` to `gpu_diagnostics_integrated`; then *High performance*
(discrete), run step 10 again → `gpu_diagnostics_discrete`. Send both folders.

**Physical-hardware acceptance is PENDING until these steps are done on your PC.** CI ran the GPU backend only on Mesa software OpenGL.

## 1. Get the build
1. Open the Draft PR → Checks → *phase01r-b-director-3d* → the latest green run → **Artifacts** → `BlueberryDirectorLab-phase01r-b-win64`.
2. Unzip anywhere (e.g. `D:\BlueberryDirectorLab`). Optional integrity check in PowerShell:
   `Get-FileHash .\BlueberryDirectorLab-phase01r-b-win64.zip -Algorithm SHA256` and compare with the `.sha256` file in the same artifact;
   inside the folder, `SHA256SUMS.txt` lists every file.
3. The build is **unsigned**: Windows SmartScreen may warn ("More info → Run anyway"). No installer, nothing is written outside the folder
   (exports go to `exports\`, tests to `test_output\`).
4. Optional engines (`phase01r-b-optional-engines-win64`: forma.exe, jolteon.exe, bonedry.exe) are **not** needed for the Lab. They are evidence for the engine evaluation; Forma is GPL-3.0 (see `SOURCE.txt`).

## 2. Automated checks on your PC (5 min)
Double-click `run_tests.cmd`. It runs the same self-tests as CI, the simulated AI workflow, measurements, storyboards and UI screenshots.
Expected: `selftest exit=0  ai-sim exit=0`. Then double-click `run_bench_window.cmd` and **do not touch the mouse for ~15 s** (it measures idle CPU,
orbit frame time, minimized behaviour and memory after unloading the 3D module; the window minimizes and closes by itself).

## 3. Hands-on checklist (15 min) — mark each ✔ / ✖ / comment
| # | Do this | Expected |
|---|---|---|
| H1 | Start `director_lab.exe` | Window within ~1 s; talking-head scene in the viewport; 9:16 preview on the right |
| H2 | Right-drag in the viewport; wheel; middle-drag (or Ctrl+right-drag); press R | Orbit, zoom, pan, reset — smooth enough to plan with |
| H3 | Switch Perspective / Top / Isometric / Shot camera | Plan view shows camera frustum and paths; Shot camera looks through the active shot |
| H4 | Click the person, then drag it sideways (left button on the selected person) | The person moves on the floor; the **preview updates** to the new composition |
| H5 | Select the key light (left list "key"), drag it, press Q/E | Light stand moves / aim rotates; lighting and shadow in viewport and preview change |
| H6 | Select a camera (e.g. cam_close), drag it; change "Vertical FOV" | Frustum and preview follow; "≈ mm" readout changes |
| H7 | Choose shot 2, click Wide / Medium / Close-up | Camera moves to frame the subject; distance/height readouts change |
| H8 | Choose a camera move (push_in, orbit…) and press Play or drag Time | Preview animates; orange path in the viewport |
| H9 | Outdoor walk scene, shot 1, drag Time from 0 to 6 s | The person walks along the pink blocking path; camera dollies |
| H10 | Press "فارسی" | Whole UI mirrors to RTL Persian with Vazirmatn; scene titles/shot names in Persian render correctly (no broken letters) |
| H11 | "Load approved script + AI scene proposal", then "Creator: I only have one ring light" | Two softboxes disappear, a ring light appears at the camera; report shows removed/added/unchanged and "2 new meshes, 20 reused" |
| H12 | Export storyboard / Export GLB / Camera PNG / Save scene JSON | Files appear in `exports\`; open the storyboard PNG — frames match the preview |
| H13 | Open the exported `.glb` in Windows 3D Viewer (or any glTF viewer) | Scene with colours, correct up-axis, cameras listed |
| H14 | Minimize the window for 30 s, watch Task Manager | ~0 % CPU while minimized and while idle |
| H15 | "Close 3D Director" | Status shows memory before/after; reopen works |

## 3b. Final-validation checklist (new visuals, photo rooms, import) — ~15 min
| # | Do this | Expected |
|---|---|---|
| H16 | Open each built-in scene; compare with your memory of the previous build (or `screenshots/final_validation/scenes/scenes_A_vs_B_sheet.png` in the repo) | Rounded furniture, smooth trees/heads/stands, soft light with darker contact areas, soft shadow edges, smooth (anti-aliased) edges |
| H17 | Tick **Quality** in the viewport toolbar | A sharper, smoother still (2×2 supersampled) appears after a short pause; untick for editing. Storyboard export always uses quality frames |
| H18 | Drag the presenter and orbit with Quality **off**, on a large window | Still smooth enough to plan with? (CI measured ~19 ms per orbit frame at 388×457 px; larger windows cost more) — note any stutter |
| H19 | Left list → *Photo-derived rooms* → Home office / Coffee shop / Clothing boutique | Your three rooms rebuilt as editable dioramas; title shows *agent-multimodal-model*; uncertainty notes in the left panel |
| H20 | In a photo room pick shot *Reference view*, toggle **Reference photo** | Without your photos: message "Reference photo not present…". After §5b: your photo beside the 3D view, "SHA-256 verified" |
| H21 | Cabinet Room 1946 (public domain) → Reference photo | The NARA photo appears next to the generated room (this one ships in `refs\`) |
| H22 | **Import location scene…** → pick `fixtures\invalid_location\bad_unknown_asset.location.json` | "Import failed: 1 problem(s)…" and the exact JSON path; scene unchanged |
| H23 | **Import location scene…** → pick `locations\supp_cabinet_room_1946.location.json` (or a JSON you got from an AI using `PHOTO_TO_SCENE_AI_PROMPT.md`) | "Imported location …: N objects; starter plan added (presenter, phone on tripod, ring light, 3 shots)" |
| H24 | In a photo room: move the presenter, phone tripod and ring light; Wide/Medium/Close-up; Export storyboard | Room stays as interpreted; only the shot plan changes; storyboard in `exports\` |
| H25 | Compare the 3D room with the real room (layout, window side, where furniture is) | Layout right? Sizes plausible? Note the biggest error |

## 4. Judgement questions (the important part)
1. Is the 3D view **useful for planning** a real shoot (where to put the phone, light and person), or is a 2D top plan enough?
2. Are Wide/Medium/Close-up and the "≈ mm" readout meaningful for *your* phone? (Compare the preview with your phone camera at the same distance.)
3. Is the CPU renderer fast enough on your PC when dragging (H4–H6)? Any stutter?
4. Is the low-poly look acceptable for storyboards you would share with a team?
5. Which equipment/props are missing from the asset list for your typical shoots?
6. Is the new soft clay look good enough for content-production and cinematography planning, compared with what you expected from Forma's demos?
7. For your three rooms: is the AI-interpreted layout close enough to plan a shoot after a few drags, or would you rather measure the room?

## 5. Optional: measure your room (helps Phase 05, BB-3D-003)
Measure width × depth × height of a room you film in, where the phone/tripod, light(s) and you usually are. Send the numbers (or a sketch).
We will build a scene from them and compare the preview with a real phone photo taken from the same spot. No photos are needed unless you choose to share them.

## 5b. Dropping your own reference photos into `refs\` (private; never uploaded)
Your three photos are **not** in the build (their rights are unverified and the build/repository are public). They are delivered to you
separately in the private pack. To see them in the Lab:
1. Copy `01_home_office.jpg`, `02_coffee_shop.jpg`, `03_clothing_boutique.jpg` into the `refs\` folder next to `director_lab.exe`
   (exact file names; `refs\` already contains the two public-domain Cabinet Room photos and `README.txt`).
2. Restart the Lab (or use **Load reference image…** to pick a photo from anywhere — nothing is copied).
3. The Lab checks each file's SHA-256 against the location layer: `4057507a…` (home office), `08c39c4f…` (coffee shop), `29ca1e72…` (boutique).
   A different file still shows, with the warning "SHA-256 differs from the location layer … not the photo it was derived from?".
4. Do not commit or upload these files anywhere public. New photos of your own: put them in `refs\`, give them + `PHOTO_TO_SCENE_AI_PROMPT.md` to
   any multimodal AI, save its JSON reply and use **Import location scene…** (H23). One real measurement in the request ("the desk is 160 cm") improves scale.

## 6. What to send back
* Your ✔/✖ table and answers to §4.
* `test_output\selftest.txt`, `test_output\bench.json`, `test_output\lab_bench.json`, `test_output\lab_shots\` (zip).
* For H16–H25: ✔/✖ + one screenshot of the view you liked least.
* CPU, GPU, RAM, Windows version, display resolution and scaling (Settings → System → Display).
