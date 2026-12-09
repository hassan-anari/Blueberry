# PH03-INT02 — acceptance matrix delta (findings, obligations, owner decisions)

Integration-side update of the PR #61 matrices (`MATRIX_R1_R11.md`, `MATRIX_OWNER_DECISIONS.md` on the QA branch, which
is NOT modified). Only rows that PH03-INT02 changes are listed; every other row stands as E-QA recorded it on `7ab4fbf`.
Final CI run IDs and the tested SHA: HANDOFF.md / the PR #55 comment.

## Findings (FINDINGS.md @650bc2e)
| Finding | QA status | INT02 status | Evidence |
|---|---|---|---|
| F-INT-01 outs on failure (OD1-05) | FAIL | **FIXED** (storage + wrappers; COMMIT failure covered) | test_storage_m0006::test_f_int_01 (before: 10 fails; after 243/243); QA copy 20/20 |
| F-INT-02 online reachability | Medium | **FIXED** (non-ABI part bound; OD-10 part pending owner adoption ODR-INT02-01) | REMEDIATION §R2; test_e2e_ui (Linux real backend; Windows TLS) |
| F-INT-03 storage ownership | Low | **ACKNOWLEDGED** — obligation on C-STORAGE (ODR-INT02-06) | agents/C-STORAGE/HANDOFF.md |
| F-INT-04 duplicate decision IDs | Low | **FIXED** (P03-D-18…23) | DECISION_LOG.md identity note |
| F-INT-05 header vs behaviour | Low | **FIXED** (text) | bbf_storage_sync.h, m0006 comment, CONTRACT_1_4_ADOPTION.md |
| F-INT-06 Windows product E2E | Medium (gate) | see §G-WIN-E2E | REMEDIATION §R5 |
| F-INT-07 harness proxy env | Info | unchanged (workflows set NO_PROXY) | — |
| F-INT-08 JuiceFS st_nlink | Info | unchanged (reproduced locally: test_file F-26 only, sandbox FS) | ctest local |

## Obligations
| Item | Before | After INT02 |
|---|---|---|
| O-OD2 coordinated F-1 amendment | OPEN | **APPLIED** (F policy + pin + parity, C m0007 + statement, tests); E-QA delta review pending |
| OD-10 UI entry points | REQUESTED | **IMPLEMENTED as isolated proposal** (`1e19d69`), adoption = ODR-INT02-01 |
| R-10 approval UI route | no route | **ODR-INT02-03** (proposed deferral to Phase 04; not approved) |
| OD-5 deletion | DEFERRED | DEFERRED (unchanged) |
| Server origin (F-INT-02) | none | mechanism implemented; policy = ODR-INT02-02 |
| G-WIN-E2E | NOT RUN | phase03-win-e2e (see REMEDIATION §R5 for the exact result) |

## Regression expectations that changed (explained, not weakened)
| Check | Change | Why |
|---|---|---|
| test_storage_m0006 | pinned to schema 6 | it is the interim (schema 6) evidence; m0007 has its own suite |
| test_storage_sync (merge resolution) | obsolete op asserted `failed` | O-OD2 amendment |
| test_storage_m0005 (future version) | uses 99 instead of 7 | 7 now exists |
| test_storage_contract (fixture reset) | exact-ACK marking instead of raw `pending→failed` | the m0007 edge guard refuses raw `pending→failed` |
| test_ui_workspace | unchanged; mode segment labels renamed | the submit buttons keep their names |
| E-QA `test_qa_contract_compat::test_delta_is_exactly_the_pinned_files` | FAILS (1/50) | hard-coded delta set; the approved amendment adds 2 files; E-owned (ODR-INT02-07) |
