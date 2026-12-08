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
} bbf_ui_context;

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
