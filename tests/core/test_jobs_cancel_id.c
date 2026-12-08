/* Core unit test: bbf_jobs_cancel_id (B REQ-6, contract v1.2.0). Owner: A-CORE.
 * Lifecycle (queued / running / done / released / unknown), idempotence, "request only" semantics (the job is still
 * RUNNING until its function returns), and a concurrency stress where cancellers race submitters, workers and handle
 * releases (run under sanitizers for use-after-free). */
#include "bbf/bbf_jobs.h"
#include "bbf/bbf_platform.h"
#include "../contract/bbf_check.h"
#include <stdio.h>
#include <string.h>

static volatile int g_release_block, g_ran_queued;

static int blocker(bbf_job *j, void *arg) {
    (void)arg;
    while (!g_release_block) bbf_sleep_ms(2);
    return bbf_job_cancelled(j) ? BBF_CANCELLED : BBF_OK;
}
static int cooperative(bbf_job *j, void *arg) {
    int i;
    (void)arg;
    for (i = 0; i < 400; i++) {
        if (bbf_job_cancelled(j)) return BBF_CANCELLED;
        bbf_sleep_ms(2);
    }
    return BBF_OK;
}
static int marks_ran(bbf_job *j, void *arg) { (void)j; (void)arg; g_ran_queued = 1; return BBF_OK; }
static int quick(bbf_job *j, void *arg) { (void)j; (void)arg; return BBF_OK; }
static int shortjob(bbf_job *j, void *arg) {
    int i;
    (void)arg;
    for (i = 0; i < 3; i++) { if (bbf_job_cancelled(j)) return BBF_CANCELLED; bbf_sleep_ms(1); }
    return BBF_OK;
}

static uint64_t id_of(bbf_jobs *js, const char *title) {
    bbf_job_info info[64];
    int n, i;
    memset(info, 0, sizeof info);
    info[0].abi = 1;
    info[0].size = (uint32_t)sizeof info[0];
    n = bbf_jobs_list(js, info, 64);
    for (i = 0; i < n && i < 64; i++) if (!strcmp(info[i].title, title)) return info[i].id;
    return 0;
}
static int state_of(bbf_jobs *js, uint64_t id) {
    bbf_job_info info[64];
    int n, i;
    memset(info, 0, sizeof info);
    info[0].abi = 1;
    info[0].size = (uint32_t)sizeof info[0];
    n = bbf_jobs_list(js, info, 64);
    for (i = 0; i < n && i < 64; i++) if (info[i].id == id) return info[i].state;
    return -1;
}

typedef struct stress { bbf_jobs *js; volatile int stop; int calls, bad; } stress;
static void canceller(void *arg) {
    stress *s = (stress *)arg;
    uint64_t k = 1;
    while (!s->stop) {
        int r = bbf_jobs_cancel_id(s->js, k);
        if (r != BBF_OK && r != BBF_E_STATE && r != BBF_E_NOT_FOUND) s->bad++;
        s->calls++;
        k = k % 3000 + 1;
    }
}

int main(void) {
    bbf_jobs_config jc;
    bbf_jobs *js;
    bbf_error e;
    bbf_job *run, *queued, *done, *coop;
    uint64_t rid, qid, did, cid;
    double t0;
    bbf_platform_init(NULL);
    BBF_STRUCT_INIT_HEADER(jc, bbf_jobs_config, 1);
    jc.workers = 1;
    js = bbf_jobs_new(&jc, &e);
    CHECK(js != NULL);

    CHECK_EQ_INT(bbf_jobs_cancel_id(NULL, 1), BBF_E_ARG);
    CHECK_EQ_INT(bbf_jobs_cancel_id(js, 0), BBF_E_ARG);
    CHECK_EQ_INT(bbf_jobs_cancel_id(js, 999999), BBF_E_NOT_FOUND);

    /* one worker: "run" occupies it, "queued" waits behind it */
    run = bbf_job_submit(js, "core", "t.run", blocker, NULL, &e);
    queued = bbf_job_submit(js, "core", "t.queued", marks_ran, NULL, &e);
    CHECK(run && queued);
    while (bbf_job_get_state(run) != BBF_JOB_RUNNING) bbf_sleep_ms(1);
    rid = id_of(js, "t.run");
    qid = id_of(js, "t.queued");
    CHECK(rid && qid && rid != qid);
    /* cancelling the running job is a request: it stays RUNNING until its function returns */
    CHECK_EQ_INT(bbf_jobs_cancel_id(js, rid), BBF_OK);
    CHECK_EQ_INT(bbf_jobs_cancel_id(js, rid), BBF_OK);                 /* idempotent */
    CHECK_EQ_INT(bbf_job_cancelled(run), 1);
    bbf_sleep_ms(50);
    CHECK_EQ_INT(bbf_job_get_state(run), BBF_JOB_RUNNING);
    CHECK_EQ_INT(state_of(js, rid), BBF_JOB_RUNNING);
    /* cancelling the queued job: it never runs */
    CHECK_EQ_INT(bbf_jobs_cancel_id(js, qid), BBF_OK);
    g_release_block = 1;
    CHECK_EQ_INT(bbf_job_wait(run, 5000), 1);
    CHECK_EQ_INT(bbf_job_result(run), BBF_CANCELLED);
    CHECK_EQ_INT(bbf_job_wait(queued, 5000), 1);
    CHECK_EQ_INT(bbf_job_result(queued), BBF_CANCELLED);
    CHECK_EQ_INT(g_ran_queued, 0);
    /* terminal jobs: still held, and after release (history) */
    CHECK_EQ_INT(bbf_jobs_cancel_id(js, rid), BBF_E_STATE);
    bbf_job_release(run);
    bbf_job_release(queued);
    CHECK_EQ_INT(bbf_jobs_cancel_id(js, rid), BBF_E_STATE);
    CHECK_EQ_INT(bbf_jobs_cancel_id(js, qid), BBF_E_STATE);
    /* a job that finished normally is not re-labelled */
    done = bbf_job_submit(js, "core", "t.done", quick, NULL, &e);
    CHECK_EQ_INT(bbf_job_wait(done, 5000), 1);
    did = id_of(js, "t.done");
    CHECK_EQ_INT(bbf_jobs_cancel_id(js, did), BBF_E_STATE);
    CHECK_EQ_INT(bbf_job_result(done), BBF_OK);
    bbf_job_release(done);
    /* cancel by id after the submitter released its handle: still reaches the live job */
    coop = bbf_job_submit(js, "core", "t.coop", cooperative, NULL, &e);
    while (bbf_job_get_state(coop) != BBF_JOB_RUNNING) bbf_sleep_ms(1);
    cid = id_of(js, "t.coop");
    bbf_job_release(coop);
    t0 = bbf_now();
    CHECK_EQ_INT(bbf_jobs_cancel_id(js, cid), BBF_OK);
    while (state_of(js, cid) != BBF_JOB_DONE && bbf_now() - t0 < 5.0) bbf_sleep_ms(2);
    CHECK_EQ_INT(state_of(js, cid), BBF_JOB_DONE);
    CHECK(bbf_now() - t0 < 1.0);
    /* existing paths unchanged: cancel by owner */
    {
        bbf_job *a = bbf_job_submit(js, "mod.x", "t.owner", cooperative, NULL, &e);
        CHECK_EQ_INT(bbf_jobs_cancel_owner(js, "mod.x"), 1);
        CHECK_EQ_INT(bbf_job_wait(a, 5000), 1);
        CHECK_EQ_INT(bbf_job_result(a), BBF_CANCELLED);
        bbf_job_release(a);
    }
    bbf_jobs_free(js);

    /* stress: 4 cancellers sweep ids while 2000 short jobs are submitted, finish and are released */
    {
        bbf_thread *t[4];
        stress s;
        int i, k, done_n = 0;
        BBF_STRUCT_INIT_HEADER(jc, bbf_jobs_config, 1);
        jc.workers = 4;
        jc.max_queued = 4096;
        js = bbf_jobs_new(&jc, &e);
        memset(&s, 0, sizeof s);
        s.js = js;
        for (i = 0; i < 4; i++) t[i] = bbf_thread_start(canceller, &s);
        for (k = 0; k < 2000; k++) {
            bbf_job *j = bbf_job_submit(js, "core", "t.stress", (k & 1) ? quick : shortjob, NULL, &e);
            if (!j) { bbf_sleep_ms(1); continue; }
            if (k % 3 == 0) bbf_job_cancel(j);                       /* handle path races the id path */
            bbf_job_release(j);
            done_n++;
        }
        while (bbf_jobs_active(js, NULL) > 0) bbf_sleep_ms(5);
        s.stop = 1;
        for (i = 0; i < 4; i++) bbf_thread_join(t[i]);
        CHECK(done_n > 0);
        CHECK_EQ_INT(s.bad, 0);
        CHECK(s.calls > 0);
        printf("jobs_cancel_id_stress submitted=%d cancel_calls=%d\n", done_n, s.calls);
        bbf_jobs_free(js);
    }
    printf("jobs_cancel_id=checked\n");
    return CHECK_DONE("test_jobs_cancel_id");
}
