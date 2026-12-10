# PH06-J-MODEL03 — optional FP32 product readiness: criteria (declared before any J-MODEL03 measurement)

Continues PR #82 from executable `543908dc47a6a91df81079357c075c6f43fdbf55` / records `7e05ea9212dce20c0fd714a7cb763d0da36e00a5`.
Authority: owner decision Issue #69 comment 7593865922 and PR #82 comment 7593867189 (2026-12-10). This file is committed
before the J-MODEL03 workflow first runs; any later amendment is appended with its commit and reason, never rewritten.

## Fixed inputs (not reopened)
- **FP32 is the selected optional V1 Semantic model**: frozen pin `189cd1a588b9c7c18bb564a51638d0a5c65646d6d3aa4342a75e3eee89e3f6c2`,
  649 245 700 B, upstream `Reza2kn/ShenavaSanj-v1.0@c1f2c771`, vocab `8d960672…3a3c`. No INT8, quantization, training,
  ORT-format or architecture work. No new model search. Frozen corpus and FP32 reference unchanged.
- **Rules** stays the lightweight default, needs no download, and stays the only semantic provider in the shared product.
- **Runtime**: the engineering static-CRT ONNX Runtime 1.32.0 (`5ce3f3fa…3794`, 24 409 600 B, packaged as
  `bb_onnxruntime_mt.dll`, run 48593536597) with OD-4/OD-7 unchanged: no VC++ runtime package, no System32 shadowing,
  plugin reaches `OrtGetApiBase` only through `runtime_symbol` of a leased, trust-gated runtime package.
- **Historical QA4 remains FAIL** under its original criteria (≥ 10× Tract, ≤ 110 % Tract footprint). Nothing below
  relabels it. The relative 110 % footprint criterion is superseded **only for the optional FP32 product path**, by the
  absolute budget below (owner approval, #69).
- Quality criteria are not changed. Speed targets are the ARCHITECTURE_FREEZE engineering targets, unchanged.

## 1. Reference devices (no change to the product minimum)
| Id | Definition | Source | Role |
|---|---|---|---|
| RD-A | Windows 10 22H2 / 11 x64, **8 GB RAM**, four-core x64 CPU (AVX2), integrated graphics | TECHNICAL_FEASIBILITY "Reference machine A"; ARCHITECTURE_FREEZE §budgets; PRODUCT_SPEC (target 8 GB) | Product minimum, **unchanged**. FP32 eligibility on RD-A is conditional (admission check, §3), never promised. |
| RD-B | Owner reference device (stronger CPU or discrete GPU) | TECHNICAL_FEASIBILITY "B" | Physical acceptance, owner-run |
| CI-W | GitHub `windows-2025`: AMD EPYC 7763 (or the assigned family), 2 cores / 4 logical, 16 GB, Windows Server 2025 | runs 48593536597 / 48595760385 | Engineering proxy only. **Not a device guarantee.** |

The application's minimum hardware requirement is not raised. The optional model has its own eligibility (§3) that the
installer and loader evaluate; an ineligible device keeps Rules and shows why (§D handoff).

## 2. Absolute resource budget (optional FP32 path)
Evidence it is derived from: static-CRT FP32 peak working set 1 567.9 MiB, loaded 664.2 MiB (bare `bbsem bench`,
run 48593536597, CI-W). That number is a process measurement on one runner, not a universal figure.

Application overhead model (what runs beside the model in the same process / on the same machine):
| Component | Basis | Allowance |
|---|---|---|
| UI shell idle | ARCHITECTURE_FREEZE target idle UI WS ≤ 50 MB | 50 MiB (target; physical measurement open) |
| Foundation host + package manager + jobs + component (no model) | measured in this run as stage `H0` | measured |
| Concurrent ASR job (Media → ASR product host) | GH-MEDIA-ASR run 48585386164: peak WS 126 MiB (1 200 s audio) | 128 MiB |
| Concurrent semantic analyses | `bbsem_ctx` max_concurrent 2; analyses share one session (runs serialised on the session) | measured as stage `P2` |
| Windows 11 + background on RD-A | not measured by CI | **owner/physical (open)** |

| Id | Budget (declared now) | Measured how |
|---|---|---|
| **M1** model-attributable peak | **≤ 1 700 MiB** = process peak WS during FP32 load + first 220-word analysis − process WS just before load | `sem_svc_probe` J-MODEL03 mode, services route, static runtime |
| **M2** loaded steady state | **≤ 800 MiB** WS increment after load + analysis settle (vs before load) | same |
| **M3** full host-process peak | **≤ 1 900 MiB** process peak WS over the whole J-MODEL03 sequence incl. two concurrent analyses (P2) | same |
| **M4** combined machine budget | M3 + 50 MiB UI + 128 MiB concurrent ASR **≤ 2 100 MiB** (computed from M3; stated, not measured on a device) | arithmetic in results |
| **M5** release | private bytes after unload ≤ private before first load + 64 MiB | same |

Rationale for 1 700 / 1 900 / 2 100 MiB: on RD-A (8 GB) Windows plus typical background use leaves roughly 3.5–5 GB
available; a 2.1 GiB combined peak keeps ≥ 1.4 GiB headroom at the low end, and the admission check (§3) refuses the
load on a machine that does not have it. Budgets are ~8 % above the evidence for M1 (services-route verified handoff
streams the 619 MiB ONNX into one private buffer, so a small margin over the bare probe is expected) — they are fixed
here and are **not** adjusted after measurement. A budget miss is reported as FAIL.

## 3. Eligibility and safe low-resource refusal
- **E1** device suitability (installer + loader): total physical memory ≥ **7 168 MiB** (an 8 GB device reports
  ~7.7–7.9 GiB after firmware/iGPU reservation), x64, Windows 10+ — evaluated by the host before offering install.
  Ineligible ⇒ the model is shown as *unavailable on this device* with the reason; Rules unaffected.
- **E2** load-time admission: `bbsem_ctx_load_model_services` refuses before reading any model byte when the OS reports
  available physical memory < the spec's `min_available_mib` (product value **2 048 MiB** = M1 + ~20 %), returning
  `BBSEM_E_NOMEM` "insufficient memory for the optional semantic model … Rules remains available". Nothing leased,
  nothing loaded, context stays Rules-capable.
- Test: E2 forced deterministically on CI-W by a spec value above the machine's available memory; the same refusal
  path with the product value is exercised (load proceeds on CI-W). Real low-memory behaviour on RD-A: **physical, open**.

## 4. Latency (ARCHITECTURE_FREEZE targets, unchanged)
| Id | Target | Note |
|---|---|---|
| **L1** 8-word analysis p50 (services route, 4 threads, warm, 9 runs) | < 100 ms; p95 reported | freeze target |
| **L2** 220-word analysis p50 (same) | < 2 000 ms; p95 reported | freeze target |
| **L3** cold load (verify + runtime lease + session) | ≤ 15 s on CI-W; reported | new, informational bound for UX copy |
| **L4** unload (session + lease release) | ≤ 2 s | new |
Measured on CI-W only; RD-A/RD-B latency: **physical, open**.

## 5. Lifecycle, retention, cancellation, fallback
| Id | Criterion |
|---|---|
| **R1** on-demand | no model memory before the first explicit load; load only on request; unload returns to M5 |
| **R2** bounded retention | 20 FP32 load/analyse/unload cycles, `unload_policy: process`: every call OK, private-bytes growth cycle 10 → 20 < 8 MiB (J-MODEL02 L2 bound) |
| **C1** cancel before load | pre-cancelled token ⇒ `E_CANCELLED`, model not loaded, no runtime lease held |
| **C2** cancel during analysis | cancel requested 50 ms into a long analysis ⇒ `E_CANCELLED` within ≤ 1 000 ms of the request; model stays loaded and serves the next request |
| **C3** cancel-and-unload | `bbsem_ctx_cancel_and_unload` with an analysis in flight ⇒ unloaded within its timeout |
| **F1** explicit model request, model unavailable/refused | error (`E_UNAVAILABLE` / `E_NOMEM`), **no result object**, never a Rules result presented as model output |
| **F2** explicit Rules | provider `rules`, empty fallback_reason |
| **F3** AUTO (host-internal only) | provider `rules` with a non-empty, visible fallback_reason |

## 6. Identity and reproducibility
- **I1** model data package `bb.semantic.shenavasanj-fp32` and runtime package `runtime.semantic-ort` (static) built
  twice from the same inputs in one run: byte-identical package archives and manifests (packaging reproducibility).
  Manifest SHA-256 values recorded as the engineering identities. Test-trust signed only.
- **I2** static ORT rebuild: one independent from-source rebuild without cache (same tag/commit/deps.txt/toolchain
  family) compared with `5ce3f3fa…3794`. Reported as found (bit-identical / differs, with PE header/section diff);
  MSVC non-determinism is a known risk and a difference is **reported, not hidden**. Informational, not a gate.
- **I3** no weights and no runtime binaries in any artifact; packages built in the runner only.

## 7. Quality (no new search)
- **Q1** FP32 on the static runtime vs the frozen PyTorch FP32 reference (`eval/fp32_reference.jsonl`, 115 cases):
  tolerance 1e-4 (unchanged G3 gate), identical word lists, null agreement, top-1 identical.
- **Q2** services route vs path route (same static runtime, same bytes): fa001 scores equal within 1e-6.
- R4 (run 48593536597: official vs static bit-identical on 321 cases, F2 recomputed) is carried, not repeated.
- Human Persian quality acceptance: **separately tracked, open** (#58).

## 8. Installation handoff (documented, not implemented in Subtitle Studio)
Actual download size (package archive bytes) and installed size (extracted bytes) of model + runtime packages are
measured in I1 and written into the handoff with the resource warning text, eligibility states, install/remove, on-demand
loading, offline use after install, and Rules-default / explicit-selection rules. Subtitle Studio UI is not modified and
no public `semantic@1` capability is advertised.

## Verdict rule
Each id is reported PASS / FAIL / NOT RUN / OPEN(physical). `READY-FOR-OPTIONAL-FP32-TARGETED-ACCEPTANCE` means the
evidence package is complete and every CI-establishable gate is reported; it is **not** activation. The model stays
unavailable in the shared product until the owner accepts the gates, physical-device validation, human Persian
quality, redistribution, signing and production trust.

## Amendment A1 (checkpoint 2, before any J-MODEL03 run)
Q2 compares the services route (printed at 9 decimals) with the path route as written by `bbsem eval`, whose sem-eval
format rounds scores to 5 decimals (PR #8 format, unchanged). A 1e-6 bound cannot be evaluated against a 5-decimal
value; Q2's bound is therefore the rounding bound **5e-6** (equal at the CLI's printed precision). Q1 (1e-4) unaffected.
No measurement existed when this was amended.
