/* E-QA TB-004 jobs: completion + publication, cooperative cancel, timeouts, bounded queue, event sequence without
 * idle spin, owner accounting, shutdown with running work, submit/cancel race. Contract: bbf_jobs.h. */
#include "qa.h"
#include "bbf/bbf_jobs.h"
#include "bbf/bbf_platform.h"

typedef struct { volatile int gate; volatile int started; int out; } qa_arg;
static int job_value(bbf_job *j, void *a) { qa_arg *x = (qa_arg *)a; bbf_job_progress(j, 0.5, "half"); x->out = 4242; return BBF_OK; }
static int job_until_cancel(bbf_job *j, void *a) {
    qa_arg *x = (qa_arg *)a; x->started = 1;
    while (!bbf_job_cancelled(j)) qa_sleep_ms(2);
    return BBF_CANCELLED;
}
static int job_until_gate(bbf_job *j, void *a) { qa_arg *x = (qa_arg *)a; (void)j; x->started = 1; while (!x->gate) qa_sleep_ms(2); return BBF_OK; }
static int job_fail(bbf_job *j, void *a) { (void)j; (void)a; return BBF_E_IO; }
static int job_noop(bbf_job *j, void *a) { (void)j; (void)a; return BBF_OK; }

int main(void) {
    bbf_error e; bbf_jobs *js; bbf_jobs_config cfg; qa_arg a; bbf_job *j;
    qa_begin("jobs");
    bbf_platform_init(&e);
    /* NULL contract is live at G0 */
    qa_expect("JOB-00", bbf_job_done(NULL) == 0 && bbf_job_wait(NULL, 0) == 0 && bbf_job_result(NULL) == BBF_E_ARG &&
              bbf_job_cancelled(NULL) == 0, "NULL job accessors are safe (done/wait 0, result ARG)");
    bbf_job_cancel(NULL); bbf_job_release(NULL); bbf_jobs_free(NULL);

    memset(&cfg, 0, sizeof cfg); cfg.abi = 1; cfg.size = (uint32_t)sizeof cfg; cfg.workers = 2; cfg.max_queued = 0;
    js = bbf_jobs_new(&cfg, &e);
    if (!js) { qa_gate("JOB-01", e.code == BBF_OK ? BBF_E_INTERNAL : e.code, "bbf_jobs_new", "JOB-02..JOB-14 (TB-004 jobs)"); return qa_end(); }
    qa_pass("JOB-01", "job pool created (2 workers)");

    memset(&a, 0, sizeof a);
    j = bbf_job_submit(js, "qa", "value", job_value, &a, &e);
    qa_expect("JOB-02", j && bbf_job_wait(j, 5000) == 1 && bbf_job_done(j) && bbf_job_result(j) == BBF_OK &&
              bbf_job_get_state(j) == BBF_JOB_DONE && a.out == 4242, "completes; result and job writes visible after wait");
    bbf_job_release(j);

    j = bbf_job_submit(js, "qa", "fails", job_fail, &a, &e);
    qa_expect("JOB-03", j && bbf_job_wait(j, 5000) == 1 && bbf_job_result(j) == BBF_E_IO, "error result propagated");
    bbf_job_release(j);

    memset(&a, 0, sizeof a);
    j = bbf_job_submit(js, "qa", "gated", job_until_gate, &a, &e);
    {
        double t0 = qa_wall(); int w = bbf_job_wait(j, 100); double dt = qa_wall() - t0;
        qa_expect("JOB-04", j && w == 0 && dt >= 0.08 && dt < 2.0 && bbf_job_result(j) == BBF_E_STATE,
                  "wait times out (0) after ~100 ms; result BBF_E_STATE while running");
        a.gate = 1; bbf_job_wait(j, 5000); bbf_job_release(j);
    }

    memset(&a, 0, sizeof a);
    j = bbf_job_submit(js, "qa", "cancel", job_until_cancel, &a, &e);
    while (j && !a.started) qa_sleep_ms(1);
    {
        double t0 = qa_wall(); bbf_job_cancel(j);
        qa_expect("JOB-05", qa_wall() - t0 < 0.05, "bbf_job_cancel only requests, never blocks");
        qa_expect("JOB-06", j && bbf_job_wait(j, 5000) == 1 && bbf_job_result(j) == BBF_CANCELLED, "cooperative cancel -> BBF_CANCELLED");
        qa_expect("JOB-07", j && bbf_job_cancel_flag(j) && *bbf_job_cancel_flag(j) != 0, "cancel flag address exposed for engines");
        bbf_job_release(j);
    }
    {   /* event sequence and no idle spin */
        uint64_t s0 = bbf_jobs_sequence(js), s1; double w0, c0;
        j = bbf_job_submit(js, "qa", "noop", job_noop, &a, &e); bbf_job_wait(j, 5000); bbf_job_release(j);
        s1 = bbf_jobs_sequence(js);
        qa_expect("JOB-08", s1 > s0, "sequence advances on submit/complete (%llu -> %llu)", (unsigned long long)s0, (unsigned long long)s1);
        w0 = qa_wall(); c0 = qa_cpu();
        s0 = bbf_jobs_wait_change(js, s1, 300);
        qa_expect("JOB-09", s0 == s1 && qa_wall() - w0 >= 0.25, "wait_change with no events returns after the timeout");
        qa_expect("JOB-10", qa_cpu() - c0 < 0.03, "idle wait_change consumes no CPU (%.3f s over 300 ms)", qa_cpu() - c0);
    }
    {   /* bounded queue */
        bbf_jobs_config c1; bbf_jobs *q; qa_arg g; bbf_job *h[8]; int n = 0, busy = 0, i;
        memset(&c1, 0, sizeof c1); c1.abi = 1; c1.size = (uint32_t)sizeof c1; c1.workers = 1; c1.max_queued = 2;
        memset(&g, 0, sizeof g);
        q = bbf_jobs_new(&c1, &e);
        for (i = 0; q && i < 8; i++) {
            h[n] = bbf_job_submit(q, "qa", "fill", job_until_gate, &g, &e);
            if (h[n]) n++; else if (e.code == BBF_E_BUSY) busy = 1;
        }
        qa_expect("JOB-11", q && busy && n <= 3, "queue bound enforced: submit returns NULL + BBF_E_BUSY (accepted %d)", n);
        qa_expect("JOB-12", q && bbf_jobs_active(q, "qa") >= 1 && bbf_jobs_active(q, "other") == 0, "per-owner active count");
        g.gate = 1;
        for (i = 0; i < n; i++) { bbf_job_wait(h[i], 5000); bbf_job_release(h[i]); }
        bbf_jobs_free(q);
    }
    {   /* cancel_owner + shutdown with running cooperative work */
        qa_arg b; bbf_job *k; memset(&b, 0, sizeof b);
        k = bbf_job_submit(js, "qa.owner", "long", job_until_cancel, &b, &e);
        while (k && !b.started) qa_sleep_ms(1);
        qa_expect("JOB-13", bbf_jobs_cancel_owner(js, "qa.owner") >= 1 && bbf_job_wait(k, 5000) == 1 &&
                  bbf_job_result(k) == BBF_CANCELLED, "cancel_owner signals that owner's jobs");
        bbf_job_release(k);
    }
    {   /* race: 300 submit/cancel/release with no wait */
        int i, ok = 1; qa_arg r; memset(&r, 0, sizeof r);
        for (i = 0; i < 300; i++) {
            bbf_job *x = bbf_job_submit(js, "qa.race", "r", (i & 1) ? job_noop : job_until_cancel, &r, &e);
            if (!x) { if (e.code != BBF_E_BUSY) ok = 0; continue; }
            bbf_job_cancel(x); bbf_job_release(x);
        }
        bbf_jobs_cancel_owner(js, "qa.race");
        { double t0 = qa_wall(); while (bbf_jobs_active(js, "qa.race") > 0 && qa_wall() - t0 < 10) qa_sleep_ms(5); }
        qa_expect("JOB-14", ok && bbf_jobs_active(js, "qa.race") == 0, "300 submit/cancel/release race drains, no crash");
    }
    {
        qa_arg s; bbf_job *k; double t0; memset(&s, 0, sizeof s);
        k = bbf_job_submit(js, "qa.shutdown", "running-at-free", job_until_cancel, &s, &e);
        while (k && !s.started) qa_sleep_ms(1);
        bbf_job_release(k);
        t0 = qa_wall(); bbf_jobs_free(js);
        qa_expect("JOB-15", qa_wall() - t0 < 5.0, "jobs_free cancels and joins running work promptly");
    }
    return qa_end();
}
