/* Jobs: bounded worker pool, progress, cooperative cancel, change events (TB-004 / R1). Owner: A-CORE.
 * Provenance: PR #9 spikes/unified_foundation/src/core/bbf_jobs.c @ e078bf7 — reference-counted jobs (pool +
 * submitter), result/state published under the pool mutex, NULL-safe accessors, per-owner cancel. Phase 02 changes:
 * condition variables instead of sleep polling (workers and waiters never spin), bounded queue (BBF_E_BUSY when full),
 * event sequence + wake-up hook for an idle UI, pool lifetime outlives bbf_jobs_free while submitters still hold jobs.
 *
 * Lock order: only the pool mutex is ever taken; job functions run without it. */
#include "bbf/bbf_jobs.h"
#include "bbf/bbf_platform.h"
#include <stdlib.h>
#include <string.h>

struct bbf_job {
    char owner[64], title[128], stage[64];
    bbf_job_fn fn;
    void *arg;
    volatile int cancel;
    int state;                 /* bbf_job_state, under pool->mu */
    int result;
    int refs;                  /* pool reference (until done) + submitter reference (until release) */
    double frac;
    bbf_jobs *pool;
    bbf_job *next;             /* queue link */
    bbf_job *all_next, *all_prev;
};

struct bbf_jobs {
    bbf_mutex *mu;
    bbf_cond *work;            /* signalled when a job is queued or the pool stops */
    bbf_cond *changed;         /* broadcast on every state change (waiters) */
    bbf_thread **workers;
    int nworkers, max_queued, queued;
    bbf_job *head, *tail, *all;
    int stop, freed;
    int live_jobs;             /* jobs not yet destroyed (keeps the pool memory alive) */
    uint64_t seq;
    void (*wake)(void *);
    void *wake_user;
};

static void pool_destroy(bbf_jobs *js) {
    bbf_cond_free(js->work);
    bbf_cond_free(js->changed);
    bbf_mutex_free(js->mu);
    free(js->workers);
    free(js);
}

/* called with js->mu held */
static void bump(bbf_jobs *js) {
    js->seq++;
    bbf_cond_broadcast(js->changed);
    if (js->wake) js->wake(js->wake_user);
}

/* drop one reference; called with js->mu held; returns 1 if the pool itself must be destroyed after unlock */
static int unref_locked(bbf_job *j) {
    bbf_jobs *js = j->pool;
    if (--j->refs > 0) return 0;
    if (j->all_prev) j->all_prev->all_next = j->all_next; else js->all = j->all_next;
    if (j->all_next) j->all_next->all_prev = j->all_prev;
    free(j);
    js->live_jobs--;
    return js->freed && js->live_jobs == 0;
}

static void finish_locked(bbf_job *j, int result) {
    j->result = result;
    j->state = BBF_JOB_DONE;
    if (result == BBF_OK) j->frac = 1.0;
    bump(j->pool);
}

static void worker_main(void *arg) {
    bbf_jobs *js = (bbf_jobs *)arg;
    bbf_mutex_lock(js->mu);
    for (;;) {
        bbf_job *j;
        int r;
        while (!js->head && !js->stop) bbf_cond_wait(js->work, js->mu, -1);
        if (!js->head && js->stop) break;
        j = js->head;
        js->head = j->next;
        if (!js->head) js->tail = NULL;
        js->queued--;
        if (j->cancel || js->stop) {            /* cancelled while queued: never runs its function */
            finish_locked(j, BBF_CANCELLED);
            unref_locked(j);
            continue;
        }
        j->state = BBF_JOB_RUNNING;
        bump(js);
        bbf_mutex_unlock(js->mu);
        r = j->fn(j, j->arg);
        bbf_mutex_lock(js->mu);
        finish_locked(j, r);
        unref_locked(j);
    }
    bbf_mutex_unlock(js->mu);
}

bbf_jobs *bbf_jobs_new(const bbf_jobs_config *cfg, bbf_error *err) {
    bbf_jobs *js;
    int i;
    if (!cfg || cfg->abi != 1 || cfg->size < (uint32_t)sizeof(bbf_jobs_config)) {
        bbf_err(err, BBF_E_INCOMPATIBLE, "jobs", "bbf_jobs_config abi/size mismatch");
        return NULL;
    }
    if (cfg->workers < 1 || cfg->workers > 64 || cfg->max_queued < 0) {
        bbf_err(err, BBF_E_ARG, "jobs", "workers must be 1..64, max_queued >= 0");
        return NULL;
    }
    js = (bbf_jobs *)calloc(1, sizeof *js);
    if (!js) { bbf_err(err, BBF_E_INTERNAL, "jobs", "out of memory"); return NULL; }
    js->mu = bbf_mutex_new();
    js->work = bbf_cond_new();
    js->changed = bbf_cond_new();
    js->workers = (bbf_thread **)calloc((size_t)cfg->workers, sizeof *js->workers);
    js->max_queued = cfg->max_queued ? cfg->max_queued : 256;
    if (!js->mu || !js->work || !js->changed || !js->workers) {
        pool_destroy(js);
        bbf_err(err, BBF_E_INTERNAL, "jobs", "cannot create synchronisation objects");
        return NULL;
    }
    for (i = 0; i < cfg->workers; i++) {
        js->workers[i] = bbf_thread_start(worker_main, js);
        if (!js->workers[i]) break;
        js->nworkers++;
    }
    if (js->nworkers != cfg->workers) {
        bbf_jobs_free(js);
        bbf_err(err, BBF_E_INTERNAL, "jobs", "cannot start worker threads");
        return NULL;
    }
    bbf_err_clear(err);
    return js;
}

void bbf_jobs_free(bbf_jobs *js) {
    int i, destroy;
    bbf_job *j;
    if (!js) return;
    bbf_mutex_lock(js->mu);
    js->stop = 1;
    for (j = js->all; j; j = j->all_next) j->cancel = 1;
    bbf_cond_broadcast(js->work);
    bbf_mutex_unlock(js->mu);
    for (i = 0; i < js->nworkers; i++) bbf_thread_join(js->workers[i]);
    bbf_mutex_lock(js->mu);
    /* queued jobs that no worker picked up (possible when nworkers == 0) */
    while (js->head) {
        j = js->head;
        js->head = j->next;
        js->queued--;
        finish_locked(j, BBF_CANCELLED);
        unref_locked(j);
    }
    js->tail = NULL;
    js->freed = 1;
    js->wake = NULL;
    destroy = js->live_jobs == 0;
    bbf_mutex_unlock(js->mu);
    if (destroy) pool_destroy(js);
}

bbf_job *bbf_job_submit(bbf_jobs *js, const char *owner, const char *title, bbf_job_fn fn, void *arg, bbf_error *err) {
    bbf_job *j;
    if (!js) { bbf_err(err, BBF_E_ARG, "jobs", "NULL job pool"); return NULL; }
    if (!fn) { bbf_err(err, BBF_E_ARG, "jobs", "NULL job function"); return NULL; }
    j = (bbf_job *)calloc(1, sizeof *j);
    if (!j) { bbf_err(err, BBF_E_INTERNAL, "jobs", "out of memory"); return NULL; }
    bbf_strlcpy(j->owner, owner ? owner : "core", sizeof j->owner);
    bbf_strlcpy(j->title, title ? title : "", sizeof j->title);
    j->fn = fn;
    j->arg = arg;
    j->refs = 2;
    j->pool = js;
    bbf_mutex_lock(js->mu);
    if (js->stop || js->freed) { bbf_mutex_unlock(js->mu); free(j); bbf_err(err, BBF_E_STATE, "jobs", "pool is stopping"); return NULL; }
    if (js->queued >= js->max_queued) { bbf_mutex_unlock(js->mu); free(j); bbf_err(err, BBF_E_BUSY, "jobs", "job queue full"); return NULL; }
    j->all_next = js->all;
    if (js->all) js->all->all_prev = j;
    js->all = j;
    js->live_jobs++;
    if (js->tail) js->tail->next = j; else js->head = j;
    js->tail = j;
    js->queued++;
    bbf_cond_signal(js->work);
    bump(js);
    bbf_mutex_unlock(js->mu);
    bbf_err_clear(err);
    return j;
}

void bbf_job_progress(bbf_job *j, double frac, const char *stage) {
    if (!j) return;
    if (frac < 0) frac = 0;
    if (frac > 1) frac = 1;
    bbf_mutex_lock(j->pool->mu);
    j->frac = frac;
    if (stage) bbf_strlcpy(j->stage, stage, sizeof j->stage);
    bump(j->pool);
    bbf_mutex_unlock(j->pool->mu);
}

int bbf_job_cancelled(const bbf_job *j) { return j ? j->cancel != 0 : 0; }
volatile int *bbf_job_cancel_flag(bbf_job *j) { return j ? &j->cancel : NULL; }

void bbf_job_cancel(bbf_job *j) {
    if (!j) return;
    bbf_mutex_lock(j->pool->mu);
    if (j->state != BBF_JOB_DONE && !j->cancel) { j->cancel = 1; bump(j->pool); }
    bbf_mutex_unlock(j->pool->mu);
}

int bbf_job_done(const bbf_job *j) {
    int d;
    if (!j) return 0;
    bbf_mutex_lock(j->pool->mu);
    d = j->state == BBF_JOB_DONE;
    bbf_mutex_unlock(j->pool->mu);
    return d;
}

int bbf_job_wait(bbf_job *j, int timeout_ms) {
    bbf_jobs *js;
    double deadline;
    int done;
    if (!j) return 0;
    js = j->pool;
    deadline = bbf_now() + (timeout_ms < 0 ? 0 : timeout_ms / 1000.0);
    bbf_mutex_lock(js->mu);
    while (j->state != BBF_JOB_DONE) {
        int left;
        if (timeout_ms < 0) { bbf_cond_wait(js->changed, js->mu, -1); continue; }
        left = (int)((deadline - bbf_now()) * 1000.0);
        if (left <= 0) break;
        bbf_cond_wait(js->changed, js->mu, left);
    }
    done = j->state == BBF_JOB_DONE;
    bbf_mutex_unlock(js->mu);
    return done;
}

int bbf_job_result(const bbf_job *j) {
    int r;
    if (!j) return BBF_E_ARG;
    bbf_mutex_lock(j->pool->mu);
    r = j->state == BBF_JOB_DONE ? j->result : BBF_E_STATE;
    bbf_mutex_unlock(j->pool->mu);
    return r;
}

bbf_job_state bbf_job_get_state(const bbf_job *j) {
    int s;
    if (!j) return BBF_JOB_QUEUED;
    bbf_mutex_lock(j->pool->mu);
    s = j->state;
    bbf_mutex_unlock(j->pool->mu);
    return (bbf_job_state)s;
}

double bbf_job_fraction(const bbf_job *j) {
    double f;
    if (!j) return 0.0;
    bbf_mutex_lock(j->pool->mu);
    f = j->frac;
    bbf_mutex_unlock(j->pool->mu);
    return f;
}

int bbf_job_describe(const bbf_job *j, char *owner, size_t ocap, char *title, size_t tcap, char *stage, size_t scap) {
    if (owner && ocap) owner[0] = 0;
    if (title && tcap) title[0] = 0;
    if (stage && scap) stage[0] = 0;
    if (!j) return BBF_E_ARG;
    bbf_mutex_lock(j->pool->mu);
    if (owner && ocap) bbf_strlcpy(owner, j->owner, ocap);
    if (title && tcap) bbf_strlcpy(title, j->title, tcap);
    if (stage && scap) bbf_strlcpy(stage, j->stage, scap);
    bbf_mutex_unlock(j->pool->mu);
    return BBF_OK;
}

void bbf_job_release(bbf_job *j) {
    bbf_jobs *js;
    int destroy;
    if (!j) return;
    js = j->pool;
    bbf_mutex_lock(js->mu);
    destroy = unref_locked(j);
    bbf_mutex_unlock(js->mu);
    if (destroy) pool_destroy(js);
}

int bbf_jobs_active(bbf_jobs *js, const char *owner) {
    bbf_job *j;
    int n = 0;
    if (!js) return BBF_E_ARG;
    bbf_mutex_lock(js->mu);
    for (j = js->all; j; j = j->all_next)
        if (j->state != BBF_JOB_DONE && (!owner || !strcmp(owner, j->owner))) n++;
    bbf_mutex_unlock(js->mu);
    return n;
}

int bbf_jobs_cancel_owner(bbf_jobs *js, const char *owner) {
    bbf_job *j;
    int n = 0;
    if (!js || !owner) return BBF_E_ARG;
    bbf_mutex_lock(js->mu);
    for (j = js->all; j; j = j->all_next)
        if (j->state != BBF_JOB_DONE && !strcmp(owner, j->owner) && !j->cancel) { j->cancel = 1; n++; }
    if (n) bump(js);
    bbf_mutex_unlock(js->mu);
    return n;
}

uint64_t bbf_jobs_sequence(bbf_jobs *js) {
    uint64_t s;
    if (!js) return 0;
    bbf_mutex_lock(js->mu);
    s = js->seq;
    bbf_mutex_unlock(js->mu);
    return s;
}

uint64_t bbf_jobs_wait_change(bbf_jobs *js, uint64_t last_seen, int timeout_ms) {
    uint64_t s;
    double deadline;
    if (!js) return last_seen;
    deadline = bbf_now() + (timeout_ms < 0 ? 0 : timeout_ms / 1000.0);
    bbf_mutex_lock(js->mu);
    while (js->seq == last_seen) {
        int left;
        if (timeout_ms < 0) { bbf_cond_wait(js->changed, js->mu, -1); continue; }
        left = (int)((deadline - bbf_now()) * 1000.0);
        if (left <= 0) break;
        bbf_cond_wait(js->changed, js->mu, left);
    }
    s = js->seq;
    bbf_mutex_unlock(js->mu);
    return s;
}

int bbf_jobs_set_wakeup(bbf_jobs *js, void (*fn)(void *user), void *user) {
    if (!js) return BBF_E_ARG;
    bbf_mutex_lock(js->mu);
    js->wake = fn;
    js->wake_user = user;
    bbf_mutex_unlock(js->mu);
    return BBF_OK;
}
