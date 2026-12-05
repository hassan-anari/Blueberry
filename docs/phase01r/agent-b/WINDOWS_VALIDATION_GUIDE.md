# Windows Validation Guide — Director 3D spike (owner, ~30 minutes)
Revision 0.1.0 | 2026-12-05 | Phase 01R-B, Agent B

CI proves the build, the headless tests and window behaviour on a GitHub-hosted Windows Server 2025 VM (2 cores, Hyper-V video, no GPU).
It cannot prove what you will see on your own PC: real DPI, your GPU/driver, mouse feel, and whether the tool is *useful* for planning a shoot.
This guide is the part only you can do. Please report results as short notes plus the files listed in §6.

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

## 4. Judgement questions (the important part)
1. Is the 3D view **useful for planning** a real shoot (where to put the phone, light and person), or is a 2D top plan enough?
2. Are Wide/Medium/Close-up and the "≈ mm" readout meaningful for *your* phone? (Compare the preview with your phone camera at the same distance.)
3. Is the CPU renderer fast enough on your PC when dragging (H4–H6)? Any stutter?
4. Is the low-poly look acceptable for storyboards you would share with a team?
5. Which equipment/props are missing from the asset list for your typical shoots?

## 5. Optional: measure your room (helps Phase 05, BB-3D-003)
Measure width × depth × height of a room you film in, where the phone/tripod, light(s) and you usually are. Send the numbers (or a sketch).
We will build a scene from them and compare the preview with a real phone photo taken from the same spot. No photos are needed unless you choose to share them.

## 6. What to send back
* Your ✔/✖ table and answers to §4.
* `test_output\selftest.txt`, `test_output\bench.json`, `test_output\lab_bench.json`, `test_output\lab_shots\` (zip).
* CPU, GPU, RAM, Windows version, display resolution and scaling (Settings → System → Display).
