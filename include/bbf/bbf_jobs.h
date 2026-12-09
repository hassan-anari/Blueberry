/* Blueberry jobs — bounded worker pool, progress, cooperative cancel, events for an idle (no-spin) UI.
 *
 * Owner: A-CORE (src/core/). Contract v1.1.0 (v1.0.0 + bbf_jobs_list). Conventions: bbf_contract.h.
 * Provenance: PR #9 bbf_core.h jobs section + src/core/bbf_jobs.c @ e078bf7 (NULL-safe accessors, publication of
 * results on done, reference counting, per-owner cancel). Phase 02 additions: bounded queue, BBF_E_TIMEOUT from
 * waits, an event sequence so the UI sleeps until something changes (TB-004 "bounded wait / no idle spin", R1).
 * Status: implemented (A1).
 *
 * Threads: submit/cancel/query from any thread; job functions run on pool threads and must only touch their own
 * argument plus thread-safe services. Observing done (bbf_job_done/bbf_job_wait) synchronises with the worker: the
 * result and everything the job wrote to its argument are visible afterwards. A job argument must stay valid until
 * the job is done. Every bbf_job_* accessor accepts NULL: done/wait return 0, result returns BBF_E_ARG,
 * release/cancel/progress do nothing.
 */
#ifndef BBF_JOBS_H
#define BBF_JOBS_H
#include "bbf_core.h"
BBF_EXTERN_C_BEGIN

typedef struct bbf_jobs bbf_jobs;
typedef struct bbf_job bbf_job;
typedef int (*bbf_job_fn)(bbf_job *job, void *arg);       /* runs on a worker; returns bbf_status */

typedef enum bbf_job_state {
    BBF_JOB_QUEUED = 0, BBF_JOB_RUNNING = 1, BBF_JOB_DONE = 2
} bbf_job_state;

typedef struct bbf_jobs_config {
    uint32_t abi, size;             /* abi = 1 */
    int workers;                    /* >= 1 */
    int max_queued;                 /* bound; submit returns NULL + BBF_E_BUSY when full (0 = default 256) */
} bbf_jobs_config;

BBF_API bbf_jobs *bbf_jobs_new(const bbf_jobs_config *cfg, bbf_error *err);
BBF_API void bbf_jobs_free(bbf_jobs *js);                 /* cancels and joins everything */
/* owner: module id ("core" for the core); title: UI text key. NULL on failure (err says why). */
BBF_API bbf_job *bbf_job_submit(bbf_jobs *js, const char *owner, const char *title, bbf_job_fn fn, void *arg,
                                bbf_error *err);
BBF_API void bbf_job_progress(bbf_job *j, double frac, const char *stage);   /* worker side */
BBF_API int bbf_job_cancelled(const bbf_job *j);                             /* worker side */
BBF_API volatile int *bbf_job_cancel_flag(bbf_job *j);    /* address handed to engines (bbf_progress.cancel) */
BBF_API void bbf_job_cancel(bbf_job *j);                  /* request only; never blocks */
BBF_API int bbf_job_done(const bbf_job *j);
/* 1 done, 0 timeout or NULL. timeout_ms < 0 waits indefinitely (only off the main thread). */
BBF_API int bbf_job_wait(bbf_job *j, int timeout_ms);
BBF_API int bbf_job_result(const bbf_job *j);             /* BBF_E_STATE while not done, BBF_E_ARG for NULL */
BBF_API bbf_job_state bbf_job_get_state(const bbf_job *j);
BBF_API double bbf_job_fraction(const bbf_job *j);
/* copies stage/title/owner into caller buffers (no borrowed pointers into a mutating job) */
BBF_API int bbf_job_describe(const bbf_job *j, char *owner, size_t ocap, char *title, size_t tcap, char *stage, size_t scap);
BBF_API void bbf_job_release(bbf_job *j);                 /* caller drops its reference */
BBF_API int bbf_jobs_active(bbf_jobs *js, const char *owner);         /* owner NULL: all */
BBF_API int bbf_jobs_cancel_owner(bbf_jobs *js, const char *owner);   /* returns jobs signalled */

/* Events: a monotonically increasing sequence bumped on every submit/progress/state change.
 * The UI thread calls bbf_jobs_wait_change(js, last_seen, timeout_ms) from its idle handler, or the platform loop
 * registers bbf_jobs_set_wakeup() to be woken (e.g. PostMessage) — no polling loop is required. */
BBF_API uint64_t bbf_jobs_sequence(bbf_jobs *js);
/* returns the new sequence (> last_seen) or last_seen on timeout. */
BBF_API uint64_t bbf_jobs_wait_change(bbf_jobs *js, uint64_t last_seen, int timeout_ms);
/* fn is called on the thread that caused the change; it must only post a wake-up (thread: any). */
BBF_API int bbf_jobs_set_wakeup(bbf_jobs *js, void (*fn)(void *user), void *user);

/* ------------------------------------------------------------------ enumeration (v1.1.0, B REQ-2: job center OV-03)
 * A consistent snapshot copied into caller memory (no pointers into live jobs). Order: queued and running jobs by
 * submission, then the most recently finished jobs (newest first, at most BBF_JOBS_HISTORY), so the job center can
 * show outcomes after the submitter released its handle. Thread: any. */
#define BBF_JOBS_HISTORY 32
typedef struct bbf_job_info {
    uint32_t abi, size;             /* abi = 1; caller sets both on out[0] (all entries use out[0].size) */
    uint64_t id;                    /* unique per pool, increasing with submission */
    char owner[64], title[128], stage[64];
    int state;                      /* bbf_job_state */
    int result;                     /* bbf_status when DONE, else BBF_E_STATE */
    int cancel_requested;           /* 1 once cancellation was requested */
    double fraction;                /* 0..1 */
    int64_t submitted_ms, finished_ms;   /* bbf_unix_ms; finished_ms = 0 while not done */
} bbf_job_info;
/* Fills up to cap entries; returns the total number available (may exceed cap) or a negative status
 * (BBF_E_ARG for NULL js/out with cap > 0, BBF_E_INCOMPATIBLE when out[0].abi/size are not a known header). */
BBF_API int bbf_jobs_list(bbf_jobs *js, bbf_job_info *out, int cap);

/* ------------------------------------------------------------------ cancel by id (v1.2.0, B REQ-6: per-row Cancel)
 * Requests cooperative cancellation of the job with this id (bbf_job_info.id) without holding its handle. Request only:
 * it never blocks and never reports that the job stopped; the job's DONE state (result BBF_CANCELLED, or its own
 * result if it finished first) is observed through bbf_jobs_list / bbf_jobs_wait_change. The lookup and the flag are
 * done under the pool lock against the pool's own live-job list, so a job that finishes or is released concurrently
 * is never touched after it is freed. Returns:
 *   BBF_OK                 queued or running job: cancellation requested now, or already requested (idempotent)
 *   BBF_E_STATE            the job exists but is already DONE (terminal; nothing to cancel)
 *   BBF_E_NOT_FOUND        no job with this id in this pool (never submitted, or finished and no longer tracked)
 *   BBF_E_ARG              NULL pool or id 0
 * A queued job that is cancelled never runs its function. Thread: any. */
BBF_API int bbf_jobs_cancel_id(bbf_jobs *js, uint64_t id);

BBF_EXTERN_C_END
#endif
