/* Blueberry UI contract — route registry and capability view model consumed by the composition root.
 *
 * Interface owner: A-CORE (this header). Implementation owner: B-UI (src/ui/). Contract v1.0.0.
 * Route IDs are the frozen design IDs (docs/design/navigation/NAVIGATION_ROUTING.json, SCREEN_INVENTORY.json):
 * 46 desktop archetypes + 11 overlay families. A route without an implementation is registered with state
 * BBF_ROUTE_NOT_IMPLEMENTED and renders an honest unavailable state — never prototype/mock data.
 * G0 status: BBF_E_NOT_IMPLEMENTED (seed stub in src/ui/). Thread: main.
 */
#ifndef BBF_UI_H
#define BBF_UI_H
#include "bbf_core.h"
#include "bbf_caps.h"
BBF_EXTERN_C_BEGIN

typedef struct bbf_ui bbf_ui;
#include "bbf_settings.h"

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

typedef struct bbf_ui_services {
    uint32_t abi, size;             /* abi = 1 */
    bbf_host *host;                 /* capability states (bbf_caps.h) */
    bbf_settings *settings;         /* appearance persistence */
    void *jobs;                     /* bbf_jobs* (job center) */
} bbf_ui_services;

BBF_API bbf_ui *bbf_ui_new(const bbf_ui_services *svc, bbf_error *err);
BBF_API void bbf_ui_free(bbf_ui *ui);
BBF_API int bbf_ui_route_count(bbf_ui *ui);
BBF_API int bbf_ui_route_get(bbf_ui *ui, int index, bbf_route_info *out);
BBF_API int bbf_ui_navigate(bbf_ui *ui, const char *route_id, bbf_error *err);
/* runs the native window message loop until the window closes; returns process exit status */
BBF_API int bbf_ui_run(bbf_ui *ui, bbf_error *err);

BBF_EXTERN_C_END
#endif
