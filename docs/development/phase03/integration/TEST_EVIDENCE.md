# PH03-INT01 — test evidence

Vocabulary: PASS / FAIL / PARTIAL / BLOCKED / NOT RUN. A Linux run is never a Windows PASS.

## Windows CI on the candidate (exact heads)

| Head | Workflow | Run | Result |
|---|---|---|---|
| `b617f09` (assembly only) | contracts-v1 (push / PR) | 48359626783 / 48359672424 | PASS |
| `b617f09` | server-ci | 48359672179 | PASS |
| `b617f09` | qa-phase03-backend-validation | 48359672119 | PASS |
| `b617f09` | phase03-build (PR) | 48359672349 | NOT RUN (cancelled: superseded by `33d235a`) |
| `33d235a` (assembly + 1.4.0) | contracts-v1 (push / PR) | 48361200696 / 48361221608 | PASS |
| `33d235a` | server-ci | 48361222291 | PASS |
| `33d235a` | qa-phase03-backend-validation | 48361221854 | PASS |
| `33d235a` | phase03-n13-script (PS 5.1 / 7) | 48361267151 | PASS |
| `33d235a` | phase03-build dispatch, heavy (release / debug-asserts / stubs / heavy) | 48361259172 | pending — see HANDOFF.md |
| `33d235a` | phase03-native-a04 (candidate + combined + negative control, reps 6) | 48361246322 | pending |
| `33d235a` | phase03-native-remediation (A03 R1–R6 gates) | 48361253311 | pending |
| INT4 head | phase03-build (PR) | see HANDOFF.md | pending |

## Local (Linux aarch64, gcc 14, NOT a Windows result)
| Tree | Configuration | Result |
|---|---|---|
| `b617f09` | stubs (no deps) | 60/60 PASS (8 skipped by configuration) |
| `33d235a` | real deps (`BB_FETCH_DEPS=ON`, Debug, asserts) | 121/121 PASS |
| INT4 | real deps | `test_app_recovery` 62/62 PASS (`app_recovery=checked`) |
| INT4 | stubs | `test_app_recovery` 28/28 PASS (truthful NOT_IMPLEMENTED) |
| `33d235a` | `tools/contracts/validate.py --native-abi` | 3919 assertions, 0 failed (native 162/0, qa-regression 47/0) |

## Validation map (INT5)
| Area | Evidence | Status |
|---|---|---|
| Phase 02 regressions | phase03-build ctest (all Phase 02 suites + E acceptance suites incl. qa_cr003 AB-01 at 1.4.0) | pending Windows; Linux PASS |
| Storage upgrades / populated data | `test_storage_m0005`, `test_storage_m0006`, `test_storage_migrate` in phase03-build; storage subtree identical to QA #43 tree | pending Windows; reused QA #43 |
| Backend migrations / transactions | server-ci + qa-phase03-backend-validation on candidate | PASS |
| Desktop/backend integration | `test_api_transport` (real backend vs loopback server) | pending Windows; Linux PASS. End-to-end product wiring BLOCKED (OD-1/OD-8) |
| Workspace & brand isolation | `test_ui_workspace` (adapter), storage scope tests | pending Windows; product binding BLOCKED (OD-6) |
| Offline startup | phase03-build smoke (`--version`, startup report) | pending Windows |
| Core grants / transport invariants | `test_net_grants`, PH03 markers (N-7, N-11) | pending Windows |
| Native package trust restrictions | `test_pkg_native`, `test_pkg_host_cr`, `test_pkg_lifecycle` (R3) | pending Windows |
| N-12/N-13 originals + A04 targeted | phase03-native-a04 + phase03-native-remediation on `33d235a` | pending |
| Recovery behaviour | `test_app_n13`, `test_pkg_setaside_crash`, `test_app_recovery` (INT4) | Linux PASS; Windows pending |
| End-to-end sync / reconciliation | `test_storage_sync`, `test_api_reconcile` (component level) | component PASS reused; end-to-end BLOCKED (OD-1) |

Not rerun by instruction: broad component benchmarks, historical feasibility investigations.
