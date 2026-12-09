# PH06-J01 J6 — TB-016 bounded runtime comparison: Tract INT8 vs ONNX Runtime INT8 (Windows x64)

Status: **evidence + recommendation only.** F07 is unchanged: Rules is the default provider and Tract INT8 remains the provisional runtime for the optional model provider. Nothing is switched in code; the ORT plugin is a TB-016 comparison artifact. Replacing Tract needs explicit owner approval (decision D2).

## Method (identical except the runtime)

| Item | Value |
|---|---|
| Source / run | `1829bfacc33fffc56edf6b7554a3b63274d94fb2`, run [48366354570](https://github.com/hassan-anari/Blueberry/actions/runs/48366354570), Windows job [148527521815](https://github.com/hassan-anari/Blueberry/actions/runs/48366354570/job/148527521815) |
| Machine | GitHub `windows-2025`, AMD EPYC 7763, 2 cores / 4 logical, 16 GB, Windows Server 2025 10.0.26100 |
| Model | ShenavaSanj-v1.0 INT8 ONNX `ae0fce4f…4168` (frozen pin, 163 044 341 bytes), same file for both runtimes |
| Host, tokenizer, windows, scoring | Same `bbsem.exe`; same native WordPiece ids, same 62/16 window plan, same first-sub-word alignment and sigmoid head; only the `bbss` ABI-2 plugin differs |
| Tract | `bb_sem_shenavasanj.dll`, tract-onnx 0.23.11, Rust 1.100.1 MSVC, static CRT, `multithread-mm` executor |
| ORT | `bbss_ort.dll` + official `onnxruntime.dll` 1.32.0 (zip SHA-256 pinned), CPU EP, intra-op = threads, inter-op 1, sequential, ORT_ENABLE_ALL |
| Threads | 1, 2, 4 (each runtime in its own process, Tract first) |
| Inputs | PR #8 sem-bench: 8-word caption and 220-word text; 7 warm runs per point after one cold run |

## Output parity (same machine)

| Check | max \|Δ\| | top-word changes | Result |
|---|---|---|---|
| Tract INT8 vs ORT INT8, 115 examples | 0.0329 | 0 | PASS (budget 0.05) |
| Tract INT8 vs ORT INT8, 36 J4 incl. multi-window | 0.0271 | 0 | PASS |
| Tract INT8 vs PyTorch FP32 | 0.0338 | 0 | PASS |
| ORT INT8 vs PyTorch FP32 | 0.0356 | 0 | PASS |
| Tract FP32 vs ORT FP32 (J4 incl. multi-window) | 1e-5 | 0 | PASS (1e-4) |
| Semantic metrics vs FP32 (Pearson / Spearman / top-30% agreement / P@K vs machine ref) | Tract 0.9999 / 0.9997 / 0.9928 / 0.7487; ORT 0.9998 / 0.9997 / 0.9809 / 0.7472 | | equivalent |

INT8 outputs are CPU-ISA dependent for both runtimes (dynamic u8/s8 kernels): on an AMD EPYC 9V45 runner (run 48364215253) the same pairs measured 0.0259 / 0.0268, and on this EPYC 7763 runner Tract INT8 reproduced the PR #8 Windows Tract INT8 output exactly (max \|Δ\| 0.0) and native ORT INT8 matched Python ORT INT8 within 5e-6. Neither runtime is more accurate than the other.

## Latency (ms, warm = 7 runs)

| Runtime | Threads | Cold load (verify + runtime) | First 8 w | Warm 8 w p50 / p95 | First 220 w | Warm 220 w p50 / p95 |
|---|---|---|---|---|---|---|
| Tract | 1 | 2 179 (684 + 1 495) | 2 519 | 2 517 / 2 524 | 57 034 | 57 011 / 57 037 |
| Tract | 2 | 2 148 (678 + 1 471) | 1 294 | 1 293 / 1 301 | 29 345 | 29 330 / 29 349 |
| Tract | 4 | 2 142 (683 + 1 459) | 750 | 729 / 751 | 16 917 | 16 893 / 16 949 |
| ORT | 1 | 1 184 (685 + 499) | 15.8 | 15.0 / 15.3 | 419 | 417 / 424 |
| ORT | 2 | 1 196 (693 + 503) | 15.4 | 9.2 / 10.0 | 249 | 239 / 279 |
| ORT | 4 | 1 211 (706 + 505) | 10.5 | 9.1 / 9.7 | 238 | 235 / 277 |

At 4 threads ORT is ~80× faster on an 8-word caption and ~72× faster on 220 words. Tract scales almost linearly with threads, so it is compute-bound in its INT8 kernels, consistent with the owner's TB-016 measurement (10.48 s long text). Hash verification (~0.69 s, SHA-256 of 164 MB) is the same for both and is part of every load.

## Memory (MiB)

| Runtime | Threads | Private loaded | Peak WS | Peak private | WS after unload (before: 3.4) | Private after unload |
|---|---|---|---|---|---|---|
| Tract | 4 | 178.7 | 327.1 | 324.9 | 5.8 | 4.2 |
| ORT | 4 | 190.1 | 268.8 | 290.6 | 9.2 | 3.6 |

8 load/analyse/unload cycles (4 threads): unload is refused while a result is owned (E_BUSY) and succeeds after release every cycle for both. Private bytes after unload grew from 3.54 to 9.34 MiB (Tract) and 3.45 to 4.87 MiB (ORT) over 8 cycles. Eight cycles cannot distinguish a leak from allocator/thread-pool retention; it is recorded, not concluded.

## Dependency size

| Runtime | Files shipped | Bytes |
|---|---|---|
| Tract | `bb_sem_shenavasanj.dll` (static CRT, 110 Rust crates, all permissive) | 18 403 328 |
| ORT | `bbss_ort.dll` + `onnxruntime.dll` 1.32.0 (MIT, prebuilt Microsoft binary) | 35 836 + 20 602 168 = 20 638 004 |

## Lifecycle parity

Both: cancel before load E_CANCELLED; cancel during a 2 200-word analysis E_CANCELLED (latency Tract 0.3 ms, ORT 0.8 ms); 2 of 4 concurrent requests admitted, 2 E_BUSY; unload refused with active work and with owned results, OK after release.

## Recommendation (for owner decision D2)

The Windows evidence shows a **material** benefit for ONNX Runtime INT8 on the optional model path: ~70–80× lower latency at equal output quality, ~18% lower peak working set, ~43% faster cold load, similar footprint (+2.2 MB), equal cancellation and unload behaviour. Tract INT8 at 4 threads needs ~17 s for 220 words on this runner, which fails any interactive use.

I recommend the owner **evaluate adopting ONNX Runtime 1.32.0 CPU as the runtime for the optional ShenavaSanj provider**, with Rules unchanged as the default, subject to: (1) an approved executable-module trust boundary for a prebuilt third-party DLL, (2) an owner-machine run of the same benchmark (CI vCPUs are not owner hardware), (3) a longer unload-cycle soak for both runtimes. Until then Tract INT8 stays provisional and nothing in the component changes.
