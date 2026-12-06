# Performance and Resource Lifecycle Report — Phase 01R-E

Source of every number: Windows x64 CI run **47669960365** on source **4901a42b67a12a98b3a374ea7790b4f0f55b6b84** (windows-2025 hosted runner, no GPU), e2e phase 1/2 and build job (`evidence/windows_ci_47669960365/`). Measurements are single CLI runs on a shared VM: indicative, not benchmarks. Working set (WS) and private bytes come from `GetProcessMemoryInfo`, handles/threads/DLLs from the process snapshot taken by the test (`bbf_proc_stats_get`).

## 1. Startup and idle
| Metric | Value |
|---|---|
| Core startup (e2e, `bbf_app_init`) | 10.5 ms (phase 1), 6.8 ms (phase 2 reopen) |
| Core idle (no optional module) | WS 7.2 MB, private 3.5 MB, 6 threads, 103 handles, 13 DLLs |
| Clean extracted core ZIP, 10 s idle (`measure-idle`) | 0.0156 s CPU, WS 6.66 MB, private 3.20 MB, 6 threads, 90 handles, 12 DLLs |
| E08 idle with modules installed but closed, 3 s | 0.000 s CPU (was 0.047 s before the pass-3 worker back-off; limit 0.05) |
| Real Lab window (Win32 backend, software presentation on the runner) | WS 28.5 MB, 6 threads, 204 handles after 2 s |

## 2. Module latency
| Operation | Value |
|---|---|
| Media module load (+ 6 FFmpeg DLLs) | 16.6 ms; WS 8.0 → 10.2 MB, private 3.7 → 7.1 MB, DLLs 14 → 30 |
| Probe + waveform + frame + 16 kHz audio extraction | peak WS 14.2 MB, private 8.9 MB |
| ASR module load | 1.8 ms |
| Shenava Rizeh v1.5 model load | 219 ms; WS 14.2 → 60.1 MB, private 8.9 → 53.7 MB |
| **WAV transcription** (9.54 s FLEURS utterance, beam 4, 4 threads) | **0.238 s (RTF 0.025)**, CER 0.075 (informational; threshold 0.35) |
| **MP4 transcription** (audio via media@1) | **0.276 s** |
| Model unload (engine DLL unmapped) | 6.0 ms |
| ASR module unload | 9.5 ms |
| **Local MP4 export** (6 s clip, 540×960, burned ASS subtitles, shared font package) | **1.24 s**, 2,005,298 bytes |
| Director module + engine load | 12.5 ms |
| **Director 9:16 shot render** (405×720, CPU renderer) | **28.2 ms** |
| Director unload (both DLLs unmapped) | 9.5 ms |
| E07 average over 10 cycles: load media / asr / director | 2.7 / 1.2 / 2.8 ms |
| E07 average unload media / asr / director | 1.3 / 0.3 / 0.3 ms |
| E07 average model load + unload per cycle | 223.4 ms |

## 3. Switching (E07, 10 cycles Media → ASR (model load/unload) → Director → close all)
First → last: WS 19.0 → 20.7 MB, private 8.9 → 12.1 MB (per-cycle private 9.7–14.0 MB, not monotonic), handles 225 → 225, threads 9 → 9, loaded DLLs 29 → 29, every module/FFmpeg/engine DLL unmapped after each cycle, 10/10 cycles fully successful.

## 4. Post-unload memory classification
| Observation | Classification | Basis |
|---|---|---|
| After ASR unload, private bytes 8.9 → 14.5 MB (+5.6 MB) vs before the ASR module was loaded | **allocator retention (probable), not proven** | engine DLL and module DLL unmapped, module counters 0, no growth across 10 further model load/unload cycles; a heap profiler run is needed to prove it (Phase 02 R8) |
| E07 private bytes oscillate 9.7–14.0 MB without trend | bounded allocator behaviour | non-monotonic over 10 cycles |
| Threads 6 → 9 after the first transcription, constant afterwards | **unexplained but bounded** | ASR/engine report 0 worker threads and their DLLs are unmapped (a live engine thread would crash after unmap); likely OS thread-pool/loader workers — unverified |
| Handles 147 → 230 after the first Director load, 225–230 constant afterwards | **unexplained one-time growth, bounded** | constant over 10 load/unload cycles |
| WS retention after Director unload (23.9 → 23.8 MB) | none | — |
| Confirmed leaks | **none found** | no monotonic growth in handles, threads, DLLs or private bytes across cycles |

Not classified as leaks without evidence (owner instruction). Linux note: glibc kept the Rust tinyasr `.so` mapped after `dlclose` in the local Linux run (E04/E07 unmap checks fail there); Windows FreeLibrary unmapped it in every CI check.

## 5. UI
Headless software renderer, 1440×900: 10,008-row virtual list frame avg 3.75 ms, max 12.96 ms (WS 19.9 → 25.3 MB). Real-window frame times on GPUs: NOT RUN.

## 6. Not measured
GPU export paths (nvenc/amf/qsv on real hardware), long recordings (> 1 min) and multi-file batch transcription, cold-cache disk I/O, low-end hardware, battery. No optimisation cycle was started (owner instruction).
