# [PH03][B] Interface requirements from B-UI (to A-CORE and C-STORAGE)

Status of each request: **OPEN** until the owning role lands it on an accepted branch. B does not edit
`include/bbf/**`, `src/app/**`, `src/storage/**` or the root CMake. Until a request lands, the UI shows the capability
as honestly unavailable (reason text, no fake success); the UI side is implemented against the exact shape below
through `src/ui/bb_workspace.h` (`bb_ws_service`), and tests drive it only through a LABELLED test adapter.

Verified on baseline `001b541`:
- `bbf_ui_context` (bbf_ui.h) exposes the open `workspace` handle and its `scope`, but **no operation** to list, create,
  open/switch or close workspaces, and the UI has no `bbf_app*` (`ctx.user` is opaque callback data, not a contract).
- `bbf_app_workspace_open/close` (bbf_app.h) exist and already quiesce the UI first — the right primitive, not reachable
  from the UI.
- `bbf_store_list_workspaces_json` / `bbf_store_create_workspace` need a `bbf_store_config` the UI does not hold.
- C has `bbf_brand_create` but **no brand listing / brand metadata read**.
- There is **no account, session or sync-state API** in any accepted header.

---

## REQ-B-A-01 — workspace operations in the UI context (A-CORE, additive, size-gated)

Add to `bbf_ui.h` (after `first_idle`; readers gate on `size`):

```c
typedef struct bbf_ui_workspace_ops {
    uint32_t abi, size;                 /* abi = 1 */
    void *user;                         /* first argument of every call */
    /* owned JSON: [ {"id","name","state":"ok"|"missing_database"|"unreadable"|"newer_schema",
     *                "kind":"local"|"online","account_id":null|"<id>"} ... ]  (bbf_store_list_workspaces_json + kind) */
    char *(*list_json)(void *user, bbf_error *err);
    int (*create)(void *user, const char *name, char out_workspace_id[37], bbf_error *err);   /* local only */
    /* bbf_app_workspace_open: quiesces the UI, opens, publishes the new context, persists "app.workspace" */
    int (*open)(void *user, const char *workspace_id, const char *brand_id /* NULL: default */, bbf_error *err);
    int (*close)(void *user, bbf_error *err);                                                  /* bbf_app_workspace_close */
    /* last persisted selection ("app.workspace" = "<ws>|<brand>"), "" when none; never opened implicitly */
    int (*last_selection)(void *user, char ws[37], char brand[37]);
} bbf_ui_workspace_ops;
/* in bbf_ui_context, additive: */
    const bbf_ui_workspace_ops *workspace_ops;   /* NULL: workspace management unavailable */
```

Threading: main thread only, called by the UI between frames, never while a UI service operation runs (the UI calls
`bb_ops_quiesce` first; `open` quiesces again). After `open/close` the root bumps `generation`.

## REQ-B-C-01 — brand listing and metadata (C-STORAGE, additive to bbf_storage_ext.h)

```c
/* owned: [ {"id","name","locale","created_at":"<RFC3339 UTC>"} ... ] ordered by created_at; brands of THIS workspace
 * only (no cross-workspace read). BBF_E_STATE for a closed handle. */
BBF_API char *bbf_brand_list_json(bbf_store *s, bbf_error *err);
BBF_API int bbf_brand_rename(bbf_store *s, const char *brand_id, const char *name, bbf_error *err);   /* optional */
```
and REQ-B-A-02 to expose them through the context (`bbf_ui_workspace_ops`, abi 1 size-gated):
```c
    char *(*brands_json)(void *user, bbf_error *err);                         /* brands of the OPEN workspace */
    int (*brand_create)(void *user, const char *name, const char *locale, char out_brand_id[37], bbf_error *err);
    /* switch brand inside the open workspace = open(ws, brand_id) (scope republished, pins reconciled) */
```

## REQ-B-A-03 — account, session and sync state (A-CORE; Phase 03 server contract v1 `auth/*`)

```c
typedef enum bbf_account_state { BBF_ACCT_UNAVAILABLE = 0, BBF_ACCT_SIGNED_OUT, BBF_ACCT_SIGNING_IN,
    BBF_ACCT_SIGNED_IN, BBF_ACCT_EXPIRED, BBF_ACCT_ERROR } bbf_account_state;
typedef struct bbf_ui_account_ops {
    uint32_t abi, size; void *user;
    int  (*state)(void *user);                                    /* bbf_account_state */
    /* owned JSON {"account_id","email","display_name","server":"<origin>"} or NULL when signed out */
    char *(*current_json)(void *user, bbf_error *err);
    /* asynchronous; result through state(): never blocks the UI thread; network only after the user's action */
    int  (*sign_in)(void *user, const char *email, const char *password /* wiped by callee */, bbf_error *err);
    int  (*register_account)(void *user, const char *email, const char *password, const char *invite, bbf_error *err);
    int  (*sign_out)(void *user, int keep_local_data, bbf_error *err);
    int  (*recover)(void *user, const char *email, bbf_error *err);
    /* per open workspace: owned JSON {"mode":"local"|"online","state":"local_only"|"idle"|"pending"|"syncing"|
     *   "conflict"|"paused"|"error","pending_ops":N,"conflicts":N,"last_sync":null|"<RFC3339>"} — from the outbox
     *   (bbf_outbox_list_json) and the sync engine; NEVER a synthetic "synced" */
    char *(*sync_json)(void *user, bbf_error *err);
} bbf_ui_account_ops;
    const bbf_ui_account_ops *account_ops;       /* NULL: account and sync unavailable in this build */
```
Rules the UI relies on: no automatic upload (sync starts only on the user's explicit action per workspace),
local workspaces stay usable signed out and offline, switching account closes online workspaces of the previous account
first (UI quiesced), and the password never crosses the context after the call.

## REQ-B-A-04 — composition (A-CORE)
- Fill `workspace_ops` from `bbf_app_workspace_*` + `bbf_store_list_workspaces_json/create_workspace(&a->scfg, …)`.
- Root CMake: no change needed by B in this PR (new UI sources are added in `src/ui/CMakeLists.txt`).
