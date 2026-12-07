/* GENERATED G0 SEED STUB for bbf/bbf_ui.h by tools/ci/gen_stubs.py (A-CORE bootstrap).
 * Every function reports BBF_E_NOT_IMPLEMENTED (never success). Ownership passes to the implementation owner
 * at G0 GO (docs/development/phase02/OWNERSHIP.md); replace this file with the real implementation. */
#include "bbf/bbf_ui.h"

bbf_ui * bbf_ui_new(const bbf_ui_services *svc, bbf_error *err) {
    (void)svc;
    (void)err;
    bbf_err(err, BBF_E_NOT_IMPLEMENTED, "ui", "bbf_ui_new is not implemented in G0");
    return NULL;
}

void bbf_ui_free(bbf_ui *ui) {
    (void)ui;
}

int bbf_ui_route_count(bbf_ui *ui) {
    (void)ui;
    if (!ui) return BBF_E_ARG;
    return BBF_E_NOT_IMPLEMENTED;
}

int bbf_ui_route_get(bbf_ui *ui, int index, bbf_route_info *out) {
    (void)ui;
    (void)index;
    (void)out;
    if (!ui) return BBF_E_ARG;
    return BBF_E_NOT_IMPLEMENTED;
}

int bbf_ui_navigate(bbf_ui *ui, const char *route_id, bbf_error *err) {
    (void)ui;
    (void)route_id;
    (void)err;
    if (!ui) return bbf_err(err, BBF_E_ARG, "ui", "NULL handle");
    return bbf_err(err, BBF_E_NOT_IMPLEMENTED, "ui", "bbf_ui_navigate is not implemented in G0");
}

int bbf_ui_run(bbf_ui *ui, bbf_error *err) {
    (void)ui;
    (void)err;
    if (!ui) return bbf_err(err, BBF_E_ARG, "ui", "NULL handle");
    return bbf_err(err, BBF_E_NOT_IMPLEMENTED, "ui", "bbf_ui_run is not implemented in G0");
}

