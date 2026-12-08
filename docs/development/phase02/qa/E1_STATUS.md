# E1 — independent acceptance suite status

Suite: `tests/acceptance/` (README there defines PASS / FAIL / BLOCKED / OPEN). Contract v1.0.0.
Integration base merged into `phase02/qa`: `378ec7b54112f0d8102867e62fd3f86aad23974d` (headers unchanged since G0-GO SHA 0b49942).

## Run on integration base 378ec7b (Linux host gcc 14.2, aarch64 — host only, not Windows)
Evidence: `evidence/e1/linux-acceptance-378ec7b.log`.

Windows x64 (MinGW-w64 UCRT64 gcc 16.2.0, windows-2025, `-Werror`): CI run 47947981602 (push) / 47947991255 (PR #12) on `phase02/qa@c6484fad50b7db8b6575908803fda2629cd5ffa0` — all 11 suites compile; CTest 19 tests: 8 A/B/C/D seed tests Passed, qa_app Passed, qa_net_policy **Failed (F-02, same 5 checks)**, 9 qa_* Skipped (BLOCKED/OPEN). Identical classification to Linux. Excerpt: `evidence/e1/windows-ci-47947981602-ctest-excerpt.log`. The red CI on the QA branch is the open F-02 finding, not a suite defect.

| Suite | PASS | FAIL | BLOCKED | OPEN | Verdict | Meaning |
|---|---|---|---|---|---|---|
| qa_abi | 47 | 0 | 0 | 2 | OPEN | ABI/negotiation/status verified; F-08 SemVer strictness undecided |
| qa_crypto | 10 | 0 | 5 | 0 | BLOCKED | SHA-256 verified; file hash, Ed25519, RNG, UUID not implemented (A1) — stubs never report success |
| qa_net_policy | 24 | **5** | 0 | 0 | **FAIL** | **F-02 still open**: UNC, `//host`, `\\?\UNC`, `\\.\` device, `http://[::1]evil` accepted |
| qa_platform | 9 | 0 | 9 | 0 | BLOCKED | init/clock/main-thread verified; threads, sync, FS, disk, roots, dl, stats not implemented |
| qa_jobs | 1 | 0 | 1 | 0 | BLOCKED | NULL contract only; 14 TB-004 checks wait for jobs (A1) |
| qa_host | 2 | 0 | 1 | 0 | BLOCKED | 22 lifecycle checks wait for host (A1) |
| qa_storage | 1 | 0 | 1 | 0 | BLOCKED | ~30 scope/revision/outbox checks wait for C1 |
| qa_settings | 1 | 0 | 1 | 0 | BLOCKED | 10 checks wait for C1 |
| qa_packages | 6 | 0 | 3 | 0 | BLOCKED | class mapping verified; path predicate, 13 hostile ZIPs, manager wait for D1; PKG-10 (F-04) will report OPEN once the manager opens |
| qa_ui | 3 | 0 | 1 | 0 | BLOCKED | frozen routing JSON verified; route registry waits for B1 |
| qa_app | 8 | 0 | 0 | 0 | PASS | headless start, truthful status, **no network at launch**, 50 cycles |

A PASS on a stub-backed path only means "fails closed / NULL-safe"; no service is claimed implemented.
The first real implementation candidate of each service is the first real execution of its BLOCKED checks; E reviews
that run and fixes only QA-side mistakes (with a note), never production code.

## Not yet covered (planned E1b, needs owner-role hooks)
- TB-006 crash injection mid-transaction / mid-install (needs C/D crash point names; `BBF_CRASH_AT` child-process runner).
- TB-005 signed fixture lifecycle (manifest schema from D; Ed25519 from A1; test keys generated at test time).
- TB-007 handle/thread/DLL retention over long cycles (`heavy` label, needs `bbf_proc_stats_get`).
- Real DLL module load/unload (A1 builds `bb_test_module` as DLL).
- G2 native visual/IME/DPI/UIA, artifact closure — manual/native, owner-physical where stated.

## New finding
- **F-08 (P2, A):** `bbf_version_valid` (PR #9 parser) accepts `1`, `1.2`, `v1.2.3`, `01.2.3`, `1.2.3-01`; negotiation therefore accepts module version `1.2`. Contract says SemVer 2.0 without stating strictness. Decide strict vs documented-lenient; packages/pins (D) depend on it.

## Update 2026-12-08 — A1 review
Suite at `phase02/qa@0cff76fe839e6bcefa435fffc3b08b755562f709` adds `qa_dll`, strict mode and four documented QA-side fixes. Against A1 candidate `e3de6c7` (combined review commit `758c5378`, Windows run 47960387727): crypto, net_policy, platform, jobs, host, dll and app all PASS on Windows in both configs; abi OPEN (F-08); C/D/B suites BLOCKED. See `A1_REVIEW.md`.
