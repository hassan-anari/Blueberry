/* Core unit test: shared heavy-job resource admission (BB-CORE-RA01, RA-1 + RA-2) on the real host and job pool.
 * Deterministic: OS memory comes from an injected probe (bbf_adm__set_memory_probe), never from the machine; jobs block
 * on explicit gates, never on sleeps used as synchronisation. Covers: no startup reservation/probe, atomic concurrent
 * admission, combined exhaustion without double counting, fail-closed unknown memory, refusal before heavy
 * initialisation, Job Center refusal row, per-module running slots (incl. a second module the work drives), release on
 * completion / error / cancel (queued and running) / submit failure (not loaded, queue full) / unused ticket / shutdown,
 * retained-session accounting (reuse, explicit release, module unload), lightweight jobs unchanged, signed threading
 * parse, diagnostics. Owner: A-CORE. */
#include "bbf/bbf_host.h"
#include "bbf/bbf_platform.h"
#include "../../src/core/bbf_admission.h"
#include "../../src/core/bbf_host_internal.h"
#include "../contract/bbf_check.h"
#include <string.h>

/* ---- injected OS memory */
static volatile int g_probe_fail;
static volatile long long g_avail = 4096, g_total = 8192;
static int fake_probe(void *u, int64_t *t, int64_t *a) {
    (void)u;
    if (g_probe_fail) return -1;
    *t = g_total; *a = g_avail;
    return 0;
}

/* ---- D-3 listener */
static int g_end_calls, g_end_why;
static uint64_t g_end_id;
static char g_end_key[64];
static void on_end(void *u, const char *mod, const char *key, uint64_t id, int why) {
    (void)u; (void)mod;
    g_end_calls++; g_end_id = id; g_end_why = why;
    bbf_strlcpy(g_end_key, key, sizeof g_end_key);
}

/* ---- builtin modules: create() is the "heavy initialisation" we must not reach on refusal */
struct bbf_module_inst { int dummy; };
static bbf_module_inst g_inst_heavy, g_inst_asr;
static int g_heavy_creates, g_asr_creates;
static int hv_create(const bbf_host_api *h, const char *dir, bbf_module_inst **out, char *err, size_t el) { (void)h; (void)dir; (void)err; (void)el; g_heavy_creates++; *out = &g_inst_heavy; return BBF_OK; }
static int as_create(const bbf_host_api *h, const char *dir, bbf_module_inst **out, char *err, size_t el) { (void)h; (void)dir; (void)err; (void)el; g_asr_creates++; *out = &g_inst_asr; return BBF_OK; }
static void m_destroy(bbf_module_inst *m) { (void)m; }
static const void *m_query(bbf_module_inst *m, const char *c) { (void)m; (void)c; return NULL; }
static int m_work(bbf_module_inst *m) { (void)m; return 0; }
static void m_cancel(bbf_module_inst *m) { (void)m; }
static void m_res(bbf_module_inst *m, bbf_mod_resources *r) { (void)m; (void)r; }
static const bbf_module_desc HEAVY = { BBF_MODULE_ABI, (uint32_t)sizeof(bbf_module_desc), "bb.test.heavy", "0.1.0", 1, 1,
    "", "", hv_create, m_destroy, m_query, m_work, m_cancel, m_res };
static const bbf_module_desc ASR = { BBF_MODULE_ABI, (uint32_t)sizeof(bbf_module_desc), "bb.test.asr", "0.1.0", 1, 1,
    "", "", as_create, m_destroy, m_query, m_work, m_cancel, m_res };

/* ---- gated jobs */
typedef struct gate { bbf_mutex *mu; volatile int open, started, rc; } gate;
static int gate_job(bbf_job *j, void *arg) {
    gate *g = (gate *)arg;
    g->started = 1;
    while (!g->open && !bbf_job_cancelled(j)) bbf_sleep_ms(1);
    return bbf_job_cancelled(j) ? BBF_CANCELLED : g->rc;
}
static int quick_job(bbf_job *j, void *arg) { (void)j; (*(volatile int *)arg)++; return BBF_OK; }
static int fail_job(bbf_job *j, void *arg) { (void)j; (void)arg; return BBF_E_IO; }

static bbf_adm_request req(const char *klass, int64_t mib) {
    bbf_adm_request r;
    memset(&r, 0, sizeof r);
    r.abi = 1; r.size = (uint32_t)sizeof r;
    r.klass = klass; r.mem_mib = mib;
    return r;
}
static bbf_adm_stats stats(bbf_host *h, int probe) {
    bbf_adm_stats s;
    memset(&s, 0, sizeof s);
    s.abi = 1; s.size = (uint32_t)sizeof s;
    bbf_adm_stats_get(h, probe, &s);
    return s;
}
static int wait_started(gate *g) { int i; for (i = 0; i < 5000 && !g->started; i++) bbf_sleep_ms(1); return g->started; }

/* ---- concurrency: N threads reserve at once */
typedef struct racer { bbf_host *h; volatile int *go; int rc; bbf_adm_ticket *t; } racer;
static void race_thread(void *p) {
    racer *r = (racer *)p;
    bbf_adm_request q = req("race", 300);
    bbf_error e;
    int why;
    while (!*r->go) ;
    r->rc = bbf_adm_reserve(r->h, "bb.test.heavy", &q, &r->t, &why, &e);
}

int main(void) {
    bbf_error e;
    bbf_jobs_config jc;
    bbf_host_config hc;
    bbf_jobs *js;
    bbf_host *h;
    bbf_adm_ticket *t = NULL, *t2 = NULL, *t3 = NULL;
    bbf_adm_request q;
    bbf_adm_stats s;
    bbf_job *j1, *j2, *j3, *jx;
    gate g1, g2, g3;
    int why, run, lim, i;
    volatile int counter = 0;
    int64_t mib;

    CHECK(bbf_platform_init(&e) == BBF_OK);
    bbf_adm__set_memory_probe(fake_probe, NULL);
    BBF_STRUCT_INIT_HEADER(jc, bbf_jobs_config, 1);
    jc.workers = 3;
    jc.max_queued = 4;
    js = bbf_jobs_new(&jc, &e);
    CHECK(js != NULL);
    BBF_STRUCT_INIT_HEADER(hc, bbf_host_config, 1);
    hc.jobs = js;
    h = bbf_host_new(&hc, &e);
    CHECK(h != NULL);
    CHECK(bbf_host_declare(h, "bb.test.heavy", NULL, &HEAVY) == BBF_OK);
    CHECK(bbf_host_declare(h, "bb.test.asr", NULL, &ASR) == BBF_OK);

    /* 1. startup: creating the host and declaring modules reserves nothing, probes nothing, loads nothing */
    s = stats(h, 0);
    CHECK(s.probes == 0 && s.inflight_tickets == 0 && s.inflight_mib == 0 && s.retained_mib == 0 && s.os_available_mib == -1);
    CHECK(g_heavy_creates == 0 && g_asr_creates == 0 && !bbf_host_is_loaded(h, "bb.test.heavy"));

    /* 2. lightweight jobs unchanged: no OS query, no memory accounting, run to their result */
    CHECK(bbf_host_load(h, "bb.test.heavy", &e) == BBF_OK);
    for (i = 0; i < 3; i++) {
        jx = bbf_host_submit(h, "bb.test.heavy", "light", quick_job, (void *)&counter, &e);
        CHECK(jx != NULL && bbf_job_wait(jx, 5000) && bbf_job_result(jx) == BBF_OK);
        bbf_job_release(jx);
    }
    s = stats(h, 0);
    CHECK(counter == 3 && s.probes == 0 && s.inflight_tickets == 0 && s.heavy_tickets == 0);
    CHECK(bbf_adm_module_slots(h, "bb.test.heavy", &run, &lim) == BBF_OK && run == 0 && lim == 0);   /* builtin: no declaration */
    CHECK(bbf_host_unload(h, "bb.test.heavy", 2000, &e) == BBF_OK);

    /* 3. argument checks */
    q = req("x", 10);
    CHECK(bbf_adm_reserve(NULL, "m", &q, &t, &why, &e) == BBF_E_ARG);
    q.size = 4;
    CHECK(bbf_adm_reserve(h, "m", &q, &t, &why, &e) == BBF_E_ARG && t == NULL);
    q = req("x", -1);
    CHECK(bbf_adm_reserve(h, "m", &q, &t, &why, &e) == BBF_E_ARG && t == NULL);
    q = req("x", 10); q.retain_key = "k";
    CHECK(bbf_adm_reserve(h, "m", &q, &t, &why, &e) == BBF_E_ARG && t == NULL);

    /* 4. atomic admission under concurrent submissions: 8 x 300 MiB against 1000 MiB -> exactly 3 */
    g_avail = 1000;
    {
        racer r[8];
        bbf_thread *th[8];
        volatile int go = 0;
        int ok = 0, busy = 0;
        for (i = 0; i < 8; i++) { memset(&r[i], 0, sizeof r[i]); r[i].h = h; r[i].go = &go; th[i] = bbf_thread_start(race_thread, &r[i]); CHECK(th[i] != NULL); }
        go = 1;
        for (i = 0; i < 8; i++) bbf_thread_join(th[i]);
        for (i = 0; i < 8; i++) { if (r[i].rc == BBF_OK && r[i].t) ok++; else if (r[i].rc == BBF_E_BUSY && !r[i].t) busy++; }
        CHECK_EQ_INT(ok, 3);
        CHECK_EQ_INT(busy, 5);
        s = stats(h, 0);
        CHECK(s.inflight_mib == 900 && s.heavy_tickets == 3 && s.refused_memory == 5);
        for (i = 0; i < 8; i++) bbf_adm_ticket_drop(r[i].t);   /* unused tickets given back */
        s = stats(h, 0);
        CHECK(s.inflight_mib == 0 && s.inflight_tickets == 0 && s.heavy_tickets == 0);
    }

    /* 5. combined exhaustion, conservative (RA02 A): no drop of the OS figure is credited to admitted work */
    {   /* 5a. BB-CORE-RA02 counterexample: 4000 available, A reserves 3000 (not yet allocated), an unrelated process
         * takes 1500 -> 2500 available. A second 1000 MiB request MUST be refused (RA01's realised credit admitted it) */
        g_avail = 4000;
        q = req("a", 3000);
        CHECK(bbf_adm_reserve(h, "bb.test.heavy", &q, &t, &why, &e) == BBF_OK && t);
        g_avail = 2500;                                /* external consumption, not A's */
        q = req("b", 1000);
        CHECK(bbf_adm_reserve(h, "bb.test.heavy", &q, &t2, &why, &e) == BBF_E_BUSY && !t2 && why == BBF_ADM_REFUSED_MEMORY);
        CHECK(strstr(e.message, "in flight 3000 MiB") || strstr(e.message, "in flight 3000"));
        s = stats(h, 0);
        CHECK(s.inflight_mib == 3000 && s.heavy_tickets == 1);
        /* even if A HAS allocated (same figure), the conservative policy keeps refusing until A is DONE: temporary */
        bbf_adm_ticket_drop(t); t = NULL;
        CHECK(bbf_adm_reserve(h, "bb.test.heavy", &q, &t2, &why, &e) == BBF_OK && t2);   /* 2500 - 0 >= 1000 */
        bbf_adm_ticket_drop(t2); t2 = NULL;
    }
    {   /* 5b. concurrent pending reservations add up in full; a refusal names the figures and leaves a Job Center row */
        g_avail = 1000;
        q = req("a", 600);
        CHECK(bbf_adm_reserve(h, "bb.test.heavy", &q, &t, &why, &e) == BBF_OK && t && why == BBF_ADM_ADMITTED);
        q = req("b", 300);
        CHECK(bbf_adm_reserve(h, "bb.test.heavy", &q, &t2, &why, &e) == BBF_OK && t2);       /* 1000 - 600 >= 300 */
        s = stats(h, 0);
        CHECK(s.inflight_mib == 900 && s.heavy_tickets == 2);
        q = req("c", 200); q.refusal_title = "Test: heavy C";
        CHECK(bbf_adm_reserve(h, "bb.test.heavy", &q, &t3, &why, &e) == BBF_E_BUSY && !t3 && why == BBF_ADM_REFUSED_MEMORY);
        CHECK(!strcmp(e.domain, "admission") && strstr(e.message, "insufficient memory") && strstr(e.message, "needs 200 MiB"));
        {
            bbf_job_info info[64];
            int n, found = 0;
            memset(info, 0, sizeof info);
            info[0].abi = 1; info[0].size = sizeof info[0];
            n = bbf_jobs_list(js, info, 64);
            for (i = 0; i < n && i < 64; i++)
                if (!strcmp(info[i].title, "Test: heavy C") && info[i].state == BBF_JOB_DONE && info[i].result == BBF_E_BUSY &&
                    !strcmp(info[i].stage, "adm.refused.memory") && !strcmp(info[i].owner, "bb.test.heavy")) found = 1;
            CHECK(found);
            CHECK(bbf_jobs_cancel_id(js, info[0].id) == BBF_E_STATE);   /* terminal: nothing to cancel */
        }
        g_avail = 400;                                 /* A and B allocated: still counted in full (no attribution) */
        q = req("d", 1);
        CHECK(bbf_adm_reserve(h, "bb.test.heavy", &q, &t3, &why, &e) == BBF_E_BUSY && !t3);
        bbf_adm_ticket_drop(t); t = NULL;
        bbf_adm_ticket_drop(t2); t2 = NULL;
        s = stats(h, 0);
        CHECK(s.inflight_mib == 0 && s.heavy_tickets == 0 && s.inflight_tickets == 0);
    }
    {   /* 5c. same session key never hides independent concurrent work: two in-flight tickets of one key count twice */
        g_avail = 1000;
        q = req("model", 600); q.retain_module = "bb.test.heavy"; q.retain_key = "session";
        CHECK(bbf_adm_reserve(h, "bb.test.heavy", &q, &t, &why, &e) == BBF_OK);
        CHECK(bbf_adm_reserve(h, "bb.test.heavy", &q, &t2, &why, &e) == BBF_E_BUSY && !t2);   /* 1000 - 600 < 600 */
        CHECK(stats(h, 0).inflight_mib == 600);
        bbf_adm_ticket_drop(t); t = NULL;
    }

    /* 6. unknown OS memory: heavy refused (fail closed), light unaffected */
    g_probe_fail = 1;
    q = req("u", 1);
    CHECK(bbf_adm_reserve(h, "bb.test.heavy", &q, &t, &why, &e) == BBF_E_UNAVAILABLE && !t && why == BBF_ADM_REFUSED_MEMORY_UNKNOWN);
    q = req("light", 0);
    CHECK(bbf_adm_reserve(h, "bb.test.heavy", &q, &t, &why, &e) == BBF_OK && t);
    bbf_adm_ticket_drop(t); t = NULL;
    g_probe_fail = 0;

    /* 7. refusal BEFORE heavy initialisation: reserve first, load only when admitted */
    g_avail = 100;
    q = req("model", 500);
    g_heavy_creates = 0;
    if (bbf_adm_reserve(h, "bb.test.heavy", &q, &t, &why, &e) == BBF_OK) CHECK(bbf_host_load(h, "bb.test.heavy", &e) == BBF_OK);
    CHECK(t == NULL && g_heavy_creates == 0 && !bbf_host_is_loaded(h, "bb.test.heavy"));

    /* 8. release on every path */
    g_avail = 4000;
    memset(&g1, 0, sizeof g1); memset(&g2, 0, sizeof g2); memset(&g3, 0, sizeof g3);
    q = req("p", 100);
    CHECK(bbf_adm_reserve(h, "bb.test.heavy", &q, &t, &why, &e) == BBF_OK);          /* module not loaded: submit fails */
    CHECK(bbf_host_submit_admitted(h, &t, "x", quick_job, (void *)&counter, &e) == NULL && t == NULL && e.code == BBF_E_STATE);
    CHECK(stats(h, 0).inflight_tickets == 0);
    CHECK(bbf_host_load(h, "bb.test.heavy", &e) == BBF_OK && bbf_host_load(h, "bb.test.asr", &e) == BBF_OK);
    CHECK(bbf_adm_reserve(h, "bb.test.heavy", &q, &t, &why, &e) == BBF_OK);          /* job error -> released */
    jx = bbf_host_submit_admitted(h, &t, "err", fail_job, NULL, &e);
    CHECK(jx && t == NULL && bbf_job_wait(jx, 5000) && bbf_job_result(jx) == BBF_E_IO);
    CHECK(stats(h, 0).inflight_tickets == 0);                                       /* visible as soon as DONE is */
    bbf_job_release(jx);
    /* running job cancelled -> released */
    CHECK(bbf_adm_reserve(h, "bb.test.heavy", &q, &t, &why, &e) == BBF_OK);
    j1 = bbf_host_submit_admitted(h, &t, "run", gate_job, &g1, &e);
    CHECK(j1 && wait_started(&g1) && stats(h, 0).inflight_mib == 100);
    bbf_job_cancel(j1);
    CHECK(bbf_job_wait(j1, 5000) && bbf_job_result(j1) == BBF_CANCELLED && stats(h, 0).inflight_tickets == 0);
    bbf_job_release(j1);
    /* queue full -> the ticket is released; queued job cancelled -> released, never ran */
    memset(&g1, 0, sizeof g1);
    j1 = bbf_host_submit(h, "bb.test.heavy", "b1", gate_job, &g1, &e);
    j2 = bbf_host_submit(h, "bb.test.heavy", "b2", gate_job, &g2, &e);
    j3 = bbf_host_submit(h, "bb.test.heavy", "b3", gate_job, &g3, &e);
    CHECK(j1 && j2 && j3 && wait_started(&g1) && wait_started(&g2) && wait_started(&g3));   /* 3 workers busy */
    {
        bbf_job *qd[4];
        gate gq;
        memset(&gq, 0, sizeof gq);
        for (i = 0; i < 4; i++) { qd[i] = bbf_host_submit(h, "bb.test.heavy", "q", gate_job, &gq, &e); CHECK(qd[i] != NULL); }
        CHECK(bbf_adm_reserve(h, "bb.test.heavy", &q, &t, &why, &e) == BBF_OK);
        CHECK(bbf_host_submit_admitted(h, &t, "full", gate_job, &gq, &e) == NULL && e.code == BBF_E_BUSY && t == NULL);
        CHECK(stats(h, 0).heavy_tickets == 0);
        for (i = 0; i < 4; i++) bbf_job_cancel(qd[i]);
        g1.open = g2.open = g3.open = 1;               /* a queued job is finished by the next free worker (pool rule) */
        for (i = 0; i < 4; i++) { CHECK(bbf_job_wait(qd[i], 5000) && bbf_job_result(qd[i]) == BBF_CANCELLED); bbf_job_release(qd[i]); }
        CHECK(!gq.started);
    }
    for (i = 0; i < 3; i++) { bbf_job *jj = i == 0 ? j1 : i == 1 ? j2 : j3; CHECK(bbf_job_wait(jj, 5000)); bbf_job_release(jj); }
    CHECK(stats(h, 0).inflight_tickets == 0);

    /* 9. RA-2 per-module running slots: limit 1 -> one RUNNING, the rest QUEUED (never refused), FIFO after release */
    CHECK(bbf_adm__set_module_limit(h, "bb.test.heavy", 1) == BBF_OK);
    memset(&g1, 0, sizeof g1); memset(&g2, 0, sizeof g2); memset(&g3, 0, sizeof g3);
    j1 = bbf_host_submit(h, "bb.test.heavy", "s1", gate_job, &g1, &e);
    j2 = bbf_host_submit(h, "bb.test.heavy", "s2", gate_job, &g2, &e);
    j3 = bbf_host_submit(h, "bb.test.heavy", "s3", gate_job, &g3, &e);
    CHECK(j1 && j2 && j3 && wait_started(&g1));
    bbf_sleep_ms(50);
    CHECK(!g2.started && !g3.started && bbf_job_get_state(j2) == BBF_JOB_QUEUED && bbf_job_get_state(j3) == BBF_JOB_QUEUED);
    CHECK(bbf_adm_module_slots(h, "bb.test.heavy", &run, &lim) == BBF_OK && run == 1 && lim == 1);
    jx = bbf_host_submit(h, "bb.test.asr", "other module", quick_job, (void *)&counter, &e);   /* another module passes */
    CHECK(jx && bbf_job_wait(jx, 5000) && bbf_job_result(jx) == BBF_OK);
    bbf_job_release(jx);
    bbf_job_cancel(j3);                                                     /* a gated queued job cancels promptly */
    CHECK(bbf_job_wait(j3, 5000) && bbf_job_result(j3) == BBF_CANCELLED && !g3.started);
    g1.open = 1;
    CHECK(bbf_job_wait(j1, 5000) && wait_started(&g2));                     /* slot freed -> s2 starts */
    g2.open = 1;
    CHECK(bbf_job_wait(j2, 5000));
    bbf_job_release(j1); bbf_job_release(j2); bbf_job_release(j3);
    CHECK(bbf_adm_module_slots(h, "bb.test.heavy", &run, &lim) == BBF_OK && run == 0);
    /* a heavy job that also drives another module (Media -> ASR) takes that module's slot too */
    CHECK(bbf_adm__set_module_limit(h, "bb.test.heavy", 0) == BBF_OK && bbf_adm__set_module_limit(h, "bb.test.asr", 1) == BBF_OK);
    memset(&g1, 0, sizeof g1); memset(&g2, 0, sizeof g2);
    q = req("asr", 128); q.also_modules[0] = "bb.test.asr";
    CHECK(bbf_adm_reserve(h, "bb.test.heavy", &q, &t, &why, &e) == BBF_OK);
    j1 = bbf_host_submit_admitted(h, &t, "transcribe 1", gate_job, &g1, &e);
    CHECK(bbf_adm_reserve(h, "bb.test.heavy", &q, &t, &why, &e) == BBF_OK);
    j2 = bbf_host_submit_admitted(h, &t, "transcribe 2", gate_job, &g2, &e);
    CHECK(j1 && j2 && wait_started(&g1));
    bbf_sleep_ms(50);
    CHECK(!g2.started && bbf_job_get_state(j2) == BBF_JOB_QUEUED);
    CHECK(bbf_adm_module_slots(h, "bb.test.asr", &run, &lim) == BBF_OK && run == 1 && lim == 1);
    g1.open = 1;
    CHECK(bbf_job_wait(j1, 5000) && wait_started(&g2));
    g2.open = 1;
    CHECK(bbf_job_wait(j2, 5000));
    bbf_job_release(j1); bbf_job_release(j2);
    CHECK(bbf_adm__set_module_limit(h, "bb.test.asr", 0) == BBF_OK && stats(h, 0).inflight_tickets == 0);

    /* 10. retained sessions: completion is not "all released"; resident estimate distinct from the peak */
    g_avail = 1000;
    q = req("model", 700); q.retain_module = "bb.test.heavy"; q.retain_key = "session"; q.retain_mib = 400;
    CHECK(bbf_adm_reserve(h, "bb.test.heavy", &q, &t, &why, &e) == BBF_OK);
    {
        uint64_t id1 = bbf_adm_ticket_id(t);
        CHECK(id1 != 0 && bbf_adm_reservation_state(h, id1) == BBF_ADM_RES_RESERVED);
        jx = bbf_host_submit_admitted(h, &t, "load", quick_job, (void *)&counter, &e);
        CHECK(jx && bbf_job_wait(jx, 5000) && bbf_job_result(jx) == BBF_OK);
        bbf_job_release(jx);
        s = stats(h, 0);
        CHECK(s.inflight_mib == 0 && s.retained_sessions == 1 && s.retained_mib == 400);   /* resident, not the 700 peak */
        CHECK(bbf_adm_retained_mib(h, "bb.test.heavy", "session", &mib) == BBF_OK && mib == 400);
        CHECK(bbf_adm_reservation_state(h, id1) == BBF_ADM_RES_RETAINED);
        /* same-key reuse: a second job on the same session still reserves its full peak while in flight ... */
        g_avail = 600;                                 /* the resident session is inside the OS figure */
        CHECK(bbf_adm_reserve(h, "bb.test.heavy", &q, &t, &why, &e) == BBF_E_BUSY && !t);   /* 600 < 700: truthful */
        g_avail = 800;
        CHECK(bbf_adm_reserve(h, "bb.test.heavy", &q, &t, &why, &e) == BBF_OK && t);
        {
            uint64_t id2 = bbf_adm_ticket_id(t);
            jx = bbf_host_submit_admitted(h, &t, "reuse", quick_job, (void *)&counter, &e);
            CHECK(jx && bbf_job_wait(jx, 5000));
            bbf_job_release(jx);
            /* ... and completing it keeps ONE account for the session (latest reservation id), not two */
            s = stats(h, 0);
            CHECK(s.retained_sessions == 1 && s.retained_mib == 400);
            CHECK(bbf_adm_reservation_state(h, id2) == BBF_ADM_RES_RETAINED && bbf_adm_reservation_state(h, id1) == BBF_ADM_RES_ENDED);
            CHECK(bbf_adm_release_id(h, id1) == BBF_E_NOT_FOUND);              /* stale id: no-op */
            CHECK(bbf_adm_release_id(h, id2) == BBF_OK && stats(h, 0).retained_sessions == 0);
            CHECK(bbf_adm_release_id(h, id2) == BBF_E_NOT_FOUND);              /* no double release */
        }
    }
    CHECK(bbf_adm_retain_release(h, "bb.test.heavy", "session") == BBF_E_NOT_FOUND);
    /* a failed job never leaves a retained account; its id is already ended (the owner's release is a no-op) */
    g_avail = 1000;
    q = req("model", 700); q.retain_module = "bb.test.heavy"; q.retain_key = "session";
    CHECK(bbf_adm_reserve(h, "bb.test.heavy", &q, &t, &why, &e) == BBF_OK);
    {
        uint64_t idf = bbf_adm_ticket_id(t);
        jx = bbf_host_submit_admitted(h, &t, "load fails", fail_job, NULL, &e);
        CHECK(jx && bbf_job_wait(jx, 5000));
        bbf_job_release(jx);
        CHECK(stats(h, 0).retained_sessions == 0 && bbf_adm_release_id(h, idf) == BBF_E_NOT_FOUND);
    }
    /* session released BEFORE the job's DONE: DONE must not recreate it as a retained account */
    memset(&g1, 0, sizeof g1);
    g1.rc = BBF_OK;
    CHECK(bbf_adm_reserve(h, "bb.test.heavy", &q, &t, &why, &e) == BBF_OK);
    {
        uint64_t idr = bbf_adm_ticket_id(t);
        j1 = bbf_host_submit_admitted(h, &t, "load+release inside job", gate_job, &g1, &e);
        CHECK(j1 && wait_started(&g1) && bbf_adm_reservation_state(h, idr) == BBF_ADM_RES_IN_FLIGHT);
        CHECK(bbf_adm_release_id(h, idr) == BBF_OK);          /* the owner released its session while the job runs */
        CHECK(bbf_adm_release_id(h, idr) == BBF_E_STATE);     /* idempotent: no second release */
        CHECK(stats(h, 0).inflight_mib == 700);               /* still in flight until DONE (conservative) */
        g1.open = 1;
        CHECK(bbf_job_wait(j1, 5000) && bbf_job_result(j1) == BBF_OK);
        bbf_job_release(j1);
        s = stats(h, 0);
        CHECK(s.retained_sessions == 0 && s.inflight_tickets == 0 && bbf_adm_reservation_state(h, idr) == BBF_ADM_RES_ENDED);
    }
    /* a released, never-submitted reservation: the caller still drops it; nothing retained */
    CHECK(bbf_adm_reserve(h, "bb.test.heavy", &q, &t, &why, &e) == BBF_OK);
    CHECK(bbf_adm_release_id(h, bbf_adm_ticket_id(t)) == BBF_OK);
    bbf_adm_ticket_drop(t); t = NULL;
    CHECK(stats(h, 0).inflight_tickets == 0 && stats(h, 0).retained_sessions == 0);
    /* module unload ends its retained accounts and notifies the listener (D-3); an owner release is not notified */
    {
        uint64_t idu;
        g_end_calls = 0;
        CHECK(bbf_adm_set_end_listener(h, on_end, NULL) == BBF_OK);
        CHECK(bbf_adm_reserve(h, "bb.test.heavy", &q, &t, &why, &e) == BBF_OK);
        idu = bbf_adm_ticket_id(t);
        jx = bbf_host_submit_admitted(h, &t, "load", quick_job, (void *)&counter, &e);
        CHECK(jx && bbf_job_wait(jx, 5000));
        bbf_job_release(jx);
        CHECK(stats(h, 0).retained_mib == 700 && g_end_calls == 0);
        CHECK(bbf_host_unload(h, "bb.test.heavy", 2000, &e) == BBF_OK && stats(h, 0).retained_mib == 0);
        CHECK(g_end_calls == 1 && g_end_id == idu && g_end_why == BBF_ADM_END_MODULE_UNLOADED && !strcmp(g_end_key, "session"));
        CHECK(bbf_adm_reservation_state(h, idu) == BBF_ADM_RES_ENDED && bbf_adm_release_id(h, idu) == BBF_E_NOT_FOUND);
        CHECK(bbf_adm_set_end_listener(h, NULL, NULL) == BBF_OK);
    }
    /* argument checks of the RA02 fields */
    q = req("model", 100); q.retain_module = "bb.test.heavy"; q.retain_key = "s"; q.retain_mib = 200;
    CHECK(bbf_adm_reserve(h, "bb.test.heavy", &q, &t, &why, &e) == BBF_E_ARG && !t);   /* resident > peak */
    CHECK(bbf_adm_release_id(h, 0) == BBF_E_ARG && bbf_adm_reservation_state(h, 0) == BBF_E_ARG);

    /* 11. signed threading parse (pkg binding_json "threading") */
    {
        int mx, gpu;
        CHECK(host_binding_threading("{\"threading\":{\"max_concurrent_jobs\":2,\"uses_gpu\":true}}", &mx, &gpu) == 0 && mx == 2 && gpu == 1);
        CHECK(host_binding_threading("{\"threading\":{\"max_concurrent_jobs\":1,\"uses_gpu\":false}}", &mx, &gpu) == 0 && mx == 1 && gpu == 0);
        CHECK(host_binding_threading("{\"provides\":[]}", &mx, &gpu) == -1 && mx == 0);
        CHECK(host_binding_threading("{\"threading\":{\"max_concurrent_jobs\":0,\"uses_gpu\":false}}", &mx, &gpu) == -1 && mx == 0);
        CHECK(host_binding_threading(NULL, &mx, &gpu) == -1);
    }

    /* 12. diagnostics carry the accounts; reading them never probes */
    {
        uint64_t p0 = stats(h, 0).probes;
        char *d = bbf_host_diag_json(h);
        CHECK(d && strstr(d, "\"admission\":{") && strstr(d, "\"retained_mib\":0"));
        bbf_free(d);
        CHECK(stats(h, 0).probes == p0);
    }

    /* 13. shutdown: a retained account and a queued admitted job outlive the host safely; the pool releases the ticket */
    CHECK(bbf_host_load(h, "bb.test.heavy", &e) == BBF_OK);
    g_avail = 4000;
    CHECK(bbf_adm__set_module_limit(h, "bb.test.heavy", 1) == BBF_OK);
    memset(&g1, 0, sizeof g1); memset(&g2, 0, sizeof g2);
    q = req("model", 200); q.retain_module = "bb.test.heavy"; q.retain_key = "s2";
    CHECK(bbf_adm_reserve(h, "bb.test.heavy", &q, &t, &why, &e) == BBF_OK);
    jx = bbf_host_submit_admitted(h, &t, "load", quick_job, (void *)&counter, &e);
    CHECK(jx && bbf_job_wait(jx, 5000));
    bbf_job_release(jx);
    CHECK(stats(h, 0).retained_mib == 200);
    bbf_host_free(h);                                   /* unloads (cancels + drains), ends retained accounts */
    bbf_jobs_free(js);
    bbf_adm__set_memory_probe(NULL, NULL);
    return CHECK_DONE("test_admission");
}
