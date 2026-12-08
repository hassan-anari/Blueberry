/* E-QA contract v1.1.0 job enumeration (PH02-CR-001 item 2, B REQ-2 / OV-03): bbf_jobs_list. Checks: argument and
 * header negotiation, extended caller struct stride, order (live by submission, then history newest first), states and
 * results, history bound BBF_JOBS_HISTORY after handles are released, cancelled jobs, snapshot consistency under
 * concurrent submit/progress/finish from several threads (no duplicates, no DONE in the live part, total consistent,
 * strings terminated, fractions in range), and "returns the total available" beyond 1024 live jobs. Contract: bbf_jobs.h. */
#include "qa.h"
#include "bbf/bbf_jobs.h"
#include "bbf/bbf_platform.h"

#if BBF_CONTRACT_VERSION_MAJOR == 1 && BBF_CONTRACT_VERSION_MINOR < 1
/* tree still at contract v1.0.0: these v1.1.0 checks do not apply (reported, never passed) */
int main(void) {
    qa_begin("jobs_list");
    qa_unavailable("JL-00", "contract %s in this tree; v1.1.0 (PH02-CR-001) checks not applicable", BBF_CONTRACT_VERSION);
    return qa_end();
}
#else

typedef struct { volatile int gate; volatile int started; } gate_arg;
static int job_gate(bbf_job *j, void *a) { gate_arg *g = (gate_arg *)a; g->started = 1; bbf_job_progress(j, 0.25, "held"); while (!g->gate) qa_sleep_ms(1); return BBF_OK; }
static int job_noop(bbf_job *j, void *a) { (void)j; (void)a; return BBF_OK; }
static int job_io(bbf_job *j, void *a) { (void)j; (void)a; return BBF_E_IO; }
static int job_busy(bbf_job *j, void *a) {
    int i; (void)a;
    for (i = 1; i <= 20 && !bbf_job_cancelled(j); i++) { bbf_job_progress(j, i / 20.0, i % 2 ? "odd-stage" : "even-stage"); qa_sleep_ms(0); }
    return BBF_OK;
}

static void init_out(bbf_job_info *o) { memset(o, 0, sizeof *o); o->abi = 1; o->size = (uint32_t)sizeof *o; }

static bbf_jobs *g_js;
static volatile int g_stop, g_bad;
static char g_why[256];
static void hammer(void *u) {
    bbf_job_info local[96];
    (void)u;
    while (!g_stop && !g_bad) {
        int n, k, i, m, seen_done = 0;
        init_out(&local[0]);
        n = bbf_jobs_list(g_js, local, 96);
        if (n < 0) { g_bad = 1; snprintf(g_why, sizeof g_why, "list returned %d", n); break; }
        m = n < 96 ? n : 96;
        for (k = 0; k < m && !g_bad; k++) {
            const bbf_job_info *x = &local[k];
            if (x->abi != 1 || x->size != sizeof *x) { g_bad = 1; snprintf(g_why, sizeof g_why, "entry %d header %u/%u", k, x->abi, x->size); }
            if (!memchr(x->owner, 0, sizeof x->owner) || !memchr(x->title, 0, sizeof x->title) || !memchr(x->stage, 0, sizeof x->stage)) {
                g_bad = 1; snprintf(g_why, sizeof g_why, "entry %d string not terminated", k); }
            if (x->fraction < 0.0 || x->fraction > 1.0) { g_bad = 1; snprintf(g_why, sizeof g_why, "entry %d fraction %f", k, x->fraction); }
            if (x->state == BBF_JOB_DONE) seen_done = 1;
            else if (seen_done) { g_bad = 1; snprintf(g_why, sizeof g_why, "live entry %d after a finished one", k); }
            if (x->state != BBF_JOB_DONE && (x->result != BBF_E_STATE || x->finished_ms != 0)) {
                g_bad = 1; snprintf(g_why, sizeof g_why, "live entry %d has result/finished_ms", k); }
            if (x->state == BBF_JOB_DONE && x->finished_ms < x->submitted_ms) { g_bad = 1; snprintf(g_why, sizeof g_why, "entry %d finished before submitted", k); }
            for (i = 0; i < k; i++) if (local[i].id == x->id) { g_bad = 1; snprintf(g_why, sizeof g_why, "duplicate id %llu", (unsigned long long)x->id); }
        }
        if (!g_bad && m >= 2) {   /* live part increasing ids, history part decreasing ids */
            for (k = 1; k < m; k++) {
                if (local[k].state != BBF_JOB_DONE && local[k - 1].state != BBF_JOB_DONE && local[k].id <= local[k - 1].id) {
                    g_bad = 1; snprintf(g_why, sizeof g_why, "live order broken at %d", k); }
                if (local[k].state == BBF_JOB_DONE && local[k - 1].state == BBF_JOB_DONE && local[k].finished_ms > local[k - 1].finished_ms) {
                    g_bad = 1; snprintf(g_why, sizeof g_why, "history not newest-first at %d", k); }
            }
        }
    }
}

int main(void) {
    bbf_error e; bbf_jobs *js; bbf_jobs_config cfg; bbf_job_info out[64]; gate_arg g; bbf_job *h[8]; int n, i;
    qa_begin("jobs_list");
    bbf_platform_init(&e);
    memset(&cfg, 0, sizeof cfg); cfg.abi = 1; cfg.size = (uint32_t)sizeof cfg; cfg.workers = 1; cfg.max_queued = 0;
    js = bbf_jobs_new(&cfg, &e);
    if (!js) { qa_gate("JL-00", e.code == BBF_OK ? BBF_E_INTERNAL : e.code, "bbf_jobs_new", "JL-01..JL-12"); return qa_end(); }

    init_out(&out[0]);
    qa_expect("JL-01", bbf_jobs_list(js, out, 64) == 0 && bbf_jobs_list(js, NULL, 0) == 0, "empty pool lists 0 (cap 0 counts only)");
    qa_expect("JL-02", bbf_jobs_list(NULL, out, 4) == BBF_E_ARG && bbf_jobs_list(js, NULL, 4) == BBF_E_ARG && bbf_jobs_list(js, out, -1) == BBF_E_ARG,
              "NULL pool / NULL out with cap > 0 / negative cap -> BBF_E_ARG");
    out[0].abi = 2;
    qa_expect("JL-03", bbf_jobs_list(js, out, 4) == BBF_E_INCOMPATIBLE, "unknown abi -> BBF_E_INCOMPATIBLE");
    init_out(&out[0]); out[0].size = 16;
    qa_expect("JL-04", bbf_jobs_list(js, out, 4) == BBF_E_INCOMPATIBLE, "size below the v1.1.0 struct -> BBF_E_INCOMPATIBLE");

    memset(&g, 0, sizeof g);
    h[0] = bbf_job_submit(js, "qa.owner", "title.running", job_gate, &g, &e);
    while (h[0] && !g.started) qa_sleep_ms(1);
    h[1] = bbf_job_submit(js, "qa.owner", "title.queued1", job_noop, NULL, &e);
    h[2] = bbf_job_submit(js, "qa.other", "title.queued2", job_noop, NULL, &e);
    bbf_job_cancel(h[2]);
    init_out(&out[0]);
    n = bbf_jobs_list(js, out, 64);
    qa_expect("JL-05", n == 3 && out[0].state == BBF_JOB_RUNNING && !strcmp(out[0].title, "title.running") && !strcmp(out[0].stage, "held") &&
              out[0].fraction > 0.2 && out[0].fraction < 0.3 && out[1].state == BBF_JOB_QUEUED && !strcmp(out[1].title, "title.queued1") &&
              out[2].state != BBF_JOB_RUNNING && out[2].cancel_requested == 1 && !strcmp(out[2].owner, "qa.other") &&
              out[0].id < out[1].id && out[1].id < out[2].id && out[0].result == BBF_E_STATE && out[0].submitted_ms > 0,
              "live jobs in submission order with owner/title/stage/fraction/cancel_requested (n=%d)", n);
    {   /* caller compiled against a larger future struct: stride = out[0].size */
        unsigned char big[3 * (sizeof(bbf_job_info) + 32)];
        bbf_job_info *b0 = (bbf_job_info *)(void *)big, *b1;
        memset(big, 0xAB, sizeof big); b0->abi = 1; b0->size = (uint32_t)(sizeof(bbf_job_info) + 32);
        n = bbf_jobs_list(js, b0, 3);
        b1 = (bbf_job_info *)(void *)(big + sizeof(bbf_job_info) + 32);
        qa_expect("JL-06", n == 3 && b1->abi == 1 && b1->size == sizeof(bbf_job_info) + 32 && !strcmp(b1->title, "title.queued1") &&
                  big[sizeof(bbf_job_info) + 8] == 0, "larger caller struct: entries strided by out[0].size, tail zeroed");
    }
    init_out(&out[0]);
    qa_expect("JL-07", bbf_jobs_list(js, out, 1) == 3 && out[0].id != 0, "cap smaller than total: returns total, fills cap");
    g.gate = 1;
    for (i = 0; i < 3; i++) { bbf_job_wait(h[i], 5000); }
    init_out(&out[0]);
    n = bbf_jobs_list(js, out, 64);
    qa_expect("JL-08", n == 3 && out[0].state == BBF_JOB_DONE && out[0].id > out[1].id && out[1].id > out[2].id &&
              !strcmp(out[2].title, "title.running") && out[2].result == BBF_OK && out[0].result == BBF_CANCELLED &&
              out[0].finished_ms >= out[0].submitted_ms,
              "finished jobs newest first with results (cancelled queued job: %s)", bbf_status_name(out[0].result));
    for (i = 0; i < 3; i++) bbf_job_release(h[i]);
    for (i = 0; i < 40; i++) { bbf_job *x = bbf_job_submit(js, "qa.hist", i % 3 ? "t.ok" : "t.io", i % 3 ? job_noop : job_io, NULL, &e); bbf_job_wait(x, 5000); bbf_job_release(x); }
    init_out(&out[0]);
    n = bbf_jobs_list(js, out, 64);
    {
        int ok = n == BBF_JOBS_HISTORY, k;
        for (k = 1; ok && k < n; k++) ok = out[k].id < out[k - 1].id && out[k].state == BBF_JOB_DONE;
        qa_expect("JL-09", ok && out[0].result == ((39 % 3) ? BBF_OK : BBF_E_IO), "history bounded to BBF_JOBS_HISTORY=%d after handles released (n=%d), newest first",
                  BBF_JOBS_HISTORY, n);
    }
    bbf_jobs_free(js);

    {   /* concurrent snapshot consistency */
        bbf_job *hs[64]; int r, total = 0;
        cfg.workers = 4; cfg.max_queued = 512;
        g_js = js = bbf_jobs_new(&cfg, &e);
        g_stop = 0; g_bad = 0;
        {
            qa_thread_t t1 = qa_thread_start(hammer, (void *)0), t2 = qa_thread_start(hammer, (void *)1);
            for (r = 0; r < 30 && !g_bad; r++) {
                for (i = 0; i < 64; i++) hs[i] = bbf_job_submit(js, "qa.race", "t.race", job_busy, NULL, &e);
                for (i = 0; i < 64; i += 7) bbf_job_cancel(hs[i]);
                for (i = 0; i < 64; i++) { if (hs[i]) { bbf_job_wait(hs[i], 10000); bbf_job_release(hs[i]); total++; } }
            }
            g_stop = 1; qa_thread_join(t1); qa_thread_join(t2);
        }
        qa_expect("JL-10", !g_bad && total == 30 * 64, "%d jobs with 2 concurrent listing threads: every snapshot consistent%s%s", total,
                  g_bad ? ": " : "", g_bad ? g_why : "");
        bbf_jobs_free(js);
    }
    {   /* "returns the total number available" beyond 1024 live jobs */
        bbf_job *first; int want = 1100, got = 0;
        cfg.workers = 1; cfg.max_queued = 2000;
        js = bbf_jobs_new(&cfg, &e);
        memset(&g, 0, sizeof g);
        first = bbf_job_submit(js, "qa.many", "t.hold", job_gate, &g, &e);
        while (first && !g.started) qa_sleep_ms(1);
        for (i = 1; i < want; i++) { bbf_job *x = bbf_job_submit(js, "qa.many", "t.q", job_noop, NULL, &e); if (x) { got++; bbf_job_release(x); } }
        n = bbf_jobs_list(js, NULL, 0);
        qa_expect("JL-11", got == want - 1 && n == want, "max_queued=2000, %d live jobs: bbf_jobs_list total = %d (contract: total available)", want, n);
        {   /* JL-12: snapshots stay consistent while 1100 queued jobs drain (> 1024 live, concurrent readers) */
            qa_thread_t t1, t2; int k, drained = 0;
            g_js = js; g_stop = 0; g_bad = 0;
            t1 = qa_thread_start(hammer, (void *)0); t2 = qa_thread_start(hammer, (void *)1);
            g.gate = 1; bbf_job_wait(first, 10000);
            for (k = 0; k < 2000 && !drained; k++) { if (bbf_jobs_active(js, NULL) == 0) drained = 1; else qa_sleep_ms(5); }
            g_stop = 1; qa_thread_join(t1); qa_thread_join(t2);
            qa_expect("JL-12", !g_bad && drained, "1100 jobs drained with 2 concurrent listing threads: every snapshot consistent%s%s",
                      g_bad ? ": " : "", g_bad ? g_why : "");
        }
        bbf_job_release(first);
        {   /* JL-13: a snapshot owns its data: readable after every handle is released and the pool is freed */
            bbf_job_info snap[4]; int m;
            init_out(&snap[0]); m = bbf_jobs_list(js, snap, 4);
            bbf_jobs_free(js); js = NULL;
            qa_expect("JL-13", m >= 1 && snap[0].state == BBF_JOB_DONE && memchr(snap[0].title, 0, sizeof snap[0].title) &&
                      snap[0].id > 0 && strlen(snap[0].owner) > 0, "snapshot copies outlive the pool (no pointers into live jobs; owner \"%s\")",
                      m >= 1 ? snap[0].owner : "");
        }
    }
    return qa_end();
}
#endif
