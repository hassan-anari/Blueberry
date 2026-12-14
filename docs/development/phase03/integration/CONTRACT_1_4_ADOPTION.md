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

## B. Owner decisions of 2026-12-09 (P03-D-22, P03-D-23, P03-D-11..17) — adopted into 1.4.0 where approved

| ID | Decision | Implemented as (exact) | Commit | Evidence |
|---|---|---|---|---|
| **OD-1 (S-1)** | APPROVED as specified | `include/bbf/bbf_storage_sync.h`: 1:1 `bbf_` renames of every `bb_` function of `src/storage/bb_storage_sync.h` (CR-C-P03-01 §1.4); size-gated `bbf_rev_ref {abi,size,rev,sha256[65]}` / `bbf_pull_stats {abi,size,applied,unchanged,cached,quarantined}` (abi≠1 or size<v1 → `BBF_E_ARG`, nothing written); outs cleared on every path; `src/storage/bbf_storage_sync.c` (real) + `bbf_storage_sync_stub.c` (`BBF_E_NOT_IMPLEMENTED`, NULL + err, outs cleared); seed asserts in `test_storage_seed` | `da03137` | `test_storage_m0006::test_public_od1_od4`, `test_storage_seed`, phase03-build stubs |
| **OD-4 (S-4)** | APPROVED after OD-1, exact RevisionRef identity | `bbf_approval_grant_ref(s, sc, content_id, const bbf_rev_ref *ref, approver, out_id, err)` — ref must equal the CURRENT entity head (rev AND sha256), else `BBF_E_CONFLICT`; tombstoned/purged → `BBF_E_STATE`; binding frozen (approval_binding). `bbf_approval_check_ref(…, bbf_rev_ref *out_bound, err)` — OK only when unrevoked, bound, and bound ref == head exactly; an unbound (pre-schema-6) approval never passes; a counter grant on schema ≥ 6 is bound to that revision's exact RevisionRef (F-INT-05) | `da03137` | m0006 suite (same rev number, other digest → stale), E2E step 9 (pulled revision → stale) |
| **OD-6 (REQ-B-A-01/02)** | APPROVED as specified | `bbf_ui_workspace_ops {abi,size,user,list_json,create,open,close,last_selection,brands_json,brand_create}`; `bbf_ui_context` appended `workspace_ops` (size-gated; `BBF_UI_CONTEXT_V1_SIZE` = the v1 prefix); root: `install_ops` in `bbf_app.c`; UI: `bb_workspace.c` live binding | `22eb96f` | `test_ui_live_services` (size gate: an older context reads nothing), E2E steps 1, 6, 7, 17 |
| **OD-7 (REQ-B-C-01)** | covered by OD-1; no rename API | brand listing = `bbf_brand_list_json`; `bbf_brand_rename` NOT introduced | — | — |
| **OD-8 (REQ-B-A-03)** | APPROVED as specified | `bbf_account_state` enum + `bbf_ui_account_ops {abi,size,user,state,current_json,sign_in,register_account,sign_out,recover,sync_json}`; `bbf_ui_context.account_ops`; root: `src/app/bbf_app_online.{h,c}` | `22eb96f` | E2E steps 1–5, 15–17; `test_ui_live_services` |
| **OD-9** | APPROVED as specified | `bbf_ui_recovery_ops {abi,size,user,diagnose_json,set_aside,resume}`; `bbf_ui_context.recovery_ops`; `bbf_app_packages_resume(a, confirmation, action, report, err)` (public); UI recovery panel in `bb_shell_packages.c` | `22eb96f` | `test_app_recovery` (real child), `test_ui_live_services` (BUSY/CONFLICT/rollback) |
| OD-2 (S-2) | APPROVED: F-1 transition semantics; coordinated amendment; interim kept | NOT switched: interim behaviour (blocked + `obsoleted_by_resolution`) preserved; exact coordinated delta in `OD2_F1_DELTA.md` | — | obligation O-OD2 (explicit) |
| OD-3 (S-3) | APPROVED: opaque idempotency-key clarification | `contracts/v1/SPEC.md` §4.3 bullet "Opaque keys (OD-3)"; `CONTRACT_DELTA_P1_P2.sha256` re-pinned for SPEC.md only; `contract_delta.py` docstring names OD-3 | this docs commit | contracts-v1 (validate.py 3892/0 locally), server-ci contract guard |
| OD-5 (S-5) | DEFERRED; whole-workspace deletion not authorised | nothing implemented | — | — |

ABI: no existing struct layout, prototype, status value, module ABI (1), core API (1) or `bbf_api` client ABI (1)
changes. New structs follow `{abi,size}`; `tools/contracts/native_abi_test.c` asserts their headers, the
`bbf_rev_ref` layout and the appended (never inserted) `bbf_ui_context` members. Stubs: every new storage function is
exported by the stub library and returns `BBF_E_NOT_IMPLEMENTED` with outs cleared (seed suite).

### B.1 Requested owner decision (new): OD-10 — UI entry points for the explicit online actions
The approved OD-8 struct has no operation for the user's explicit *link this workspace*, *sync now*, *live updates*
and *export my account* actions (REQ-B-A-03 itself requires "sync starts only on the user's explicit action per
workspace"; `WorkspaceLink` is "created only by explicit user action"). They are implemented and E2E-validated in the
composition (`bb_online_link`, `bb_online_sync_now`, `bb_online_stream_start/stop`, `bb_online_export_start/_json`,
internal), but no UI control can reach them without a contract addition. Proposed (additive, size-gated, appended to
`bbf_ui_account_ops` after `sync_json`): `int (*link_workspace)(user, err)`, `int (*sync_now)(user, err)`,
`int (*set_live)(user, int on, err)`, `int (*export_start)(user, err)`, `char *(*export_json)(user, err)`. Not adopted;
nothing in 1.4.0 depends on it. Until decided, an online workspace exists only through these composition calls.

## C. Explicitly out of 1.4.0
PH03-CR-002 (interop, `bbf_interop_v1.h`, PCM source, ASR table) stays a separate CR, not enabled. No Phase 04/05/06
engine-specific amendment (agent, director, ASR, media, subtitle, semantic) is included; none of those branches is merged.
