# BB-CORE-RA01 — records: SHARED-RESOURCE-ADMISSION-READY-FOR-INTEGRATION

| Item | Value |
|---|---|
| Baseline (promoted INT05 records, not reopened) | `c0de64948a03d074f7ad5817adcf0e39ba2f88e2` |
| **Executable** (all code, tests, docs of RA-1/RA-2) | **`c221161a4d5882957384a68b90ef60104f5eedec`** (tree `664e075c`, parent = baseline) |
| Records | this commit (`[skip ci]`, documentation only; executable unchanged) |
| Branch / Draft PR | `phase03/resource-admission-ra01` → `phase03/integration`, Draft PR #133 (not merged, not promoted) |
| Interface for PH06-SEM-ACT01 | `SEMANTIC_INTEGRATION_INTERFACE.md` (+ `src/core/bbf_admission.h`) |
| Model / estimates | `ADMISSION_MODEL.md` |
| ABI | unchanged (`include/bbf/`, `contracts/` untouched); `ABI_EXTENSION_PROPOSAL.md` = proposals only |

## CI evidence on the executable (head-exact, every job success)

| Workflow | Event | Run | Jobs |
|---|---|---|---|
| phase03-cr002-linux | dispatch | 49037572986 | 2/2 — Linux gcc **ASan+UBSan** (190/191; sole failure `qa_dll` DLL-13 classified SANITIZER-DIAGNOSTIC by the accepted G-4 rule, unchanged from baseline) and Linux native 191/191 |
| phase03-build | dispatch | 49037580783 | 3/3 — Windows x64 stubs, debug-asserts, release (MinGW-w64 UCRT64 locked toolchain) |
| phase03-build | pull_request | 49035725930 | 3/3 |
| phase05-director-studio | dispatch | 49037577094 | 6/6 — incl. Linux ASan+UBSan Studio suites, Windows combined Studio + GPU build, shared baseline, restricted boundary |
| phase06-ma-i01 | dispatch | 49037584014 | 5/5 — incl. Media workflow on the real product path (Windows x64), Media producer/verifier under ASan+UBSan |
| product-i01-integrated | dispatch | 49037587224 | 4/4 — Linux four configurations, Windows integrated configuration, restricted boundary |
| phase03-e2e | pull_request | 49035725998 | 1/1 |
| phase03-win-e2e | pull_request | 49035725936 | 1/1 |
| contracts-v1 | push / pull_request | 49035691029 / 49035725924 | 1/1 each |
| server-ci | pull_request | 49035725949 | success |
| qa-phase03-backend-validation | pull_request | 49035725960 | success |

`test_admission` 114/114 in every configuration that runs it (Linux ASan+UBSan, Linux native, Windows stubs, debug-asserts,
release); `test_app_compose` compose 52/52 (startup assertion); `test_pkg_native` 198/198 (binding threading).
Not run (out of scope by instruction): the full 26-workflow matrix. Reused accepted evidence: INT05 F3 matrix
(`INT05_COORDINATED_INTEGRATION.md` §4) for everything this change does not touch.

## Verification mapping

| Required | Evidence |
|---|---|
| Concurrent heavy admissions | `test_admission` §4: 8 threads × 300 MiB against 1 000 MiB → exactly 3 admitted, 5 `BBF_E_BUSY` |
| Combined resource exhaustion | §5: realised memory not double-counted (B admitted), C refused with figures; departure keeps B pending |
| Per-module concurrency | §9: limit 1 → one RUNNING, others QUEUED, FIFO after release, other modules pass; transcription takes the `also_modules` ASR slot |
| Cancel / error / queue-full cleanup | §8: error, running cancel, queued cancel (never ran), not-loaded submit, queue-full submit, unused ticket → 0 tickets |
| Retained-session accounting | §10: OK completion → retained 700 MiB (not "all released"); reuse needs 0 more; failed load leaves none; explicit release; module unload ends it; §13 host shutdown |
| Low-resource refusal before heavy initialisation | §7: refusal → `create()` never called, module not loaded; Media/Director call sites reserve before `engines()` / session open |
| Existing lightweight behaviour | §2: light jobs make no OS query and keep their results; all pre-existing suites green above |
| No startup reservation or heavy loading | §1 and `test_app_compose` compose: 0 probes, 0 tickets, 0 retained, 0 loaded modules after compose + workspace open/restore |
| Truthful refusal in existing UI/job states | §5: terminal Job Center row (`adm.refused.memory`, `BBF_E_BUSY`); EN/FA copy; Media record FAILED; Director OPEN_FAILED |
| Windows / Linux / sanitizer regressions | table above |

## Notes

- Semantic component thresholds/checks unchanged (`engines/semantic` untouched).
- No universal idle timeout, no new benchmark (estimates are recorded figures, ADMISSION_MODEL.md §4), no GPU memory claim.
- Local sandbox runs (zig cc, Linux): `test_admission` stable 5/5; `test_file` APPEND check (-15) fails only in that sandbox
  filesystem (bbf_file is not touched by this change) and passes in every CI configuration above.
