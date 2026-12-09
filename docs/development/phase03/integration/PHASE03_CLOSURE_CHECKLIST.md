# Phase 03 — closure checklist (finite)

State as of candidate `33d235a8304f2c892e3d93d41e80bc7b477962ca` (+ docs). ✅ done · ⏳ running/pending · ⛔ gated · ☐ open.

## 1. Accepted component work (independent component acceptance on record)
- ✅ Core PH03-CR-001 / N-7 / N-11 — #36 `a8984d8`, QA #37 GO
- ✅ Storage m0005/m0006, sync storage, outbox, exact ACK — #34 `aa6727f`, QA #43 GO
- ✅ Native UI PH03-B01/B02 — #33 `bf29a61`, QA #47 GO
- ✅ Packages N-12 / N-13 — #35 `02a57d4`, GO (component)
- ✅ Native activation CR-D1..D3, A03, A04 — #38 `0b2b314` / exe `8b32db7`, QA #41 GO, run 48351956307
- ✅ Backend PH03-F01/F02 — #32 `0bf324d`, QA #40 GO

## 2. Integrated and tested behaviour (this candidate)
- ✅ History-preserving assembly, approved order, no duplicate Core/PM changes (INTEGRATION_SEQUENCE.md)
- ✅ `bb_stg_pkgreg.c` verbatim from #38; pre-open gate before every connection; A04 init lock/observer retained
- ✅ Reference tree `869f848` reproduced; storage/packages subtrees identical to it
- ✅ INT4 recovery controller, `test_app_recovery` Windows PASS
- ✅ Coordinated native contract 1.4.0 for owner-approved items (CONTRACT_1_4_ADOPTION.md §A)
- ✅ phase03-build Windows release 123/123, debug-asserts 123/123, stubs 60/60 on `6d9425b` (run 48362577015)
- ✅ contracts-v1, server-ci, qa-phase03-backend-validation, phase03-n13-script
- ✅ A04 targeted gates (run 48361246322, 6/6 jobs) (original suites 10 NOT reproduced, QA strict copy, delta D-1..D-4 ×6, create ×6, author suites, exe/PS parity) on the combined head
- ✅ phase03-native-remediation (A03 R1–R6 gates) on the combined head (run 48361253311)

## 3. Contract changes awaiting owner approval (nothing adopted)
- ⛔ OD-1 S-1 `bbf_storage_sync.h` · ⛔ OD-2 S-2 (F) · ⛔ OD-3 S-3 (F) · ⛔ OD-4 S-4 approvals on RevisionRef
- ⛔ OD-5 S-5 deletion marker (out by decision) · ⛔ OD-6 REQ-B-A-01/02 · ⛔ OD-7 REQ-B-C-01 · ⛔ OD-8 REQ-B-A-03 · ⛔ OD-9 recovery ops

## 4. Remaining implementation obligations (each names its gate)
| # | Obligation | Blocked operation | Gate |
|---|---|---|---|
| R-1 | Compose `bbf_api` client in `bbf_app` (origin from settings, offline default, grant from user action, `bbf_api_poll` on UI wakeup) | no consumer surface for account/sync | OD-8 |
| R-2 | Storage sync engine: push_begin → `bbf_api` → push_result / `bbf_outbox_ack_exact`; pull → `bbf_api_reconcile_decide` | storage API is storage-private (`bb_*`) | OD-1 |
| R-3 | Revision-aware reconciliation wiring (A boundary ↔ C outbox transitions) | as R-2 | OD-1 (+OD-2 for strict F-1 parity) |
| R-4 | Workspace/brand service integration + switching (quiesce, scope republish, grant release on account switch) | `bbf_ui_workspace_ops` absent | OD-6 (+OD-7/OD-1 for brands) |
| R-5 | Account/session UI (AUTH-01/02/03), sync state never synthetic | `bbf_ui_account_ops` absent | OD-8 |
| R-6 | Terminal `stream.reset` / 409 `snapshot_required` → recovery driver → UI state | driver accepted (`bbf_api_recovery_*`); no composed stream consumer | OD-1 + OD-8 |
| R-7 | Account export download with size/hash verification (`bbf_api` download verify, accepted) | no account surface | OD-8 |
| R-8 | Job Center: sync/export jobs with truthful cancel (`bbf_jobs_cancel_id`, outcome_unknown kept) | jobs come from R-2/R-7 | OD-1, OD-8 |
| R-9 | Recovery UI: re-diagnose (ΔO1), token from the shown diagnosis, BUSY→retry then re-diagnose (ΔO8), CONFLICT→re-diagnose, STATE, interrupted recovery complete/rollback, evidence kept | UI cannot reach composition recovery | OD-9 |
| R-10 | Approvals bound to RevisionRef in UI | — | OD-4 |
| R-11 | UI process singleton note in `bbf_ui.h` (CR-D123) | doc-only, B-owned header | B |

## 5. Final independent combined-head acceptance
- ☐ E-QA review of the exact candidate head after §2 is green (and again after any OD adoption).

## 6. Owner-profile validation
- ☐ Owner runs `blueberry --diagnose-packages` / `n13_profile_diagnose.ps1` (read-only) on the real profile. Not done here; no owner data touched.

## 7. PH03-CR-002
- ☐ Separate CR; not enabled; `bbf_interop.h` not added. Engine activation disabled; no engine package in any catalogue or trust store.

## 8. Production signing and trust
- ☐ DEC-009; production trust roots empty; no signing, release, deployment or provider call performed.
