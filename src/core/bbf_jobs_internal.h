/* Job pool internals for the shared resource admission (BB-CORE-RA01). Owner: A-CORE. NOT public ABI: the public
 * bbf_jobs.h contract (v1.2.0) is unchanged; these are reachable only from in-tree code that includes this header. */
#ifndef BBF_JOBS_INTERNAL_H
#define BBF_JOBS_INTERNAL_H
#include "bbf/bbf_jobs.h"

/* Hooks of one job, both called with the pool mutex held (they must be short, must not call any bbf_job* / bbf_jobs*
 * function and must not take the host mutex: lock order host -> pool -> admission).
 *   try_start(user)                  NULL = start whenever a worker is free. Otherwise asked when a worker considers the
 *                                    queued job: 1 = it starts now (the hook claimed its start slots), 0 = it stays
 *                                    QUEUED and a later queued job may start first. Never asked for a cancelled job
 *                                    (it is finished without running) nor while the pool stops.
 *   on_done(user, result, started)   EXACTLY ONCE for an accepted job (submit returned non-NULL), on the thread that
 *                                    finishes it, before DONE, its history row and the change event are published - so
 *                                    a waiter that sees DONE also sees what the hook did. started = try_start claimed.
 * The pool wakes every worker on each finish and cancel once a gated job was queued (no polling). */
typedef struct bbf_job_hooks {
    int (*try_start)(void *user);
    void (*on_done)(void *user, int result, int started);
    void *user;
    int started;                    /* pool-owned */
} bbf_job_hooks;

/* bbf_job_submit with hooks (copied). NULL return: nothing was queued and no hook will ever run - the caller still
 * owns whatever user refers to. */
bbf_job *bbf_job__submit_hooked(bbf_jobs *js, const char *owner, const char *title, bbf_job_fn fn, void *arg,
                                const bbf_job_hooks *hooks, bbf_error *err);

/* Appends a terminal row (DONE, the given non-OK result, a stage key) to the finished-job history so the Job Center
 * (bbf_jobs_list) shows a refusal that never became a job. Fresh id (bbf_jobs_cancel_id answers BBF_E_STATE). BBF_E_STATE
 * while the pool stops. Thread: any. */
int bbf_jobs__record_refused(bbf_jobs *js, const char *owner, const char *title, const char *stage, int result);
#endif
