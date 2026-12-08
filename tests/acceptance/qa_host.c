/* E-QA TB-004/TB-007 host lifecycle with an E-authored builtin module fixture (qa.echo): lazy load, capability
 * require, non-destructive check, unload-if-idle, cancel-and-unload with TIMEOUT keeping the module loaded, drained
 * unload + handle invalidation (generation), dependents, failed load + retry, fail-closed native trust, repeated
 * lifecycle accounting. Contract: bbf_host.h unload contract A-D, bbf_module.h, bbf_caps.h. */
#include "qa.h"
#include "bbf/bbf_host.h"
#include "bbf/bbf_platform.h"

/* ---- fixture module (E-authored; never shipped) */
typedef struct qa_echo_tbl { uint32_t abi, size; int (*ping)(bbf_module_inst *m, int x); } qa_echo_tbl;
struct bbf_module_inst { int magic; };
static int n_create, n_destroy, n_cancel_all;
static volatile int fx_work;            /* active_work() result */
static volatile int fx_honour_cancel = 1;
static int fx_ping(bbf_module_inst *m, int x) { return (m && m->magic == 0x5151) ? x + 1 : -1; }
static const qa_echo_tbl fx_tbl = { 1, sizeof(qa_echo_tbl), fx_ping };
static int fx_create(const bbf_host_api *h, const char *dir, bbf_module_inst **o, char *err, size_t el) {
    static struct bbf_module_inst inst; (void)dir; (void)err; (void)el;
    if (!h || h->abi == 0 || h->core_api != BBF_CORE_API_VERSION || !o) return BBF_E_ARG;
    inst.magic = 0x5151; *o = &inst; n_create++; return BBF_OK;
}
static void fx_destroy(bbf_module_inst *m) { if (m) m->magic = 0xdead; n_destroy++; }
static const void *fx_query(bbf_module_inst *m, const char *cap) { (void)m; return (cap && strcmp(cap, "qa.echo@1") == 0) ? &fx_tbl : NULL; }
static int fx_active(bbf_module_inst *m) { (void)m; return fx_work; }
static void fx_cancel(bbf_module_inst *m) { (void)m; n_cancel_all++; if (fx_honour_cancel) fx_work = 0; }
static void fx_res(bbf_module_inst *m, bbf_mod_resources *o) { (void)m; if (o) { o->worker_threads = 0; o->open_handles = 0; o->bytes_reserved = 0; o->rendering = 0; } }
static bbf_module_desc fx_desc(const char *id, const char *provides, const char *req) {
    bbf_module_desc d; memset(&d, 0, sizeof d);
    d.abi = BBF_MODULE_ABI; d.size = (uint32_t)sizeof d; d.id = id; d.version = "1.0.0"; d.core_api_min = 1; d.core_api_max = 1;
    d.provides = provides; d.requires_caps = req; d.create = fx_create; d.destroy = fx_destroy; d.query = fx_query;
    d.active_work = fx_active; d.cancel_all = fx_cancel; d.resources = fx_res; return d;
}
static int dep_create(const bbf_host_api *h, const char *dir, bbf_module_inst **o, char *err, size_t el) {
    static struct bbf_module_inst inst; bbf_module_inst *prov = NULL; (void)dir; (void)err; (void)el;
    if (!h || !h->require || !h->require("qa.dep", "qa.echo@1", &prov)) return BBF_E_DEPENDENCY;
    inst.magic = 0x5151; *o = &inst; return BBF_OK;
}
static int flaky_fail;
static int flaky_create(const bbf_host_api *hh, const char *dir, bbf_module_inst **o, char *err, size_t el) {
    if (flaky_fail) { if (err && el) bbf_strlcpy(err, "qa: simulated create failure", el); return BBF_E_IO; }
    return fx_create(hh, dir, o, err, el);
}
static int trust_calls;
static int gate_deny(void *u, const char *pkg, char *path, size_t cap, bbf_error *err) {
    (void)u; (void)pkg; (void)path; (void)cap; trust_calls++; return bbf_err(err, BBF_E_UNTRUSTED, "pkg", "qa: deny");
}
static int gate_state(void *u, const char *pkg, char *v, size_t vc) { (void)u; (void)pkg; if (v && vc) v[0] = 0; return BBF_CAP_INSTALLED; }
static int job_spin(bbf_job *j, void *a) { volatile int *started = (volatile int *)a; *started = 1; while (!bbf_job_cancelled(j)) qa_sleep_ms(2); return BBF_CANCELLED; }

int main(void) {
    bbf_error e; bbf_jobs_config jc; bbf_jobs *js; bbf_host_config hc; bbf_host *h; bbf_mod_info mi;
    bbf_module_desc echo = fx_desc("qa.echo", "qa.echo@1", ""), dep = fx_desc("qa.dep", "qa.dep@1", "qa.echo@1");
    bbf_module_desc bad = fx_desc("qa.bad", "qa.bad@1", "");
    bbf_trust_gate tg; int i;
    qa_begin("host");
    /* QA fix 2026-12-08: callers must initialise the {abi,size} header (bbf_contract.h); v1 of this suite did not */
    memset(&mi, 0, sizeof mi); mi.abi = 1; mi.size = (uint32_t)sizeof mi;
    bbf_platform_init(&e);
    qa_expect("HST-00", strcmp(bbf_mod_state_name(BBF_MOD_NOT_IMPLEMENTED), "NOT_IMPLEMENTED") == 0 ||
              strstr(bbf_mod_state_name(BBF_MOD_NOT_IMPLEMENTED), "NOT_IMPLEMENTED") != NULL, "module state names (implemented at G0)");
    qa_expect("HST-00b", bbf_host_load(NULL, "x", &e) == BBF_E_ARG && bbf_host_count(NULL) <= 0 && bbf_host_is_loaded(NULL, "x") == 0 &&
              bbf_host_require(NULL, "x@1", NULL, &e) == NULL, "NULL host handle is safe");

    memset(&jc, 0, sizeof jc); jc.abi = 1; jc.size = (uint32_t)sizeof jc; jc.workers = 2;
    js = bbf_jobs_new(&jc, &e);
    memset(&hc, 0, sizeof hc); hc.abi = 1; hc.size = (uint32_t)sizeof hc; hc.jobs = js; hc.trust = NULL; hc.locale = "en";
    h = bbf_host_new(&hc, &e);
    if (!h) { qa_gate("HST-01", e.code == BBF_OK ? BBF_E_INTERNAL : e.code, "bbf_host_new", "HST-02..HST-20 (TB-004 unload contract A-D, TB-007 cycles)"); bbf_jobs_free(js); return qa_end(); }
    qa_pass("HST-01", "host created");

    qa_expect_status("HST-02", bbf_host_declare(h, "qa.echo", NULL, &echo), BBF_OK, "declare builtin qa.echo");
    qa_expect("HST-03", bbf_host_info_by_id(h, "qa.echo", &mi) == BBF_OK && mi.loads == 0 && mi.builtin == 1 &&
              mi.state != BBF_MOD_READY && n_create == 0, "declared but not loaded (lazy, no create())");
    qa_expect_status("HST-04", bbf_host_load(h, "qa.echo", &e), BBF_OK, "load qa.echo");
    qa_expect("HST-05", bbf_host_info_by_id(h, "qa.echo", &mi) == BBF_OK && mi.state == BBF_MOD_READY && mi.loads == 1 &&
              n_create == 1 && bbf_host_is_loaded(h, "qa.echo"), "READY, loads=1, create() once");
    {
        bbf_module_inst *inst = NULL; const qa_echo_tbl *t = (const qa_echo_tbl *)bbf_host_require(h, "qa.echo@1", &inst, &e);
        qa_expect("HST-06", t && inst && t->abi == 1 && t->ping(inst, 41) == 42, "require returns the table + instance");
        t = (const qa_echo_tbl *)bbf_host_require(h, "qa.echo@2", &inst, &e);
        qa_expect("HST-07", t == NULL, "different major qa.echo@2 not served");
        t = (const qa_echo_tbl *)bbf_host_require(h, "qa.missing@1", &inst, &e);
        qa_expect("HST-08", t == NULL && e.code == BBF_E_UNAVAILABLE, "unknown capability -> NULL + UNAVAILABLE (%s)", bbf_status_name(e.code));
    }
    {   /* C: non-destructive check + unload_if_idle */
        int jobs = -1, work = -1, deps = -1; fx_work = 1; n_cancel_all = 0;
        bbf_host_unload_check(h, "qa.echo", &jobs, &work, &deps);
        qa_expect("HST-09", work > 0 && n_cancel_all == 0 && bbf_host_is_loaded(h, "qa.echo"), "unload_check reports module work, cancels nothing");
        qa_expect("HST-10", bbf_host_unload_if_idle(h, "qa.echo", &e) == BBF_E_BUSY && bbf_host_is_loaded(h, "qa.echo") && n_cancel_all == 0,
                  "unload_if_idle -> BUSY, untouched");
        /* D: cancel-and-unload, module ignores cancel -> TIMEOUT, stays loaded, pointers valid */
        fx_honour_cancel = 0;
        {
            double t0 = qa_wall(); int r = bbf_host_unload(h, "qa.echo", 150, &e);
            qa_expect("HST-11", r == BBF_E_TIMEOUT && n_cancel_all >= 1 && bbf_host_is_loaded(h, "qa.echo") && n_destroy == 0 &&
                      qa_wall() - t0 < 2.0, "undrained unload -> BBF_E_TIMEOUT, still loaded, destroy() not called (%s)", bbf_status_name(r));
        }
        fx_honour_cancel = 1;
        qa_expect("HST-12", bbf_host_unload(h, "qa.echo", 2000, &e) == BBF_OK && !bbf_host_is_loaded(h, "qa.echo") && n_destroy == 1 &&
                  bbf_host_info_by_id(h, "qa.echo", &mi) == BBF_OK && mi.unloads == 1, "drained unload -> OK, destroy() once, unloads=1");
    }
    {   /* B: job cancel leaves the module loaded; D cancels queued/running jobs */
        volatile int started = 0; bbf_job *j;
        bbf_host_load(h, "qa.echo", &e);
        j = bbf_host_submit(h, "qa.echo", "spin", job_spin, (void *)&started, &e);
        while (j && !started) qa_sleep_ms(1);
        {
            int jobs = 0, work = 0, deps = 0; bbf_host_unload_check(h, "qa.echo", &jobs, &work, &deps);
            qa_expect("HST-13", j && jobs >= 1, "running module job counted by unload_check (jobs=%d)", jobs);
        }
        bbf_job_cancel(j);
        qa_expect("HST-14", bbf_job_wait(j, 3000) == 1 && bbf_job_result(j) == BBF_CANCELLED && bbf_host_is_loaded(h, "qa.echo"),
                  "explicit job cancel -> CANCELLED, module stays loaded");
        bbf_job_release(j); started = 0;
        j = bbf_host_submit(h, "qa.echo", "spin2", job_spin, (void *)&started, &e);
        while (j && !started) qa_sleep_ms(1);
        qa_expect("HST-15", bbf_host_unload(h, "qa.echo", 3000, &e) == BBF_OK && bbf_job_wait(j, 3000) == 1 &&
                  bbf_job_result(j) == BBF_CANCELLED, "cancel-and-unload cancels the module's running job then unloads");
        bbf_job_release(j);
        qa_expect("HST-16", bbf_host_submit(h, "qa.echo", "after", job_spin, (void *)&started, &e) == NULL, "submit to an unloaded module -> NULL");
    }
    {   /* dependents */
        dep.create = dep_create;
        bbf_host_declare(h, "qa.dep", NULL, &dep);
        if (bbf_host_load(h, "qa.dep", &e) == BBF_OK) {
            n_cancel_all = 0;
            qa_expect("HST-17", bbf_host_unload(h, "qa.echo", 500, &e) == BBF_E_BUSY && n_cancel_all == 0 && bbf_host_is_loaded(h, "qa.echo"),
                      "provider with a loaded dependent -> BUSY immediately, nothing cancelled");
            bbf_host_unload(h, "qa.dep", 1000, &e);
        } else qa_fail("HST-17", "dependent module failed to load via host_api->require (%s)", bbf_status_name(e.code));
        bbf_host_unload(h, "qa.echo", 1000, &e);
    }
    {   /* incompatible builtin: refusing at declare or failing the load are both fail-closed (QA fix 2026-12-08:
         * the first version required load-time failure, which the contract does not state) */
        int rd, rl;
        bad.abi = 2;
        rd = bbf_host_declare(h, "qa.bad", NULL, &bad);
        rl = bbf_host_load(h, "qa.bad", &e);
        qa_expect("HST-18", rl != BBF_OK && !bbf_host_is_loaded(h, "qa.bad") &&
                  (rd == BBF_E_INCOMPATIBLE || (rl == BBF_E_INCOMPATIBLE && bbf_host_info_by_id(h, "qa.bad", &mi) == BBF_OK &&
                   mi.state == BBF_MOD_FAILED && mi.message[0])),
                  "incompatible builtin never loads (declare %s, load %s)", bbf_status_name(rd), bbf_status_name(rl));
    }
    {   /* create() failure -> FAILED with message, retry allowed */
        bbf_module_desc fl = fx_desc("qa.flaky", "qa.flaky@1", "");
        fl.create = flaky_create; flaky_fail = 1;
        bbf_host_declare(h, "qa.flaky", NULL, &fl);
        qa_expect("HST-18b", bbf_host_load(h, "qa.flaky", &e) != BBF_OK && bbf_host_info_by_id(h, "qa.flaky", &mi) == BBF_OK &&
                  mi.state == BBF_MOD_FAILED && mi.message[0], "create() failure -> FAILED with message (%s)", mi.message);
        flaky_fail = 0;
        qa_expect("HST-18c", bbf_host_load(h, "qa.flaky", &e) == BBF_OK && bbf_host_is_loaded(h, "qa.flaky"), "retry after failure loads");
        bbf_host_unload(h, "qa.flaky", 1000, &e);
    }
    {   /* PH02-DEC-017: one host per process */
        bbf_error e2; bbf_host *h2 = bbf_host_new(&hc, &e2);
        qa_expect("HST-18d", h2 == NULL && e2.code == BBF_E_STATE, "second concurrent host refused with BBF_E_STATE (DEC-017)");
        if (h2) bbf_host_free(h2);
    }
    {   /* fail-closed trust for non-builtin modules */
        qa_expect("HST-19", bbf_host_declare(h, "qa.native", "qa-native-pkg", NULL) != BBF_OK || bbf_host_load(h, "qa.native", &e) != BBF_OK,
                  "native module without a trust gate never loads");
    }
    {   /* repeated lifecycle (TB-007) */
        int ok = 1, c0 = n_create, d0 = n_destroy;
        for (i = 0; i < 200 && ok; i++) {
            if (bbf_host_load(h, "qa.echo", &e) != BBF_OK) ok = 0;
            if (bbf_host_unload(h, "qa.echo", 1000, &e) != BBF_OK) ok = 0;
        }
        bbf_host_info_by_id(h, "qa.echo", &mi);
        qa_expect("HST-20", ok && n_create - c0 == 200 && n_destroy - d0 == 200 && mi.loads == mi.unloads,
                  "200 load/unload cycles balanced (loads=%d unloads=%d)", mi.loads, mi.unloads);
    }
    {
        bbf_cap_info ci; memset(&ci, 0, sizeof ci); ci.abi = 1; ci.size = (uint32_t)sizeof ci;
        int r = bbf_caps_find(h, "qa.echo@1", &ci);
        if (r == BBF_E_NOT_IMPLEMENTED) qa_blocked("CAPS-01", "capability discovery not implemented");
        else qa_expect("CAPS-01", r == BBF_OK && strcmp(ci.provider_module, "qa.echo") == 0 && ci.state >= 0 && ci.state < BBF_CAP_STATE_COUNT,
                       "capability discovery names provider and a valid state");
    }
    bbf_host_load(h, "qa.echo", &e);
    { int d0 = n_destroy; bbf_host_free(h); qa_expect("HST-21", n_destroy == d0 + 1, "host_free unloads loaded modules"); }
    {   /* trust gate verdict is final: a denying gate aborts the native load (fail-closed) */
        bbf_host *h2; memset(&tg, 0, sizeof tg); tg.abi = 1; tg.size = (uint32_t)sizeof tg;
        tg.verify_native_entry = gate_deny; tg.package_state = gate_state; hc.trust = &tg;
        h2 = bbf_host_new(&hc, &e);
        if (!h2) qa_fail("HST-22", "second host with trust gate not created (%s)", bbf_status_name(e.code));
        else {
            int r; bbf_host_declare(h2, "qa.native", "qa-native-pkg", NULL); r = bbf_host_load(h2, "qa.native", &e);
            qa_expect("HST-22", r != BBF_OK && trust_calls >= 1 && !bbf_host_is_loaded(h2, "qa.native"),
                      "denying trust gate is consulted and aborts the load (%s)", bbf_status_name(r));
            bbf_host_free(h2);
        }
    }
    bbf_jobs_free(js);
    return qa_end();
}
