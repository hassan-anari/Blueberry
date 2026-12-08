/* Core unit test: jobs (TB-004). Completion + publication, progress, cancel queued/running, bounded waits that do
 * not spin, queue bound, per-owner cancel, change events + wake-up hook, pool free with outstanding references.
 * Owner: A-CORE. */
#include "bbf/bbf_jobs.h"
#include "bbf/bbf_platform.h"
#include "../contract/bbf_check.h"
#include <stdlib.h>
#include <string.h>

typedef struct gate { bbf_mutex *m; bbf_cond *c; int open, started; int payload[64]; } gate;

static int fill_job(bbf_job *j, void *arg) {
    gate *g = (gate *)arg;
    int i;
    for (i = 0; i < 64; i++) g->payload[i] = i * i;          /* plain writes, visible after done */
    bbf_job_progress(j, 0.5, "half");
    return BBF_OK;
}

static int blocking_job(bbf_job *j, void *arg) {
    gate *g = (gate *)arg;
    bbf_mutex_lock(g->m);
    g->started++;
    bbf_cond_broadcast(g->c);
    while (!g->open && !bbf_job_cancelled(j)) bbf_cond_wait(g->c, g->m, 20);
    bbf_mutex_unlock(g->m);
    return bbf_job_cancelled(j) ? BBF_CANCELLED : BBF_OK;
}

static int never_runs(bbf_job *j, void *arg) { (void)j; *(int *)arg = 1; return BBF_OK; }
static int fail_job(bbf_job *j, void *arg) { (void)j; (void)arg; return BBF_E_IO; }

static int g_wakes;
static void on_wake(void *u) { (void)u; g_wakes++; }

static void wait_started(gate *g, int n) {
    bbf_mutex_lock(g->m);
    while (g->started < n) bbf_cond_wait(g->c, g->m, 1000);
    bbf_mutex_unlock(g->m);
}

int main(void) {
    bbf_error e;
    bbf_jobs_config cfg;
    bbf_jobs *js;
    gate g;
    char owner[64], title[128], stage[64];
    CHECK(bbf_platform_init(&e) == BBF_OK);
    memset(&g, 0, sizeof g);
    g.m = bbf_mutex_new(); g.c = bbf_cond_new();
    BBF_STRUCT_INIT_HEADER(cfg, bbf_jobs_config, 1);
    cfg.workers = 1;
    cfg.max_queued = 3;
    js = bbf_jobs_new(&cfg, &e);
    CHECK(js != NULL);
    if (!js) return CHECK_DONE("test_jobs");
    CHECK(bbf_jobs_set_wakeup(js, on_wake, NULL) == BBF_OK);

    /* completion + publication + progress */
    {
        uint64_t s0 = bbf_jobs_sequence(js);
        bbf_job *j = bbf_job_submit(js, "core", "fill", fill_job, &g, &e);
        CHECK(j != NULL);
        CHECK(bbf_job_wait(j, 5000) == 1 && bbf_job_done(j));
        CHECK_EQ_INT(bbf_job_result(j), BBF_OK);
        CHECK(g.payload[63] == 63 * 63);
        CHECK(bbf_job_fraction(j) == 1.0 && bbf_job_get_state(j) == BBF_JOB_DONE);
        CHECK(bbf_job_describe(j, owner, sizeof owner, title, sizeof title, stage, sizeof stage) == BBF_OK);
        CHECK(!strcmp(owner, "core") && !strcmp(title, "fill") && !strcmp(stage, "half"));
        CHECK(bbf_jobs_sequence(js) > s0 && g_wakes > 0);
        bbf_job_release(j);
    }
    /* failing job keeps its status */
    {
        bbf_job *j = bbf_job_submit(js, "core", "fail", fail_job, NULL, &e);
        CHECK(bbf_job_wait(j, 5000) && bbf_job_result(j) == BBF_E_IO);
        bbf_job_release(j);
    }
    /* B: cancel a running job (cooperative) + C: a queued job cancelled never runs; bounded wait does not spin */
    {
        int ran = 0;
        bbf_job *a = bbf_job_submit(js, "mod.x", "block", blocking_job, &g, &e);
        bbf_job *b, *c, *d, *full;
        bbf_proc_stats st0, st1;
        double t0;
        wait_started(&g, 1);
        b = bbf_job_submit(js, "mod.x", "queued", never_runs, &ran, &e);
        c = bbf_job_submit(js, "mod.y", "queued", never_runs, &ran, &e);
        d = bbf_job_submit(js, "mod.y", "queued", never_runs, &ran, &e);
        CHECK(b && c && d);
        full = bbf_job_submit(js, "mod.y", "overflow", never_runs, &ran, &e);
        CHECK(full == NULL && e.code == BBF_E_BUSY);                 /* bounded queue */
        CHECK(bbf_job_result(b) == BBF_E_STATE);
        CHECK_EQ_INT(bbf_jobs_active(js, "mod.x"), 2);
        CHECK_EQ_INT(bbf_jobs_active(js, NULL), 4);
        BBF_STRUCT_INIT_HEADER(st0, bbf_proc_stats, 1);
        BBF_STRUCT_INIT_HEADER(st1, bbf_proc_stats, 1);
        bbf_proc_stats_get(&st0);
        t0 = bbf_now();
        CHECK(bbf_job_wait(d, 300) == 0);                             /* timeout while a is blocked */
        CHECK(bbf_now() - t0 >= 0.25);
        bbf_proc_stats_get(&st1);
        CHECK((st1.cpu_user_s + st1.cpu_kernel_s) - (st0.cpu_user_s + st0.cpu_kernel_s) < 0.2);   /* no busy wait */
        CHECK_EQ_INT(bbf_jobs_cancel_owner(js, "mod.y"), 2);
        bbf_job_cancel(b);
        bbf_job_cancel(a);
        CHECK(bbf_job_wait(a, 5000) && bbf_job_result(a) == BBF_CANCELLED);
        CHECK(bbf_job_wait(b, 5000) && bbf_job_result(b) == BBF_CANCELLED);
        CHECK(bbf_job_wait(c, 5000) && bbf_job_result(c) == BBF_CANCELLED);
        CHECK(bbf_job_wait(d, 5000) && bbf_job_result(d) == BBF_CANCELLED);
        CHECK(ran == 0);
        CHECK_EQ_INT(bbf_jobs_active(js, NULL), 0);
        bbf_job_release(a); bbf_job_release(b); bbf_job_release(c); bbf_job_release(d);
    }
    /* event wait: returns on change, times out unchanged */
    {
        uint64_t s = bbf_jobs_sequence(js), s2;
        double t0 = bbf_now();
        CHECK(bbf_jobs_wait_change(js, s, 100) == s && bbf_now() - t0 >= 0.08);
        g.open = 1;
        {
            bbf_job *j = bbf_job_submit(js, "core", "quick", fill_job, &g, &e);
            s2 = bbf_jobs_wait_change(js, s, 5000);
            CHECK(s2 > s);
            bbf_job_wait(j, 5000);
            bbf_job_release(j);
        }
    }
    /* v1.1.0 enumeration: live jobs in submission order, then finished history newest first */
    {
        bbf_job_info info[8];
        int n, k;
        g.open = 0; g.started = 0;
        {
            bbf_job *blk = bbf_job_submit(js, "mod.list", "running", blocking_job, &g, &e);
            bbf_job *q = bbf_job_submit(js, "mod.list", "queued", never_runs, &g, &e);
            wait_started(&g, 1);
            memset(info, 0, sizeof info);
            info[0].abi = 1; info[0].size = (uint32_t)sizeof info[0];
            n = bbf_jobs_list(js, info, 8);
            CHECK(n >= 4);
            CHECK(!strcmp(info[0].title, "running") && info[0].state == BBF_JOB_RUNNING && info[0].result == BBF_E_STATE);
            CHECK(!strcmp(info[1].title, "queued") && info[1].state == BBF_JOB_QUEUED && info[1].id > info[0].id);
            CHECK(info[2].state == BBF_JOB_DONE && info[2].finished_ms >= info[2].submitted_ms && info[2].finished_ms > 0);
            for (k = 0; k < (n < 8 ? n : 8); k++) CHECK(info[k].abi == 1 && info[k].size == sizeof info[0]);
            bbf_job_cancel(q);
            g.open = 1;
            bbf_job_wait(blk, 5000); bbf_job_wait(q, 5000);
            n = bbf_jobs_list(js, info, 8);
            CHECK(n >= 2 && info[0].state == BBF_JOB_DONE && !strcmp(info[0].title, "queued") && info[0].result == BBF_CANCELLED && info[0].cancel_requested);
            CHECK(!strcmp(info[1].title, "running") && info[1].result == BBF_OK);
            bbf_job_release(blk); bbf_job_release(q);
        }
        CHECK(bbf_jobs_list(js, NULL, 0) >= 2);                       /* count only */
        CHECK(bbf_jobs_list(NULL, info, 8) == BBF_E_ARG);
        info[0].size = 8;
        CHECK(bbf_jobs_list(js, info, 8) == BBF_E_INCOMPATIBLE);
        {   /* history is bounded */
            for (k = 0; k < BBF_JOBS_HISTORY + 5; k++) { bbf_job *x = bbf_job_submit(js, "core", "h", fill_job, &g, &e); bbf_job_wait(x, 5000); bbf_job_release(x); }
            CHECK(bbf_jobs_list(js, NULL, 0) == BBF_JOBS_HISTORY);
        }
    }
    /* F-16: the total counts every live job (no internal cap), the snapshot stays ordered */
    {
        bbf_jobs_config big;
        bbf_jobs *bj;
        bbf_job_info *info2;
        bbf_job *blk2, **many;
        int want = 1500, n2, k2, ok = 1, ran2 = 0;
        memset(&big, 0, sizeof big); big.abi = 1; big.size = (uint32_t)sizeof big; big.workers = 1; big.max_queued = 2000;
        bj = bbf_jobs_new(&big, &e);
        CHECK(bj != NULL);
        many = (bbf_job **)calloc((size_t)want, sizeof *many);
        info2 = (bbf_job_info *)calloc((size_t)want + 8, sizeof *info2);
        g.open = 0; g.started = 0;
        blk2 = bbf_job_submit(bj, "core", "blocker", blocking_job, &g, &e);
        wait_started(&g, 1);
        for (k2 = 0; k2 < want - 1; k2++) many[k2] = bbf_job_submit(bj, "core", "q", never_runs, &ran2, &e);
        n2 = bbf_jobs_list(bj, NULL, 0);
        CHECK_EQ_INT(n2, want);
        info2[0].abi = 1; info2[0].size = (uint32_t)sizeof info2[0];
        n2 = bbf_jobs_list(bj, info2, want + 8);
        CHECK_EQ_INT(n2, want);
        CHECK(!strcmp(info2[0].title, "blocker") && info2[0].state == BBF_JOB_RUNNING);
        for (k2 = 1; k2 < want; k2++) if (info2[k2].id <= info2[k2 - 1].id || info2[k2].state != BBF_JOB_QUEUED) ok = 0;
        CHECK(ok);
        info2[0].abi = 1; info2[0].size = (uint32_t)sizeof info2[0];
        CHECK_EQ_INT(bbf_jobs_list(bj, info2, 10), want);              /* cap smaller than total: total still exact */
        CHECK(info2[9].id == info2[0].id + 9);
        for (k2 = 0; k2 < want - 1; k2++) bbf_job_cancel(many[k2]);
        g.open = 1;
        bbf_job_wait(blk2, 10000);
        for (k2 = 0; k2 < want - 1; k2++) { bbf_job_wait(many[k2], 10000); bbf_job_release(many[k2]); }
        bbf_job_release(blk2);
        CHECK_EQ_INT(bbf_jobs_list(bj, NULL, 0), BBF_JOBS_HISTORY);
        CHECK(ran2 == 0);
        bbf_jobs_free(bj);
        free(many); free(info2);
    }
    /* NULL-handle contract */
    CHECK(bbf_job_done(NULL) == 0 && bbf_job_wait(NULL, 10) == 0 && bbf_job_result(NULL) == BBF_E_ARG);
    CHECK(bbf_job_submit(js, "core", "x", NULL, NULL, &e) == NULL && e.code == BBF_E_ARG);
    CHECK(bbf_jobs_active(NULL, NULL) == BBF_E_ARG);
    /* pool freed while the submitter still holds a queued job: the job completes CANCELLED and stays readable */
    {
        bbf_job *held;
        int ran = 0;
        g.open = 0; g.started = 0;
        {
            bbf_job *blk = bbf_job_submit(js, "core", "block", blocking_job, &g, &e);
            wait_started(&g, 1);
            held = bbf_job_submit(js, "core", "held", never_runs, &ran, &e);
            bbf_jobs_free(js);                                        /* cancels + joins */
            CHECK(bbf_job_done(blk) && bbf_job_result(blk) == BBF_CANCELLED);
            bbf_job_release(blk);
        }
        CHECK(bbf_job_done(held) && bbf_job_result(held) == BBF_CANCELLED && ran == 0);
        bbf_job_release(held);                                        /* last reference frees the pool */
    }
    /* config negotiation */
    cfg.size = 4;
    CHECK(bbf_jobs_new(&cfg, &e) == NULL && e.code == BBF_E_INCOMPATIBLE);
    cfg.size = (uint32_t)sizeof cfg; cfg.workers = 0;
    CHECK(bbf_jobs_new(&cfg, &e) == NULL && e.code == BBF_E_ARG);
    bbf_cond_free(g.c); bbf_mutex_free(g.m);
    return CHECK_DONE("test_jobs");
}
