# Phase 01A — Benchmark Report
Revision 0.1.0 | 2026-12-04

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

Hardware decode rows in the run log (`hw=dxva2`) are **not** counted: FFmpeg logged `dxva2_vld` initialisation failures, so the
frames were most likely decoded in software. The test now counts frames that really come from the hardware path (commit after `7c79d49`).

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
_Populated from Actions job "Persian ASR benchmark (CPU, CI VM)"; see §4 results below._
