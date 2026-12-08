/* Core unit test: module host lifecycle over the real DLL boundary (TB-003 / TB-004, BB-CORE-016/018).
 * Trust gate fail-closed, lazy load via require(), A/B/C/D unload contract incl. TIMEOUT that keeps the module loaded,
 * generation after reload, queued job cancelled by unload never runs, dependency edges, capability states + events,
 * diagnostics. Uses only the injectable test module (never shipped). Owner: A-CORE. */
#include "bbf/bbf_host.h"
#include "bbf/bbf_platform.h"
#include "../contract/bbf_check.h"
#include <string.h>

typedef struct bb_echo_v1 { uint32_t abi, size; char *(*echo)(bbf_module_inst *m, const char *s); void (*free_mem)(void *p); } bb_echo_v1;
typedef struct bb_work_v1 {
    uint32_t abi, size;
    void (*set_busy)(bbf_module_inst *m, int n);
    void (*set_cooperative)(bbf_module_inst *m, int on);
    int (*cancel_calls)(bbf_module_inst *m);
} bb_work_v1;

/* ---- trust gate fixture (D implements the real one) */
static int g_verify_calls;
static int fx_verify(void *u, const char *pkg, char *dll, size_t cap, bbf_error *err) {
    (void)u;
    g_verify_calls++;
    if (!strcmp(pkg, "pkg.echo")) { bbf_strlcpy(dll, BB_TEST_MODULE_PATH, cap); return BBF_OK; }
    return bbf_err(err, BBF_E_VERIFY, "trust", "inventory hash mismatch for %s", pkg);
}
static int fx_state(void *u, const char *pkg, char *ver, size_t vcap) {
    (void)u;
    if (!strcmp(pkg, "pkg.echo") || !strcmp(pkg, "pkg.tampered")) { bbf_strlcpy(ver, "1.0.0", vcap); return BBF_CAP_INSTALLED; }
    return BBF_CAP_NOT_INSTALLED;
}

/* ---- builtin client module that depends on echo@1 through the host API */
struct bbf_module_inst { const bb_echo_v1 *echo; bbf_module_inst *prov; };
static bbf_module_inst g_client;
static int cl_create(const bbf_host_api *h, const char *dir, bbf_module_inst **out, char *err, size_t el) {
    (void)dir;
    g_client.echo = (const bb_echo_v1 *)h->require("bb.test.client", "echo@1", &g_client.prov);
    if (!g_client.echo) { bbf_strlcpy(err, "echo@1 unavailable", el); return BBF_E_DEPENDENCY; }
    *out = &g_client;
    return BBF_OK;
}
static void cl_destroy(bbf_module_inst *m) { (void)m; memset(&g_client, 0, sizeof g_client); }
static const void *cl_query(bbf_module_inst *m, const char *c) { (void)m; (void)c; return NULL; }
static int cl_work(bbf_module_inst *m) { (void)m; return 0; }
static void cl_cancel(bbf_module_inst *m) { (void)m; }
static void cl_res(bbf_module_inst *m, bbf_mod_resources *r) { (void)m; (void)r; }
static const bbf_module_desc CLIENT = { BBF_MODULE_ABI, (uint32_t)sizeof(bbf_module_desc), "bb.test.client", "0.1.0", 1, 1,
    "", "echo@1", cl_create, cl_destroy, cl_query, cl_work, cl_cancel, cl_res };
static const bbf_module_desc BAD = { 9, (uint32_t)sizeof(bbf_module_desc), "bb.test.bad", "0.1.0", 1, 1,
    "", "", cl_create, cl_destroy, cl_query, cl_work, cl_cancel, cl_res };

/* ---- jobs */
static int quick_job(bbf_job *j, void *arg) { (void)j; (*(int *)arg)++; return BBF_OK; }
static int coop_job(bbf_job *j, void *arg) {
    (void)arg;
    while (!bbf_job_cancelled(j)) bbf_sleep_ms(5);
    return BBF_CANCELLED;
}

static int g_events, g_last_state;
static void on_cap(void *u, const char *cap, int st) { (void)u; if (!strcmp(cap, "echo@1")) { g_events++; g_last_state = st; } }

static bbf_host *make_host(bbf_jobs *js, const bbf_trust_gate *tg) {
    bbf_host_config hc;
    bbf_error e;
    BBF_STRUCT_INIT_HEADER(hc, bbf_host_config, 1);
    hc.jobs = js;
    hc.trust = tg;
    hc.locale = "fa";
    return bbf_host_new(&hc, &e);
}

int main(void) {
    bbf_error e;
    bbf_jobs_config jc;
    bbf_jobs *js;
    bbf_host *h;
    bbf_host_config hc;
    bbf_trust_gate tg;
    bbf_mod_info mi;
    bbf_cap_info ci;
    bbf_module_inst *inst = NULL;
    const bb_echo_v1 *echo;
    const bb_work_v1 *work;
    char *s;
    int ja, mw, dp, counter = 0;

    CHECK(bbf_platform_init(&e) == BBF_OK);
    BBF_STRUCT_INIT_HEADER(jc, bbf_jobs_config, 1);
    jc.workers = 1;
    js = bbf_jobs_new(&jc, &e);
    CHECK(js != NULL);
    BBF_STRUCT_INIT_HEADER(mi, bbf_mod_info, 1);
    BBF_STRUCT_INIT_HEADER(ci, bbf_cap_info, 1);

    /* config negotiation */
    BBF_STRUCT_INIT_HEADER(hc, bbf_host_config, 1);
    CHECK(bbf_host_new(&hc, &e) == NULL && e.code == BBF_E_ARG);              /* no job pool */
    hc.jobs = js; hc.size = 8;
    CHECK(bbf_host_new(&hc, &e) == NULL && e.code == BBF_E_INCOMPATIBLE);

    /* ---- no trust gate: fail-closed */
    h = make_host(js, NULL);
    CHECK(h != NULL);
    CHECK(make_host(js, NULL) == NULL);                                         /* one host per process */
    CHECK(bbf_host_declare(h, "bb.test.echo", "pkg.echo", NULL) == BBF_OK);
    CHECK(bbf_host_info_by_id(h, "bb.test.echo", &mi) == BBF_OK && mi.state == BBF_MOD_UNAVAILABLE);
    CHECK(bbf_host_load(h, "bb.test.echo", &e) == BBF_E_UNAVAILABLE);
    CHECK(bbf_host_require(h, "echo@1", &inst, &e) == NULL && e.code == BBF_E_UNAVAILABLE && inst == NULL);
    CHECK(!bbf_dl_is_loaded(BB_TEST_MODULE_FILE));
    CHECK(bbf_host_declare(h, "bb.test.bad", NULL, &BAD) == BBF_E_INCOMPATIBLE);   /* builtin negotiation */
    CHECK(bbf_host_declare(h, "bb.test.echo", "pkg.echo", NULL) == BBF_E_STATE);    /* duplicate */
    bbf_host_free(h);

    /* ---- trust gate fixture */
    BBF_STRUCT_INIT_HEADER(tg, bbf_trust_gate, 1);
    tg.verify_native_entry = fx_verify;
    tg.package_state = fx_state;
    h = make_host(js, &tg);
    CHECK(h != NULL);
    if (!h) return CHECK_DONE("test_host");
    CHECK(bbf_caps_subscribe(h, on_cap, NULL) == BBF_OK);
    CHECK(bbf_host_declare(h, "bb.test.echo", "pkg.echo", NULL) == BBF_OK);
    CHECK(bbf_host_declare(h, "bb.test.tampered", "pkg.tampered", NULL) == BBF_OK);
    CHECK(bbf_host_declare(h, "bb.test.absent", "pkg.absent", NULL) == BBF_OK);
    CHECK(bbf_host_count(h) == 3);
    CHECK(bbf_host_info_by_id(h, "bb.test.echo", &mi) == BBF_OK && mi.state == BBF_MOD_INSTALLED && !strcmp(mi.version, "1.0.0"));
    CHECK(!bbf_host_is_loaded(h, "bb.test.echo") && !bbf_dl_is_loaded(BB_TEST_MODULE_FILE));   /* installed != loaded */

    /* tampered package: trust gate refuses, FAILED with message, nothing mapped */
    CHECK(bbf_host_load(h, "bb.test.tampered", &e) == BBF_E_VERIFY);
    CHECK(bbf_host_info_by_id(h, "bb.test.tampered", &mi) == BBF_OK && mi.state == BBF_MOD_FAILED && strstr(mi.message, "mismatch"));
    CHECK(bbf_host_load(h, "bb.test.absent", &e) == BBF_E_UNAVAILABLE);

    /* lazy load through require() */
    echo = (const bb_echo_v1 *)bbf_host_require(h, "echo@1", &inst, &e);
    CHECK(echo != NULL && inst != NULL);
    if (!echo) { printf("require: %s\n", e.message); bbf_host_free(h); bbf_jobs_free(js); return CHECK_DONE("test_host"); }
    s = echo->echo(inst, "سلام");
    CHECK(s && !strcmp(s, "echo:سلام"));
    echo->free_mem(s);
    CHECK(bbf_dl_is_loaded(BB_TEST_MODULE_FILE) && bbf_host_is_loaded(h, "bb.test.echo"));
    CHECK(bbf_host_info_by_id(h, "bb.test.echo", &mi) == BBF_OK && mi.state == BBF_MOD_READY && mi.loads == 1 && !mi.builtin);
    CHECK(bbf_caps_find(h, "echo@1", &ci) == BBF_OK && ci.state == BBF_CAP_READY && !strcmp(ci.provider_module, "bb.test.echo"));
    CHECK(g_events > 0 && g_last_state == BBF_CAP_READY);
    CHECK(bbf_caps_count(h) >= 2);
    work = (const bb_work_v1 *)bbf_host_require(h, "bb.test.work@1", &inst, &e);
    CHECK(work != NULL);

    /* A: normal completion */
    {
        bbf_job *j = bbf_host_submit(h, "bb.test.echo", "quick", quick_job, &counter, &e);
        CHECK(j && bbf_job_wait(j, 5000) && bbf_job_result(j) == BBF_OK && counter == 1);
        bbf_job_release(j);
        bbf_host_refresh(h);
        CHECK(bbf_host_info_by_id(h, "bb.test.echo", &mi) == BBF_OK && mi.state == BBF_MOD_READY);
    }
    /* B: explicit cancel of one job; module stays loaded */
    {
        bbf_job *j = bbf_host_submit(h, "bb.test.echo", "coop", coop_job, NULL, &e);
        CHECK(j != NULL);
        bbf_job_cancel(j);
        CHECK(bbf_job_wait(j, 5000) && bbf_job_result(j) == BBF_CANCELLED);
        bbf_job_release(j);
        CHECK(bbf_host_is_loaded(h, "bb.test.echo"));
    }
    /* C: non-destructive check while a job runs; unload_if_idle refuses */
    {
        bbf_job *j = bbf_host_submit(h, "bb.test.echo", "coop", coop_job, NULL, &e);
        CHECK(bbf_host_unload_check(h, "bb.test.echo", &ja, &mw, &dp) == BBF_E_BUSY && ja == 1 && mw == 0 && dp == 0);
        CHECK(bbf_host_unload_if_idle(h, "bb.test.echo", &e) == BBF_E_BUSY);
        CHECK(!bbf_job_cancelled(j) && bbf_host_is_loaded(h, "bb.test.echo"));   /* nothing cancelled */
        bbf_job_cancel(j);
        bbf_job_wait(j, 5000);
        bbf_job_release(j);
    }
    /* D (timeout): non-cooperative module work -> TIMEOUT, module stays loaded and usable */
    {
        double t0 = bbf_now();
        work->set_busy(inst, 1);
        CHECK(bbf_host_unload(h, "bb.test.echo", 200, &e) == BBF_E_TIMEOUT);
        CHECK(bbf_now() - t0 >= 0.18);
        CHECK(bbf_host_is_loaded(h, "bb.test.echo") && bbf_dl_is_loaded(BB_TEST_MODULE_FILE));
        CHECK(bbf_host_info_by_id(h, "bb.test.echo", &mi) == BBF_OK && mi.state == BBF_MOD_BUSY && mi.unloads == 0);
        CHECK(work->cancel_calls(inst) == 1);
        s = echo->echo(inst, "still");                                         /* pointers still valid */
        CHECK(s && !strcmp(s, "echo:still"));
        echo->free_mem(s);
    }
    /* D (drained): cooperative module + a queued job that must never run */
    {
        int ran = 0;
        bbf_job *running, *queued;
        work->set_cooperative(inst, 1);
        running = bbf_host_submit(h, "bb.test.echo", "running", coop_job, NULL, &e);
        queued = bbf_host_submit(h, "bb.test.echo", "queued", quick_job, &ran, &e);
        CHECK(running && queued);
        CHECK(bbf_host_unload(h, "bb.test.echo", 5000, &e) == BBF_OK);
        CHECK(bbf_job_done(running) && bbf_job_result(running) == BBF_CANCELLED);
        CHECK(bbf_job_done(queued) && bbf_job_result(queued) == BBF_CANCELLED);
        bbf_job_release(running); bbf_job_release(queued);
        CHECK(!bbf_host_is_loaded(h, "bb.test.echo"));
        CHECK(!bbf_dl_is_loaded(BB_TEST_MODULE_FILE));                         /* unmapped */
        CHECK(bbf_host_info_by_id(h, "bb.test.echo", &mi) == BBF_OK && mi.state == BBF_MOD_INSTALLED && mi.unloads == 1);
        CHECK(bbf_host_submit(h, "bb.test.echo", "late", quick_job, &ran, &e) == NULL && e.code == BBF_E_STATE);
        CHECK(bbf_caps_find(h, "echo@1", &ci) == BBF_OK && ci.state == BBF_CAP_INSTALLED);
        (void)ran;
    }
    /* reload = new generation; dependency edge from a builtin client blocks unloading the provider */
    {
        CHECK(bbf_host_declare(h, "bb.test.client", NULL, &CLIENT) == BBF_OK);
        CHECK(bbf_host_load(h, "bb.test.client", &e) == BBF_OK);                /* loads echo lazily via host API */
        CHECK(g_client.echo != NULL);
        CHECK(bbf_host_info_by_id(h, "bb.test.echo", &mi) == BBF_OK && mi.loads == 2);
        CHECK(bbf_host_unload_check(h, "bb.test.echo", &ja, &mw, &dp) == BBF_E_BUSY && dp == 1);
        CHECK(bbf_host_unload(h, "bb.test.echo", 1000, &e) == BBF_E_BUSY && bbf_host_is_loaded(h, "bb.test.echo"));
        CHECK(bbf_host_unload(h, "bb.test.client", 1000, &e) == BBF_OK);
        CHECK(bbf_host_unload_if_idle(h, "bb.test.echo", &e) == BBF_OK && !bbf_dl_is_loaded(BB_TEST_MODULE_FILE));
    }
    /* diagnostics + NULL contract */
    {
        char *d = bbf_host_diag_json(h);
        CHECK(d && strstr(d, "\"bb.test.echo\"") && strstr(d, "\"trust_gate\":true") && strstr(d, "\"mapped\":false"));
        bbf_free(d);
        CHECK(bbf_host_unload(h, "bb.test.echo", 0, &e) == BBF_E_STATE);
        CHECK(bbf_host_load(h, "nope", &e) == BBF_E_NOT_FOUND);
        CHECK(bbf_host_count(NULL) == BBF_E_ARG && bbf_host_diag_json(NULL) == NULL);
        mi.size = 8;
        CHECK(bbf_host_info(h, 0, &mi) == BBF_E_INCOMPATIBLE);
    }
    /* free with a loaded module unloads it */
    CHECK(bbf_host_load(h, "bb.test.echo", &e) == BBF_OK && bbf_dl_is_loaded(BB_TEST_MODULE_FILE));
    bbf_host_free(h);
    CHECK(!bbf_dl_is_loaded(BB_TEST_MODULE_FILE));
    CHECK(g_verify_calls >= 3);
    bbf_jobs_free(js);
    return CHECK_DONE("test_host");
}
