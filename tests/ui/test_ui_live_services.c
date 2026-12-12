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
#include "bb_workspace.h"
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


/* ---- 1.4.0 OD-9 recovery ops double: records what the UI asked, answers what the test scripts */
static int rd_calls, rs_calls, rr_calls, rr_action, r_next_rc, r_kind;
static char r_last_token[160];
static char *rd_diag(void *u, bbf_error *err) {
    char b[400];
    (void)u; (void)err;
    rd_calls++;
    if (r_kind == 2)
        snprintf(b, sizeof b, "{\"schema\":\"blueberry.pkg_diagnosis.v1\",\"classification\":\"interrupted_recovery\",\"set_aside_allowed\":false,"
                              "\"recovery\":{\"resume_allowed\":true,\"confirmation\":\"interrupted_recovery:%d\"}}", rd_calls);
    else
        snprintf(b, sizeof b, "{\"schema\":\"blueberry.pkg_diagnosis.v1\",\"classification\":\"corrupt\",\"set_aside_allowed\":true,"
                              "\"confirmation\":\"corrupt:%d\"}", rd_calls);
    return bbf_strdup(b);
}
static int rd_set_aside(void *u, const char *conf, char **report, bbf_error *err) {
    (void)u; (void)err;
    rs_calls++;
    snprintf(r_last_token, sizeof r_last_token, "%s", conf ? conf : "");
    if (report) *report = NULL;
    return r_next_rc;
}
static int rd_resume(void *u, const char *conf, int action, char **report, bbf_error *err) {
    (void)u; (void)err;
    rr_calls++;
    rr_action = action;
    snprintf(r_last_token, sizeof r_last_token, "%s", conf ? conf : "");
    if (report) *report = NULL;
    return r_next_rc;
}
/* ---- OD-6/OD-8 ops doubles (binding only: the composition E2E drives the real ones) */
static int ac_state_calls;
static int ac_state(void *u) { (void)u; ac_state_calls++; return BBF_ACCT_SIGNED_OUT; }
static char *ac_none(void *u, bbf_error *err) { (void)u; bbf_err(err, BBF_E_STATE, "t", "signed out"); return NULL; }
/* OD-10 members (1.5.0): never called by the binding test; any call is counted and fails the test */
static int od10_calls;
static int o10_verify(void *u, const char *c, bbf_error *e) { (void)u; (void)c; (void)e; od10_calls++; return BBF_E_STATE; }
static int o10_live(void *u, int on, bbf_error *e) { (void)u; (void)on; (void)e; od10_calls++; return BBF_E_STATE; }
static int o10_link(void *u, bbf_error *e) { (void)u; (void)e; od10_calls++; return BBF_E_STATE; }
static int o10_sync(void *u, bbf_error *e) { (void)u; (void)e; od10_calls++; return BBF_E_STATE; }
static int o10_export(void *u, bbf_error *e) { (void)u; (void)e; od10_calls++; return BBF_E_STATE; }
static char *o10_status(void *u, bbf_error *e) { (void)u; (void)e; od10_calls++; return NULL; }
/* 0: member k unbound; 2: bound to the root's own function; 1: anything else */
static int od10_bound(const bb_account_service *a, int k) {
    switch (k) {
        case 0: return !a->verify_email ? 0 : a->verify_email == o10_verify ? 2 : 1;
        case 1: return !a->link_workspace ? 0 : a->link_workspace == o10_link ? 2 : 1;
        case 2: return !a->sync_now ? 0 : a->sync_now == o10_sync ? 2 : 1;
        case 3: return !a->set_live ? 0 : a->set_live == o10_live ? 2 : 1;
        case 4: return !a->export_start ? 0 : a->export_start == o10_export ? 2 : 1;
        default: return !a->status_json ? 0 : a->status_json == o10_status ? 2 : 1;
    }
}
static char *ws_list(void *u, bbf_error *err) { (void)u; (void)err; return bbf_strdup("[]"); }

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

    /* ---------------- 1.4.0 OD-6/OD-8: the live bindings read the root's ops only when the context's size covers them */
    {
        bbf_ui_workspace_ops wo;
        bbf_ui_account_ops ao;
        uint32_t full = ctx.size;
        BBF_STRUCT_INIT_HEADER(wo, bbf_ui_workspace_ops, 1);
        BBF_STRUCT_INIT_HEADER(ao, bbf_ui_account_ops, 1);
        wo.user = &wo; wo.list_json = ws_list;
        ao.user = &ao; ao.state = ac_state; ao.current_json = ac_none; ao.sync_json = ac_none;
        ctx.workspace_ops = &wo;
        ctx.account_ops = &ao;
        CHECK(bb_services_ws()->list_json == ws_list && bb_services_ws()->user == &wo && bb_services_ws()->why_key == NULL);
        CHECK(bb_services_account()->state == ac_state && bb_services_account()->sync_json == ac_none);
        ctx.size = BBF_UI_CONTEXT_V1_SIZE;   /* an older root: nothing beyond its size is read */
        CHECK(bb_services_ws()->list_json == NULL && bb_services_account()->state == NULL);
        ctx.size = full;
        /* OD-10 (native contract 1.5.0, PH03-INT03 / RECONCILIATION R-3): a 1.4.0 root (BBF_UI_ACCOUNT_OPS_V1_SIZE 72) is
         * accepted with the OD-10 actions unavailable; per-member size negotiation truth table (end-1 absent, end present);
         * nothing is called by binding */
        {
            static const struct { size_t off; int k; } M[] = {
                { offsetof(bbf_ui_account_ops, verify_email), 0 }, { offsetof(bbf_ui_account_ops, link_workspace), 1 },
                { offsetof(bbf_ui_account_ops, sync_now), 2 }, { offsetof(bbf_ui_account_ops, set_live), 3 },
                { offsetof(bbf_ui_account_ops, export_start), 4 }, { offsetof(bbf_ui_account_ops, status_json), 5 } };
            size_t i;
            int rows = 0;
            const bb_account_service *a;
            ao.verify_email = o10_verify; ao.link_workspace = o10_link; ao.sync_now = o10_sync; ao.set_live = o10_live;
            ao.export_start = o10_export; ao.status_json = o10_status;
            CHECK_EQ_INT(BBF_UI_ACCOUNT_OPS_V1_SIZE, 72);
            CHECK_EQ_INT(sizeof(bbf_ui_account_ops), 120);
            CHECK_EQ_INT(sizeof(bbf_ui_context), 248);
            ao.size = BBF_UI_ACCOUNT_OPS_V1_SIZE;   /* 1.4.0 root: accepted, OD-8 bound, OD-10 unavailable */
            a = bb_services_account();
            CHECK(a->state == ac_state && a->sync_json == ac_none && a->why_key == NULL);
            CHECK(!a->verify_email && !a->link_workspace && !a->sync_now && !a->set_live && !a->export_start && !a->status_json);
            for (i = 0; i < sizeof M / sizeof M[0]; i++) {
                ao.size = (uint32_t)(M[i].off + sizeof(void (*)(void)) - 1);   /* end - 1: absent */
                a = bb_services_account();
                CHECK_EQ_INT(od10_bound(a, M[i].k), 0);
                CHECK(a->state == ac_state);                                  /* the 1.4.0 prefix stays bound */
                ao.size = (uint32_t)(M[i].off + sizeof(void (*)(void)));       /* end: present */
                a = bb_services_account();
                CHECK_EQ_INT(od10_bound(a, M[i].k), 2);
                rows++;
            }
            ao.size = (uint32_t)sizeof ao;
            a = bb_services_account();
            CHECK(a->verify_email == o10_verify && a->status_json == o10_status);
            CHECK_EQ_INT(rows, 6);
            CHECK_EQ_INT(od10_calls, 0);
            printf("int03_od10_negotiation=checked rows=%d\n", rows);
            ao.verify_email = NULL; ao.link_workspace = NULL; ao.sync_now = NULL; ao.set_live = NULL; ao.export_start = NULL; ao.status_json = NULL;
        }
        ctx.workspace_ops = NULL;
        ctx.account_ops = NULL;
    }

    /* ---------------- OD-9 / R-9: explicit registry recovery from the packages page (pm unavailable) */
    {
        bbf_ui_recovery_ops ro;
        BBF_STRUCT_INIT_HEADER(ro, bbf_ui_recovery_ops, 1);
        ro.user = &ro; ro.diagnose_json = rd_diag; ro.set_aside = rd_set_aside; ro.resume = rd_resume;
        ctx.recovery_ops = &ro;
        ctx.generation++;
        tk_key(sh, CUI_KEY_ESCAPE, 0);   /* close OV-05 from the quarantine check */
        bb_router_navigate_id(&st.router, "SET-02", NULL, 0, &e);
        tk_frames(sh, 5);
        CHECK(tk_find_ex(sh, bb_t(sh, "rec.title"), 0, 1, NULL) >= 0);
        CHECK_EQ_INT(rd_calls, 0);                                    /* nothing runs on its own */
        CHECK(tk_click(sh, bb_t(sh, "rec.diagnose")));
        tk_frames(sh, 3);
        CHECK_EQ_INT(rd_calls, 1);
        CHECK(tk_find_ex(sh, "corrupt", 0, 1, NULL) >= 0);
        CHECK(tk_click(sh, bb_t(sh, "rec.set_aside")));                /* disabled until confirmed */
        tk_frames(sh, 2);
        CHECK_EQ_INT(rs_calls, 0);
        CHECK(tk_click(sh, bb_t(sh, "rec.confirm")));
        tk_frames(sh, 2);
        r_next_rc = BBF_E_BUSY;                                      /* another process holds the registry */
        CHECK(tk_click(sh, bb_t(sh, "rec.set_aside")));
        tk_frames(sh, 3);
        CHECK_EQ_INT(rs_calls, 1);
        CHECK(!strcmp(r_last_token, "corrupt:1"));                    /* exactly the token shown */
        CHECK(tk_find_ex(sh, bb_t(sh, "rec.busy"), 0, 1, NULL) >= 0);
        CHECK(tk_find_ex(sh, bb_t(sh, "rec.set_aside"), 0, 1, NULL) < 0);   /* no action without a new diagnosis */
        CHECK(tk_click(sh, bb_t(sh, "rec.retry")));                    /* retry = diagnose again */
        tk_frames(sh, 3);
        CHECK_EQ_INT(rd_calls, 2);
        CHECK(tk_click(sh, bb_t(sh, "rec.confirm")));
        tk_frames(sh, 2);
        r_next_rc = BBF_E_CONFLICT;                                  /* changed since shown: re-diagnosed, nothing done */
        CHECK(tk_click(sh, bb_t(sh, "rec.set_aside")));
        tk_frames(sh, 3);
        CHECK_EQ_INT(rs_calls, 2);
        CHECK(!strcmp(r_last_token, "corrupt:2"));
        CHECK_EQ_INT(rd_calls, 3);
        CHECK(tk_find_ex(sh, bb_t(sh, "rec.changed"), 0, 1, NULL) >= 0);
        CHECK(tk_click(sh, bb_t(sh, "rec.set_aside")));                /* the new offer needs its own confirmation */
        tk_frames(sh, 2);
        CHECK_EQ_INT(rs_calls, 2);
        /* interrupted recovery: only Complete or Roll back, each confirmed */
        r_kind = 2;
        CHECK(tk_click(sh, bb_t(sh, "rec.diagnose")));
        tk_frames(sh, 3);
        CHECK(tk_find_ex(sh, bb_t(sh, "rec.set_aside"), 0, 1, NULL) < 0);
        CHECK(tk_find_ex(sh, bb_t(sh, "rec.complete"), 0, 1, NULL) >= 0 && tk_find_ex(sh, bb_t(sh, "rec.rollback"), 0, 1, NULL) >= 0);
        CHECK(tk_click(sh, bb_t(sh, "rec.confirm")));
        tk_frames(sh, 2);
        r_next_rc = BBF_OK;
        CHECK(tk_click(sh, bb_t(sh, "rec.rollback")));
        tk_frames(sh, 3);
        CHECK_EQ_INT(rr_calls, 1);
        CHECK_EQ_INT(rr_action, BBF_PKG_RESUME_ROLLBACK);
        CHECK(!strncmp(r_last_token, "interrupted_recovery:", 21));
        CHECK(tk_find_ex(sh, bb_t(sh, "rec.done"), 0, 1, NULL) >= 0);
        ctx.recovery_ops = NULL;
    }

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
