/* Shell stub for builds without CUI (BB_UI_NATIVE=OFF). Owner: B-UI. Reports the absence honestly. */
#include "bb_shell.h"
#include "bb_services.h"

/* REQ-9 without the native shell: no UI operation can run, so there is nothing to bind or quiesce */
void bb_services_bind(const bbf_ui_context *ctx) { (void)ctx; }
int bb_ops_quiesce(int timeout_ms) { (void)timeout_ms; return BBF_OK; }
/* PRV-008 notification: no projection exists without the native shell; the counter still moves for any consumer */
static volatile uint64_t g_reg_rev;
void bb_pkg_notify_changed(const char *origin) { (void)origin; g_reg_rev++; }
uint64_t bb_pkg_registry_revision(void) { return g_reg_rev; }
const char *bb_pkg_last_change_origin(void) { return ""; }

int bb_shell_available(void) { return 0; }
int bb_shell_default_locale(void) { return BBF_LOCALE_EN; }
bb_shell *bb_shell_create(bb_ui_state *st, bbf_error *err) {
    (void)st;
    bbf_err(err, BBF_E_NOT_IMPLEMENTED, "ui", "native window backend not in this build (BB_UI_NATIVE=OFF)");
    return NULL;
}
int bb_shell_run(bb_shell *sh, bbf_error *err) {
    (void)sh;
    return bbf_err(err, BBF_E_NOT_IMPLEMENTED, "ui", "native window backend not in this build (BB_UI_NATIVE=OFF)");
}
void bb_shell_destroy(bb_shell *sh) { (void)sh; }
bb_shell *bb_shell_create_headless(bb_ui_state *st, int w, int h, float s, bbf_error *err) {
    (void)st; (void)w; (void)h; (void)s;
    bbf_err(err, BBF_E_NOT_IMPLEMENTED, "ui", "native backend not in this build (BB_UI_NATIVE=OFF)");
    return NULL;
}
void bb_shell_frame(bb_shell *sh, double dt) { (void)sh; (void)dt; }
int bb_shell_write_png(bb_shell *sh, const char *path) { (void)sh; (void)path; return BBF_E_NOT_IMPLEMENTED; }
void *bb_shell_cui(bb_shell *sh) { (void)sh; return 0; }
int bb_shell_resize(bb_shell *sh, int w, int h, float s) { (void)sh; (void)w; (void)h; (void)s; return BBF_E_NOT_IMPLEMENTED; }
const char *bb_shell_focus_name(bb_shell *sh) { (void)sh; return ""; }
