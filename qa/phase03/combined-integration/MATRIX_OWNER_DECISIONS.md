# Owner-decision verification matrix — P03-D-09…P03-D-17 (2026-12-09)

IDs refer to the **second** block of DECISION_LOG.md (owner decisions on PR #55). The log also contains earlier entries
with the same IDs P03-D-05…P03-D-10 (F-INT-04).

| ID | OD | Decision | Implemented as (verified) | Commit | E-QA evidence | Verdict |
|---|---|---|---|---|---|---|
| P03-D-09 | OD-1 (S-1) | APPROVED as specified: `include/bbf/bbf_storage_sync.h` in 1.4.0 | 40 `BBF_API` functions = 1:1 `bbf_` renames of `bb_` (wrappers only delegate; nm set equality header/real/stub = 40/40/40); size-gated `bbf_rev_ref`/`bbf_pull_stats`; stub `BBF_E_NOT_IMPLEMENTED` | `da03137` | REVIEW §2; Q OD4-03/04/06; Q OD1-01 PASS; **Q OD1-05 FAIL** | **CONFORMS with one defect**: header promise "out-parameters cleared on EVERY path, failure included" not met for `quarantine_retry` (`*applied`) and, by code reading, `purge` (`*purged`) and `out_state` on a failed COMMIT → F-INT-01 (Low) |
| P03-D-10 | OD-6 | APPROVED: `bbf_ui_workspace_ops` | struct `{abi,size,user,list_json,create,open,close,last_selection,brands_json,brand_create}` appended to context; root `install_ops`; UI binds 5 of 7 ops (`close`, `last_selection` unbound) | `22eb96f` | CR; `test_ui_live_services` size gate; E2E steps 1, 6, 7, 17 | **CONFORMS** (contract); UI coverage partial → F-INT-02 |
| P03-D-11 | OD-8 | APPROVED: `bbf_ui_account_ops` | `bbf_account_state` + struct `{…,state,current_json,sign_in,register_account,sign_out,recover,sync_json}`; `account_ops` NULL unless the online service exists | `22eb96f` | E2E steps 1–5, 15–17; CR | **CONFORMS** (contract); `register_account` unbound in UI, no `api.origin` path → F-INT-02 |
| P03-D-12 | OD-9 | APPROVED: `bbf_ui_recovery_ops` + `bbf_app_packages_resume` | struct `{diagnose_json,set_aside,resume}`; public `bbf_app_packages_resume` (exported); UI recovery panel | `22eb96f` | `test_app_recovery` 62/0, `test_ui_live_services`, CR | **CONFORMS** |
| P03-D-13 | OD-4 | APPROVED after OD-1: exact RevisionRef identity (rev AND sha256) | `bbf_approval_grant_ref`/`check_ref`; new storage code `bb_approval_grant_ref/check_ref` | `da03137` | Q OD4-01…14 PASS; E2E step 9; mutation M2 killed | **CONFORMS**; header sentence on legacy approvals inaccurate → F-INT-05 (Low, doc) |
| P03-D-14 | OD-7 | brand listing via OD-1 `bbf_brand_list_json`; no `bbf_brand_rename` | `bbf_brand_list_json` present; `grep -r bbf_brand_rename include src` → none | `da03137` | CR, nm | **CONFORMS** |
| P03-D-15 | OD-2 | APPROVED F-1 semantics; coordinated amendment; interim preserved until ready | NOT switched; interim (blocked + `obsoleted_by_resolution`, proof-gated) unchanged; exact delta in `OD2_F1_DELTA.md` | — | E2E step 11; m0006 triggers; CR | **CONFORMS** (interim preserved); obligation O-OD2 open |
| P03-D-16 | OD-3 | APPROVED opaque idempotency-key clarification | `contracts/v1/SPEC.md` §4.3 one bullet; delta pin re-pinned for SPEC.md only; `contract_delta.py` docstring | `7ab4fbf` | diff vs #32 = 1 line; `contract_delta.py` OK; contracts-v1 48383683769, server-ci 48383683658 success | **CONFORMS** |
| P03-D-17 | OD-5 | DEFERRED; whole-workspace deletion not authorised | nothing implemented (no deletion markers in header or storage diff) | — | CR | **CONFORMS** |

Requested, not decided: **OD-10** (UI entry points). E-QA treats it as a legitimate product requirement and does not
waive it on the strength of passing composition operations (REVIEW §7).
