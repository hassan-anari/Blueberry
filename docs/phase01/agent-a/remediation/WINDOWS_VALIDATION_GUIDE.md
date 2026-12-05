# Phase 01R-C — Windows validation guide (owner hardware)
Revision 0.1.0 | 2026-12-06 | Agent A. Complements `../WINDOWS_VALIDATION_GUIDE.md` (Phase 01A, still valid for the UI
checks U1–U15). Everything here is **NOT RUN on physical hardware** until you send results back.

## 1. Download and verify
From the Actions run linked in PR #4, download:
* `BlueberryLab-runtime-phase01rc-win64` — **the app** (required)
* `BlueberryLab-qa-phase01rc-win64` — QA tools + synthetic fixtures (for the self-test / benchmark repeat)
* `BlueberryLab-asr-phase01rc-win64` — optional local ASR (only to repeat transcription tests)

Each artifact contains `<name>.zip` and `<name>.zip.sha256`. Verify in PowerShell:
```
certutil -hashfile BlueberryLab-runtime-phase01rc-win64.zip SHA256
type BlueberryLab-runtime-phase01rc-win64.zip.sha256
```
Unzip the runtime anywhere (e.g. `C:\BB\`), giving `C:\BB\BlueberryLab\`. To add QA or ASR, unzip those zips **into the same
`C:\BB\`** (they add files to `BlueberryLab\`; nothing is overwritten). Unsigned → SmartScreen "More info → Run anyway".

## 2. Repeat your previous test (same workflow as Phase 01A)
1. **Size**: note the runtime ZIP size and the extracted `BlueberryLab` folder size (Explorer → Properties). Compare with your
   Phase 01A notes (ZIP ~70 MB, extracted ~173 MB). Do this with the **runtime zip only** (QA/ASR are separate).
2. **Startup / idle**: start `bb_lab.exe`, wait 20 s on the Text page, read *Memory (private working set)* in Task Manager →
   Details (add the column "Memory (private working set)" and "GPU" / "GPU engine").
3. **Loaded video**: Subtitles → *Open video* → your same ~23 s test clip. Leave it **paused** for 30 s. Record memory and the
   **GPU** column (previously: significant 3D usage while paused — expected now ≈ the idle value).
4. **Playback**: press Play, record memory and GPU during playback.
5. **Export**: *Export MP4*. Record peak memory during export, the encoder named in the status line (expected `h264_nvenc` on
   the RTX 4050 when the app runs on it, otherwise Intel/AMD/MF), and memory 30 s after export finished.
6. Minimize the window during playback and switch to another tab during playback: GPU and CPU should drop to ≈ idle.

## 3. Automated benchmark (sends us comparable JSON)
```
cd C:\BB\BlueberryLab
run_benchmark.cmd "C:\path\to\your_test_clip.mp4"
```
A window opens and drives itself for ~3–4 minutes (do not touch it). It runs: the Phase 01A UI bench; the scripted media session
(`--bench-media 10`: idle → loaded+paused → playing → playing minimized → playing on another tab → paused → export → after export),
once with the new preview and once with `BB_PREVIEW_LEGACY=1` (Phase 01A behaviour) and once with `BB_HWDEC=auto`; then the
hardware diagnostics. Send back the whole `bench_out\` folder. Per phase the JSON has frames/s, texture uploads/s, decoded and
rendered frames, CPU %, working set / private bytes (end and max), handles and — on your machine — **GPU 3D engine utilisation of the
process** (`gpu3d_avg_percent`, Windows "GPU Engine" counters; `null` where Windows exposes none).

## 4. Hardware acceleration diagnostics
```
hw_diagnostics.cmd "C:\path\to\your_test_clip.mp4"
```
(or `bb_lab.exe --hwdiag out.json clip.mp4`). The JSON separates:
* `adapters` — every DXGI adapter (name, vendor, VRAM, LUID);
* `device_init` — which hardware device types *initialise* (this alone does **not** prove hardware decode) and, for D3D11VA, which adapter it landed on;
* `decode_hw_auto` — `hw_frames` vs `sw_frames` actually delivered, `fallback_reason`, fps; `hardware_decode_demonstrated` is true only if hw_frames > 0;
* `encoders_ok` / `encoders_failed` (reason per encoder) and `export_encoder` (what export uses);
* `export_hwdec` vs `export_swdec` — 3 s export through the real pipeline with hardware decode on/off, frames per path, fps, and
  `hwdec_vs_swdec_export_psnr_db` (≥ 35 dB expected if hardware decode is correct).

Optional: Windows Settings → System → Display → Graphics → add `bb_lab.exe` → "High performance" to run it on the RTX 4050, then run
the diagnostics again (the app does not force the discrete GPU by itself).

## 5. Self-test and lifecycle soak (QA overlay required)
```
run_selftest.cmd
```
Runs the media/subtitle/store self-test on the bundled fixtures, the CUI Persian probe, screenshots, and a 20-cycle
import → play → export → close soak (`selftest_out\soak.json`: working set, private bytes, handles, GDI/USER objects and live engine
objects after every cycle). Send `selftest_out\` back.

## 6. What to send back
`bench_out\` + `selftest_out\` + your Task Manager notes from §2 (+ Windows build number and GPU driver versions).
Report anything visually different from Phase 01A (UI, Persian text, subtitles, exported video).
