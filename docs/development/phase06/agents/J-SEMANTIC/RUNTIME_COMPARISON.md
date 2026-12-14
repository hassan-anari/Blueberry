# PH06-J02 — ORT 1.32.0 CPU INT8 as the selected ENGINEERING runtime candidate (Tract = reference only)

Status: owner direction applied (J02 brief): Rules remains the default; ORT 1.32.0 CPU EP, INT8, Windows x64 is the
selected candidate **for further optional-model engineering**; Tract is retained only as an engineering reference (built,
compared, not gating, no further remediation — QA F3/F9 stay recorded, not fixed). Nothing is activated (D4 open).

## What changed in the ORT path
| Item | J01 (TB-016 comparison) | J02 (engineering candidate) |
|---|---|---|
| Runtime discovery | plugin loaded `onnxruntime.dll` from its own folder or `BBSS_ORT_DLL` | none in the plugin; the HOST loads the runtime bundle declared by `bbsem-runtime.json`, every file size+SHA-256 verified, absolute paths, manifest order, post-load module-path check; `onnxruntime.dll` pinned (`348c3d29…f042`, official 1.32.0) |
| Dependency closure (F15) | VC++ runtime assumed present on the machine | app-local `vcruntime140.dll`, `vcruntime140_1.dll`, `msvcp140.dll`, `msvcp140_1.dll` 14.44.35211.0 from the VS 2022 redist folder (14.44.35112), Microsoft Authenticode verified at assembly; closure checker 0 unresolved; runs in a servercore ltsc2025 container that has **no** VC++ runtime; removing a closure file → E_MISSING (never falls back to System32) |
| Model handoff (F10) | path re-opened by ORT after hashing | ABI 3: exact verified bytes, `CreateSessionFromArray` |
| Provenance | runtime string | `runtime_identity` (runtime id, manifest/plugin/library SHA-256, closure, handoff) + `runtime_trust: unverified-engineering` + `activation: engineering-only-not-activated` |
| Product builds | — | refuse every runtime plugin (`E_UNAVAILABLE`); Rules kept |

## Legal/strategy note on the VC++ closure (for owner/legal review — not a clearance)
Microsoft lists `vcruntime140*.dll` / `msvcp140*.dll` as redistributable ("Distributable Code" of Visual Studio, redist
list) and documents app-local deployment ("Redistributing Visual C++ Files"), with the caveat that app-local copies are
not serviced by Windows Update. Options, in order of engineering preference: (A) **app-local closure** as implemented
(verified, versioned, requires owner/legal sign-off and a servicing policy); (B) ONNX Runtime built from source with the
static MSVC runtime — removes the redistribution question and the closure, costs a pinned ORT source build in CI; (C) a
verified prerequisite check that refuses truthfully when the VC++ runtime is missing (no auto-install). (A) is the
J02 engineering default; the choice for any release is an owner decision together with G11/D4.

## Measurements (run 48404589903, AMD EPYC 9V45, 4 logical CPUs; 7 warm runs)
| Runtime | Threads | Load (verify + runtime) | 8 w p50 | 220 w p50 / p95 | Private loaded | Peak WS / private | After unload WS / private |
|---|---|---|---|---|---|---|---|
| ORT (bundle, ABI 3) | 1 | 842 (609 + 233) ms | 6.34 ms | 124.9 / 133.7 ms | 189.3 MiB | 423.9 / 411.9 MiB | 8.7 / 3.4 MiB |
| ORT | 2 | 842 (609 + 233) | 4.05 | 74.2 / 89.0 | 189.5 | 424.0 / 412.0 | 8.7 / 3.0 |
| ORT | 4 | 841 (598 + 243) | 4.06 | 71.7 / 95.9 | 189.4 | 424.3 / 412.3 | 9.0 / 3.8 |
| Tract (reference) | 4 | 1 441 (572 + 869) | 44.7 | 1 253 / 1 258 | 176.6 | 327.1 / 324.9 | 6.4 / 3.4 |

- ORT vs Tract on this CPU: 11× (8 w) and 17× (220 w) at 4 threads; QA measured 9.3–16.4× on EPYC 9V45/9V74 and the
  author 72–80× on EPYC 7763 (F9, Tract is CPU-dependent).
- **Peak memory regression, reported:** the in-memory verified handoff holds the 163 MB model buffer during session
  creation, so ORT peak WS rose from 269 MiB (J01, path load) to 424 MiB; loaded and post-unload memory are unchanged.
  Against QA4's footprint criterion (peak WS not > 110 % of Tract) this is now **worse than Tract (130 %)**. Owner option
  for a bounded fix: hash and hand over a read-only file mapping instead of a private copy, or keep a deny-write handle
  open between verify and a path load (closes F10 for writes without the copy). Not done in J02.
- Lifecycle and 100 cycles: see TEST_EVIDENCE.md #13/#14 (STABLE RETENTION in the final run, INCONCLUSIVE in the
  pre-final run; bimodal ~70–75 MiB retained block as QA observed; no unbounded growth seen).

## R4 — INT8 decision quality after the tokenizer correction
Measured with QA's unchanged `qa_int8.py` on the validation runner (EPYC, same machine, 321 cases incl. multi-window;
FP32 reference = native ORT FP32, which equals the independent windowed FP32 within 5e-6 on all 321 cases).

| Metric (ORT INT8 vs FP32) | Value | Declared gate | Result |
|---|---|---|---|
| Strict top-1 agreement | 307/321 = 95.6 % (14 changes; 0 beyond the 0.05 rule) | ≥ 97 % | **FAIL** |
| Highlight decision agreement | 98.63 % (61 flips of 4 443 words, 25 examples) | ≥ 99.0 % | **FAIL** |
| Ranking (Spearman per example) | mean 0.9932, min 0.5 (short examples) | — | reported |
| Null alignment | 0 mismatches | 0 | PASS |
| Threshold (0.62) crossings | 10, all within ±0.05 of the threshold | reported | reported |
| Same-machine determinism | bit-identical (a/b, 4 vs 1 threads) | identical | PASS |
| Cross-machine exact scores | max 0.0103 between runners, 0 top-1 changes (informational, original QA evidence retained) | informational | — |

The tokenizer correction did not change these numbers: the QA decision metrics are identical to QA RUN2 (the 25
previously mis-tokenised cases were consistent between FP32 and INT8, so their decisions agreed either way). **The INT8
decision-quality gates remain failed; they are not relaxed or redefined.**

Where the flips come from: 60 of the 61 highlight flips are pair swaps between two candidates of the same phrase whose
FP32 emphasis differs by 0.007 (median; max 0.013) — mostly around emphasis ≈ 0.80; only 1 involves the 0.62 threshold.

Policy proposals for owner review (not enabled, defaults unchanged):
1. **Evaluated in the component, rejected:** `decision_quantum` (quantised ranking, ties → Rules importance → word
   order), measured end-to-end: q 0.02 → 98.67 %, q 0.05 → 98.63 %. Quantisation boundaries (0.80 is a multiple of both
   steps) sit exactly where the near-ties cluster, so it does not help. Kept as a default-off option only to document
   the measurement; recommended for removal unless the owner wants it.
2. **Proposed, offline estimate only:** a *tie band* — within a phrase, every candidate whose emphasis is within d of the
   best is tied, and the tie goes to the higher Rules importance, then the earlier word. Offline simulation on the same
   decision outputs (`engines/semantic/author-validation/tools/decision_policy_sim.py`; approximate: it reproduces the
   current decisions exactly in 612 of 642 example outputs): d 0.01 → 99.30 %, d 0.015 → 99.53 %, **d 0.02 → 99.62 %**
   (17 flips, 8 examples), d 0.03 → 99.66 %. Cost: d 0.02 changes 128 of 4 443 FP32 decisions versus the current policy
   (a product-quality change that needs human semantic review). It cannot change **strict top-1**, which QA defines on
   scores, so QA3-C2 would still fail on top-1 (95.6 % < 97 %); closing that needs either a different INT8 artefact
   (e.g. per-channel or selective FP32 layers — a new frozen model identity, owner decision) or an owner decision to
   judge top-1 on decisions. Implementation + independent re-measurement would be a separate, bounded work item.


---

# Previous: PH06-J01 J6 TB-016 comparison (unchanged)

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
