/* Package and update services as the UI consumes them (owner: B-UI, internal).
 *
 * The UI calls only the accepted public contracts (bbf_pkg.h, bbf_update.h, bbf_storage_ext.h v1.3.0). Each service
 * is a handle plus the contract functions bound to it; a NULL handle is "unavailable" and is shown as such, with the
 * reason, never as loading and never as an empty success. In the product the handles come from the composition root
 * through the live REQ-9 context (bbf_ui_services.context, bbf_ui.h), re-read on every access, so a workspace switch,
 * a workspace close or a registry restore is seen at once. Tests install LABELLED fixtures through bb_services_set
 * (never the product): the views show a "Test fixture" badge then.
 *
 * Nothing here implements package, storage or update functionality: every operation is the service's own call. */
#ifndef BB_SERVICES_H
#define BB_SERVICES_H
#include "bbf/bbf_core.h"
#include "bbf/bbf_module.h"   /* bbf_progress */
#include "bbf/bbf_ui.h"       /* bbf_ui_context (REQ-9) */

typedef struct bb_pkg_service {
    void *pm;                        /* bbf_pkgmgr*; NULL = unavailable */
    const char *why_key;             /* i18n key: why it is unavailable (NULL: generic) */
    int quarantined;                 /* CR-003 §6 step 1 failed: registry quarantined -> NO package pin of any kind */
    const char *fixture;             /* non-NULL: a labelled test fixture (badge text) */
    const char *project_id;          /* workspace project pins are taken for; NULL: no workspace open */
    char *(*list_json)(void *pm, bbf_error *err);                                          /* bbf_pkg_list_json */
    int (*plan)(void *pm, const char *id, const char *constraint, char **plan_json, bbf_error *err);
    int (*install)(void *pm, const char *id, const char *constraint, const bbf_progress *pr, bbf_error *err);
    int (*import_dir)(void *pm, const char *dir, const char *id, const char *version, const bbf_progress *pr, bbf_error *err);
    int (*pin)(void *pm, const char *project_id, const char *id, const char *version, bbf_error *err);   /* D: verified */
    int (*provider)(void *pm, const char *cap_id, char *package_id, size_t cap);
    /* pin reconciliation of the open workspace (after restore/import): input from bbf_pin_list_json */
    void *store;                     /* bbf_store* of the open workspace; NULL: none */
    char *(*pin_list_json)(void *store, bbf_error *err);
    int (*reconcile)(void *pm, const char *pin_list_json, char **report_json, bbf_error *err);   /* bbf_pkg_reconcile_pins */
    int (*pin_release)(void *store, const char *pin_id, bbf_error *err);
    /* PRV-R02 lifecycle (existing accepted bbf_pkg.h operations; long ones run on a job, serialised like the rest).
     * NULL in a fixture that does not offer them: the control is then not shown as available. */
    int (*remove)(void *pm, const char *id, const char *version, char *impact, size_t icap, bbf_error *err);   /* force 0 */
    int (*verify)(void *pm, const char *id, bbf_error *err);                                                 /* bbf_pkg_verify */
    int (*rollback)(void *pm, const char *id, bbf_error *err);                                               /* bbf_pkg_rollback */
    int (*trust_add)(void *pm, const char *key_id, const char *pub_hex, const char *allow, bbf_error *err);  /* pinned eng keys */
    char *(*catalog_json)(void *pm, bbf_error *err);   /* the shared verified catalogue as cached on this device (R03 fills it) */
} bb_pkg_service;

typedef struct bb_update_service {
    void *u;                         /* bbf_update*; NULL = unavailable */
    const char *why_key;
    const char *fixture;
    int (*state)(void *u);                                   /* bbf_update_state_get */
    char *(*status_json)(void *u);                           /* bbf_update_status_json (owned) */
    int (*check)(void *u, int force, int *found, bbf_error *err);   /* bbf_update_check: network, run on a job */
} bb_update_service;

/* the services the UI uses now (product: the live context; tests: fixtures). The returned struct is refreshed from the
 * context on every call: an operation that outlives the frame keeps its own copy (bb_shell_packages.c). */
const bb_pkg_service *bb_services_pkg(void);
const bb_update_service *bb_services_update(void);
void bb_services_set(const bb_pkg_service *pkg, const bb_update_service *upd);   /* tests only; NULL restores */
/* REQ-9: bbf_ui_new binds the root's live context (NULL: none, "not connected"); bbf_ui_free unbinds it */
void bb_services_bind(const bbf_ui_context *ctx);
/* the context's generation (0 without one): changes whenever the root replaced a handle or the workspace */
uint64_t bb_services_generation(void);
/* the bound live context (NULL: none); read on the UI thread only (bb_workspace.c reads the open workspace from it) */
const bbf_ui_context *bb_services_context(void);
/* cancel every UI service operation and wait (bounded) until none runs (bbf_ui_quiesce); BBF_E_BUSY when one still
 * runs after timeout_ms (it is kept). bb_shell_packages.c (native) / bb_shell_stub.c. */
int bb_ops_quiesce(int timeout_ms);

/* PRV-R02 / PRV-008: narrow registry-change notification shared by every package mutation path (central Package
 * Manager, Director / Subtitle kit installs, Semantic optional install/remove, and R01/R03/R04 paths). Call
 * bb_pkg_notify_changed after a registry mutation ATTEMPT ends (success, failure or cancel: a failed or cancelled
 * operation may still have changed state, and a re-read is cheap). Any thread; never blocks; no scan. Consumers compare
 * bb_pkg_registry_revision() with the value they last projected (once per frame is a 64-bit load) and re-read their
 * projection (registry list, feature availability) only when it changed. `origin` is a short static tag for
 * diagnostics ("central-import", "director-kit", ...). */
void bb_pkg_notify_changed(const char *origin);
uint64_t bb_pkg_registry_revision(void);
const char *bb_pkg_last_change_origin(void);   /* diagnostics/tests: the origin of the latest notification ("" none) */

/* small JSON readers over the services' owned documents (cJSON; unknown keys ignored, missing values reported) */
typedef struct bb_pkg_row {
    char id[96], version[48], state[32], kind[32], deps[192];   /* deps: "id range, id range" as the registry records them */
    int active, pins, loaded, versions;   /* loaded: the host reports it loaded (installed != active != loaded); versions: of this id */
    double disk_bytes;
} bb_pkg_row;
int bb_pkg_rows(const char *list_json, bb_pkg_row *out, int cap, int *verification_pending);   /* rows or < 0 */
typedef struct bb_pin_row { char pin_id[64], package_id[96], version[48], reason[32]; } bb_pin_row;
/* reconcile report: stale pins (offered for release) and verification_pending (never offered) kept apart */
int bb_pin_report(const char *report_json, bb_pin_row *stale, int scap, int *nstale, bb_pin_row *pending, int pcap,
                  int *npending, int *ok);
typedef struct bb_plan_item { char id[96], version[48], action[16]; double download_bytes, disk_bytes; } bb_plan_item;
int bb_plan_items(const char *plan_json, bb_plan_item *out, int cap, double *download, double *disk);
/* PRV-R02: catalogue entries of bbf_pkg_catalog_json ("packages":[{id, version, kind, state, download_bytes?}]); "stale" -> *stale */
typedef struct bb_cat_row { char id[96], version[48], kind[32], state[16]; double download_bytes; } bb_cat_row;   /* state: available|installed|active|incompatible */
int bb_cat_rows(const char *catalog_json, bb_cat_row *out, int cap, int *stale);   /* rows or < 0 */
#endif
