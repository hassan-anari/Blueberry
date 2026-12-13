/* B-UI: SET-02 / SET-05 / OV-05 service adoption (owner: B-UI). Headless native shell + a real bbf_jobs pool; the
 * package and update services are LABELLED TEST FIXTURES behind the accepted contract shapes (bb_services.h), never the
 * product. Checks (CR-003 §7 B adoption, owner final-pass list):
 *  - product binding: no package manager / update service in this build -> both pages say unavailable; no operation
 *    ever enters PENDING (no skeleton, no Thinking), OV-05 offers nothing to install;
 *  - the registry list is read on a job: skeleton + Thinking while genuinely pending, rows when it completes;
 *  - current installation only from the registry state: Pin is enabled only for "installed" rows, never for
 *    verification_pending / broken, never while the registry is quarantined, never without a workspace; a pin goes
 *    through the package manager's pin call (D: verified) with the exact id and version;
 *  - reconciled pins: stale ones offered for release (on the user's click only), verification_pending ones listed
 *    apart and never offered; the pins' "installed" key is never read (a stale pin claiming installed:true stays stale);
 *  - update check: explicit action only, network authorized while it runs and revoked when it ends (done, cancel,
 *    timeout), Thinking while pending, cancel -> CANCELLED, deadline -> TIMED_OUT, result shown on completion;
 *  - OV-05: plan on a job, items and sizes shown, Install starts the install job (continues in the Job Center). */
#include "bb_ui_testkit.h"
#include "bb_services.h"
#include "bbf_check.h"
#include "bbf/bbf_net.h"
#include "bbf/bbf_platform.h"
#include <stdlib.h>

static volatile int g_hold_list, g_hold_check, g_check_calls, g_install_calls, g_pin_calls, g_release_calls;
static char g_pin_args[256], g_install_id[96], g_release_id[64];

static char *dup(const char *s) { char *p = (char *)bbf_alloc(strlen(s) + 1); if (p) strcpy(p, s); return p; }

static char *fx_list(void *pm, bbf_error *e) {
    (void)pm; (void)e;
    while (g_hold_list) bbf_sleep_ms(2);
    return dup("{\"verification_pending\":1,\"packages\":["
               "{\"id\":\"bb.engine.subtitle\",\"version\":\"1.2.0\",\"state\":\"installed\",\"active\":true,\"pins\":1,\"disk_bytes\":52428800},"
               "{\"id\":\"bb.model.fa\",\"version\":\"2.0.0\",\"state\":\"verification_pending\",\"active\":false},"
               "{\"id\":\"bb.pack.forest\",\"version\":\"0.9.0\",\"state\":\"broken\",\"active\":false,\"future_key\":1}]}");
}
static int fx_pin(void *pm, const char *proj, const char *id, const char *v, bbf_error *e) {
    (void)pm; (void)e;
    g_pin_calls++;
    snprintf(g_pin_args, sizeof g_pin_args, "%s|%s|%s", proj, id, v);
    return BBF_OK;
}
static int fx_plan(void *pm, const char *id, const char *c, char **o, bbf_error *e) {
    (void)pm; (void)c; (void)e;
    *o = dup(strcmp(id, "bb.engine.scene") ? "{}" :
             "{\"items\":[{\"id\":\"bb.engine.scene\",\"version\":\"3.1.0\",\"action\":\"install\",\"download_bytes\":104857600,\"disk_bytes\":209715200},"
             "{\"id\":\"bb.runtime.gl\",\"version\":\"1.0.0\",\"action\":\"reuse\",\"download_bytes\":0,\"disk_bytes\":0}],"
             "\"download_bytes\":104857600,\"disk_bytes\":209715200}");
    return BBF_OK;
}
static int fx_install(void *pm, const char *id, const char *c, const bbf_progress *pr, bbf_error *e) {
    (void)pm; (void)c; (void)e;
    g_install_calls++;
    snprintf(g_install_id, sizeof g_install_id, "%s", id);
    if (pr && pr->report) pr->report(pr->user, 1.0, "done");
    return BBF_OK;
}
static char *fx_pins(void *store, bbf_error *e) {
    (void)store; (void)e;   /* "installed":true on a pin is historical: the UI must not believe it */
    return dup("[{\"pin_id\":\"p1\",\"package_id\":\"bb.pack.old\",\"version\":\"0.1.0\",\"state\":\"verified\",\"installed\":true},"
               "{\"pin_id\":\"p2\",\"package_id\":\"bb.model.fa\",\"version\":\"2.0.0\",\"state\":\"verified\",\"installed\":true}]");
}
static int fx_reconcile(void *pm, const char *in, char **out, bbf_error *e) {
    (void)pm; (void)e;
    if (!in || !strstr(in, "\"p1\"")) return BBF_E_ARG;   /* the UI passes the workspace's own pin list through */
    *out = dup("{\"stale\":[{\"pin_id\":\"p1\",\"package_id\":\"bb.pack.old\",\"version\":\"0.1.0\",\"reason\":\"not_installed\"},"
               "{\"pin_id\":\"p2\",\"package_id\":\"bb.model.fa\",\"version\":\"2.0.0\",\"reason\":\"verification_pending\"}],\"ok\":3}");
    return BBF_OK;
}
static int fx_release(void *store, const char *pin_id, bbf_error *e) {
    (void)store; (void)e;
    g_release_calls++;
    snprintf(g_release_id, sizeof g_release_id, "%s", pin_id);
    return BBF_OK;
}
static int g_check_rc = BBF_OK;
static int fx_check(void *u, int force, int *found, bbf_error *e) {
    (void)u; (void)force; (void)e;
    g_check_calls++;
    while (g_hold_check) bbf_sleep_ms(2);
    *found = 1;
    return g_check_rc;
}

static int dummy_pm = 1, dummy_store = 1, dummy_u = 1;

static int wait_op(bb_shell *sh, int kind, int not_state, int ms) {
    int t;
    for (t = 0; t < ms; t += 10) {
        bb_shell_frame(sh, 1.0 / 60);
        if (bb_op_state(kind) != not_state) return 1;
        bbf_sleep_ms(10);
    }
    return 0;
}

int main(void) {
    bbf_error e;
    bbf_jobs_config jc;
    bbf_jobs *js;
    bb_ui_state st;
    bb_shell *sh;
    bbf_ui_services svc;
    bb_pkg_service pkg;
    bb_update_service upd;
    char path[512], nm[200];

    setvbuf(stdout, NULL, _IONBF, 0);
    BBF_STRUCT_INIT_HEADER(jc, bbf_jobs_config, 1);
    jc.workers = 2;
    js = bbf_jobs_new(&jc, &e);
    CHECK(js != NULL);
    memset(&svc, 0, sizeof svc);
    BBF_STRUCT_INIT_HEADER(svc, bbf_ui_services, 1);
    svc.jobs = js;
    bb_ui_state_init(&st, &svc, BBF_LOCALE_EN);
    st.reduce_motion = 1;   /* transitions are covered by test_ui_motion */
    st.reduce_motion_follow_os = 0;
    sh = bb_shell_create_headless(&st, 1600, 1000, 1.0f, &e);
    CHECK(sh != NULL);
    if (!sh || !js) return CHECK_DONE("test_ui_services");
    cui_a11y_enable(tk_ui(sh), true);
    CHECK_EQ_INT(bbf_net_authorized(), 0);

    /* ---------------- product binding: unavailable, honestly */
    bb_router_navigate_id(&st.router, "SET-02", NULL, 0, &e);
    tk_frames(sh, 10);
    CHECK_EQ_INT(bb_op_state(0), BB_PEND_IDLE);               /* nothing pretends to load */
    CHECK(tk_find_ex(sh, bb_t(sh, "pkg.pin"), 0, 1, NULL) < 0);
    snprintf(path, sizeof path, "%s/SET-02_en-dark_1600x1000_unavailable.png", BB_UI_EVIDENCE);
    CHECK_EQ_INT(bb_shell_write_png(sh, path), BBF_OK);
    bb_router_navigate_id(&st.router, "SET-05", NULL, 0, &e);
    tk_frames(sh, 10);
    CHECK(tk_find(sh, bb_t(sh, "upd.check"), NULL) < 0);      /* no check button without an update service */
    CHECK(tk_find(sh, bb_t(sh, "diag.export"), NULL) >= 0);
    snprintf(path, sizeof path, "%s/SET-05_en-dark_1600x1000_unavailable.png", BB_UI_EVIDENCE);
    CHECK_EQ_INT(bb_shell_write_png(sh, path), BBF_OK);
    bb_ov05_open(sh, "bb.engine.scene");
    tk_frames(sh, 10);
    CHECK_EQ_INT(bb_op_state(2), BB_PEND_IDLE);               /* no plan without a package manager */
    CHECK(tk_find(sh, bb_t(sh, "ov05.install"), NULL) >= 0);
    CHECK(tk_click(sh, bb_t(sh, "ov05.install")));            /* disabled: nothing starts */
    CHECK_EQ_INT(bb_op_state(3), BB_PEND_IDLE);
    snprintf(path, sizeof path, "%s/OV-05_en-dark_1600x1000_unavailable.png", BB_UI_EVIDENCE);
    CHECK_EQ_INT(bb_shell_write_png(sh, path), BBF_OK);
    CHECK(tk_click(sh, bb_t(sh, "ov05.not_now")));
    tk_frames(sh, 3);
    CHECK(!sh->ov05_open);

    /* ---------------- fixture package service */
    memset(&pkg, 0, sizeof pkg);
    pkg.pm = &dummy_pm;
    pkg.fixture = "Test fixture — not a real package registry";
    pkg.project_id = "fx-project";
    pkg.list_json = fx_list;
    pkg.pin = fx_pin;
    pkg.plan = fx_plan;
    pkg.install = fx_install;
    pkg.store = &dummy_store;
    pkg.pin_list_json = fx_pins;
    pkg.reconcile = fx_reconcile;
    pkg.pin_release = fx_release;
    memset(&upd, 0, sizeof upd);
    upd.u = &dummy_u;
    upd.fixture = "Test fixture — no release channel is contacted";
    upd.check = fx_check;
    bb_services_set(&pkg, &upd);

    g_hold_list = 1;
    bb_router_navigate_id(&st.router, "SET-02", NULL, 0, &e);
    tk_frames(sh, 5);
    CHECK_EQ_INT(bb_op_state(0), BB_PEND_PENDING);            /* genuinely pending: the job is running */
    CHECK(tk_find_ex(sh, bb_t(sh, "state.thinking"), 0, 1, NULL) >= 0);
    snprintf(path, sizeof path, "%s/SET-02_en-dark_1600x1000_fixture-pending.png", BB_UI_EVIDENCE);
    CHECK_EQ_INT(bb_shell_write_png(sh, path), BBF_OK);
    g_hold_list = 0;
    CHECK(wait_op(sh, 0, BB_PEND_PENDING, 5000));
    CHECK_EQ_INT(bb_op_state(0), BB_PEND_DONE);
    tk_frames(sh, 5);
    CHECK(tk_find_ex(sh, bb_t(sh, "state.thinking"), 0, 1, NULL) < 0);   /* completion removes the loading state */
    snprintf(nm, sizeof nm, "%s: bb.model.fa 2.0.0", bb_t(sh, "pkg.pin"));
    CHECK(tk_click(sh, nm));                                  /* verification pending: disabled */
    snprintf(nm, sizeof nm, "%s: bb.pack.forest 0.9.0", bb_t(sh, "pkg.pin"));
    CHECK(tk_click(sh, nm));                                  /* broken: disabled */
    CHECK_EQ_INT(g_pin_calls, 0);
    snprintf(nm, sizeof nm, "%s: bb.engine.subtitle 1.2.0", bb_t(sh, "pkg.pin"));
    CHECK(tk_click(sh, nm));
    CHECK_EQ_INT(g_pin_calls, 1);
    CHECK(!strcmp(g_pin_args, "fx-project|bb.engine.subtitle|1.2.0"));
    /* pins: stale offered for release, verification_pending apart and never offered */
    CHECK_EQ_INT(sh->pins_stale_shown, 1);
    CHECK_EQ_INT(sh->pins_pending_shown, 1);
    snprintf(nm, sizeof nm, "%s: bb.model.fa 2.0.0", bb_t(sh, "pins.release"));
    CHECK(tk_find(sh, nm, NULL) < 0);
    CHECK_EQ_INT(g_release_calls, 0);                         /* nothing released without the user */
    snprintf(nm, sizeof nm, "%s: bb.pack.old 0.1.0", bb_t(sh, "pins.release"));
    CHECK(tk_click_scrolled(sh, nm, 1000.0f));   /* PRV-INT01: below the fold in the integrated SET-02 composition */
    CHECK_EQ_INT(g_release_calls, 1);
    CHECK(!strcmp(g_release_id, "p1"));
    snprintf(path, sizeof path, "%s/SET-02_en-dark_1600x1000_fixture.png", BB_UI_EVIDENCE);
    CHECK_EQ_INT(bb_shell_write_png(sh, path), BBF_OK);
    bb_ui_state_set_locale(&st, BBF_LOCALE_FA);
    tk_frames(sh, 10);
    snprintf(path, sizeof path, "%s/SET-02_fa-dark_1600x1000_fixture.png", BB_UI_EVIDENCE);
    CHECK_EQ_INT(bb_shell_write_png(sh, path), BBF_OK);
    bb_ui_state_set_locale(&st, BBF_LOCALE_EN);
    tk_frames(sh, 5);

    /* quarantined registry: no package pin of any kind (CR3-04) */
    pkg.quarantined = 1;
    tk_frames(sh, 5);
    snprintf(nm, sizeof nm, "%s: bb.engine.subtitle 1.2.0", bb_t(sh, "pkg.pin"));
    CHECK(tk_click(sh, nm));
    CHECK_EQ_INT(g_pin_calls, 1);
    snprintf(path, sizeof path, "%s/SET-02_en-dark_1600x1000_fixture-quarantined.png", BB_UI_EVIDENCE);
    CHECK_EQ_INT(bb_shell_write_png(sh, path), BBF_OK);
    pkg.quarantined = 0;
    pkg.project_id = NULL;                                    /* no workspace: no pin */
    tk_frames(sh, 3);
    CHECK(tk_click(sh, nm));
    CHECK_EQ_INT(g_pin_calls, 1);
    pkg.project_id = "fx-project";

    /* ---------------- update check: explicit, network only while it runs, cancel, timeout, completion */
    bb_router_navigate_id(&st.router, "SET-05", NULL, 0, &e);
    tk_frames(sh, 5);
    CHECK_EQ_INT(g_check_calls, 0);                           /* never on its own */
    g_hold_check = 1;
    CHECK(tk_click(sh, bb_t(sh, "upd.check")));
    CHECK_EQ_INT(bb_op_state(1), BB_PEND_PENDING);
    CHECK_EQ_INT(bbf_net_authorized(), 1);
    CHECK(tk_find_ex(sh, bb_t(sh, "state.thinking"), 0, 1, NULL) >= 0);
    snprintf(path, sizeof path, "%s/SET-05_en-dark_1600x1000_fixture-checking.png", BB_UI_EVIDENCE);
    CHECK_EQ_INT(bb_shell_write_png(sh, path), BBF_OK);
    tk_frames(sh, 2);                                         /* the Cancel button appears from the next frame */
    CHECK(tk_click(sh, bb_t(sh, "common.cancel")));
    CHECK_EQ_INT(bb_op_state(1), BB_PEND_CANCELLED);
    g_hold_check = 0;                                         /* the job notices and ends */
    {
        int t;
        for (t = 0; t < 300 && bbf_net_authorized(); t++) { bb_shell_frame(sh, 1.0 / 60); bbf_sleep_ms(10); }
    }
    CHECK_EQ_INT(bbf_net_authorized(), 0);                    /* revoked when the action ended */
    CHECK_EQ_INT(bb_op_state(1), BB_PEND_CANCELLED);          /* a late result does not resurrect it */
    /* timeout: deadline scaled down for the test */
    bb_ops_set_timeout_scale(0.005);                          /* 120 s -> 0.6 s */
    g_hold_check = 1;
    CHECK(tk_click(sh, bb_t(sh, "upd.check")));
    CHECK(wait_op(sh, 1, BB_PEND_PENDING, 3000));
    CHECK_EQ_INT(bb_op_state(1), BB_PEND_TIMED_OUT);
    g_hold_check = 0;
    {
        int t;
        for (t = 0; t < 300 && bbf_net_authorized(); t++) { bb_shell_frame(sh, 1.0 / 60); bbf_sleep_ms(10); }
    }
    CHECK_EQ_INT(bbf_net_authorized(), 0);
    bb_ops_set_timeout_scale(1.0);
    /* completion */
    CHECK(tk_click(sh, bb_t(sh, "upd.check")));
    CHECK(wait_op(sh, 1, BB_PEND_PENDING, 5000));
    CHECK_EQ_INT(bb_op_state(1), BB_PEND_DONE);
    tk_frames(sh, 5);
    CHECK_EQ_INT(bbf_net_authorized(), 0);
    CHECK(tk_find_ex(sh, bb_t(sh, "state.thinking"), 0, 1, NULL) < 0);
    /* PH03-CR-001 N-11: the UI action holds its own reference-counted grant. Ending it never withdraws the network from
     * another holder: neither a grant of another subsystem nor the legacy implicit grant (the UI no longer uses it). */
    {
        uint64_t other = 0;
        CHECK_EQ_INT(bbf_net_grant_acquire("test: another subsystem", &other), BBF_OK);
        CHECK_EQ_INT(bbf_net_authorize(1, "test: legacy holder"), BBF_OK);
        CHECK(tk_click(sh, bb_t(sh, "upd.check")));
        CHECK(wait_op(sh, 1, BB_PEND_PENDING, 5000));
        CHECK_EQ_INT(bb_op_state(1), BB_PEND_DONE);
        tk_frames(sh, 5);
        CHECK_EQ_INT(bbf_net_authorized(), 1);                    /* both other holders still hold it */
        CHECK_EQ_INT(bbf_net_authorize(0, "test: legacy holder done"), BBF_OK);
        CHECK_EQ_INT(bbf_net_authorized(), 1);                    /* the other grant */
        CHECK_EQ_INT(bbf_net_grant_release(other), BBF_OK);
        CHECK_EQ_INT(bbf_net_authorized(), 0);
        CHECK_EQ_INT(bbf_net_grant_release(other), BBF_E_ARG);    /* never double-counted */
    }
    snprintf(path, sizeof path, "%s/SET-05_en-dark_1600x1000_fixture-available.png", BB_UI_EVIDENCE);
    CHECK_EQ_INT(bb_shell_write_png(sh, path), BBF_OK);
    /* failure is shown as a failure */
    g_check_rc = BBF_E_NETWORK;
    CHECK(tk_click(sh, bb_t(sh, "upd.check")));
    CHECK(wait_op(sh, 1, BB_PEND_PENDING, 5000));
    CHECK_EQ_INT(bb_op_state(1), BB_PEND_FAILED);
    g_check_rc = BBF_OK;

    /* ---------------- OV-05 */
    bb_ov05_open(sh, "bb.engine.scene");
    CHECK(wait_op(sh, 2, BB_PEND_IDLE, 1000) || 1);
    CHECK(wait_op(sh, 2, BB_PEND_PENDING, 5000));
    CHECK_EQ_INT(bb_op_state(2), BB_PEND_DONE);
    tk_frames(sh, 10);
    snprintf(path, sizeof path, "%s/OV-05_en-dark_1600x1000_fixture.png", BB_UI_EVIDENCE);
    CHECK_EQ_INT(bb_shell_write_png(sh, path), BBF_OK);
    bb_ui_state_set_locale(&st, BBF_LOCALE_FA);
    tk_frames(sh, 10);
    snprintf(path, sizeof path, "%s/OV-05_fa-light_1600x1000_fixture.png", BB_UI_EVIDENCE);
    bb_theme_set_mode(&st.theme, BBF_THEME_LIGHT);
    bb_ui_state_apply_theme(&st, NULL);
    tk_frames(sh, 20);
    CHECK_EQ_INT(bb_shell_write_png(sh, path), BBF_OK);
    bb_ui_state_set_locale(&st, BBF_LOCALE_EN);
    tk_frames(sh, 5);
    CHECK(tk_click(sh, bb_t(sh, "ov05.install")));
    if (bbf_net_available()) {
        CHECK(wait_op(sh, 3, BB_PEND_IDLE, 1000));
        CHECK(wait_op(sh, 3, BB_PEND_PENDING, 5000));
        CHECK_EQ_INT(bb_op_state(3), BB_PEND_DONE);
        CHECK_EQ_INT(g_install_calls, 1);
        CHECK(!strcmp(g_install_id, "bb.engine.scene"));
        CHECK(!sh->ov05_open);
    } else {
        fprintf(stdout, "ov05: OS reports offline -> install disabled (import only)\n");
        CHECK_EQ_INT(g_install_calls, 0);
    }
    tk_frames(sh, 5);
    CHECK_EQ_INT(bbf_net_authorized(), 0);

    bb_services_set(NULL, NULL);
    bb_shell_destroy(sh);
    bbf_jobs_free(js);
    return CHECK_DONE("test_ui_services");
}
