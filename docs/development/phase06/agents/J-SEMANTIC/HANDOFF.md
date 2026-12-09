# J-SEMANTIC handoff — PH06-J01

Status: IN PROGRESS — continuation 2026-12-09 (Windows CI remediation). Full rewrite follows after the Windows run.

## Frozen inputs
- Accepted baseline: `001b5419ecad1b202c7d56b09a9263e18f31ed44`
- Branch: `phase06/semantic`; Draft PR base `phase03/integration`
- Feasibility PR #8 final HEAD `62cd866b592a4f49ebb7b83bdc9583dce03d8d0a`; tested executable `9cceb5dea7b0da5ddbd0b10956ed58e78a5429a7`
- Windows evidence run 47663681173
- ShenavaSanj model revision `c1f2c771b50e3febf38c095d2c2093063128e195`

## Plan
J1 interface → J2 Rules → J4 tokenizer parity → J3 ShenavaSanj (Tract) → J5 overrides → J7 lifecycle → J6 Tract vs ORT → J8 packaging → J9 Windows CI.

## Completed
- Branch created from baseline; docs directory initialised.

## Next action
Recover feasibility semantic source (spikes/subtitle_intelligence/src/semantic.c, engines/shenavasanj_tract, ci/tokenizer_parity.py, shenavasanj/PIN.txt) and record pins.

## Continuation checkpoint 1 (2026-12-09, after Windows run 48350987070)
- Remote HEAD before continuation: `3d0fc9ca7f168a2bef40638f13e7b714d6805a12`.
- Run 48350987070: convert SUCCESS (FP32 189cd1a5…f6c2 = frozen pin, INT8 ae0fce4f…4168 = frozen pin, regenerated FP32 reference vs committed max|d| 2.98e-7); windows FAILURE at "Build Tract provider plugin" (`error: cannot find macro bail` lib.rs:116).
- Fixes in this checkpoint (unverified on Windows):
  - tract plugin: import `bail` from `tract_onnx::prelude::tract_data::internal` (tract 0.23.11 keeps anyhow macros out of the prelude). No dependency/version change. Linux aarch64 `cargo build --release --locked` with Rust 1.100.1: OK, no warnings.
  - test fixture `tests/fixtures/fake_model/fake_int8.onnx` was never committed (`*.onnx` ignored) -> T11–T16 could not pass on a clean checkout. Recreated (112 bytes, reconstructed, not recovered), un-ignored, test pin updated to `61ea2f7c…4dab`.
  - `bbsem_tests` compared provenance against production pins (missing `BBSEM_TEST_PINS` define on the test executable) -> fixed.
  - CLI `analyze --provider model` now exits with the real load error (14 = E_INCOMPATIBLE) instead of 19, as the CI step expects.
  - CI: licence inventory step (`ci/license_inventory.py`), exit-code checks on bench/cycles.
- Local (Linux aarch64, GCC 14, fake provider): component tests 19/19 on a clean checkout; production pins reject fixture with exit 14; rules parity 115/115.

## Continuation checkpoint 2 (after run 48355804859)
- Run 48355804859 @ `8e13f179`: convert SUCCESS; Windows: **Tract plugin build PASS** (Rust 1.100.1 MSVC, 3m58s), licence inventory PASS, C build PASS, DLL closure PASS; component tests FAIL T11/T12/T14/T15 (fake model never loaded), process aborted before T16.
- Root cause: `bbsem_dl_open` used `LoadLibraryExW(LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR)` with the relative path `out/bbss_fake.dll`; that flag requires an absolute path. Fixed by resolving with `GetFullPathNameW` and backslashes (affects every relative `--plugin`). Tests now report the first failed check.
- Local: Linux 19/19; MinGW-w64 x86_64 cross-compile of component, CLI, tests, fake and ORT plugins clean (no execution).

## Continuation checkpoint 3 (after run 48358601418 @ 8e71ff41)
- Windows: Tract build PASS, licence inventory PASS, C build PASS, DLL closure PASS, **component tests 19/19 PASS on Windows**. Production-pin step printed exit 14 + PASS but failed because the runner's pwsh wrapper exits with `$LASTEXITCODE` (14): step now ends with `exit 0`.

## Continuation checkpoint 4 (after run 48360549051 @ 904c9a68)
- Windows: production pins reject fixture (exit 14) PASS; Rules-only isolated folder PASS (rules parity 115/115, 0 base mismatches, 21 examples changed by J2 R1–R4, deterministic). Model cache restore FAILED: Linux-saved cache is invisible on Windows without `enableCrossOsArchive: true` on save and restore (first time the workflow reached this step). Fixed.

## Continuation checkpoint 5 (after run 48362467988 @ 64b2b0e2)
- Windows (AMD EPYC 9V45): cache restore PASS, model data folder PASS, **tokenizer parity 115/115 + 36/36 PASS**, model inference ran for Tract and ORT; parity step FAILED 3 checks, all cross-machine INT8 comparisons at 0.0005: native ORT INT8 vs Python ORT INT8 (Linux runner) max 0.0307 (5 top-word changes), J4 max 0.0270, Tract INT8 vs PR #8 Windows Tract INT8 max 0.0303. Same-machine and FP32-reference checks passed: Tract vs ORT INT8 max 0.0259 (115) / 0.0268 (J4 multi-window), 0 top-word mismatches; Tract INT8 vs PyTorch FP32 0.0229; ORT INT8 vs PyTorch FP32 0.0275. Python ORT INT8 (Linux) vs PyTorch FP32 = 0.0356, Python ORT FP32 vs PyTorch = 7e-7.
- Diagnosis: INT8 dynamic quantisation kernels (u8s8 MatMulInteger) are CPU-ISA dependent; a 0.0005 cross-machine INT8 tolerance cannot hold and does not test the component. Not a pipeline fault: same tokenizer ids (115/115), same word alignment, scores within the quantisation budget of FP32.
- Change: FP32 ONNX handed to Windows (cache only, never uploaded); gating = FP32 identity proof (native ORT FP32 vs Python ORT FP32, Tract FP32 vs PyTorch FP32, Tract vs ORT FP32 multi-window, all 1e-4) + same-machine INT8 (Tract vs ORT, each vs PyTorch, 0.05 + same top word) + Tract INT8 determinism. Cross-machine INT8 checks kept at 0.0005 as recorded, non-gating evidence (I1–I3). Owner may reject this reclassification.

## Continuation checkpoint 6 (after run 48364215253 @ 6f667b21)
- Model parity on Windows ALL GATES PASS: G1 native ORT FP32 vs Python ORT FP32 5e-6; G2 J4 5e-6; G3 Tract FP32 vs PyTorch FP32 5.2e-6; G4 Tract vs ORT FP32 multi-window 1e-5; G5/G6 Tract vs ORT INT8 0.0259/0.0268 (0 top-word changes); G7 Tract INT8 vs FP32 0.0229; G8 ORT INT8 vs FP32 0.0275; G9 Tract INT8 deterministic (0.0).
- Informational: I1 native ORT INT8 vs Python ORT INT8 = **5e-6 in this run** vs 0.0307 in run 48362467988 — the Linux convert runner's CPU changed between runs, confirming the ISA dependence. I2 Tract INT8 vs PR #8 Windows Tract INT8 0.0303 (801 words > 0.0005, 0 top-word changes).
- Lifecycle: Tract PASS (cancel during 220 words E_CANCELLED, 0.3 ms latency, limit 2/4, unload refusals). ORT FAIL: the 220-word analysis completed before the fixed 300 ms cancel (test design, not a cancellation fault). Fixed: 2200-word input, cancel 25 ms after the job is admitted.
