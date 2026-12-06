/* Application context: the one place that wires the core services together (used by the CUI shell, the CLI and
 * the tests, so all three start the same way). Startup performs NO network access. */
#ifndef BBF_APP_H
#define BBF_APP_H
#include "bbf_core.h"
#include "bbf_pkg.h"
#include "bbf_registry.h"
#include "bbf_project.h"
#include "bbf_sync.h"
#ifdef __cplusplus
extern "C" {
#endif

typedef struct bbf_app {
    bbf_paths paths;
    bbf_pkgmgr *pm;
    bbf_jobs *jobs;
    bbf_registry *reg;
    bbf_ws *ws;                 /* open workspace (may be NULL) */
    bbf_scope scope;            /* current brand */
    char settings_path[1100];
    double startup_ms;
    char startup_report[2048];
} bbf_app;

/* data_root NULL: portable flag / per-user default. Declares the known modules (installed or not). */
int bbf_app_init(bbf_app *a, const char *data_root, bbf_error *err);
void bbf_app_shutdown(bbf_app *a);
/* settings: small JSON in user/settings.json (atomic writes) */
char *bbf_setting_get(bbf_app *a, const char *key, const char *def);   /* caller frees */
int bbf_setting_set(bbf_app *a, const char *key, const char *value);
/* open (or create on first run) the default workspace + brands used by the lab */
int bbf_app_open_default_workspace(bbf_app *a, bbf_error *err);

extern const bbf_module_desc BBF_TEMPLATES_DESC;
void bbf_templates_bind(bbf_pkgmgr *pm);

#ifdef __cplusplus
}
#endif
#endif
