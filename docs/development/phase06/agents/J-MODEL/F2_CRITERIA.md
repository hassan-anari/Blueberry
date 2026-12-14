# PH06-J-MODEL01 — F2 bounded comparison: pre-declared design and criteria

Status: **DECLARED BEFORE ANY RECORDED RUN** (checkpoint 1). Nothing below is changed after a result exists. Source of the
gates: Issue #69 (owner disposition 2026-12-10), QA #58 DELTA_REVIEW (QA3-C1..C3), CR-002 plan §4.6.

## Frozen inputs
| Item | Identity |
|---|---|
| Model snapshot | ShenavaSanj-v1.0 @ `c1f2c771b50e3febf38c095d2c2093063128e195` (model/PIN.txt, SHA-256 verified) |
| FP32 reference ONNX | `189cd1a588b9c7c18bb564a51638d0a5c65646d6d3aa4342a75e3eee89e3f6c2` (unchanged PR #8 reference.py; reproduced in CI) |
| Current INT8 (failed F2, context only) | `ae0fce4fb1f818bac30efeaa7af2a2c3ecc1bd47947c69a8a7e71380a3694168` — not re-measured for quality |
| Corpus | `engines/semantic/eval/f2_corpus_321.jsonl`, 321 cases, SHA-256 `4d75ec1a97b75cb9b44c69896c50427d9f9b50208d7d01d5a394077d28c7c366` = QA #58 delta refs `all_cases.jsonl` (artifact 16341592689, `sha256:611399878f…cc28`, compared byte-for-byte) = 115 semantic_eval_fa + 36 j4_regressions_fa + 170 QA cases. Regenerated in CI and compared. |
| Runtime | ONNX Runtime 1.32.0 CPU EP, official win-x64 zip `aaa1d04f…d127`, `onnxruntime.dll` `348c3d29…f042`; ABI-3 verified-bytes handoff; 4 threads |
| Measurement tool | QA's `qa_int8.py`, byte-identical to QA head `0bdc47f` (checked in the run) |
| Reference policy | FP32 reference = native ORT FP32 on the **same machine**, same binaries, same decision policy (`bbsem eval --decisions`, default `decision_quantum` 0). No tie band, no quantum, no policy or threshold change. |

## Candidates (fixed now; at most two)
| Id | Method (model/f2_candidates.py) | SHA-256 | Bytes |
|---|---|---|---|
| C1 `int8w` | weight-only INT8: every MatMul weight → `MatMulNBits` bits 8, block 32, symmetric, accuracy_level 0 (FP32 activations and accumulation); embeddings/LayerNorm/head FP32 | `a5dfc3e7695f2d881a6b9f4cd120717be32ea093c6ed70c9df0de4a9f2009e50` (x86_64 CI converter; see amendment A1) | 405 067 298 (aarch64 copy) |
| C2 `int8pc` | dynamic INT8 with per-channel weight scales (`quantize_dynamic` QInt8, per_channel=True); otherwise as the current INT8 | `fad041ca27f0d82bf29afafa0bc939cfac8feada8cb6a8ca85547c8538be7aa1` | 163 459 425 |
Rationale (a priori, no measurement used to choose): QA localised the INT8 failures to near-tie pair swaps (FP32 gap
~0.007) caused by score noise. C1 removes activation quantisation (the dominant dynamic-INT8 error source); C2 keeps the
fast integer kernels and only reduces weight error. Both are deterministic (hashes reproduced twice locally and in CI).
No training, no calibration data, no corpus change.

### Amendment A1 (before any recorded run; no measurement exists)
Run 48560587453 (checkpoint 1, `29cd8b9`) stopped in `convert` before any evaluation: C1's bytes from the canonical
x86_64 CI converter are `a5dfc3e7…9e50`, not the linux-aarch64 sandbox bytes `2f995f7f…5599` (the MatMulNBits
quantiser is host-architecture dependent). Method and settings are unchanged; the pin now names the CI converter's
bytes, as for the frozen FP32/INT8 pins. No eval/bench job ran (eval-a/b/c skipped), so nothing was measured.
The F2 workflow is now started only by an explicit workflow_dispatch so that later source checkpoints cannot start a
second recorded run.

## Gates (per candidate, per CPU family, from `qa_int8.py` pair `fp32:<candidate>`)
- **Highlight decision agreement ≥ 99.0 %** (`highlight_agreement_pct`).
- **Strict top-1 agreement ≥ 97.0 %** = (examples − `strict_top1_changes`) / examples.
- The run must cover all 321 cases with no word-list mismatch, else INCOMPLETE.
- A candidate **PASSES only if both gates pass on every recorded CPU family and ≥ 2 distinct CPU families are recorded.**
- Reported, not gating: max/p99 |Δ|, null mismatches, Spearman, 0.62 crossings, examples with a decision change.

## Runs
- Windows x64 GitHub runners. **One recorded run per candidate per CPU family.** CPU family = microarchitecture from the
  model name (`ci/cpu_family.py` table; unknown models are their own family). Job a records; job b records only if its
  family differs; job c runs only if b landed on a's family. Same-family jobs skip all measurement.
- No run is repeated to obtain a different result. If fewer than two families are reached, the verdict is
  INSUFFICIENT-FAMILIES and is reported as such.

## If no INT8 candidate passes
FP32 is evaluated as the V1 model path: footprint (file bytes, loaded/peak memory), latency (1/2/4 threads), 100-cycle
retention, on the same runs. Rules stays the default either way. A failing candidate is never labelled accepted.

## Runtime/memory (same runs, measured once)
QA4 footprint criterion unchanged: ORT peak WS ≤ 110 % of the Tract INT8 reference peak WS on the same machine
(Tract built from the unchanged lock, reference only). QA5 100-cycle classification by QA's unchanged `qa_cycles.py`.
Memory diagnosis (`ci/ort_mem_probe.c`): handoff modes copy / copy-noprepack / path (informational, not F10-safe) /
ORT-format direct bytes (informational, new artefact identity), and allocator-trim cycles. No threshold changes.
