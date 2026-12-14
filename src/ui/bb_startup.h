/* PRV-R01 (PRV-001, PRV-011): startup gate and mandatory workspace entry. Composition-internal: NOT a public native ABI.
 *
 * The composition root (src/app/bbf_app.c) publishes one bb_startup_host; the shell reads it on the UI (main) thread,
 * exactly like bb_agent_host (src/ui/agent/bb_agent_host.h). No bbf_ui_context member is added and no header under
 * include/bbf changes, so the public native ABI is untouched. A shell with no published host (headless fixtures, the
 * stub shell) behaves exactly as before.
 *
 * Startup gate (PRV-001):
 *  - health() reports whether every CRITICAL service is usable: data roots, jobs, host, storage, settings and the
 *    package registry. A missing optional package, offline operation and an unavailable update/remote service are
 *    NOT blockers (the update service is never critical here).
 *  - while blocked the shell shows only the dedicated recovery screen (no normal shell, no workspace entry);
 *  - every registry change goes through the EXISTING recovery controller (fresh read-only diagnosis, the token of the
 *    diagnosis shown, the user's explicit confirmation, rename-only set-aside / complete / roll back); nothing is
 *    deleted and the originals stay beside RECOVERY.json;
 *  - recheck() reopens what can be reopened in this run (a registry that was busy, or the package manager after the
 *    data changed) and the gate asks health() again before normal entry. Exit is always offered.
 *
 * Workspace entry (PRV-011), only after a healthy gate:
 *  - no valid workspace -> setup (workspace name AND an explicit initial Brand name; no automatic "Default" brand);
 *  - one valid workspace -> opened (its last-used / default / only brand; none -> initial Brand setup);
 *  - several -> the last successfully used valid workspace and Brand; an invalid last context -> chooser.
 *  Local use never needs an account. Main thread only. */
#ifndef BB_STARTUP_H
#define BB_STARTUP_H
#include "bbf/bbf_core.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
    BB_SU_OK = 0,              /* every critical service usable */
    BB_SU_DATA_ROOT,           /* the data roots could not be resolved / created */
    BB_SU_SERVICE,             /* jobs, host, storage or settings did not start (service names it) */
    BB_SU_REGISTRY,            /* the package registry did not open: the diagnosis says why and what is offered */
    BB_SU_REGISTRY_BUSY,       /* another process holds the registry: retry */
    BB_SU_REGISTRY_INCOMPATIBLE, /* newer registry schema: needs the newer Blueberry; set-aside is not offered */
    BB_SU_REGISTRY_UPDATE      /* an interrupted updater restore quarantined the registry in this run */
};

typedef struct bb_startup_health {
    int reason;                /* BB_SU_* */
    int status;                /* bbf status of the failing step (BBF_OK when healthy) */
    char service[16];          /* failing service name ("" healthy) */
} bb_startup_health;

typedef struct bb_startup_host {
    void *user;
    int (*health)(void *user, bb_startup_health *out);                      /* 1 healthy, 0 blocked */
    /* registry recovery: the existing controller (fresh diagnosis; token + explicit confirmation; rename-only) */
    char *(*diagnose_json)(void *user, bbf_error *err);
    int (*set_aside)(void *user, const char *confirmation, char **report_json, bbf_error *err);
    int (*resume)(void *user, const char *confirmation, int action, char **report_json, bbf_error *err);
    int (*recheck)(void *user, bbf_error *err);                             /* reopen what this run can reopen */
    /* workspace entry */
    char *(*brands_json_of)(void *user, const char *ws_id, bbf_error *err); /* brands of a (not necessarily open) workspace */
    /* BBF_OK + brand_out: the brand to open (preferred if valid, else the workspace default, else the only one);
     * BBF_E_STATE: the workspace has no brand yet (initial Brand setup); BBF_E_CONFLICT: several brands and none
     * preferred or default (choice); other: the workspace cannot be opened */
    int (*resolve_brand)(void *user, const char *ws_id, const char *preferred, char brand_out[37], bbf_error *err);
    /* creates a local workspace with its explicit initial Brand (made its default); the shell then opens it through
     * the workspace operations. Recoverable: when the workspace was
     * created but its brand was not, ws_out is set and the workspace is offered for initial Brand setup next. */
    int (*create_initial)(void *user, const char *ws_name, const char *brand_name, const char *brand_locale,
                          char ws_out[37], char brand_out[37], bbf_error *err);
    /* the initial Brand of an existing workspace that has none (legacy / interrupted creation); the shell opens it */
    int (*add_initial_brand)(void *user, const char *ws_id, const char *brand_name, const char *brand_locale,
                             char brand_out[37], bbf_error *err);
} bb_startup_host;

/* composition root, main thread; NULL withdraws */
void bb_startup_host_publish(const bb_startup_host *h);
const bb_startup_host *bb_startup_host_get(void);
uint64_t bb_startup_host_generation(void);       /* bumped on every publish: the shell restarts its gate */

/* pure entry decision (tests: tests/ui/test_ui_startup.c) */
enum { BB_SU_ENTRY_SETUP = 0, BB_SU_ENTRY_OPEN_ONLY, BB_SU_ENTRY_RESTORE_LAST, BB_SU_ENTRY_CHOOSER };
/* valid_ids: the valid workspaces; last_ws: the last successfully used workspace ("" none). *target: index of the
 * workspace to open (OPEN_ONLY / RESTORE_LAST), -1 otherwise. */
int bb_su_entry_decide(const char (*valid_ids)[37], int nvalid, const char *last_ws, int *target);

#ifdef __cplusplus
}
#endif
#endif
