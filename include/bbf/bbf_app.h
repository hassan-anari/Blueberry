/* Blueberry application composition root — the one place that wires core services, storage, packages and UI.
 * Used identically by the GUI entrypoint, the CLI and tests. Startup performs NO network access and installs nothing.
 *
 * Owner: A-CORE (src/app/). Contract v1.0.0.
 * Provenance: PR #9 include/bbf/bbf_app.h @ e078bf7 (single wiring point, offline startup report); settings moved to
 * bbf_settings.h; registry -> bbf_host.
 * G0 status: bbf_app_init succeeds in "skeleton" mode: it records build identity and reports every service as
 * NOT_IMPLEMENTED (bbf_app_service_status). It never claims a service is ready.
 */
#ifndef BBF_APP_H
#define BBF_APP_H
#include "bbf_core.h"
BBF_EXTERN_C_BEGIN

typedef enum bbf_service {
    BBF_SVC_PLATFORM = 0, BBF_SVC_LOG, BBF_SVC_JOBS, BBF_SVC_HOST, BBF_SVC_STORAGE, BBF_SVC_SETTINGS,
    BBF_SVC_PACKAGES, BBF_SVC_UI, BBF_SVC_COUNT
} bbf_service;

typedef struct bbf_app bbf_app;   /* opaque in Phase 02 (PR #9 exposed the struct) */

typedef struct bbf_app_config {
    uint32_t abi, size;           /* abi = 1 */
    const char *data_root;        /* NULL: portable flag / per-user default */
    int headless;                 /* 1: no window (CLI, tests) */
    int locale;                   /* bbf_locale, -1: from settings */
} bbf_app_config;

BBF_API bbf_app *bbf_app_init(const bbf_app_config *cfg, bbf_error *err);
BBF_API void bbf_app_shutdown(bbf_app *a);
BBF_API const char *bbf_app_service_name(int svc);
/* bbf_status of the service's initialisation (BBF_E_NOT_IMPLEMENTED at G0 for all but PLATFORM) */
BBF_API int bbf_app_service_status(bbf_app *a, int svc);
/* human-readable startup report (borrowed) */
BBF_API const char *bbf_app_startup_report(bbf_app *a);
/* GUI: runs the UI (B); returns BBF_E_NOT_IMPLEMENTED at G0 */
BBF_API int bbf_app_run(bbf_app *a, bbf_error *err);

BBF_EXTERN_C_END
#endif
