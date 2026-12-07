/* G0 stub for bbf_jobs.h. Owner: A-CORE. Replaced in A1 by the PR #9 src/core/bbf_jobs.c port (condition variable,
 * bounded queue, event sequence). No job can be created in G0, so every accessor follows the documented NULL-handle
 * contract; nothing reports success. */
#include "bbf/bbf_jobs.h"

#define NI "jobs are not implemented in G0 (A1)"

bbf_jobs *bbf_jobs_new(const bbf_jobs_config *cfg, bbf_error *err) {
    (void)cfg;
    bbf_err(err, BBF_E_NOT_IMPLEMENTED, "jobs", NI);
    return NULL;
}
void bbf_jobs_free(bbf_jobs *js) { (void)js; }
bbf_job *bbf_job_submit(bbf_jobs *js, const char *owner, const char *title, bbf_job_fn fn, void *arg, bbf_error *err) {
    (void)owner; (void)title; (void)fn; (void)arg;
    bbf_err(err, js ? BBF_E_NOT_IMPLEMENTED : BBF_E_ARG, "jobs", js ? NI : "NULL job pool");
    return NULL;
}
void bbf_job_progress(bbf_job *j, double frac, const char *stage) { (void)j; (void)frac; (void)stage; }
int bbf_job_cancelled(const bbf_job *j) { (void)j; return 0; }
volatile int *bbf_job_cancel_flag(bbf_job *j) { (void)j; return NULL; }
void bbf_job_cancel(bbf_job *j) { (void)j; }
int bbf_job_done(const bbf_job *j) { (void)j; return 0; }
int bbf_job_wait(bbf_job *j, int timeout_ms) { (void)j; (void)timeout_ms; return 0; }
int bbf_job_result(const bbf_job *j) { return j ? BBF_E_NOT_IMPLEMENTED : BBF_E_ARG; }
bbf_job_state bbf_job_get_state(const bbf_job *j) { (void)j; return BBF_JOB_QUEUED; }
double bbf_job_fraction(const bbf_job *j) { (void)j; return 0.0; }
int bbf_job_describe(const bbf_job *j, char *owner, size_t ocap, char *title, size_t tcap, char *stage, size_t scap) {
    if (owner && ocap) owner[0] = 0;
    if (title && tcap) title[0] = 0;
    if (stage && scap) stage[0] = 0;
    return j ? BBF_E_NOT_IMPLEMENTED : BBF_E_ARG;
}
void bbf_job_release(bbf_job *j) { (void)j; }
int bbf_jobs_active(bbf_jobs *js, const char *owner) { (void)owner; return js ? BBF_E_NOT_IMPLEMENTED : BBF_E_ARG; }
int bbf_jobs_cancel_owner(bbf_jobs *js, const char *owner) { (void)owner; return js ? BBF_E_NOT_IMPLEMENTED : BBF_E_ARG; }
uint64_t bbf_jobs_sequence(bbf_jobs *js) { (void)js; return 0; }
uint64_t bbf_jobs_wait_change(bbf_jobs *js, uint64_t last_seen, int timeout_ms) { (void)js; (void)timeout_ms; return last_seen; }
int bbf_jobs_set_wakeup(bbf_jobs *js, void (*fn)(void *user), void *user) {
    (void)fn; (void)user;
    return js ? BBF_E_NOT_IMPLEMENTED : BBF_E_ARG;
}
