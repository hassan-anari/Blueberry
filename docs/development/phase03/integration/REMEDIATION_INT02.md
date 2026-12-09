# PH03-INT02 — finite remediation after independent combined acceptance (PR #61)

| Field | Value |
|---|---|
| Branch | `phase03/integration-candidate` (continued; Draft PR #55) |
| Start HEAD | `d9d12f0e58016af39d41163994aaa6e20c5571d1` (tested candidate `7ab4fbf`) |
| Independent QA | PR #61, head `650bc2e13c870b4f98004c84a41c4544b598b77e`, Windows run 48399946718 (read only; not modified) |
| Inputs read | qa/phase03/combined-integration/{REVIEW,FINDINGS,HANDOFF,MATRIX_R1_R11,MATRIX_OWNER_DECISIONS}.md @650bc2e; integration/{HANDOFF,TEST_EVIDENCE,CONTRACT_1_4_ADOPTION,PHASE03_CLOSURE_CHECKLIST,OD2_F1_DELTA}.md |
| Status | IN PROGRESS (see HANDOFF.md for the last verified checkpoint) |

The accepted combined foundation is not rebuilt. Every change below is scoped to one finding or obligation.

## R1 — Storage output correctness (F-INT-01) + ownership (F-INT-03)

**Defect (preserved evidence).** QA OD1-05 (`qa_int_storage_boundary.c` on PR #61, Linux + Windows run 48399946718):
`bbf_sync_quarantine_retry` returned a failure with `*applied = 1` after its transaction rolled back, with the error text
"constraint: not an error". The same pattern, confirmed here by test before the fix
(`int02/evidence/R1_f_int_01_before_fix_linux.log`, 10 failing checks):

| Out | Before (COMMIT failure / rollback) | Cause |
|---|---|---|
| `bbf_sync_quarantine_retry *applied` | 1 (statement fault), 2 (COMMIT fault) | count published before `bb_stg_wend` |
| quarantine error text | `constraint: not an error` | `sqlite3_errmsg` read after `sqlite3_finalize` of the cursor reset it |
| `bbf_sync_push_result out_state` | `unknown` on COMMIT failure | state written inside the transaction, not cleared when COMMIT failed |
| `bbf_sync_reconcile_result out_state` | `unknown` on COMMIT failure (malformed path and main path) | same |
| `bbf_purge_tombstoned_payloads *purged` | 3 on COMMIT failure | count published before `bb_stg_wend` |

**Fix.** `src/storage/bb_stg_sync.c`: each count/state is published only after `bb_stg_wend` returned `BBF_OK`, and is
cleared otherwise (rollback and COMMIT failure); the quarantine error is mapped before the cursor is finalized, so the
real cause is reported. `src/storage/bbf_storage_sync.c`: the four public wrappers additionally clear their outs when
`rc != BBF_OK` (defence in depth for the header promise "outs cleared on every path"). No behaviour, schema or ABI change.

**Regression.** `tests/storage/test_storage_m0006.c::test_f_int_01` (origin: QA OD1-05): statement fault mid quarantine
retry (OD1-05 verbatim semantics + error text), and a forced COMMIT failure (deferred temp foreign key violated by a temp
trigger inside the transaction) for quarantine retry, push result, reconcile result and tombstone purge, each at the
public `bbf_` and internal `bb_` layers, each followed by a no-fault control. After the fix:
`int02/evidence/R1_f_int_01_after_fix_linux.log` (243/243).

**F-INT-03 (ownership, no code change).** The integration-era storage additions of `da03137`
(`bb_approval_grant_ref` / `bb_approval_check_ref` in `src/storage/bb_stg_content.c`, `bbf_storage_sync.c` and its stub)
and the R1 fix above are C-STORAGE-owned code written by integration. C-STORAGE ownership acknowledgement is recorded in
`docs/development/phase03/agents/C-STORAGE/HANDOFF.md` (§ Integration-authored storage code) as an obligation for the
C-STORAGE owner to confirm; E-QA coverage of `da03137` is OD4-01…14 on PR #61.

## R2 — Online product reachability (OD-10, F-INT-02)
_pending_

## R3 — Coordinated O-OD2 amendment
_pending_

## R4 — Records integrity (F-INT-04, F-INT-05)
F-INT-05 (text): `include/bbf/bbf_storage_sync.h` (comment only), m0006 test comment, CONTRACT_1_4_ADOPTION.md OD-4 row —
distinguish UNBOUND legacy approvals (pre-schema-6: never pass `check_ref`) from counter grants on schema ≥ 6 (bound to
that revision's exact RevisionRef; pass while head, stale like any exact approval). Remaining R4 items: _pending_.

## R5 — Windows product E2E (G-WIN-E2E / F-INT-06)
_pending_
