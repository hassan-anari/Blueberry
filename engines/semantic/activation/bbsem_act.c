/* PH06-SEM-ACT01 — Semantic FP32 activation controller. See bbsem_act.h for the binding policy. */
#include "bbsem_act.h"
#include "bbf/bbf_core.h"
#include "bbf/bbf_platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { PH_IDLE = 0, PH_LOADING = 1, PH_PROCESSING = 2 };
enum { ER_NONE = 0, ER_INSUFFICIENT = 1, ER_ERROR = 2 };

typedef struct act_job { bbsem_act *a; void *request; volatile int ran; } act_job;

struct bbsem_act {
    bbsem_act_config cfg;
    bbf_mutex *m;
    int installed, opted_in, session, phase, err;
    char inst_detail[256], msg[512];
    int has_res; uint64_t res;
    bbf_job *job; act_job *jarg;
    int last_result; char last_msg[512]; int have_last;
    int64_t last_work_ms;
    bbsem_act_stats st;
};

static const char *const KEYS[] = { "sem.state.not_installed", "sem.state.installed_inactive", "sem.state.loading",
                                    "sem.state.ready", "sem.state.processing", "sem.state.insufficient_resources",
                                    "sem.state.error" };
const char *bbsem_act_state_key(bbsem_act_state s) { return (s >= 0 && (int)s <= 6) ? KEYS[s] : "sem.state.error"; }

static int64_t now_ms(bbsem_act *a) { return a->cfg.now_ms ? a->cfg.now_ms() : bbf_unix_ms(); }
static void cpy(char *d, size_t cap, const char *s) { if (d && cap) bbf_strlcpy(d, s ? s : "", cap); }

static void query_installed(bbsem_act *a) {
    char d[256] = "";
    int r = a->cfg.backend.installed ? a->cfg.backend.installed(a->cfg.backend.user, d, sizeof d) : 0;
    bbf_mutex_lock(a->m);
    a->st.metadata_queries++;
    a->installed = r == 1;
    if (r < 0) { a->err = ER_ERROR; cpy(a->msg, sizeof a->msg, d[0] ? d : "package metadata could not be read"); }
    cpy(a->inst_detail, sizeof a->inst_detail, d);
    bbf_mutex_unlock(a->m);
}

bbsem_act *bbsem_act_new(const bbsem_act_config *cfg, char *err, size_t cap) {
    bbsem_act *a; char *v = NULL;
    if (!cfg || cfg->abi != 1 || cfg->size < sizeof(bbsem_act_config) || !cfg->jobs || !cfg->backend.installed || !cfg->backend.load ||
        !cfg->backend.run || !cfg->backend.unload_if_idle || !cfg->backend.cancel_and_unload || !cfg->settings.get || !cfg->settings.set ||
        cfg->retain_ms < 0 || (cfg->admission.admit && !cfg->admission.release)) {
        cpy(err, cap, "bbsem_act_new: incomplete configuration"); return NULL;
    }
    a = (bbsem_act *)calloc(1, sizeof *a);
    if (!a || !(a->m = bbf_mutex_new())) { free(a); cpy(err, cap, "out of memory"); return NULL; }
    a->cfg = *cfg;
    /* startup: one settings read + package metadata; nothing else (no load, lease, reservation, job or warm-up) */
    v = cfg->settings.get(cfg->settings.user, BBSEM_ACT_OPT_IN_KEY);
    a->opted_in = v && !strcmp(v, "1");
    if (v) { if (cfg->settings.free_str) cfg->settings.free_str(v); else free(v); }
    query_installed(a);
    return a;
}

static int job_running_locked(bbsem_act *a) { return a->job && !bbf_job_done(a->job); }

/* releases the session (and then the reservation). force: cancel_and_unload. Not under the lock. */
static int release_session(bbsem_act *a, int force) {
    int rc, had; uint64_t res = 0; int has_res = 0;
    bbf_mutex_lock(a->m); had = a->session; bbf_mutex_unlock(a->m);
    if (!had) {   /* a reservation without a session cannot persist, but stay defensive */
        bbf_mutex_lock(a->m); has_res = a->has_res; res = a->res; a->has_res = 0; if (has_res) a->st.releases++; bbf_mutex_unlock(a->m);
        if (has_res && a->cfg.admission.release) a->cfg.admission.release(a->cfg.admission.user, res);
        return BBF_OK;
    }
    rc = force ? a->cfg.backend.cancel_and_unload(a->cfg.backend.user, 2000) : a->cfg.backend.unload_if_idle(a->cfg.backend.user);
    if (rc != BBF_OK) return rc;
    bbf_mutex_lock(a->m);
    a->session = 0; a->st.unloads++;
    has_res = a->has_res; res = a->res; a->has_res = 0; if (has_res) a->st.releases++;
    bbf_mutex_unlock(a->m);
    if (has_res && a->cfg.admission.release) a->cfg.admission.release(a->cfg.admission.user, res);
    return BBF_OK;
}

/* main thread: hand the hosting module back once nothing is held */
static void give_back(bbsem_act *a) {
    int idle;
    if (!a->cfg.backend.after_release) return;
    bbf_mutex_lock(a->m); idle = !a->session && !job_running_locked(a); bbf_mutex_unlock(a->m);
    if (idle) a->cfg.backend.after_release(a->cfg.backend.user);
}

static void finish(bbsem_act *a, int phase_err, const char *msg, int rc) {
    bbf_mutex_lock(a->m);
    a->phase = PH_IDLE; a->err = phase_err;
    cpy(a->msg, sizeof a->msg, phase_err ? msg : "");
    a->last_result = rc; cpy(a->last_msg, sizeof a->last_msg, msg); a->have_last = 1;
    a->last_work_ms = now_ms(a);
    bbf_mutex_unlock(a->m);
}

static int job_fn(bbf_job *job, void *arg) {
    act_job *j = (act_job *)arg; bbsem_act *a = j->a;
    volatile int *cancel = bbf_job_cancel_flag(job);
    j->ran = 1;
    char msg[512] = ""; int rc, session, memref = 0, keep;
    bbf_mutex_lock(a->m); session = a->session; a->phase = session ? PH_PROCESSING : PH_LOADING; a->err = ER_NONE; a->msg[0] = 0; bbf_mutex_unlock(a->m);
    if (!session) {
        uint64_t res = 0;
        bbf_job_progress(job, 0.0, "sem.stage.admission");
        if (a->cfg.admission.admit) {
            bbf_mutex_lock(a->m); a->st.admits++; bbf_mutex_unlock(a->m);
            rc = a->cfg.admission.admit(a->cfg.admission.user, BBSEM_ACT_JOB_OWNER, "model", BBSEM_ACT_ESTIMATE_MIB, &res, msg, sizeof msg);
            if (rc != BBF_OK) {
                bbf_mutex_lock(a->m); a->st.admit_refusals++; bbf_mutex_unlock(a->m);
                finish(a, ER_INSUFFICIENT, msg[0] ? msg : "resource admission refused the Semantic model", rc);
                return rc;
            }
            bbf_mutex_lock(a->m); a->has_res = 1; a->res = res; a->st.reservations_held = 1; bbf_mutex_unlock(a->m);
        }
        if (*cancel) { release_session(a, 0); finish(a, ER_NONE, "cancelled", BBF_CANCELLED); return BBF_CANCELLED; }
        bbf_job_progress(job, 0.1, "sem.stage.loading");
        bbf_mutex_lock(a->m); a->st.loads++; bbf_mutex_unlock(a->m);
        rc = a->cfg.backend.load(a->cfg.backend.user, cancel, &memref, msg, sizeof msg);
        if (rc != BBF_OK) {
            release_session(a, 0);   /* no session: releases the reservation only */
            if (rc == BBF_CANCELLED || *cancel) { finish(a, ER_NONE, "cancelled", BBF_CANCELLED); return BBF_CANCELLED; }
            finish(a, memref ? ER_INSUFFICIENT : ER_ERROR, msg[0] ? msg : bbf_status_name(rc), rc);
            return rc;
        }
        bbf_mutex_lock(a->m); a->session = 1; a->phase = PH_PROCESSING; bbf_mutex_unlock(a->m);
    }
    bbf_job_progress(job, 0.6, "sem.stage.processing");
    bbf_mutex_lock(a->m); a->st.runs++; bbf_mutex_unlock(a->m);
    msg[0] = 0;
    rc = a->cfg.backend.run(a->cfg.backend.user, j->request, cancel, msg, sizeof msg);
    bbf_mutex_lock(a->m); keep = rc == BBF_OK && a->opted_in && a->cfg.retain_ms > 0; bbf_mutex_unlock(a->m);
    if (!keep) release_session(a, rc != BBF_OK);   /* retention 0, failure, cancel or opt-out: release now */
    if (rc == BBF_CANCELLED || (*cancel && rc != BBF_OK)) { finish(a, ER_NONE, "cancelled", BBF_CANCELLED); return BBF_CANCELLED; }
    finish(a, rc == BBF_OK ? ER_NONE : ER_ERROR, rc == BBF_OK ? (msg[0] ? msg : "ok") : (msg[0] ? msg : bbf_status_name(rc)), rc);
    bbf_job_progress(job, 1.0, rc == BBF_OK ? "sem.stage.done" : "sem.stage.failed");
    return rc;
}

static void reap_locked(bbsem_act *a) {   /* drops the finished job handle */
    if (a->job && bbf_job_done(a->job)) {
        if (!a->jarg->ran) {   /* cancelled while queued: the job function never ran (Job Center contract) */
            a->phase = PH_IDLE; a->err = ER_NONE; a->msg[0] = 0;
            a->last_result = bbf_job_result(a->job); cpy(a->last_msg, sizeof a->last_msg, "cancelled before it started"); a->have_last = 1;
        }
        bbf_job_release(a->job); a->job = NULL; free(a->jarg); a->jarg = NULL;
    }
}

int bbsem_act_request(bbsem_act *a, void *request, char *err, size_t cap) {
    bbf_error e; act_job *j; bbf_job *job;
    if (!a) return BBF_E_ARG;
    memset(&e, 0, sizeof e);
    bbf_mutex_lock(a->m);
    reap_locked(a);
    if (!a->opted_in) { bbf_mutex_unlock(a->m); cpy(err, cap, "FP32 is not enabled: explicit opt-in required (Rules stays available, nothing is substituted)"); return BBF_E_STATE; }
    if (!a->installed) { bbf_mutex_unlock(a->m); cpy(err, cap, "the optional Semantic FP32 packages are not installed"); return BBF_E_UNAVAILABLE; }
    if (job_running_locked(a)) { bbf_mutex_unlock(a->m); cpy(err, cap, "an FP32 request is already running"); return BBF_E_BUSY; }
    j = (act_job *)calloc(1, sizeof *j);
    if (!j) { bbf_mutex_unlock(a->m); cpy(err, cap, "out of memory"); return BBF_E_INTERNAL; }
    j->a = a; j->request = request;
    if (a->cfg.backend.prepare) {   /* lazy, explicit-request-only module availability (main thread) */
        char pm[400] = ""; int pr;
        bbf_mutex_unlock(a->m);
        pr = a->cfg.backend.prepare(a->cfg.backend.user, pm, sizeof pm);
        bbf_mutex_lock(a->m);
        if (pr != BBF_OK) {
            a->err = ER_ERROR; cpy(a->msg, sizeof a->msg, pm[0] ? pm : bbf_status_name(pr));
            bbf_mutex_unlock(a->m); free(j); cpy(err, cap, a->msg); return pr;
        }
        if (job_running_locked(a)) { bbf_mutex_unlock(a->m); free(j); cpy(err, cap, "an FP32 request is already running"); return BBF_E_BUSY; }
    }
    a->phase = a->session ? PH_PROCESSING : PH_LOADING; a->err = ER_NONE; a->msg[0] = 0; a->have_last = 0;
    job = bbf_job_submit(a->cfg.jobs, BBSEM_ACT_JOB_OWNER, BBSEM_ACT_JOB_TITLE, job_fn, j, &e);
    if (!job) {
        a->phase = PH_IDLE;
        bbf_mutex_unlock(a->m); free(j);
        cpy(err, cap, e.message[0] ? e.message : "the Job Center refused the request");
        return e.code ? e.code : BBF_E_BUSY;
    }
    a->job = job; a->jarg = j; a->st.jobs_submitted++;
    bbf_mutex_unlock(a->m);
    return BBF_OK;
}

int bbsem_act_wait(bbsem_act *a, int timeout_ms, int *result, char *msg, size_t cap) {
    bbf_job *job;
    if (!a) return 0;
    bbf_mutex_lock(a->m); job = a->job; bbf_mutex_unlock(a->m);
    if (!job) {
        bbf_mutex_lock(a->m);
        if (a->have_last) { if (result) *result = a->last_result; cpy(msg, cap, a->last_msg); bbf_mutex_unlock(a->m); return 1; }
        bbf_mutex_unlock(a->m); return 0;
    }
    if (!bbf_job_wait(job, timeout_ms)) return 0;
    bbf_mutex_lock(a->m);
    reap_locked(a);
    if (result) *result = a->last_result;
    cpy(msg, cap, a->last_msg);
    bbf_mutex_unlock(a->m);
    return 1;
}

int bbsem_act_cancel(bbsem_act *a) {
    if (!a) return BBF_E_ARG;
    bbf_mutex_lock(a->m);
    if (job_running_locked(a)) bbf_job_cancel(a->job);
    bbf_mutex_unlock(a->m);
    return BBF_OK;
}

static void stop_job(bbsem_act *a, int timeout_ms) {
    bbf_job *job;
    bbf_mutex_lock(a->m); job = job_running_locked(a) ? a->job : NULL; if (job) bbf_job_cancel(job); bbf_mutex_unlock(a->m);
    if (job) bbf_job_wait(job, timeout_ms);
    bbf_mutex_lock(a->m); reap_locked(a); bbf_mutex_unlock(a->m);
}

bbsem_act_state bbsem_act_get_state(bbsem_act *a, char *detail, size_t cap) {
    bbsem_act_state s;
    if (!a) return BBSEM_ACT_ERROR;
    bbf_mutex_lock(a->m);
    if (a->job && a->jarg && !a->jarg->ran && bbf_job_done(a->job)) { a->phase = PH_IDLE; }   /* cancelled while queued; reaped by the main thread */
    if (a->phase == PH_LOADING) s = BBSEM_ACT_LOADING;
    else if (a->phase == PH_PROCESSING) s = BBSEM_ACT_PROCESSING;
    else if (a->err == ER_INSUFFICIENT) s = BBSEM_ACT_INSUFFICIENT_RESOURCES;
    else if (a->err == ER_ERROR) s = BBSEM_ACT_ERROR;
    else if (!a->installed) s = BBSEM_ACT_NOT_INSTALLED;
    else if (a->session) s = BBSEM_ACT_READY;
    else s = BBSEM_ACT_INSTALLED_INACTIVE;
    cpy(detail, cap, a->err ? a->msg : (!a->installed ? a->inst_detail : ""));
    bbf_mutex_unlock(a->m);
    return s;
}

int bbsem_act_installed(bbsem_act *a) { int r; if (!a) return 0; bbf_mutex_lock(a->m); r = a->installed; bbf_mutex_unlock(a->m); return r; }
int bbsem_act_opted_in(bbsem_act *a) { int r; if (!a) return 0; bbf_mutex_lock(a->m); r = a->opted_in; bbf_mutex_unlock(a->m); return r; }

int bbsem_act_set_opt_in(bbsem_act *a, int on) {
    int rc;
    if (!a) return BBF_E_ARG;
    rc = a->cfg.settings.set(a->cfg.settings.user, BBSEM_ACT_OPT_IN_KEY, on ? "1" : "0");
    if (rc != BBF_OK) return rc;
    bbf_mutex_lock(a->m); a->opted_in = on ? 1 : 0; if (!on) a->err = ER_NONE; bbf_mutex_unlock(a->m);
    if (!on) { stop_job(a, 3000); release_session(a, 1); give_back(a); }
    return BBF_OK;
}

void bbsem_act_refresh(bbsem_act *a) {
    if (!a) return;
    bbf_mutex_lock(a->m); if (!job_running_locked(a)) a->err = ER_NONE; bbf_mutex_unlock(a->m);
    query_installed(a);
}

void bbsem_act_tick(bbsem_act *a) {
    int due;
    if (!a) return;
    bbf_mutex_lock(a->m);
    reap_locked(a);
    due = a->session && !job_running_locked(a) && now_ms(a) - a->last_work_ms >= a->cfg.retain_ms;
    bbf_mutex_unlock(a->m);
    if (due) release_session(a, 0);
    give_back(a);
}

int bbsem_act_memory_pressure(bbsem_act *a) {
    int busy;
    if (!a) return BBF_E_ARG;
    bbf_mutex_lock(a->m); reap_locked(a); busy = job_running_locked(a); bbf_mutex_unlock(a->m);
    if (busy) return BBF_E_BUSY;
    busy = release_session(a, 0);
    give_back(a);
    return busy;
}

int bbsem_act_prepare_remove(bbsem_act *a) {
    int busy;
    if (!a) return BBF_E_ARG;
    bbf_mutex_lock(a->m); reap_locked(a); busy = job_running_locked(a); bbf_mutex_unlock(a->m);
    if (busy) return BBF_E_BUSY;
    busy = release_session(a, 0);
    give_back(a);
    return busy;
}

void bbsem_act_get_stats(bbsem_act *a, bbsem_act_stats *out) {
    if (!a || !out) return;
    bbf_mutex_lock(a->m); *out = a->st; out->reservations_held = a->has_res; out->session_loaded = a->session; bbf_mutex_unlock(a->m);
}

void bbsem_act_free(bbsem_act *a) {
    if (!a) return;
    stop_job(a, 5000);
    release_session(a, 1);
    bbf_mutex_lock(a->m); reap_locked(a); bbf_mutex_unlock(a->m);
    give_back(a);
    if (a->job) { bbf_job_wait(a->job, -1); bbf_job_release(a->job); free(a->jarg); }
    bbf_mutex_free(a->m);
    free(a);
}
