/* REQ-9 live services (final Phase 02 composition; A-CORE wiring test in B's harness). Headless native shell, a real
 * bbf_jobs pool and the REAL C storage + D package / update managers bound through the bbf_ui_context exactly as the
 * composition root binds them (no fixture, no bb_services_set). Checks:
 *  - SET-02 reads the real registry on a job: pending, then DONE, no fixture badge, empty registry shown as such;
 *  - no workspace: Pin hidden, pin review says no workspace; with a workspace: pins reconciled through D
 *    (bbf_pkg_reconcile_pins) once per generation, nothing offered;
 *  - SET-05: the check runs on a job, network authorized only while it runs and revoked after; no release source is
 *    configured, so the result is an honest failure and no transfer happens (counting transport);
 *  - a quarantined context: SET-02 says quarantined, no pin anywhere, OV-05 offers no install;
 *  - quiesce: no operation runs afterwards; a generation change re-reads the list. */
#include "bb_ui_testkit.h"
#include "bb_services.h"
#include "bbf_check.h"
#include "bbf/bbf_net.h"
#include "bbf/bbf_pkg.h"
#include "bbf/bbf_pkgreg.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_storage_ext.h"
#include "bbf/bbf_update.h"
#include <stdlib.h>

#ifndef BB_TEST_WORK_DIR
#define BB_TEST_WORK_DIR "."
#endif

static int net_calls;
static int cnt_dl(void *u, const char *url, const char *dst, int r, volatile int *c, void (*p)(void *, uint64_t, uint64_t), void *pu, bbf_error *err) {
    (void)u; (void)url; (void)dst; (void)r; (void)c; (void)p; (void)pu; (void)err; net_calls++; return BBF_E_NETWORK;
}
static int cnt_get(void *u, const char *url, size_t m, char **d, size_t *l, bbf_error *err) { (void)u; (void)url; (void)m; (void)d; (void)l; (void)err; net_calls++; return BBF_E_NETWORK; }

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
    bbf_ui_context ctx;
    bbf_paths p;
    bbf_store_config sc;
    bbf_pkg_config pc;
    bbf_update_config uc;
    bbf_pkgmgr *pm;
    bbf_update *u;
    bbf_store *ws = NULL;
    bbf_transport t;
    char root[600], app_root[700], wsid[37], bid[37];
    uint64_t gen;

    setvbuf(stdout, NULL, _IONBF, 0);
    bbf_platform_init(NULL);
    memset(&t, 0, sizeof t);
    t.abi = 1; t.size = (uint32_t)sizeof t; t.name = "test-counting"; t.download = cnt_dl; t.get_small = cnt_get;
    bbf_net_set_transport(&t);
    snprintf(root, sizeof root, "%s/ui-live-%lld", BB_TEST_WORK_DIR, (long long)bbf_unix_ms());
    CHECK(bbf_mkdirs(root) == BBF_OK);
    CHECK(bbf_paths_init(&p, root, &e) == BBF_OK);
    BBF_STRUCT_INIT_HEADER(sc, bbf_store_config, 1);
    sc.user_root = bbf_root(&p, BBF_ROOT_USER);
    sc.backups_root = bbf_root(&p, BBF_ROOT_BACKUPS);
    sc.temp_root = bbf_root(&p, BBF_ROOT_TEMP);
    BBF_STRUCT_INIT_HEADER(pc, bbf_pkg_config, 1);
    pc.packages_root = bbf_root(&p, BBF_ROOT_PACKAGES);
    pc.temp_root = sc.temp_root;
    pc.platform = bbf_platform_tag();
    pc.core_api = BBF_CORE_API_VERSION;
    /* the root's order: registry binding -> pm open -> storage binding -> update manager */
    CHECK_EQ_INT(bbf_pkgreg_bind_storage(pc.packages_root, &e), BBF_OK);
    pm = bbf_pkg_open(&pc, &e);
    CHECK(pm != NULL);
    CHECK_EQ_INT(bbf_pkg_bind_storage(pm, &sc, &e), BBF_OK);
    snprintf(app_root, sizeof app_root, "%s/app", bbf_root(&p, BBF_ROOT_BASE));
    BBF_STRUCT_INIT_HEADER(uc, bbf_update_config, 1);
    uc.app_root = app_root;
    uc.temp_root = sc.temp_root;
    uc.current_version = bbf_build()->core_version;
    uc.platform = bbf_platform_tag();
    uc.core_api = BBF_CORE_API_VERSION;
    u = pm ? bbf_update_open(&uc, NULL, pm, &e) : NULL;
    CHECK(u != NULL);
    BBF_STRUCT_INIT_HEADER(jc, bbf_jobs_config, 1);
    jc.workers = 2;
    js = bbf_jobs_new(&jc, &e);
    BBF_STRUCT_INIT_HEADER(ctx, bbf_ui_context, 1);
    ctx.pkgmgr = pm;
    ctx.update = u;
    ctx.generation = 1;
    BBF_STRUCT_INIT_HEADER(svc, bbf_ui_services, 1);
    svc.jobs = js;
    svc.context = &ctx;
    bb_ui_state_init(&st, &svc, BBF_LOCALE_EN);
    bb_services_bind(st.svc.context);   /* what bbf_ui_new does */
    st.reduce_motion = 1;
    st.reduce_motion_follow_os = 0;
    sh = bb_shell_create_headless(&st, 1600, 1000, 1.0f, &e);
    CHECK(sh != NULL);
    if (!sh || !pm || !u || !js) return CHECK_DONE("test_ui_live_services");
    cui_a11y_enable(tk_ui(sh), true);

    /* ---------------- SET-02 on the real registry, no workspace */
    CHECK(bb_services_pkg()->pm == pm && bb_services_pkg()->fixture == NULL && bb_services_pkg()->pin == NULL);
    bb_router_navigate_id(&st.router, "SET-02", NULL, 0, &e);
    tk_frames(sh, 2);
    CHECK(wait_op(sh, 0, BB_PEND_PENDING, 10000) || bb_op_state(0) == BB_PEND_DONE);
    CHECK_EQ_INT(bb_op_state(0), BB_PEND_DONE);
    tk_frames(sh, 3);
    CHECK(tk_find_ex(sh, "Test fixture", 0, 1, NULL) < 0);
    CHECK(tk_find(sh, bb_t(sh, "pkg.none"), NULL) >= 0);          /* the empty real registry, said as such */
    CHECK(tk_find_ex(sh, bb_t(sh, "pins.no_workspace"), 0, 1, NULL) >= 0);

    /* ---------------- a workspace opens: verified pins in its scope, reconciled once per generation */
    CHECK_EQ_INT(bbf_store_create_workspace(&sc, "live", wsid, &e), BBF_OK);
    ws = bbf_store_open(&sc, wsid, &e);
    CHECK(ws != NULL);
    CHECK_EQ_INT(bbf_brand_create(ws, "Default", "en", bid, &e), BBF_OK);
    CHECK_EQ_INT(bbf_scope_for(ws, bid, &ctx.scope, &e), BBF_OK);
    CHECK_EQ_INT(bb_ops_quiesce(5000), BBF_OK);                     /* the root quiesces before it changes handles */
    ctx.workspace = ws;
    snprintf(ctx.project_id, sizeof ctx.project_id, "%s", wsid);
    ctx.generation++;
    tk_frames(sh, 3);
    CHECK(wait_op(sh, 0, BB_PEND_PENDING, 10000) || bb_op_state(0) == BB_PEND_DONE);   /* re-read on change */
    tk_frames(sh, 3);
    CHECK(bb_services_pkg()->pin != NULL && bb_services_pkg()->project_id && !strcmp(bb_services_pkg()->project_id, wsid));
    CHECK_EQ_INT(sh->pins_stale_shown, 0);
    CHECK_EQ_INT(sh->pins_pending_shown, 0);
    {   /* the bound pin is storage's verified pin: a version that is not installed is refused */
        bbf_error pe;
        CHECK(bb_services_pkg()->pin(pm, wsid, "bb.none", "1.0.0", &pe) == BBF_E_STATE);
    }

    /* ---------------- SET-05: explicit check on a job, network only while it runs, no release source -> honest */
    bb_router_navigate_id(&st.router, "SET-05", NULL, 0, &e);
    tk_frames(sh, 3);
    CHECK(tk_find(sh, bb_t(sh, "upd.check"), NULL) >= 0);
    CHECK_EQ_INT(bbf_net_authorized(), 0);
    CHECK(tk_click(sh, bb_t(sh, "upd.check")));
    CHECK(wait_op(sh, 1, BB_PEND_PENDING, 10000) || bb_op_state(1) != BB_PEND_PENDING);
    {
        int k;
        for (k = 0; k < 100 && bbf_net_authorized(); k++) { bb_shell_frame(sh, 1.0 / 60); bbf_sleep_ms(10); }
    }
    CHECK_EQ_INT(bb_op_state(1), BB_PEND_FAILED);                   /* "no release source configured" */
    CHECK_EQ_INT(bbf_net_authorized(), 0);
    CHECK_EQ_INT(net_calls, 0);

    /* ---------------- quarantined run: no pm / update, no pin of any kind, no install */
    CHECK_EQ_INT(bb_ops_quiesce(5000), BBF_OK);
    gen = ctx.generation;
    ctx.pkgmgr = NULL;
    ctx.update = NULL;
    ctx.registry_quarantined = 1;
    ctx.registry_status = BBF_E_FORMAT;
    ctx.generation = gen + 1;
    CHECK(bb_services_pkg()->pm == NULL && bb_services_pkg()->pin == NULL && bb_services_pkg()->quarantined);
    CHECK(bb_services_update()->u == NULL);
    bb_router_navigate_id(&st.router, "SET-02", NULL, 0, &e);
    tk_frames(sh, 5);
    CHECK(tk_find_ex(sh, bb_t(sh, "svc.pkg_quarantined"), 0, 1, NULL) >= 0);
    CHECK(tk_find_ex(sh, bb_t(sh, "pkg.pin"), 0, 1, NULL) < 0);
    bb_ov05_open(sh, "bb.engine.scene");
    tk_frames(sh, 5);
    CHECK_EQ_INT(bb_op_state(2), BB_PEND_IDLE);
    CHECK(tk_click(sh, bb_t(sh, "ov05.install")));                  /* disabled: nothing starts */
    CHECK_EQ_INT(bb_op_state(3), BB_PEND_IDLE);

    /* ---------------- teardown in the root's order: UI, jobs, update, pm, workspace */
    bb_shell_destroy(sh);
    bb_services_bind(NULL);
    bbf_jobs_free(js);
    bbf_update_close(u);
    bbf_pkg_close(pm);
    bbf_store_close(ws);
    bbf_net_set_transport(NULL);
    printf("ui_live_services=checked\n");
    return CHECK_DONE("test_ui_live_services");
}
