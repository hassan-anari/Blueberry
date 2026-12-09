/* bbf_ui.h contract implementation (interface owner A-CORE, implementation owner B-UI). Replaces the G0 seed stub.
 *
 * A build without the native backend (BB_UI_NATIVE=OFF, i.e. BB_FETCH_DEPS=OFF: CUI is not available) cannot open a
 * window, so bbf_ui_new reports BBF_E_NOT_IMPLEMENTED with that reason — never a fake success. The portable core
 * (registry, theme, catalogs) is still compiled and tested through the B-internal API in such builds.
 * With BB_UI_NATIVE=ON the shell in bb_shell.c owns the window and the message loop. */
#include "bb_ui_state.h"
#include "bb_shell.h"
#include "bb_services.h"
#include <string.h>

struct bbf_ui {
    bb_ui_state st;
    bb_shell *shell;
};

/* REQ-9: every size from the v1 struct up is accepted; fields beyond the caller's size are never read */
static int services_ok(const bbf_ui_services *svc) { return svc && svc->abi == 1 && svc->size >= BBF_UI_SERVICES_V1_SIZE; }

bbf_ui *bbf_ui_new(const bbf_ui_services *svc, bbf_error *err) {
    bbf_ui *ui;
    if (!services_ok(svc)) {
        bbf_err(err, BBF_E_INCOMPATIBLE, "ui", "bbf_ui_services abi/size mismatch");
        return NULL;
    }
    if (!bb_shell_available()) {
        bbf_err(err, BBF_E_NOT_IMPLEMENTED, "ui",
                "native window backend not in this build (CUI requires BB_FETCH_DEPS=ON; BB_UI_NATIVE=OFF)");
        return NULL;
    }
    ui = (bbf_ui *)bbf_alloc(sizeof *ui);
    if (!ui) {
        bbf_err(err, BBF_E_INTERNAL, "ui", "out of memory");
        return NULL;
    }
    memset(ui, 0, sizeof *ui);
    bb_ui_state_init(&ui->st, svc, bb_shell_default_locale());
    bb_services_bind(ui->st.svc.context);   /* REQ-9 live package / update / workspace context (NULL: none) */
    bbf_err_clear(err);
    return ui;
}

void bbf_ui_free(bbf_ui *ui) {
    if (!ui) return;
    bb_shell_destroy(ui->shell);
    bb_services_bind(NULL);   /* the context belongs to the root: never read after the UI is gone */
    bbf_free(ui);
}

int bbf_ui_route_count(bbf_ui *ui) {
    if (!ui) return BBF_E_ARG;
    return BB_SCREEN_COUNT + BB_OVERLAY_COUNT;   /* 46 archetypes + 11 overlay families (contract); LIB-01 is internal */
}

int bbf_ui_route_get(bbf_ui *ui, int index, bbf_route_info *out) {
    if (!ui || !out) return BBF_E_ARG;
    if (index < 0 || index >= BB_SCREEN_COUNT + BB_OVERLAY_COUNT) return BBF_E_NOT_FOUND;
    return bb_router_route_info(&ui->st.router, index, out);
}

int bbf_ui_navigate(bbf_ui *ui, const char *route_id, bbf_error *err) {
    if (!ui) return bbf_err(err, BBF_E_ARG, "ui", "NULL handle");
    if (!route_id) return bbf_err(err, BBF_E_ARG, "ui", "NULL route id");
    /* an id ("SET-01") or a concrete path ("settings/general", "work/content/<id>") */
    if (bb_router_find_id(route_id) >= 0) return bb_router_navigate_id(&ui->st.router, route_id, NULL, 0, err);
    return bb_router_navigate_path(&ui->st.router, route_id, err);
}

int bbf_ui_quiesce(bbf_ui *ui, int timeout_ms) {
    if (!ui) return BBF_OK;
    return bb_ops_quiesce(timeout_ms);
}

int bbf_ui_run(bbf_ui *ui, bbf_error *err) {
    if (!ui) return bbf_err(err, BBF_E_ARG, "ui", "NULL handle");
    if (!ui->shell) {
        ui->shell = bb_shell_create(&ui->st, err);
        if (!ui->shell) return err ? err->code : BBF_E_INTERNAL;
    }
    return bb_shell_run(ui->shell, err);
}
