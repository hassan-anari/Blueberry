# J-SEMANTIC handoff — PH06-J02 remediation (continuation of PH06-J01)

**J02 status: READY-FOR-TARGETED-DELTA-REVIEW** — tested executable `48c124848abda6294d32488b5167b6a32c6bb071` (author run 48404589903 SUCCESS), author validation 48408147967 SUCCESS (exact QA harness copy, CORRECTIONS.md). Dispositions and separate verdicts: REMEDIATION_J02.md. Evidence: TEST_EVIDENCE.md. ORT/R4: RUNTIME_COMPARISON.md. Trust integration: INTERFACE_PROPOSAL.md P4.
Start: remote HEAD `d9f8dad97e91cd686bf1f62eb528efbb522d9213` verified and preserved; previous tested executable `1829bfacc33fffc56edf6b7554a3b63274d94fb2`.
QA input: PR #58 @ `0bdc47f2865ba711a5fb88341fd66dc79faba551`, runs 48387783551 / 48392117399 (REVIEW.md, HANDOFF.md, criteria, evidence read in full).

---

# J-SEMANTIC handoff — PH06-J01 Persian semantic intelligence

**Status: READY-FOR-INDEPENDENT-REVIEW** (2026-12-09). Draft PR #52 stays Draft; not merged, not activated, not a release.

## Identity
- Branch `phase06/semantic`, Draft PR [#52](https://github.com/hassan-anari/Blueberry/pull/52), base `phase03/integration`.
- Final executable source: `1829bfacc33fffc56edf6b7554a3b63274d94fb2`; final CI run [48366354570](https://github.com/hassan-anari/Blueberry/actions/runs/48366354570) SUCCESS (convert + Windows). contracts-v1 SUCCESS on the same SHA. Later commits are documentation-only in this directory.
- Continuation started from remote HEAD `3d0fc9ca7f168a2bef40638f13e7b714d6805a12`; all earlier commits preserved, no force-push.
- Owned paths only: `engines/semantic/`, `.github/workflows/phase06-semantic.yml`, this directory. No shared contract, schema, subtitle, Core, UI or ASR change.

## Frozen inputs
- Accepted baseline `001b5419ecad1b202c7d56b09a9263e18f31ed44`; PR #8 final HEAD `62cd866b592a4f49ebb7b83bdc9583dce03d8d0a`; PR #8 Windows evidence run 47663681173.
- ShenavaSanj-v1.0 @ `c1f2c771b50e3febf38c095d2c2093063128e195` (Apache-2.0 upstream); FP32 ONNX `189cd1a5…f6c2`, INT8 ONNX `ae0fce4f…4168`, vocab `8d960672…3a3c` — reproduced on CI.
- tract-onnx 0.23.11 (Cargo.lock unchanged), ONNX Runtime 1.32.0 (comparison only), Rust 1.100.1, MSYS2 UCRT64 lock.

## Decisions kept
- Rules is the default provider. Tract INT8 remains provisional. ORT is a TB-016 comparison artifact only.
- Semantic recommendations carry no visual fields and are independent of subtitle rendering.
- No `semantic@1`, no shared contract change, no model-weight upload, no production activation, no merge.

## Documents
SEMANTIC_ENGINE.md · INTERFACE_PROPOSAL.md · RUNTIME_COMPARISON.md · TEST_EVIDENCE.md · DEPENDENCY_LICENSE_INVENTORY.md

## What this continuation fixed (recovered work vs new work)
All J1–J9 source was recovered from the remote branch (not reconstructed). New in this continuation:
1. Tract plugin: `use tract_onnx::prelude::tract_data::internal::bail;` — tract 0.23.11 keeps anyhow macros out of the prelude. No dependency change.
2. `tests/fixtures/fake_model/fake_int8.onnx` had never been committed (`*.onnx` ignored), so T11–T16 could not pass on a clean checkout. **Reconstructed** (new 112-byte fixture, test pin `61ea2f7c…4dab`), un-ignored explicitly.
3. `bbsem_tests` lacked `BBSEM_TEST_PINS` (compared provenance with production pins).
4. `bbsem_dl_open` (Windows): `LoadLibraryExW(LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR)` failed for relative plugin paths; now resolved with `GetFullPathNameW`.
5. CLI `analyze --provider model` returns the real load error (exit 14 E_INCOMPATIBLE).
6. Lifecycle test: 2 200-word input, cancel after admission (ORT finished 220 words before a fixed 300 ms cancel).
7. CI: cross-OS model cache, FP32 identity proof, same-machine INT8 gating, cross-machine INT8 recorded non-gating, exit-code checks on bench/cycles, licence-inventory step, `exit 0` after an expected non-zero step.

## Results summary (Windows CI, run 48366354570)
Tract build PASS · DLL closure PASS · component tests 19/19 · prod pins reject fixture (14) · Rules-only 115/115 · tokenizer 115/115 + 36/36 · model parity G1–G9 PASS · lifecycle Tract + ORT PASS · bench threads 1/2/4 · 8 unload cycles · real PM P01–P11 PASS · offline + clean extraction PASS · licence inventory 110 crates, 0 violations. Details: TEST_EVIDENCE.md.

TB-016: ORT INT8 ~72–80× faster than Tract INT8 at equal output quality (220 w p50 at 4 threads: 235 ms vs 16 893 ms). Recommendation for owner decision only (RUNTIME_COMPARISON.md).

## Open owner decisions / known limitations
- D1 `semantic@1` adoption; D2 runtime (evidence favours ORT); D3 model redistribution (G11); D4 executable-module trust boundary for the runtime plugin.
- Reclassification of cross-machine INT8 parity from gating to recorded (INT8 kernels are CPU-ISA dependent; proven by exact reproduction on the same CPU family). Owner may reject.
- Private-bytes growth over 8 unload cycles (Tract +5.8 MiB, ORT +1.4 MiB) recorded, not concluded; long soak NOT RUN.
- Owner-machine benchmark and human semantic acceptance NOT RUN.
- Git over HTTPS was not available to this agent; checkpoints were published through the GitHub REST git-data API (fast-forward only, trees verified identical to the local commits).

## Exact next action
Independent reviewer: review PR #52 at `1829bfac` + docs commits; re-run `phase06-semantic` (workflow_dispatch) if a fresh confirmation is wanted; owner decides D1–D4. Do not merge without explicit owner approval.

## Checkpoint log (this continuation)

### Checkpoint 1 (2026-12-09, after Windows run 48350987070)
- Remote HEAD before continuation: `3d0fc9ca7f168a2bef40638f13e7b714d6805a12`.
- Run 48350987070: convert SUCCESS (FP32 189cd1a5…f6c2 = frozen pin, INT8 ae0fce4f…4168 = frozen pin, regenerated FP32 reference vs committed max|d| 2.98e-7); windows FAILURE at "Build Tract provider plugin" (`error: cannot find macro bail` lib.rs:116).
- Fixes in this checkpoint (unverified on Windows):
  - tract plugin: import `bail` from `tract_onnx::prelude::tract_data::internal` (tract 0.23.11 keeps anyhow macros out of the prelude). No dependency/version change. Linux aarch64 `cargo build --release --locked` with Rust 1.100.1: OK, no warnings.
  - test fixture `tests/fixtures/fake_model/fake_int8.onnx` was never committed (`*.onnx` ignored) -> T11–T16 could not pass on a clean checkout. Recreated (112 bytes, reconstructed, not recovered), un-ignored, test pin updated to `61ea2f7c…4dab`.
  - `bbsem_tests` compared provenance against production pins (missing `BBSEM_TEST_PINS` define on the test executable) -> fixed.
  - CLI `analyze --provider model` now exits with the real load error (14 = E_INCOMPATIBLE) instead of 19, as the CI step expects.
  - CI: licence inventory step (`ci/license_inventory.py`), exit-code checks on bench/cycles.
- Local (Linux aarch64, GCC 14, fake provider): component tests 19/19 on a clean checkout; production pins reject fixture with exit 14; rules parity 115/115.

### Checkpoint 2 (after run 48355804859)
- Run 48355804859 @ `8e13f179`: convert SUCCESS; Windows: **Tract plugin build PASS** (Rust 1.100.1 MSVC, 3m58s), licence inventory PASS, C build PASS, DLL closure PASS; component tests FAIL T11/T12/T14/T15 (fake model never loaded), process aborted before T16.
- Root cause: `bbsem_dl_open` used `LoadLibraryExW(LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR)` with the relative path `out/bbss_fake.dll`; that flag requires an absolute path. Fixed by resolving with `GetFullPathNameW` and backslashes (affects every relative `--plugin`). Tests now report the first failed check.
- Local: Linux 19/19; MinGW-w64 x86_64 cross-compile of component, CLI, tests, fake and ORT plugins clean (no execution).

### Checkpoint 3 (after run 48358601418 @ 8e71ff41)
- Windows: Tract build PASS, licence inventory PASS, C build PASS, DLL closure PASS, **component tests 19/19 PASS on Windows**. Production-pin step printed exit 14 + PASS but failed because the runner's pwsh wrapper exits with `$LASTEXITCODE` (14): step now ends with `exit 0`.

### Checkpoint 4 (after run 48360549051 @ 904c9a68)
- Windows: production pins reject fixture (exit 14) PASS; Rules-only isolated folder PASS (rules parity 115/115, 0 base mismatches, 21 examples changed by J2 R1–R4, deterministic). Model cache restore FAILED: Linux-saved cache is invisible on Windows without `enableCrossOsArchive: true` on save and restore (first time the workflow reached this step). Fixed.

### Checkpoint 5 (after run 48362467988 @ 64b2b0e2)
- Windows (AMD EPYC 9V45): cache restore PASS, model data folder PASS, **tokenizer parity 115/115 + 36/36 PASS**, model inference ran for Tract and ORT; parity step FAILED 3 checks, all cross-machine INT8 comparisons at 0.0005: native ORT INT8 vs Python ORT INT8 (Linux runner) max 0.0307 (5 top-word changes), J4 max 0.0270, Tract INT8 vs PR #8 Windows Tract INT8 max 0.0303. Same-machine and FP32-reference checks passed: Tract vs ORT INT8 max 0.0259 (115) / 0.0268 (J4 multi-window), 0 top-word mismatches; Tract INT8 vs PyTorch FP32 0.0229; ORT INT8 vs PyTorch FP32 0.0275. Python ORT INT8 (Linux) vs PyTorch FP32 = 0.0356, Python ORT FP32 vs PyTorch = 7e-7.
- Diagnosis: INT8 dynamic quantisation kernels (u8s8 MatMulInteger) are CPU-ISA dependent; a 0.0005 cross-machine INT8 tolerance cannot hold and does not test the component. Not a pipeline fault: same tokenizer ids (115/115), same word alignment, scores within the quantisation budget of FP32.
- Change: FP32 ONNX handed to Windows (cache only, never uploaded); gating = FP32 identity proof (native ORT FP32 vs Python ORT FP32, Tract FP32 vs PyTorch FP32, Tract vs ORT FP32 multi-window, all 1e-4) + same-machine INT8 (Tract vs ORT, each vs PyTorch, 0.05 + same top word) + Tract INT8 determinism. Cross-machine INT8 checks kept at 0.0005 as recorded, non-gating evidence (I1–I3). Owner may reject this reclassification.

### Checkpoint 6 (after run 48364215253 @ 6f667b21)
- Model parity on Windows ALL GATES PASS: G1 native ORT FP32 vs Python ORT FP32 5e-6; G2 J4 5e-6; G3 Tract FP32 vs PyTorch FP32 5.2e-6; G4 Tract vs ORT FP32 multi-window 1e-5; G5/G6 Tract vs ORT INT8 0.0259/0.0268 (0 top-word changes); G7 Tract INT8 vs FP32 0.0229; G8 ORT INT8 vs FP32 0.0275; G9 Tract INT8 deterministic (0.0).
- Informational: I1 native ORT INT8 vs Python ORT INT8 = **5e-6 in this run** vs 0.0307 in run 48362467988 — the Linux convert runner's CPU changed between runs, confirming the ISA dependence. I2 Tract INT8 vs PR #8 Windows Tract INT8 0.0303 (801 words > 0.0005, 0 top-word changes).
- Lifecycle: Tract PASS (cancel during 220 words E_CANCELLED, 0.3 ms latency, limit 2/4, unload refusals). ORT FAIL: the 220-word analysis completed before the fixed 300 ms cancel (test design, not a cancellation fault). Fixed: 2200-word input, cancel 25 ms after the job is admitted.

### Checkpoint 7 (run 48366354570 @ 1829bfac) — final
- All Windows steps PASS on AMD EPYC 7763. Tract INT8 reproduced PR #8 Windows output exactly (I2 0.0). Lifecycle PASS for both runtimes with the 2 200-word cancel. Benchmarks, cycles, PM probe, offline/clean PASS. Documentation completed in docs-only commits.

## J02 checkpoint log

### J02-CP0 (plan)
- Remote HEAD before J02: `d9f8dad97e91cd686bf1f62eb528efbb522d9213` (= PR #52 head). QA PR #58 head `0bdc47f2…` fetched read-only.
- Plan recorded in REMEDIATION_J02.md. No source change yet. Next: R1 tokenizer table generator + native normaliser.

### J02-CP1 `d51d3b8` (unverified, [skip ci])
- R1: `src/bbsem_bertnorm_table.h` generated by `tools/gen_bertnorm_table.py` from an exhaustive probe of the pinned upstream tokenizer (tokenizers 0.23.3, tokenizer.json 7ee3c3a8…); native normaliser/pre-tokeniser rewritten on the table (+ library-derived canonical reordering and reorder barriers, algorithmic Hangul). LOCAL (linux-aarch64): 170/170 QA cases, 115/115, 36/36, 20 000/20 000 deterministic fuzz cases identical to upstream.
- R2: strict transcript members + segments + word→segment references (F5), U+0000 refused (F6), projection digest v2 length-prefixed (F7), highlight availability/source derived from final emphasis (F8).
- R3/R5: runtime bundle manifest `bbsem-runtime.json`, verified closure loaded by absolute path with module-path verification, bbss ABI 3 (verified model bytes in memory, host-supplied runtime module), ORT plugin without discovery, product library refuses runtime plugins (`BBSEM_ENGINEERING_RUNTIME` only in engineering/test builds), runtime identity + `unverified-engineering` trust in provenance.

### J02-CP2 (this commit) — first J02 Windows CI
- CLI F12 (per-call accounting, unbounded word split, U+0000 handling), tests T20–T24, ORT bundle assembly (`packaging/make_runtime_bundle.py`), closure check (`ci/runtime_closure.py`), QA5 classification (`ci/cycles_classify.py`), tokenizer fuzz (`ci/tokenizer_fuzz.py`), exact QA harness copy in `engines/semantic/author-validation/qa01/` (unmodified).
- LOCAL: component tests 24/24 (fake provider, ABI 2 and ABI 3), MinGW-w64 cross-compile clean.
- Next: Windows run of `phase06-semantic`; then the author-validation workflow on the exact new artifacts.

### J02-CP3 — final
- Author run 48404589903 @ `48c1248` (executable = `0e81008`): all 39 steps SUCCESS. Pre-final 48401796758 @ `8bfdeaa` SUCCESS.
- Validation 48407503096 FAILED at the QA-host build (PowerShell continuation broken by an inline comment in the copy) → fixed `41b6adf` → 48408147967 SUCCESS.
- Later commits are docs and `engines/semantic/author-validation/tools/decision_policy_sim.py` (analysis tool, excluded from the author workflow) only.
- Stop: READY-FOR-TARGETED-DELTA-REVIEW. Not done by design: shared contract changes, QA branch edits, weight uploads, provider calls, activation, signing, force-push, merge.
