/* Background jobs: a small fixed worker pool with per-job cancellation tokens and progress.
 * Threading: bbf_job_submit/cancel/poll from any thread; job functions run on pool threads and must only touch
 * their own argument plus thread-safe services. A job object is reference counted (pool + submitter); the
 * submitter calls bbf_job_release when it no longer reads it. Owners (module ids) let the registry refuse to
 * unload a module while any of its jobs is queued or running.
 *
 * Memory ordering (Phase 01R-E remediation): state, result, fraction and stage are written and read under the pool
 * mutex. The worker stores the job function's result and then sets state=done inside the same critical section,
 * so a thread that observes done through bbf_job_done/bbf_job_wait (which lock the same mutex) also observes the
 * result and everything the job function wrote to its argument before returning. `volatile` alone is not relied
 * upon for publication. The cancel token stays a monotonic 0->1 request flag (it publishes no data) because its
 * address is handed to engines through bbf_progress.cancel.
 *
 * Invalid handles: every bbf_job_* accessor accepts NULL (bbf_job_submit/bbf_registry_submit return NULL on
 * failure): done/wait return 0, result returns BBF_E_ARG, release/cancel/progress do nothing. */
#include "bbf/bbf_core.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

struct bbf_job {
    char owner[64], title[128], stage[64];
    bbf_job_fn fn; void *arg;
    bbf_cancel cancel;
    volatile int state;        /* 0 queued, 1 running, 2 done */
    volatile int result;
    volatile int refs;
    double frac;
    bbf_jobs *pool;            /* owning pool (release without a process-global) */
    bbf_job *next;             /* queue link */
    bbf_job *all_next;         /* registry link */
};
struct bbf_jobs {
    bbf_mutex *mu;
    bbf_thread **workers; int nworkers;
    bbf_job *head, *tail;      /* queue */
    bbf_job *all;              /* every job not yet released by both sides */
    volatile int stop;
};

static void job_unref(bbf_jobs *js, bbf_job *j) {
    if (bbf_atomic_add(&j->refs, -1) == 0) {
        bbf_job **pp;
        bbf_mutex_lock(js->mu);
        for (pp = &js->all; *pp; pp = &(*pp)->all_next) if (*pp == j) { *pp = j->all_next; break; }
        bbf_mutex_unlock(js->mu);
        free(j);
    }
}

static void worker(void *p) {
    bbf_jobs *js = (bbf_jobs *)p; int idle_ms = 1;
    for (;;) {
        bbf_job *j = NULL;
        bbf_mutex_lock(js->mu);
        if (js->head) { j = js->head; js->head = j->next; if (!js->head) js->tail = NULL; j->state = 1; }
        bbf_mutex_unlock(js->mu);
        /* idle back-off 1 -> 50 ms: a fixed 5 ms poll cost ~0.047 s CPU per 3 s idle on Windows CI (E08 limit 0.05);
         * job start latency when idle is bounded by 50 ms. A condition variable would remove polling entirely (ADR-E04). */
        if (!j) { if (js->stop) return; bbf_sleep_ms(idle_ms); if (idle_ms < 50) idle_ms *= 2; if (idle_ms > 50) idle_ms = 50; continue; }
        idle_ms = 1;
        {   int res = j->cancel.requested ? BBF_CANCELLED : j->fn(j, j->arg);
            bbf_mutex_lock(js->mu);
            j->result = res; j->state = 2; j->frac = 1.0;   /* result published together with done */
        }
        bbf_mutex_unlock(js->mu);
        job_unref(js, j);
    }
}
bbf_jobs *bbf_jobs_new(int workers) {
    bbf_jobs *js = (bbf_jobs *)calloc(1, sizeof *js); int i;
    if (!js) return NULL;
    if (workers < 1) workers = 1;
    js->mu = bbf_mutex_new();
    js->workers = (bbf_thread **)calloc((size_t)workers, sizeof *js->workers);
    js->nworkers = workers;
    for (i = 0; i < workers; i++) js->workers[i] = bbf_thread_start(worker, js);
    return js;
}
void bbf_jobs_free(bbf_jobs *js) {
    int i; bbf_job *j;
    if (!js) return;
    bbf_mutex_lock(js->mu);
    for (j = js->all; j; j = j->all_next) j->cancel.requested = 1;
    bbf_mutex_unlock(js->mu);
    /* drain the queue: queued jobs still run their function, which sees the cancel flag first */
    for (;;) { int busy; bbf_mutex_lock(js->mu); busy = js->head != NULL; bbf_mutex_unlock(js->mu); if (!busy) break; bbf_sleep_ms(2); }
    js->stop = 1;
    for (i = 0; i < js->nworkers; i++) bbf_thread_join(js->workers[i]);
    while (js->all) { j = js->all; js->all = j->all_next; free(j); }
    bbf_mutex_free(js->mu);
    free(js->workers);
    free(js);
}
bbf_job *bbf_job_submit(bbf_jobs *js, const char *owner, const char *title, bbf_job_fn fn, void *arg) {
    bbf_job *j = (bbf_job *)calloc(1, sizeof *j);
    if (!j) return NULL;
    bbf_strlcpy(j->owner, owner ? owner : "core", sizeof j->owner);
    bbf_strlcpy(j->title, title ? title : "", sizeof j->title);
    if (!js || !fn) { free(j); return NULL; }
    j->fn = fn; j->arg = arg; j->refs = 2; j->pool = js;
    bbf_mutex_lock(js->mu);
    j->all_next = js->all; js->all = j;
    if (js->tail) js->tail->next = j; else js->head = j;
    js->tail = j;
    bbf_mutex_unlock(js->mu);
    bbf_log(BBF_LOG_DEBUG, "jobs", "submit %s: %s", j->owner, j->title);
    return j;
}
void bbf_job_progress(bbf_job *j, double frac, const char *stage) {
    if (!j) return;
    bbf_mutex_lock(j->pool->mu);
    j->frac = frac;
    if (stage) bbf_strlcpy(j->stage, stage, sizeof j->stage);
    bbf_mutex_unlock(j->pool->mu);
}
int bbf_job_cancelled(const bbf_job *j) { return j ? j->cancel.requested != 0 : 1; }
bbf_cancel *bbf_job_cancel_token(bbf_job *j) { return j ? &j->cancel : NULL; }
void bbf_job_cancel(bbf_job *j) { if (j) j->cancel.requested = 1; }
static int locked_state(const bbf_job *j) { int s; bbf_mutex_lock(j->pool->mu); s = j->state; bbf_mutex_unlock(j->pool->mu); return s; }
int bbf_job_done(const bbf_job *j) { return j ? locked_state(j) == 2 : 0; }
int bbf_job_wait(bbf_job *j, int timeout_ms) {
    double t0 = bbf_now();
    if (!j) return 0;
    while (locked_state(j) != 2) {
        if (timeout_ms >= 0 && (bbf_now() - t0) * 1000.0 > timeout_ms) return 0;
        bbf_sleep_ms(2);
    }
    return 1;
}
int bbf_job_result(const bbf_job *j) {
    int r;
    if (!j) return BBF_E_ARG;
    bbf_mutex_lock(j->pool->mu); r = j->state == 2 ? j->result : BBF_E_STATE; bbf_mutex_unlock(j->pool->mu);
    return r;
}
double bbf_job_fraction(const bbf_job *j) { double f; if (!j) return 0; bbf_mutex_lock(j->pool->mu); f = j->frac; bbf_mutex_unlock(j->pool->mu); return f; }
const char *bbf_job_stage(const bbf_job *j) { return j ? j->stage : ""; }
const char *bbf_job_title(const bbf_job *j) { return j ? j->title : ""; }
const char *bbf_job_owner(const bbf_job *j) { return j ? j->owner : ""; }
void bbf_job_release(bbf_job *j) { if (j) job_unref(j->pool, j); }
int bbf_jobs_active(bbf_jobs *js, const char *owner) {
    int n = 0; bbf_job *j;
    bbf_mutex_lock(js->mu);
    for (j = js->all; j; j = j->all_next) if (j->state != 2 && (!owner || !strcmp(owner, j->owner))) n++;
    bbf_mutex_unlock(js->mu);
    return n;
}
int bbf_jobs_cancel_owner(bbf_jobs *js, const char *owner) {
    int n = 0; bbf_job *j;
    bbf_mutex_lock(js->mu);
    for (j = js->all; j; j = j->all_next) if (j->state != 2 && !strcmp(owner, j->owner)) { j->cancel.requested = 1; n++; }
    bbf_mutex_unlock(js->mu);
    return n;
}
int bbf_jobs_workers(bbf_jobs *js) { return js->nworkers; }
int bbf_jobs_snapshot(bbf_jobs *js, char *buf, size_t cap) {
    static const char *st[] = { "queued", "running", "done" };
    int n = 0; size_t used = 0; bbf_job *j;
    if (cap) buf[0] = 0;
    bbf_mutex_lock(js->mu);
    for (j = js->all; j; j = j->all_next) {
        int w = snprintf(buf + used, cap - used, "%s|%s|%.2f|%s|%s%s\n", j->owner, j->title, j->frac, j->stage,
                         st[j->state], j->state == 2 ? (j->result == BBF_OK ? ":ok" : j->result == BBF_CANCELLED ? ":cancelled" : ":failed") : "");
        if (w < 0 || (size_t)w >= cap - used) break;
        used += (size_t)w; n++;
    }
    bbf_mutex_unlock(js->mu);
    return n;
}
