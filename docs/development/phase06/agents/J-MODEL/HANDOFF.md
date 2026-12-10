# J-MODEL handoff — PH06-J-MODEL01 Optional Semantic Model V1 closure

**Status: IN PROGRESS (checkpoint 1).** Not accepted, not activated, not a release. Draft PR only.

## Identity
- Branch `phase06/semantic-model` (separate model-remediation branch; does not touch the Rules adoption branch).
- Base: Foundation 1.5.0 `c2572623458c30697067e02d8f22e0acbda2e91a` (= `phase03/integration`).
- Checkpoint 0 `564271e84466d71a319604b1c4fe757cd7f617aa`: accepted Semantic sources imported from #52 @
  `a308d23280da34f19832b5e59d6e05ee5436e742` (tested executable `48c124848abda6294d32488b5167b6a32c6bb071`). Verified tree
  identity: `engines/semantic` tree `ad63857e…`, both phase06-semantic workflows and `docs/.../J-SEMANTIC` identical to
  `a308d23`; `contracts/` identical to Foundation (the generated N1 file `transcript-fa.json.out.json` was **not** carried;
  N1–N3 remain owned by the Rules adoption work).
- Publication: git-over-HTTPS was not available to this agent; checkpoints are published through the GitHub API
  (MCP `create_branch` / `push_files`, fast-forward only) and verified by fetching the remote branch and comparing trees.

## Frozen inputs
Foundation `c2572623`; Semantic PR #52 `a308d232`; accepted executable `48c12484`; independent QA #58 `0fc56e0b`
(DELTA_REVIEW, run 48418243871); Issue #69; CR-002 IMPLEMENTATION_PLAN §4.6. F2 design and gates: F2_CRITERIA.md
(declared before any recorded run).

## Work done (checkpoint 1)
1. F2 candidates fixed a priori and pinned (engineering builds only): `model/f2_candidates.py`; `src/bbsem_pins.h`
   (`BBSEM_PIN_INT8W_SHA256`, `BBSEM_PIN_INT8PC_SHA256` under `BBSEM_ENGINEERING_RUNTIME && !BBSEM_TEST_PINS`);
   `src/bbsem_model.c` accepts variants `int8w`/`int8pc` only when those pins exist. Product library unchanged in
   behaviour (still refuses every runtime plugin; it does not even know the candidate variants).
2. Frozen corpus committed: `eval/f2_corpus_321.jsonl` (= QA #58 refs, byte-identical).
3. CI: `.github/workflows/phase06-semantic-model.yml` (convert → eval-a/b/c → verdict) and the reusable
   `phase06-semantic-model-eval.yml`; `ci/cpu_family.py`, `ci/f2_verdict.py`, `ci/ort_mem_probe.c` (+ CMake target),
   `ci/ort_format.py`.

## LOCAL observations (linux-aarch64 Neoverse-V2 sandbox; development only, never acceptance, not a CPU family run)
- FP32 and INT8 frozen pins reproduce on aarch64 with the pinned PR #8 conversion (torch 2.15.0, transformers 5.26.0,
  onnx 1.23.2, ORT 1.32.0). Both F2 candidates reproduce bit-identically on two consecutive generations.
- Pipeline smoke only (not a quality measurement, not used for candidate choice): one 30-token input through each
  candidate; 3 cases through eval → qa_int8 → f2_verdict to test the tooling. Component tests 24/24 PASS (fake provider).
- Memory diagnosis with the same ORT 1.32.0 (`ort_mem_probe`, int8, 4 threads; RSS/anon on Linux):
  | Handoff | Peak RSS | After load | Note |
  |---|---|---|---|
  | copy (current ABI 3) | 418 MiB | 263 MiB | peak = verified buffer 163 MiB + session build ~250 MiB |
  | copy + disable_prepacking | 418 MiB | 190 MiB | lowers loaded memory only (perf to be measured) |
  | path load | 266 MiB | 266 MiB | runtime re-opens the file: **not F10-safe**, informational |
  | ORT-format, verified bytes used directly | 270 MiB | 270 MiB | F10-safe, but a new model artefact identity (owner decision); ORT-format conversion is not byte-deterministic |
  - Retention: after unload ~94–172 MiB anonymous memory stays; `malloc_trim(0)` returns it to ~11 MiB every cycle,
    flat across cycles → allocator caching, not growth (LOCAL). Windows equivalent (HeapCompact) is measured in CI.
  - Foundation's `asset_file_open` view is a host-private verified copy (same peak as today), so adopting the asset
    service alone does not lower the peak.

## Pending
- Recorded F2 runs (CI) and aggregate verdict; FP32 V1-path evaluation if no INT8 candidate passes.
- Windows memory diagnosis + QA4 footprint vs Tract (same machine) + QA5 100-cycle classification.
- Runtime closure (F4): adopt the Foundation 1.5.0 services path (`runtime_acquire` of `runtime.semantic-ort`,
  exact `model_pin` asset lease, verified-bytes handoff) in engineering builds; refusal when trust/pins cannot be
  established; product builds keep refusing.
- Final HANDOFF with exact SHAs, run/artifact links and verdicts.

## Exact next action
Push checkpoint 1, open the Draft PR, let `phase06-semantic-model` run once on the pushed head, read its evidence.
