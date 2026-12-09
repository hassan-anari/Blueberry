# Phase 01R-C — Before/after benchmark
Revision 1.0 | 2026-12-06 | Agent A

> **Evidence classes.** **CI-Win** = GitHub-hosted `windows-2025` VM, run [47578125119](https://github.com/hassan-anari/Blueberry/actions/runs/47578125119) (head `1cf1377`), one job: the Phase 01A
> artifact (downloaded from run 47351065297) and the Phase 01R-C build are measured **on the same VM, with the same synthetic fixtures and
> the same commands**, back to back. The VM has no GPU (Microsoft Basic Render Driver), CUI uses its software renderer, so GPU utilisation
> is not measurable and texture uploads are CPU memory copies. Shared CI hardware varies run to run: compare within this table, not with
> other runs. **Owner hardware: NOT RUN** — all owner commands are in WINDOWS_VALIDATION_GUIDE.md. No Local-Linux (sandbox) number is used
> below. Nothing here is a reference-device acceptance result.
>
> CI machine (`evidence/ci_machine.txt`): Name : INTEL(R) XEON(R) PLATINUM 8573C NumberOfCores : 2 NumberOfLogicalProcessors : 4 Name : Microsoft Hyper-V Video DriverVersion : 10.0.26100.1150

## 1. Headline (CI-Win, same job)
| Metric | Phase 01A artifact | Phase 01R-C |
|---|---:|---:|
| Package ZIP (user download) | 70.1 MB | 9.2 MB |
| Package extracted (no ASR weights) | 173.2 MB | 22.8 MB |
| Runtime + QA + ASR zips (all components) | - | 48.0 MB |
| Startup: main() -> first frame (ms, in-app) | 57.0 | 54.0 |
| Startup: process start -> main window, median of 5 (ms, external) | 46.1 | 31.6 |
| Startup: OS process creation -> first frame (ms, in-app; the 01A binary sampled this field at exit) | n/a | 66.0 |
| Idle working set after 15 s (MB) | 32.8 | 27.7 |
| Idle CPU % of one core | 2.0 | 2.8 |
| bb_lab --bench peak WS, process (MB) | 32.9 | 27.7 |
| Export 1080x1920 + ASS, h264_mf (CPU MFT): peak WS (MB) | 201.6 | 191.1 |
| Export 1080x1920 + ASS, h264_mf (CPU MFT): max private (MB) | 261.4 | 246.9 |
| Export 1080x1920 + ASS, h264_mf (CPU MFT): wall (s) | 2.4 | 2.4 |
| Export 1080x1920 + ASS, default encoder: peak WS (MB) | 205.6 | 192.6 |
| Export 1080x1920 + ASS, default encoder: max private (MB) | 261.4 | 248.3 |
| Export 1080x1920 + ASS, default encoder: wall (s) | 2.7 | 2.5 |
| Export 4K h264_mf (CPU MFT): peak WS (MB) | 609.4 | 600.2 |
| Export 4K h264_mf (CPU MFT): max private (MB) | 739.4 | 726.0 |
| Export 4K h264_mf (CPU MFT): wall (s) | 3.7 | 3.7 |
| Decode+scale h264_1080x1920_30.mp4 (fps, software) | 693.6 | 716.4 |
| Decode h264_1080x1920_30.mp4: peak WS (MB) | 62.5 | 54.2 |
| Decode+scale hevc_1080x1920_30.mp4 (fps, software) | n/a | n/a |
| Decode hevc_1080x1920_30.mp4: peak WS (MB) | 1.9 | 1.9 |
| Decode+scale h264_2160x3840_30.mp4 (fps, software) | 167.6 | 169.4 |
| Decode h264_2160x3840_30.mp4: peak WS (MB) | 183.6 | 175.0 |
| Decode+scale vp9_720x1280.webm (fps, software) | 1,018.4 | 1,067.0 |
| Decode vp9_720x1280.webm: peak WS (MB) | 34.1 | 25.5 |

Notes: *Decode hevc* is n/a on both sides because the CI fixture generator has no LGPL HEVC encoder (fixture missing; the ~2 MB
"peak WS" rows are the process failing to open the missing file). Startup external = `Process.Start` → main window handle exists,
5 launches each, values `before [70.0, 35.6, 43.8, 46.1, 46.6]` / `after [42.8, 31.6, 32.1, 30.6, 28.5]` ms.
In-app *main() → first frame* is measured by the app itself (identical code path in both binaries). The 01R-C binary also reports OS
process creation → first frame = 0.066 s; the Phase 01A binary's field of that name was sampled when the JSON
was written (≈ total run time, ~20 s) and is therefore **not** a startup number (fixed in 01R-C, see BENCHMARK_REPORT correction).

## 2. Lab media session — RAM, uploads, CPU per phase (CI-Win)
The Phase 01A `bb_lab.exe` has no `--bench-media` mode, so the old binary cannot run this scenario. To still separate the two changes the
same job runs the **new lab** four ways: with the **Phase 01A FFmpeg DLLs** (BtbN full LGPL) and with the **minimal FFmpeg**, each with the
legacy upload behaviour (`BB_PREVIEW_LEGACY=1`, texture re-uploaded every frame as in Phase 01A) and the new identity-keyed upload.
BB-CUI-002 (no redraw request from inside a frame) is active in all four, so the Phase 01A *paused redraw loop itself* is not reproduced
here — its removal is shown by the steady-state frame counts (PREVIEW_RENDERING_REPORT.md §3: after the 1.5 s settle window no frame is drawn while paused).

| Phase | Metric | 01A FFmpeg + legacy upload | 01A FFmpeg + new upload | minimal FFmpeg + legacy upload | **minimal FFmpeg + new upload (01R-C)** |
|---|---|---:|---:|---:|---:|
| Idle, no video | WS end MB | 37.8 | 39.1 | 32.5 | 32.4 |
| | private max MB | 32.6 | 34.0 | 19.6 | 19.2 |
| | texture uploads/s | 0.00 | 0.00 | 0.00 | 0.00 |
| | CPU % of one core | 4.69 | 3.32 | 3.52 | 3.91 |
| Video loaded, paused | WS end MB | 68.8 | 68.2 | 59.9 | 59.7 |
| | private max MB | 58.0 | 57.5 | 44.7 | 44.4 |
| | texture uploads/s | 8.24 | 0.12 | 8.24 | 0.12 |
| | CPU % of one core | 8.98 | 1.56 | 14.64 | 1.37 |
| Playing (30 fps clip) | WS end MB | 76.3 | 75.9 | 67.1 | 67.0 |
| | private max MB | 64.8 | 64.5 | 51.3 | 51.3 |
| | texture uploads/s | 30.10 | 29.85 | 30.10 | 29.86 |
| | CPU % of one core | 56.21 | 60.50 | 58.16 | 58.36 |
| Playing, minimized | WS end MB | 76.3 | 75.9 | 67.1 | 67.0 |
| | private max MB | 64.8 | 64.5 | 51.3 | 51.2 |
| | texture uploads/s | 0.00 | 0.00 | 0.00 | 0.00 |
| | CPU % of one core | 0.98 | 0.00 | 0.59 | 0.00 |
| Playing, other tab | WS end MB | 76.7 | 76.3 | 67.4 | 67.3 |
| | private max MB | 65.3 | 65.1 | 51.8 | 51.6 |
| | texture uploads/s | 0.00 | 0.00 | 0.00 | 0.00 |
| | CPU % of one core | 3.32 | 0.98 | 0.59 | 1.37 |
| Paused after play | WS end MB | 76.7 | 76.3 | 67.4 | 67.3 |
| | private max MB | 65.3 | 65.1 | 51.8 | 51.6 |
| | texture uploads/s | 4.74 | 0.00 | 4.75 | 0.00 |
| | CPU % of one core | 3.32 | 0.39 | 4.88 | 0.59 |
| Export (UI worker, 1080×1920 + ASS) | WS end MB | 84.8 | 84.1 | 75.5 | 74.4 |
| | private max MB | 307.4 | 307.4 | 294.1 | 293.8 |
| | texture uploads/s | 52.39 | 0.00 | 52.14 | 0.00 |
| | CPU % of one core | 285.20 | 241.76 | 280.40 | 248.42 |
| After export | WS end MB | 84.7 | 84.0 | 75.5 | 74.5 |
| | private max MB | 69.6 | 69.1 | 56.7 | 53.9 |
| | texture uploads/s | 1.62 | 0.00 | 1.62 | 0.00 |
| | CPU % of one core | 0.00 | 0.00 | 0.20 | 0.00 |

Reading: the FFmpeg change lowers the lab's working set by ~6.7 MB idle and
~8.5 MB with a video loaded (smaller DLL images, no Vulkan/OpenCL/
codec-library initialisation); the upload change removes every redundant upload (paused: 66 → 1 uploads in 8 s;
export phase: 154 → 0) and with it the paused CPU cost (software renderer). During playback one upload per new
video frame remains (≈ 30/s), which is required.

## 3. Export (bbmedia CLI, CI-Win, identical source / ASS / size)
Default encoder on this VM — both sides: `h264_mf` (Phase 01A encoders usable: `h264_mf,libopenh264`;
Phase 01R-C: `h264_mf`). **CPU fallback export after the OpenH264 removal (ADR-A05) works**: with no
hardware encoder the selection walks NVENC → AMF → QSV → **Media Foundation H.264 (Microsoft software MFT)**, which encodes every export in
this run (self-test `MEDIA-EXPORT:*`, `SUB-BURN-EXPORT:*`, the lab's UI export, the 20-cycle soak and the A/B exports).

Quality (PSNR, `bbmedia psnr-video`, 6 timestamps):
* Phase 01A export vs Phase 01R-C export (same encoder, same settings): 500 ms 99.00, 1500 ms 99.00, 2500 ms 44.56, 4000 ms 99.00, 5500 ms 99.00, 7000 ms 99.00 (worst 44.56 dB) — 99 dB = identical frame;
  the one differing timestamp is consistent with the different libass/HarfBuzz/FreeType revisions rasterising the subtitle differently (the minimal
  build pins libass 0.17.4; BtbN used a libass git snapshot) — not an encoder change.
* Source fixture vs each export: before 500 ms 24.16, 1500 ms 24.05, 2500 ms 23.63, 4000 ms 47.06, 5500 ms 24.51, 7000 ms 24.76 (worst 23.63 dB); after 500 ms 24.16, 1500 ms 24.05, 2500 ms 23.64, 4000 ms 47.06, 5500 ms 24.51, 7000 ms 24.76 (worst 23.64 dB).
  Low values are expected and identical on both sides: the export has **burned-in subtitles** that the source does not have (the 4000 ms
  frame falls between subtitle words: 47 dB). This measures "no regression", not absolute encoder quality.
* Preview vs export golden frames (self-test, all four animation presets, minimal FFmpeg):
```
RESULT SUB-BURN-EXPORT:static PASS OK enc=h264_mf frames=240 101.6 fps wall=2.4s bytes=20427122 
RESULT SUB-GOLDEN:static PASS preview-vs-export PSNR worst full=43.76 dB subtitle-band=42.90 dB (tolerance 30/28)
RESULT SUB-BURN-EXPORT:highlight PASS OK enc=h264_mf frames=240 103.0 fps wall=2.3s bytes=20379222 
RESULT SUB-GOLDEN:highlight PASS preview-vs-export PSNR worst full=41.96 dB subtitle-band=41.03 dB (tolerance 30/28)
RESULT SUB-BURN-EXPORT:pop PASS OK enc=h264_mf frames=240 102.7 fps wall=2.3s bytes=20387266 
RESULT SUB-GOLDEN:pop PASS preview-vs-export PSNR worst full=42.68 dB subtitle-band=41.79 dB (tolerance 30/28)
RESULT SUB-BURN-EXPORT:rise PASS OK enc=h264_mf frames=240 103.3 fps wall=2.3s bytes=20372992 
RESULT SUB-GOLDEN:rise PASS preview-vs-export PSNR worst full=42.29 dB subtitle-band=41.43 dB (tolerance 30/28)
RESULT SUB-PREVIEW-PIPELINE PASS persistent pipeline vs one-shot graph identical (min PSNR 99.0) across sequential + seek; 540x960 playback with subtitles 269.4 fps
RESULT MEDIA-EXPORT:h264_1920x1080_rot90.mp4 PASS OK enc=h264_mf 1080x1920 frames=180 102.2 fps dur in=6.000s out=6.016s 
RESULT MEDIA-EXPORT:hevc_1080x1920_30.mp4 NOT_RUN fixture missing
RESULT MEDIA-EXPORT:h264_vfr.mkv PASS OK enc=h264_mf 1080x1920 frames=95 88.3 fps dur in=6.021s out=6.016s 
RESULT MEDIA-EXPORT:h264_2160x3840_30.mp4 PASS OK enc=h264_mf 2160x3840 frames=120 33.1 fps dur in=4.000s out=4.010s 
RESULT MEDIA-EXPORT:vp9_720x1280.webm PASS OK enc=h264_mf 1080x1920 frames=120 116.8 fps dur in=4.008s out=4.000s 
RESULT MEDIA-EXPORT:av1_720x1280.mkv PASS OK enc=h264_mf 1080x1920 frames=120 117.5 fps dur in=4.008s out=4.000s 
RESULT MEDIA-EXPORT:vp8_640x360.webm PASS OK enc=h264_mf 1080x1920 frames=120 160.2 fps dur in=4.003s out=4.000s 
RESULT MEDIA-EXPORT:h264_mp3.mkv PASS OK enc=h264_mf 1080x1920 frames=120 126.2 fps dur in=4.025s out=3.999s 
RESULT MEDIA-EXPORT:h264_pcm.mov PASS OK enc=h264_mf 1080x1920 frames=120 131.2 fps dur in=4.000s out=4.000s 
```
Self-test totals: SUMMARY pass=86 fail=0 not_run=20 seconds=55.1 peak_rss_mb=633.1 (Phase 01A final run: 56 PASS / 0 FAIL / 14 NOT RUN; 01R-C adds lifecycle, identity, encoder-cache and hw-diagnostic tests).

## 4. Targets
| Target (engineering) | Result (CI-Win) | Verdict / limiting component |
|---|---|---|
| Compressed ≤ ~25 MB | runtime ZIP 9.15 MB | met — `avcodec-62.dll` largest (3.51 MB compressed) |
| Extracted ≤ ~60 MB without weights | 22.81 MB | met — `avcodec-62.dll` 9.95 MB |
| Idle RAM ≤ ~60 MB | 27.7 MB working set / 14.9 MB private after 15 s idle (no video); 59.7 MB with a 1080×1920 video loaded and paused | met on CI (software renderer; a GPU driver adds its own per-process memory → owner check) |
| No repeated unchanged texture uploads | paused 1 upload (first frame), minimized/other tab/export 0, playing ≈ video fps | met |
| Paused GPU ≈ idle | CPU paused 0.59 % vs idle UI 2.81 %; 0 frames after settle | met for CPU on CI; **GPU NOT RUN** (owner `run_benchmark.cmd`) |
| No unexplained growth | RESOURCE_LIFECYCLE_REPORT.md: 20 cycles, live objects 0, handles 297→305 in two steps, private bytes settled 17.4–75.3 MB (two levels) | **partly met**: no leak signature (0 live objects, handles in two one-off steps, memory returns to the lower level), but a bimodal ~50 MB private-bytes retention after cycle 10 is bounded and **not yet attributed** (RESOURCE_LIFECYCLE_REPORT.md §2.1) |
| Export peak RAM | 1080×1920 + ASS: 191.1 MB peak WS (before 201.6); 4K: 600.2 MB | no target set; dominated by frame buffers of the filter graph + MF encoder at output resolution (unchanged by this phase) |

## 5. Owner observations (point-in-time, owner hardware, not re-measured)
Owner-reported (Phase 01R-C brief, owner's PC with Intel iGPU + NVIDIA RTX 4050, Phase 01A artifact): significant GPU 3D-engine use in
Task Manager while a video was only loaded/paused, NVENC used for export on the RTX 4050, and a package larger than wanted (hence the size
targets above). These are quoted as the owner's point-in-time observations; the agent has no owner-hardware numbers and
none appear in the tables above. The equivalent owner measurement for 01R-C is `run_benchmark.cmd your_clip.mp4` (records
`gpu3d_avg_percent` per phase, new vs legacy upload) — **NOT RUN**.

## 6. Not run
GPU utilisation, hardware decode/encode throughput, owner-PC startup/RAM, HEVC decode/export on CI (no fixture encoder), DPI/IME — see
GATE_REGISTER.md (Phase 01R-C rows) and WINDOWS_VALIDATION_GUIDE.md.
