# Windows Validation Guide — Phase 01R-E (owner)

What CI already proves and what only a person on real hardware can confirm. Artifacts come from the final acceptance run listed in GATE_REGISTER.md / PR #9 (GitHub → Actions → run → Artifacts; sign-in required). Check each ZIP against its `.sha256` file:
`Get-FileHash .\BlueberryFoundation-integration-lab-win64.zip -Algorithm SHA256`.

## A. Core only (5 min) — `BlueberryFoundation-core-win64.zip`
1. Unzip to a normal folder (e.g. `C:\BB-core`), run `BlueberryLab.exe`. Expect: window opens, Persian/English switch works, Modules shows Media/Transcription/Director as unavailable.
2. `bbf.exe diag C:\BB-core-data` in a terminal: JSON with no module DLLs loaded, working set around 7 MB.
3. Optional: Task Manager → idle CPU ~0 % with the window open and untouched.

## B. Integration Lab (20–30 min) — `BlueberryFoundation-integration-lab-win64.zip`
Follow `OWNER_TESTING.txt` inside the ZIP:
1. `bbf.exe serve packages\repo 18080` (keep the terminal open).
2. In the Lab: Packages → Refresh catalogue → install Media, Transcription, Director 3D.
3. `fetch_models.ps1` (internet once) → install `asr.fa.shenava-rizeh-v1.5`.
4. Media: open `example\clip.mp4` (probe, frame, waveform).
5. Transcription: your own short Persian WAV/MP4 → text appears; Modules shows Transcription busy while it runs; "Cancel" stops it; afterwards Close releases it.
6. Director: open `example\scene.json`, render, move actor, close; Modules shows the module unloaded.
7. Close the Lab, stop the server, start the Lab again offline: project, transcription, scene and export references are still there.

## C. Things CI cannot prove — please report PASS/FAIL with Windows version and hardware
| ID | Check | Why it is not covered by CI |
|---|---|---|
| O-1 | Physical Persian keyboard: type Persian, ZWNJ with Shift+Space, mixed English and digits, undo/redo, word selection with Ctrl+Shift+Arrow | CI injects events headless |
| O-2 | IME: switch input languages (Win+Space), any IME with composition (e.g. Japanese) — composition text is expected NOT to be drawn inline (known limit) | no real IME on CI |
| O-3 | Narrator (Win+Ctrl+Enter): expected to read only the window title (known limit: no accessibility tree) | screen readers not run |
| O-4 | Display scaling 100/125/150/200 % and moving the window between monitors with different scaling | per-monitor DPI changes not run |
| O-5 | GPU/driver presentation, laptop on battery, sleep/resume with the Lab open | CI runners have no GPU / power events |
| O-6 | Hardware H.264 export on your GPU (NVIDIA/AMD/Intel) vs Media Foundation fallback | CI export used whatever encoder the runner offered |
| O-7 | Representative Persian recordings (accent, noise, length > 1 min) — quality is informational here; PR #7 holds the benchmark | one FLEURS utterance in CI |
| O-8 | Antivirus / SmartScreen behaviour on unsigned EXE/DLLs | development builds are unsigned |
| O-9 | Power loss during save/install (pull the plug only on a test machine) | only controlled process termination is tested |

Report format: one line per ID — `O-n PASS|FAIL|SKIPPED, Windows build, CPU/GPU, note`.
