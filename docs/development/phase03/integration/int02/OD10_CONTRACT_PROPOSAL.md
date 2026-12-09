# OD-10 — exact additive contract proposal (PH03-INT02 R2) — APPROVED FOR COORDINATED 1.5.0 ADOPTION

Status: **owner-approved for coordinated native 1.5.0 adoption (P03-D-24); version transition and combined acceptance pending.** Original implementation commit `1e19d69` isolates the interface addition, but QA02-F2 confirmed that rejecting it would also require conflict resolution in i18n and adjustment of test_e2e_ui. A simple drop/revert is not valid. Rejection is not scheduled. `BBF_CONTRACT_VERSION` remains 1.4.0 on INT02 until coordinated CR-002 1.5.0 adoption; no independent 1.4.1 bump.

## Why a public addition is needed
The OD-8 struct `bbf_ui_account_ops` (1.4.0) reaches sign-in / register / sign-out / recover / sync state. It has no
member for the user's explicit *verify e-mail*, *link this workspace*, *sync now*, *live updates* and *export my account*
actions, nor one truthful status document for connection / last server answer / live mode / export. The behaviour exists
and is E2E-validated in the composition (`bb_online_*`, internal); the UI may only use the public context (REQ-9, the
UI never links composition internals). No existing internal interface reaches the UI without a contract change.

Reachable WITHOUT this proposal (commit `9bd31ec`, no ABI change): server origin (AUTH-01 Server → setting `api.origin`),
create account (OD-8 `register_account`), close workspace and last-selection restore (OD-6 `close` / `last_selection`).

## Exact declaration (appended to `bbf_ui_account_ops` after `sync_json`, `include/bbf/bbf_ui.h`)
```c
    int (*verify_email)(void *user, const char *code, bbf_error *err);
    int (*link_workspace)(void *user, bbf_error *err);
    int (*sync_now)(void *user, bbf_error *err);
    int (*set_live)(void *user, int on, bbf_error *err);
    int (*export_start)(void *user, bbf_error *err);
    char *(*status_json)(void *user, bbf_error *err);
} bbf_ui_account_ops;
#define BBF_UI_ACCOUNT_OPS_V1_SIZE ((uint32_t)offsetof(bbf_ui_account_ops, verify_email))
```
Rules:
- **Additive and size-gated.** No existing member, order, prototype, status code or ABI number changes. A consumer reads
  the new members only when `BBF_STRUCT_HAS(o, bbf_ui_account_ops, status_json)`; a 1.4.0 root (size =
  `BBF_UI_ACCOUNT_OPS_V1_SIZE`) is accepted and the UI shows these actions as unavailable with the reason
  (`sync.online_unavailable`). A producer sets `size = sizeof` via `BBF_STRUCT_INIT_HEADER` (unchanged).
- **Main thread, user-initiated.** Each call is the user's explicit action and is the network authorisation; none runs at
  startup or on its own. `verify_email`, `link_workspace`, `sync_now`, `export_start` are asynchronous (result through
  `status_json` and the Job Center); `set_live(on=0)` stops the stream synchronously.
- **`status_json`** (owned, `bbf_free`):
  `{"server":{"origin","source":"setting"|"build"|"none","configured"},"account":{"state","last_error","request":"none"|"sent"|"accepted"|"refused","verify":...,"network"},"workspace":{"open","linked","other_account","linking","sync":<sync_json>|null},"live":{"mode":"disconnected"|"recovering"|"live"|"degraded","on",...},"export":{"state","job_id","path","sha256","size","error"}}`
  — every value is the engine's real state; never a synthetic success. Unknown keys are ignored by readers.
- Composition mapping (`src/app/bbf_app.c`): `bb_online_verify_email`, `bb_online_link`, `bb_online_sync_now`,
  `bb_online_stream_start/stop`, `bb_online_export_start`, `bb_online_status_json`. No second transport, no second sync
  engine: the same `bbf_api` client and storage sync engine as INT3.
- Stubs: unaffected (the UI ops are composition-provided; a stub build has no account ops).

## Evidence
- Native ABI fixture: `tools/contracts/native_abi_test.c` prints the struct (HDR); contracts-v1 validator PASS.
- UI: `test_ui_workspace` (fixtures) and `test_e2e_ui` (real composition + real backend, through the shell: link,
  sync now, live on/off, export verified, verification).
- Windows: `phase03-win-e2e` (same UI test over TLS/WinHTTP) — see REMEDIATION_INT02.md §R5.

## Owner decision — ODR-INT02-01 / P03-D-24
Adopt the six exact members above with native 1.5.0 in the combined CR-002 candidate. Add executable member-offset and prefix-size assertions (72 B old prefix, 120 B new table, 248 B context on x64), preserve size-gated unavailable behavior, coordinate version checks, and independently accept the final combined head. See #61 and #71. No merge or activation approval.
