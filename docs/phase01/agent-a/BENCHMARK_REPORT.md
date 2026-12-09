# Phase 01A — Benchmark Report
Revision 0.1.1 | 2026-12-06 (evidence corrections only; Phase 01A numbers unchanged)

> **Correction (Phase 01R-C, 2026-12-06) — revisions behind each number.**
> * §2 (UI) and §3 (media) values were produced by run `47332005488`, which built head **`7c79d49`** — not by the final build run
>   `47351065297` (head `5bee12f`) that GATE_REGISTER and PR #4 cite for build/tests. The final run's own values were: first frame
>   0.076 s, idle CPU 1.67 % of one core, working set 32.8 MB (`phase01a-evidence-windows` of run 47351065297); its self-test was
>   56 PASS / 0 FAIL / 14 NOT RUN.
> * §4 (ASR) was produced by run `47332005488` on head **`7c79d49`**. PR #4 previously listed "code last tested `5bee12f`" next to these
>   results. `git diff 7c79d49 5bee12f` touches only `bb_media.c/.h`, `bbmedia.c` (hardware-frame counting) and the workflow; it does
>   not touch `tools/bbasr.c`, `src/asr/`, `scripts/asr_eval.py` or the whisper.cpp pin, so the ASR numbers describe the same ASR code
>   as `5bee12f`. They were **not re-run** in Phase 01R-C and do not describe the 01R-C build (different link flags: `bbasr.exe` is now
>   statically linked; whisper.cpp pin unchanged).
> * The Phase 01A `bb_lab --bench` JSON field `process_age_at_first_frame_s` was sampled when the JSON was written (≈ total bench run time,
>   ~20 s), not at the first frame; it is not a startup number and is not used in this report. Fixed in 01R-C (field now taken at the first
>   frame; `process_age_at_exit_s` added).
> * Phase 01R-C measurements are in `remediation/BEFORE_AFTER_BENCHMARK.md`; nothing in this file was re-measured.

> **Read this first.** Every number here comes from a **GitHub-hosted CI VM** (`windows-2025`, 4 vCPU, no usable GPU, Microsoft basic
> display adapter, software renderer) or, where marked, from the agent's **Linux aarch64 sandbox** (2 cores). Neither is the Phase 00
> reference device (8 GB RAM, 4-core CPU, integrated GPU). Shared CI hardware varies run to run; treat numbers as order-of-magnitude
> feasibility evidence, not acceptance results. Physical-device benchmarks: **NOT RUN** (procedure in WINDOWS_VALIDATION_GUIDE §4).
> All media fixtures are synthetic (lavfi test patterns and tones generated in CI); no third-party media.

## 1. Environment
| Item | CI-Win (primary) | Local-Linux (secondary) |
|---|---|---|
| Run / date | Actions run `47332005488`, head `7c79d49`, 2026-12-04 | sandbox, 2026-12-04 |
| OS | Windows Server 2025 10.0.26100 (image windows-2025-vs2026 20261123.321.1) | Linux aarch64 |
| CPU | 4 vCPU Azure (AVX2) — exact model in `evidence/ci_machine.txt` | 2 cores ARM |
| GPU | none usable: CUDA/AMF/QSV/Vulkan/OpenCL unavailable; DXVA2 device only on basic adapter | none |
| Toolchain | MSYS2 UCRT64 GCC 16.2.0, CMake 4.5.1, Ninja 1.13.2, `-O2`, C99 | zig cc (clang), baseline CPU |
| FFmpeg | BtbN n8.1.4 win64 LGPL shared (sha256 `9b5b5201…a0b5f1f`) | BtbN n8.1.4 linuxarm64 LGPL shared |

## 2. UI (CUI lab window, CI-Win, software renderer, 100 %)
| Metric | Value | Phase 00 provisional target (reference device) |
|---|---|---|
| Window creation → first frame | 0.066 s | cold launch < 2 s (process start → usable) — **NOT RUN on device**; on CI the process also waited for the session before the window opened, so process-age (19.9 s) is not a launch measure |
| Idle CPU, 15 s, nothing changing | 0.125 CPU-s = **0.83 % of one core** | ≈ 0 when idle |
| Working set / peak | **33.0 MB / 33.0 MB** | idle UI RAM < 100 MB |
| Scripted interaction, 300 frames | 4.776 s wall ≈ 63 frames/s (software renderer, includes test pacing) | — |
| Screenshots EN/FA × light/dark × 100/150/200 % | 32 generated, 0 crashes | — |

## 3. Media (CI-Win, run 47332005488; `bbmedia selftest`, 32.7 s total, process peak RSS 640 MB)
### 3.1 Decode (software, decode + scale to preview size, includes conversion to RGBA)
| Fixture | Frames | Output | fps | × real time |
|---|---|---|---|---|
| H.264 1080×1920 30 fps | 240 | 540×960 | 697.2 | 23.2× |
| H.264 1920×1080 | 180 | 540×302 | 832.3 | 27.7× |
| H.264 1920×1080 + 90° matrix | 180 | 540×960 (rotated) | 576.6 | 19.2× |
| H.264 VFR (MKV) | 95 | 540×960 | 1053.9 | 66.8× |
| H.264 2160×3840 (4K portrait) | 120 | 540×960 | 182.9 | 6.1× |
| VP9 720×1280 (WebM) | 120 | 540×960 | 1015.1 | 33.9× |
| H.264 1080×1920 60 fps MOV | 240 | 540×960 | 701.3 | 11.7× |
| HEVC 1080×1920 | — | — | NOT RUN on CI-Win (no LGPL HEVC encoder could create the fixture: kvazaar failed, `hevc_mf` has no MFT on the VM). Local-Linux: decode, seek (open-GOP back-off) and export PASS | — |

Hardware decode: run 47332005488 printed `hw=dxva2` PASS, which was wrong (FFmpeg logged `dxva2_vld` init failures). The hardened test in
run 47351065297 (head `5bee12f`) counts frames per path: DXVA2 device opens but **hw_frames=0** on all 8 fixtures → **NOT RUN** (no GPU on CI).
Re-run on 47351065297: selftest 56 PASS / 0 FAIL / 14 NOT RUN, 48.5 s, peak RSS 622 MB; lab idle 1.67 % of one core, 32.8 MB, first frame 0.076 s.

### 3.2 Seek (keyframe seek + decode forward to the exact frame, then 4 frame steps)
| Fixture | Seeks | Exact misses | Worst error | Mean seek + 4 steps |
|---|---|---|---|---|
| H.264 1080×1920 30 fps, GOP 60 | 25 | 0 | 0.0 ms | 30.1 ms |
| H.264 VFR | 25 | 0 | 0.0 ms | 13.8 ms |
| H.264 60 fps MOV | 25 | 0 | 0.0 ms | 82.0 ms |

### 3.3 Export / render (encoder selected by probe: `h264_mf` Media Foundation, CPU on this VM)
| Job | Output | fps | Notes |
|---|---|---|---|
| Subtitle burn-in, 4 styles, 8 s source | 1080×1920 | 169.3–175.4 | ≈ 1.4 s wall each |
| Rotation source | 1080×1920 | 164.5 | duration 6.000 → 6.016 s |
| VFR source | 1080×1920 | 142.8 | constant-frame-rate output |
| 4K portrait | 2160×3840 | 48.8 | 4 s in 2.5 s |
| VP9 source | 1080×1920 | 176.5 | |
| Proxy | 540×960 @ 1.2 Mbps | 237.9 | manifest with source SHA-256 |
| Preview pipeline with subtitles (persistent graph) | 540×960 | 437.7 | pixel-identical to one-shot graph |

Encoders probed: NVENC (no driver), AMF (no `amfrt64.dll`), QSV (no MFX session) → **failed to open**; `h264_mf` and `libopenh264` opened.
Hardware encoding speed is therefore **NOT RUN**.

### 3.4 Golden-frame consistency (preview graph vs decoded export, 4 styles × sampled frames)
| Style | Worst PSNR full frame | Worst PSNR subtitle band |
|---|---|---|
| static | 43.76 dB | 42.90 dB |
| highlight (karaoke) | 41.96 dB | 41.04 dB |
| pop | 42.68 dB | 41.79 dB |
| rise | 42.29 dB | 41.43 dB |
Tolerance 30 dB / 28 dB (the difference is H.264 compression; layout differences would drop far below 25 dB).

### 3.5 Robustness (CI-Win)
Cancel at 31 % → no output and no temp file. Disk full (byte quota) mid-video and mid-audio → typed `DISK_FULL`, partial removed.
Corrupt / non-media / missing inputs → typed errors, no crash. Source SHA-256 unchanged after every export.
Store: 12 forced `TerminateProcess` kills mid-commit across 21 869 revisions → integrity OK, 0 acknowledged commits lost.

## 4. Persian ASR (whisper.cpp v1.9.6, CPU)
Evidence class **CI-Win** only: job "Persian ASR benchmark (CPU, CI VM)", run 47332005488 (head `7c79d49`), 2026-12-04 12:15–14:08 UTC,
GitHub `windows-2025` VM, 4 threads, CPU features AVX2/FMA/F16C (from whisper.cpp system line; CPU model in `ci_machine.txt`),
greedy decoding (beam 1), language forced `fa`. Raw data: artifact `phase01a-asr-results` (id 15849692670,
https://github.com/hassan-anari/Blueberry/actions/runs/47332005488/artifacts/15849692670) — `asr_results.json`, `timing_results.json`,
`utterances.tsv`. Corpus: Google FLEURS fa_ir **dev** (rev `70bb2e84`), first 40 utterances, 635.2 s audio, 1,024 reference words —
**read Wikipedia sentences, not creator speech**. WER/CER after Persian normalisation (`bb_text_norm`). RTF = inference time / audio time
(lower is faster; > 1 means slower than real time). RAM = peak process RSS of `bbasr.exe`. No device or GPU numbers exist.

### 4.1 Clean read speech (40 utterances)
| Model | File MB | WER | CER | RTF | Peak RSS MB | WER, utterances with numbers/Latin (135 words) |
|---|---:|---:|---:|---:|---:|---:|
| tiny | 77.7 | 0.912 | 0.360 | 0.149 | 240 | 0.904 |
| base | 148.0 | 0.821 | 0.298 | 0.107 | 293 | 0.807 |
| base-q5_1 | 59.7 | 0.836 | 0.308 | 0.125 | 264 | 0.844 |
| base-q8_0 | 81.8 | 0.829 | 0.303 | 0.098 | 230 | 0.815 |
| small | 487.6 | 0.561 | 0.171 | 0.364 | 700 | 0.578 |
| small-q5_1 | 190.1 | 0.558 | 0.172 | 0.425 | 416 | 0.600 |
| small-q8_0 | 264.5 | 0.561 | 0.170 | 0.312 | 494 | 0.585 |
| medium-q5_0 | 539.2 | 0.385 | 0.114 | 1.246 | 858 | 0.407 |
| large-v3-turbo-q5_0 | 574.0 | 0.240 | 0.070 | 1.903 | 759 | 0.289 |
| large-v3-turbo-q8_0 | 874.2 | **0.237** | **0.069** | 1.409 | 1,045 | 0.282 |

Reading: only large-v3-turbo reaches a WER that is plausibly correctable (~24 %), and on this 4-thread VM it runs **slower than real time**
(RTF 1.4–1.9; a 60 s reel ≈ 85–115 s). small-q8_0 is ~3× faster than real time but WER 0.56 is not usable as a draft. tiny/base are
not usable for Persian. Quantisation q8_0 costs no accuracy versus f16 on small/turbo here.

### 4.2 Synthetic noise and denoise (15 different utterances, 255.5 s, 430 words; synthetic, not natural noise)
| Model | Noisy SNR 10 dB | Denoised SNR 10 dB | Noisy SNR 5 dB | Denoised SNR 5 dB | RTF |
|---|---|---|---|---|---:|
| base-q8_0 | 0.828 / 0.289 | 0.821 / 0.306 | 0.844 / 0.317 | 0.833 / 0.323 | 0.09–0.14 |
| small-q8_0 | 0.540 / 0.150 | 0.540 / 0.168 | 0.549 / 0.167 | 0.554 / 0.179 | 0.31 |
| large-v3-turbo-q5_0 | 0.237 / 0.057 | 0.295 / 0.117 | 0.237 / 0.054 | 0.333 / 0.165 | 1.85 |

Cells are WER / CER. Caveats: this subset has no clean baseline of its own, so it cannot be compared row-for-row with §4.1; the turbo
noisy-10 and noisy-5 WERs are identical (0.2372), which suggests the noise level barely affects this model on this subset — not verified
further. Finding that is actionable: **FFmpeg `afftdn` denoise before ASR made large-v3-turbo worse** (WER +6 to +10 points, CER ×2–3);
do not apply generic denoise before whisper by default (ADR-A07).

### 4.3 Word timestamps (synthetic composite of FLEURS clips, 99.6 s; reference = VAD speech boundaries)
| Model | Mode | Words | Onset median / max ms | Offset median / max ms | RTF | Peak RSS MB |
|---|---|---:|---|---|---:|---:|
| small-q8_0 | token | 161 | 680 / 2,200 | 1,040 / 3,260 | 0.594 | 651 |
| small-q8_0 | dtw | 161 | 680 / 2,200 | 1,040 / 3,260 | 0.600 | 651 |
| large-v3-turbo-q5_0 | token | 155 | 230 / 740 | 300 / 1,860 | 1.536 | 859 |
| large-v3-turbo-q5_0 | dtw | 155 | 230 / 740 | 300 / 1,860 | 1.821 | 859 |

The `dtw` rows are **identical** to `token` rows, so DTW alignment was evidently not applied by the harness: DTW = **NOT RUN (inconclusive)**.
The VAD reference measures segment boundaries, not true word boundaries. turbo token timestamps (median 230–300 ms) are near the
practical subtitle tolerance; small (680–1,040 ms) needs forced alignment/snapping (SUB-004).

### 4.4 Local Linux (development smoke only, not comparable)
base-q8_0, 8 FLEURS clips, aarch64 sandbox: WER 0.767, CER 0.257, RTF 0.143, RSS 178 MB.

### 4.5 What these numbers do not show
Creator speech, colloquial Tehrani/other dialects, code-switching, music beds, names and brands, correction time, GPU inference,
behaviour on the owner's PCs. **G09 stays OPEN.**
