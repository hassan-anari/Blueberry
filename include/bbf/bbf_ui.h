/* Blueberry UI contract — route registry and capability view model consumed by the composition root.
 *
 * Interface owner: A-CORE (this header). Implementation owner: B-UI (src/ui/). Contract v1.0.0; REQ-9 additive
 * service binding (Phase 02 final composition, see contracts/CR-004.md).
 * Route IDs are the frozen design IDs (docs/design/navigation/NAVIGATION_ROUTING.json, SCREEN_INVENTORY.json):
 * 46 desktop archetypes + 11 overlay families. A route without an implementation is registered with state
 * BBF_ROUTE_NOT_IMPLEMENTED and renders an honest unavailable state — never prototype/mock data.
 * Route paths (bbf_route_info.route, bbf_ui_navigate) have no leading slash ("settings/general"). The persisted
 * setting "ui.route" (bbf_settings) is the canonical stored form and ALWAYS carries the leading slash:
 * "bb-route/1|<locale>|/<path>" (C's settings store validates it); readers also accept the legacy form without slash.
 * Thread: main. */
#ifndef BBF_UI_H
#define BBF_UI_H
#include "bbf_core.h"
#include "bbf_caps.h"
#include <stddef.h>
BBF_EXTERN_C_BEGIN

typedef struct bbf_ui bbf_ui;
struct bbf_ui_workspace_ops;
struct bbf_ui_account_ops;
struct bbf_ui_recovery_ops;
#include "bbf_settings.h"
#include "bbf_pkg.h"
#include "bbf_storage.h"
#include "bbf_update.h"

typedef enum bbf_route_state {
    BBF_ROUTE_NOT_IMPLEMENTED = 0,  /* placeholder page with explicit "not available in this version" */
    BBF_ROUTE_AVAILABLE = 1,
    BBF_ROUTE_NEEDS_CAPABILITY = 2, /* offers install of the missing optional capability (OV-05) */
    BBF_ROUTE_DISABLED = 3          /* V2/future (labelled, no executable or assets shipped) */
} bbf_route_state;

typedef struct bbf_route_info {
    uint32_t abi, size;             /* abi = 1 */
    char id[24];                    /* "OV-01", "SET-01", "HOME-01" */
    char route[96];                 /* "settings/general" */
    char required_cap[64];          /* "" when none */
    int state;                      /* bbf_route_state */
} bbf_route_info;

/* REQ-9: the live service context the composition root owns and the UI reads. It is NOT copied: the UI keeps the
 * pointer and re-reads it on the UI (main) thread whenever it uses a service, so a workspace switch, a workspace close
 * or a registry restore is seen at once. Only the composition root writes it, only on the main thread, and only while
 * no UI operation uses the handles it replaces (bbf_ui_quiesce first). Every handle may be NULL: the UI then shows the
 * service as unavailable with the reason from its *_status, never as loading and never as an empty success. */
typedef struct bbf_ui_context {
    uint32_t abi, size;             /* abi = 1 */
    uint64_t generation;            /* incremented by the root on every change below; the UI re-reads on change */
    bbf_pkgmgr *pkgmgr;             /* package manager, storage-bound (CR-003 §6 step 3); NULL: unavailable */
    int pkgmgr_status;              /* bbf status explaining a NULL pkgmgr (BBF_OK when present) */
    int registry_quarantined;       /* 1: CR-003 §6 step 1/2 quarantine: no package pin of any kind (CR3-04) */
    int registry_status;            /* status of the recovery / registry binding step (BBF_OK when not quarantined) */
    bbf_update *update;             /* update manager (opened only with a pkgmgr); NULL: unavailable */
    int update_status;              /* bbf status explaining a NULL update manager */
    bbf_store *workspace;           /* the open workspace; NULL: none open (pins hidden, nothing reconciled) */
    bbf_scope scope;                /* scope pins are taken in (workspace + brand), valid with workspace */
    char project_id[64];            /* holder id pins are taken for: the workspace id (holder_kind "workspace"; Phase 02
                                     * has no project entity); "" with no workspace */
    void *user;                     /* first argument of the callbacks below */
    /* called once by the UI on the main thread after its first usable idle frame (trial health, CR-003 §6 step 8) */
    void (*first_idle)(void *user);
    /* ---- 1.4.0 additive (owner decisions OD-6, OD-8, OD-9; P03-D-23, P03-D-11..12). Read only when size covers the member
     * (BBF_STRUCT_HAS); an older root's context simply has none. Each pointer may be NULL: unavailable in this run. */
    const struct bbf_ui_workspace_ops *workspace_ops;
    const struct bbf_ui_account_ops *account_ops;
    const struct bbf_ui_recovery_ops *recovery_ops;
} bbf_ui_context;
#define BBF_UI_CONTEXT_V1_SIZE ((uint32_t)offsetof(bbf_ui_context, workspace_ops))

/* OD-6 (REQ-B-A-01/02): workspace and brand operations of the composition root. Main thread, between UI frames, never
 * while a UI service operation runs. After open/close the root bumps generation. Owned JSON is freed with bbf_free. */
typedef struct bbf_ui_workspace_ops {
    uint32_t abi, size;             /* abi = 1 */
    void *user;                     /* first argument of every call */
    /* [ {"id","name","state":"ok"|"missing_database"|"unreadable"|"newer_schema","kind":"local"|"online",
     *    "account_id":null|"<id>"} ... ] */
    char *(*list_json)(void *user, bbf_error *err);
    int (*create)(void *user, const char *name, char out_workspace_id[37], bbf_error *err);   /* local only */
    /* bbf_app_workspace_open: quiesces the UI, opens, publishes the new context, persists the selection */
    int (*open)(void *user, const char *workspace_id, const char *brand_id /* NULL: default */, bbf_error *err);
    int (*close)(void *user, bbf_error *err);
    /* last persisted selection, "" when none; never opened implicitly */
    int (*last_selection)(void *user, char ws[37], char brand[37]);
    /* brands of the OPEN workspace: [ {"id","name","locale","archived","deleted","rev","sha256"} ... ]
     * (bbf_brand_list_json); switching brand = open(ws, brand_id) */
    char *(*brands_json)(void *user, bbf_error *err);
    int (*brand_create)(void *user, const char *name, const char *locale, char out_brand_id[37], bbf_error *err);
} bbf_ui_workspace_ops;

/* OD-8 (REQ-B-A-03): account, session and sync state. Main thread. Network only after the user's action (sign_in,
 * register_account, recover); local workspaces stay usable signed out and offline; no automatic upload; switching
 * account closes the previous account's online workspace first (UI quiesced) and releases the network grant. */
typedef enum bbf_account_state {
    BBF_ACCT_UNAVAILABLE = 0, BBF_ACCT_SIGNED_OUT, BBF_ACCT_SIGNING_IN, BBF_ACCT_SIGNED_IN, BBF_ACCT_EXPIRED, BBF_ACCT_ERROR
} bbf_account_state;
typedef struct bbf_ui_account_ops {
    uint32_t abi, size;             /* abi = 1 */
    void *user;
    int (*state)(void *user);       /* bbf_account_state */
    /* {"account_id","email","display_name","server":"<origin>"} or NULL when signed out */
    char *(*current_json)(void *user, bbf_error *err);
    /* asynchronous (result through state()); never blocks the UI thread; the password is wiped by the callee and never
     * kept after the call */
    int (*sign_in)(void *user, const char *email, const char *password, bbf_error *err);
    int (*register_account)(void *user, const char *email, const char *password, const char *invite, bbf_error *err);
    int (*sign_out)(void *user, int keep_local_data, bbf_error *err);
    int (*recover)(void *user, const char *email, bbf_error *err);
    /* per OPEN workspace: {"mode":"local"|"online","state":"local_only"|"idle"|"pending"|"syncing"|"conflict"|"paused"|
     * "error","pending_ops":N,"conflicts":N,"last_sync":null|"<RFC3339>"} from the outbox and the sync engine; NEVER a
     * synthetic "synced" */
    char *(*sync_json)(void *user, bbf_error *err);
    /* ---- OD-10 (native contract 1.5.0; proposed by PH03-INT02 R2, adopted by P03-D-24 in the single coordinated 1.5.0
     * step; additive, size-gated; docs/development/phase03/integration/int02/OD10_CONTRACT_PROPOSAL.md). Read only when size covers status_json
     * (BBF_STRUCT_HAS); an older root has none and the UI shows these actions as unavailable. Main thread. Each call is
     * the user's explicit action (it is the network authorisation); nothing here runs at startup or on its own.
     * verify_email: redeems the e-mail verification code (async; answer in status_json account.verify).
     * link_workspace: links the OPEN local workspace to the signed-in account (async; never another account's).
     * sync_now: one sync round of the OPEN linked workspace (async; Job Center entry with its real outcome).
     * set_live: explicit live updates of the OPEN linked workspace (scope stream with recovery); on = 0 stops it.
     * export_start: requests the account export; the verified download lands in <data>/exports (Job Center entry).
     * status_json: one truthful document {"server":{"origin","source":"setting"|"build"|"none","configured"},
     *   "account":{"state","last_error","request","verify","network"},"workspace":{"open","linked","other_account",
     *   "linking","sync":<sync_json>|null},"live":{"mode","on",...},"export":{"state",...}}; never a synthetic success. */
    int (*verify_email)(void *user, const char *code, bbf_error *err);
    int (*link_workspace)(void *user, bbf_error *err);
    int (*sync_now)(void *user, bbf_error *err);
    int (*set_live)(void *user, int on, bbf_error *err);
    int (*export_start)(void *user, bbf_error *err);
    char *(*status_json)(void *user, bbf_error *err);
} bbf_ui_account_ops;
/* size of the 1.4.0 (OD-8) layout; every size >= this is accepted, the OD-10 members are read only when size covers them */
#define BBF_UI_ACCOUNT_OPS_V1_SIZE ((uint32_t)offsetof(bbf_ui_account_ops, verify_email))

/* OD-9: package-registry recovery reachable from the UI (composition counterpart of bbf_app_packages_set_aside /
 * bbf_app_packages_resume). Main thread. diagnose_json always re-diagnoses (never a cached result); confirmation is the
 * token of the diagnosis the user was shown; nothing destructive happens without it. */
typedef struct bbf_ui_recovery_ops {
    uint32_t abi, size;             /* abi = 1 */
    void *user;
    char *(*diagnose_json)(void *user, bbf_error *err);
    int (*set_aside)(void *user, const char *confirmation, char **report, bbf_error *err);
    int (*resume)(void *user, const char *confirmation, int action /* BBF_PKG_RESUME_* */, char **report, bbf_error *err);
} bbf_ui_recovery_ops;

typedef struct bbf_ui_services {
    uint32_t abi, size;             /* abi = 1; size = BBF_UI_SERVICES_V1_SIZE (older callers) or sizeof */
    bbf_host *host;                 /* capability states (bbf_caps.h) */
    bbf_settings *settings;         /* appearance persistence */
    void *jobs;                     /* bbf_jobs* (job center); non-NULL whenever context->pkgmgr or ->update is */
    /* ---- REQ-9 (additive): read only when size covers it; older callers simply have no context */
    const bbf_ui_context *context;  /* borrowed, app-owned, must outlive the bbf_ui; NULL: no live services */
} bbf_ui_services;
/* size of the v1 struct (host, settings, jobs): every size >= this is accepted, fields beyond size are never read */
#define BBF_UI_SERVICES_V1_SIZE ((uint32_t)offsetof(bbf_ui_services, context))

/* Process singleton (CR-D123, R-11): at most ONE bbf_ui exists per process (src/ui/bb_services.c keeps process-global
 * binding and serialiser state). A second bbf_ui_new before bbf_ui_free of the first is unsupported. Documentation of
 * existing behaviour; no layout or prototype changes. */
BBF_API bbf_ui *bbf_ui_new(const bbf_ui_services *svc, bbf_error *err);
BBF_API void bbf_ui_free(bbf_ui *ui);
BBF_API int bbf_ui_route_count(bbf_ui *ui);
BBF_API int bbf_ui_route_get(bbf_ui *ui, int index, bbf_route_info *out);
BBF_API int bbf_ui_navigate(bbf_ui *ui, const char *route_id, bbf_error *err);
/* runs the native window message loop until the window closes; returns process exit status */
BBF_API int bbf_ui_run(bbf_ui *ui, bbf_error *err);
/* REQ-9: cancels every UI-started service operation and waits (bounded, timeout_ms) until none runs, so the root may
 * replace or close the handles in the context. BBF_OK: nothing of the UI uses a service handle now; BBF_E_BUSY: an
 * operation did not finish in time (it keeps running; the root must not close the handles it uses). Main thread.
 * NULL ui: BBF_OK (nothing to quiesce). */
BBF_API int bbf_ui_quiesce(bbf_ui *ui, int timeout_ms);

BBF_EXTERN_C_END
#endif
