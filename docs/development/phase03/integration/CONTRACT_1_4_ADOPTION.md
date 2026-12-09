# PH03-INT01 — coordinated native contract 1.4.0

Commit `33d235a8304f2c892e3d93d41e80bc7b477962ca` on `phase03/integration-candidate`. `BBF_CONTRACT_VERSION` 1.3.0 → **1.4.0**
in one commit together with every assertion that pinned 1.3.0, as required by PH03-CR-001 §version and CR-D123
§"1.4.0 version synchronisation".

## A. Adopted in 1.4.0 (owner approval on record)

| Item | Source / approval | Declarations (already in the accepted component headers) | Compatibility |
|---|---|---|---|
| PH03-CR-001 | `contracts/PH03-CR-001.md`; P03-D-03; QA #37 GO | `bbf_api.h` (client, SSE frame/tracker, recovery driver, `bbf_api_reconcile_decide`); `bbf_net_grant_acquire/release`, `bbf_net_revoke_all` in `bbf_net.h` | additive; `bbf_net_authorize(1/0)` = one implicit legacy grant (single callers unchanged) |
| N-7 | CR-001 | none (shutdown order: `bbf_net_revoke_all` first) | behaviour only |
| CR-D1 | `agents/D-PACKAGES/CR_PROPOSALS.md` (owner-approved); `contracts/PH03-CR-D123.md` | `bbf_pkg_diagnose_json`, `bbf_pkg_set_aside_registry(root, confirmation, …)`, `bbf_file_lock_acquire/unlock`, `bbf_paths_resolve`, `bbf_app_packages_diagnosis/diagnose_packages/set_aside` | additive |
| CR-D2 | same | `bbf_pkg_native_entry_ex`, `BBF_PKG_ENTRY_ENGINE`, `bbf_pkg_check_module_desc/check_cap_table/native_binding_json`; `bbf_trust_gate.verify_native_entry_ex/verify_descriptor/verify_table`, `BBF_TRUST_ENTRY_ENGINE`, `BBF_TRUST_GATE_V1_SIZE` | size-gated; v1-size gates accepted with legacy rules |
| CR-D3 | same | `bbf_pkg_active_ex`; `package_state` may return `BBF_CAP_BUSY` | additive |
| A03 additive | `agents/A-CORE/REMEDIATION_A03.md` "Shared integration notes"; QA #41 GO | `bbf_pkg_set_aside_resume` + `BBF_PKG_RESUME_COMPLETE/ROLLBACK`; `bbf_file_identity/rewind/load_path`, `bbf_path_identity`, `bbf_sqlite_peek` (+ info/enums), `bbf_rename_noreplace`, `bbf_dl_path` | additive |
| R3 behaviour change | CR-D123 §R3, REMEDIATION_A03 R3; QA #41 GO | `bbf_pkg_native_entry` (1.3.0 function) refuses signed engine packages with `BBF_E_INCOMPATIBLE` | behaviour change recorded; engines only via `_ex` + host verification |
| A04 | REMEDIATION_A04 | none public (`bbf__file_open_observer`, `bbf__path_size` internal) | — |

Unchanged: module ABI 1, core API 1, `bbf_trust_gate.abi` 1, `bbf_pkg_config.abi` 1, every existing struct layout,
prototype and status value; `contracts/v1` wire version (`blueberry.*` 1.0.0; backend P-1/P-2 is the F-owned
OpenAPI 1.1.0 job-scope delta already accepted with #32). Stubs (`bbf_*_stub.c`) and exports unchanged.

Files changed by the bump: `include/bbf/bbf_contract.h` (version + history entry), `tools/contracts/validate.py`
(native ABI = 1.4.0), `tests/acceptance/qa_cr003.c` AB-01, `tests/contract/test_status.c`,
`tools/contracts/native_abi_test.c`. `phase02-build.yml` (still greps `contract=1.3.0`) is unchanged and only triggers on
`phase02/**`; `phase03-build.yml` reads the header version.

## B. NOT adopted — owner decision required (material)

None of these has a recorded owner approval of the exact declarations. Nothing below is in the candidate.

| ID | Proposal | Exact proposed change | Compatibility | Unblocks |
|---|---|---|---|---|
| **OD-1 (S-1)** | Publish storage sync API | New A-owned `include/bbf/bbf_storage_sync.h` = 1:1 `bbf_` rename of `src/storage/bb_storage_sync.h` (CR-C-P03-01 §1.4: `bbf_entity_create/update/delete/get_json/list_json/history_json`, `bbf_autosave_*`, `bbf_workspace_rename/set_archived`, `bbf_brand_set_archived`, `bbf_brand_list_json`, `bbf_selection_set/restore`, `bbf_sync_state_json/link/pause/resume/account_check/logout/push_begin/push_result`, `bbf_outbox_ack_exact`, …); size-gated `bbf_rev_ref {abi,size,rev,sha256[65]}`, `bbf_pull_stats {abi,size,applied,unchanged,cached,quarantined}`; workspace scope = `brand_id ""` at schema ≥ 6. C adds size checks, exports, stubs, seed asserts. | additive; new header only | INT3 sync/outbox/revision reconciliation, brand listing |
| OD-2 (S-2) | F-1 outbox transitions in `contracts/v1/policy/state-machines.v1.json` | CR-C-P03-01 §2 JSON; one statement + one migration step in storage | wire-policy change (F) | strict state-machine parity (interim already live) |
| OD-3 (S-3) | SPEC §4.3 opaque op-id replacement key sentence | text only (F) | none | documentation parity |
| OD-4 (S-4) | RevisionRef approvals | `bbf_approval_grant_ref(sc, content_id, const bbf_rev_ref *ref, …)`, `bbf_approval_check_ref(…, bbf_rev_ref *out_bound)` | additive (needs OD-1 `bbf_rev_ref`) | "approvals on RevisionRef" gate |
| OD-5 (S-5) | D11-1 deletion-marker contract | CR-C-P03-01 §6 | not implemented by owner decision | whole-workspace deletion |
| **OD-6 (REQ-B-A-01/02)** | Workspace/brand ops in UI context | `bbf_ui_workspace_ops {abi,size,user,list_json,create,open,close,last_selection,brands_json,brand_create}`; `bbf_ui_context.workspace_ops` appended (size-gated) | additive; older UI reads nothing beyond size | workspace & brand UI, switching |
| OD-7 (REQ-B-C-01) | Brand listing | `bbf_brand_list_json` (identical to OD-1 entry) + optional `bbf_brand_rename` in `bbf_storage_ext.h` | additive | brand chooser (subsumed by OD-1 if OD-1 is approved) |
| **OD-8 (REQ-B-A-03)** | Account/session/sync in UI context | `bbf_account_state` enum + `bbf_ui_account_ops {abi,size,user,state,current_json,sign_in,register_account,sign_out,recover,sync_json}`; `bbf_ui_context.account_ops` appended | additive | AUTH-01/02, sync state, export download UI |
| **OD-9 (INT4)** | Registry recovery reachable from the UI | `bbf_ui_context` appended `const bbf_ui_recovery_ops *recovery_ops` with `{abi,size,user, char *(*diagnose_json)(user, err), int (*set_aside)(user, const char *confirmation, char **report, err), int (*resume)(user, const char *confirmation, int action /* BBF_PKG_RESUME_* */, char **report, err)}`; `bbf_app.h` adds `bbf_app_packages_resume(a, confirmation, action, report, err)` (composition counterpart of the approved `bbf_pkg_set_aside_resume`) | additive, size-gated | recovery dialog (B) |

Recommendation: approve OD-1, OD-6, OD-8, OD-9 into 1.4.0 as listed (all additive, size-gated, specified by the
owning roles); keep OD-2/OD-3 with F; OD-4 after OD-1; OD-5 stays out by decision. Until then 1.4.0 is closed as in A.

## C. Explicitly out of 1.4.0
PH03-CR-002 (interop, `bbf_interop_v1.h`, PCM source, ASR table) stays a separate CR, not enabled. No Phase 04/05/06
engine-specific amendment (agent, director, ASR, media, subtitle, semantic) is included; none of those branches is merged.
