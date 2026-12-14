/* PH06-SEM-ACT01 — host-side activation controller for the OPTIONAL Semantic FP32 provider (Personal V1).
 *
 * Owner: J-MODEL (engines/semantic/activation). Internal to the product host; NOT a native contract (no semantic@1
 * is admitted; SEMANTIC_ADMISSION_PROPOSAL.md). Binding policy: #105 comment 7655376728 (zero eager model
 * initialization), PR #31 comment 7655409679 (Lightweight Core and On-demand Engine Lifecycle), #69 comment 7593865922
 * (optional Personal V1; Rules is the default and the only always-available provider).
 *
 * Three independent facts, never derived from one another:
 *   installed   the runtime and model packages are installed and their identities equal the pins  (package metadata)
 *   opted_in    the user's explicit, persisted opt-in for FP32                                     (settings key)
 *   session     a model session is loaded in the backend                                            (runtime state)
 *
 * Module state shown to the user (truthful; EN/FA keys "sem.state.*"):
 *   NOT_INSTALLED  INSTALLED_INACTIVE  LOADING  READY  PROCESSING  INSUFFICIENT_RESOURCES  ERROR
 *
 * Startup (bbsem_act_new): reads ONE settings key and asks the backend for package METADATA only. It never loads the
 * runtime or plugin, never reads/maps/hashes the model payload, never creates a session, never acquires a resource
 * reservation or package lease, never submits a job and never starts a timer or warm-up. Counters (bbsem_act_stats)
 * make this provable in tests.
 *
 * First use: only an explicit user request (bbsem_act_request) under opt-in, on the MAIN thread and BEFORE any heavy
 * step or job exists (PH06-SEM-ACT03, BB-CORE-RA02 SEMANTIC_INTEGRATION_INTERFACE §2): (1) admits the model-class
 * estimate through the shared Resource Admission hook (RA-1; refused -> INSUFFICIENT_RESOURCES, nothing loaded, no job),
 * (2) prepares the hosting module, (3) submits ONE Job Center job (title "sem.job.fp32"; through the optional admitted-
 * submit hook, D2, the job is bound to that reservation; without it bbf_job_submit, owner "bb.semantic"), which loads
 * the model (cancellable), runs the request, then applies the retention policy. With the hook absent the component's
 * own min_available/min_total check is the only gate; it stays the final defence in every case. An explicit FP32
 * request NEVER falls back to Rules: it either yields the FP32 result or a truthful error (F1).
 *
 * Reservation: the admission reservation is held for the actual lifetime of the loaded session and released exactly
 * once, after the session is released (unload succeeded, cancelled load, failed load). Release triggers: retention
 * expiry (bbsem_act_tick), memory pressure, opt-out, removal and shutdown. No universal idle timeout is decided here:
 * the host passes the retention policy (0 = release right after the work, the constrained-system default).
 *
 * Threads: request, tick, memory_pressure, prepare_remove, set_opt_in and free run on the MAIN thread (they may call the
 * backend's prepare/after_release, which touch the native host); state queries from any thread; the backend's
 * load/run/unload run only on Job Center workers (or in the release triggers).
 */
#ifndef BBSEM_ACT_H
#define BBSEM_ACT_H
#include "bbf/bbf_jobs.h"
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef enum bbsem_act_state {
    BBSEM_ACT_NOT_INSTALLED = 0,
    BBSEM_ACT_INSTALLED_INACTIVE = 1,
    BBSEM_ACT_LOADING = 2,
    BBSEM_ACT_READY = 3,
    BBSEM_ACT_PROCESSING = 4,
    BBSEM_ACT_INSUFFICIENT_RESOURCES = 5,
    BBSEM_ACT_ERROR = 6
} bbsem_act_state;
const char *bbsem_act_state_key(bbsem_act_state s);   /* "sem.state.not_installed", ... (i18n keys, static) */

#define BBSEM_ACT_OPT_IN_KEY "semantic.fp32.opt_in"     /* "1" opted in; anything else (or absent) not opted in */
#define BBSEM_ACT_JOB_OWNER "bb.semantic"
#define BBSEM_ACT_JOB_TITLE "sem.job.fp32"
/* model-class admission estimate: the CI-MEASURED analysing peak M1 1 564.0 MiB (FP32_INSTALL_HANDOFF.md §2, rounded
 * up). The concurrent peak M4 1 752.0 MiB is CALCULATED, not measured, and is never presented as measured. */
#define BBSEM_ACT_ESTIMATE_MIB 1564

/* Backend: where the component lives (in the product, the module hosting engines/semantic through the Foundation
 * services route). Return codes are bbf_status values; messages are copied into caller buffers. */
typedef struct bbsem_act_backend {
    void *user;
    /* metadata only: 1 installed with the pinned identities, 0 not installed, <0 error (detail says why) */
    int (*installed)(void *user, char *detail, size_t cap);
    /* heavy: create the session (runtime acquisition, model verification, session). Job worker only. cancel: set
     * non-zero to stop; BBF_CANCELLED then. BBF_E_NOMEM-like refusals map to INSUFFICIENT_RESOURCES (mem_refusal=1). */
    int (*load)(void *user, volatile int *cancel, int *mem_refusal, char *msg, size_t cap);
    /* run one explicit FP32 request on the loaded session; never substitutes Rules. Job worker only. BBF_E_BUSY means
     * a resource refusal (the component's memory check, ACT03) and is shown as INSUFFICIENT_RESOURCES. */
    int (*run)(void *user, void *request, volatile int *cancel, char *msg, size_t cap);
    int (*unload_if_idle)(void *user);                    /* BBF_OK released, BBF_E_BUSY in use */
    int (*cancel_and_unload)(void *user, int timeout_ms);  /* BBF_OK released */
    /* optional, MAIN thread (native host rule): make the hosting module available right before a request is submitted
     * (lazy: only on an explicit request), and give it back when no session and no job remain (release triggers). */
    int (*prepare)(void *user, char *msg, size_t cap);
    void (*after_release)(void *user);
} bbsem_act_backend;

/* Shared Resource Admission (RA-1, owned by BB-CORE-RA01/RA02). NULL admit = hook not present in this build.
 * PH06-SEM-ACT03: admit runs on the MAIN thread inside bbsem_act_request before prepare and submit (never inside a
 * job); release must be IDEMPOTENT (a second call, or a call after the account already ended, is a no-op) because the
 * controller releases at every session end it decides, including a release inside the job before DONE. */
typedef struct bbsem_act_admission {
    void *user;
    int (*admit)(void *user, const char *owner, const char *res_class, int64_t estimate_mib, uint64_t *reservation,
                 char *msg, size_t cap);              /* BBF_OK, or BBF_E_BUSY / BBF_E_UNAVAILABLE refusal with reason */
    void (*release)(void *user, uint64_t reservation);
    /* optional D2 (admitted submit): submits the job bound to the reservation of the preceding admit; the reservation
     * is consumed in every case (released by the host when this returns NULL). NULL = bbf_job_submit on cfg.jobs. */
    bbf_job *(*submit)(void *user, uint64_t reservation, const char *title, bbf_job_fn fn, void *arg, bbf_error *err);
    /* optional D3 reconciliation (no OS query): 1 while `reservation` is still reserved / in flight / retained, 0 once
     * it ended without the controller asking (e.g. the host unloaded the hosting module). Called only when the
     * controller's state is read, never on a timer. NULL = the controller trusts its own record. */
    int (*held)(void *user, uint64_t reservation);
} bbsem_act_admission;

typedef struct bbsem_act_settings {
    void *user;
    char *(*get)(void *user, const char *key);          /* owned string or NULL; freed with free_str */
    int (*set)(void *user, const char *key, const char *value);
    void (*free_str)(char *s);
} bbsem_act_settings;

typedef struct bbsem_act_config {
    uint32_t abi, size;                                 /* abi = 1 */
    bbf_jobs *jobs;                                     /* the app's single Job Center pool */
    bbsem_act_backend backend;
    bbsem_act_admission admission;                      /* zeroed: RA-1 absent (component check stays final defence) */
    bbsem_act_settings settings;
    int64_t retain_ms;                                  /* session retention after work; 0 = release after work */
    int64_t (*now_ms)(void);                            /* NULL = bbf_unix_ms */
    /* PH06-SEM-ACT03 (Option A): 1 when the backend can release the session ONLY on the main thread (the session lives
     * in the hosting module, released by unloading it, which a job of that module cannot do). The job then never tries
     * to release; retention 0 releases at the next bbsem_act_tick, and a failed request is taken as "no session" (the
     * hosting engine keeps no session after a failure). 0 = the backend releases inside the job (ACT01 behaviour). */
    int release_on_main;
} bbsem_act_config;

typedef struct bbsem_act bbsem_act;

typedef struct bbsem_act_stats {
    int metadata_queries;      /* backend.installed calls */
    int loads;                 /* backend.load calls (heavy) */
    int runs;
    int unloads;               /* successful session releases */
    int admits, admit_refusals, releases;
    int reservations_held;     /* 0 or 1 */
    int jobs_submitted;
    int session_loaded;        /* 0 / 1 */
    int ended_by_host;         /* ACT03 D3: session/account ended by the host (module unload), seen by listener or reconciliation */
} bbsem_act_stats;

bbsem_act *bbsem_act_new(const bbsem_act_config *cfg, char *err, size_t cap);
/* shutdown: cancels the job, releases the session and the reservation (bounded wait), then frees */
void bbsem_act_free(bbsem_act *a);

bbsem_act_state bbsem_act_get_state(bbsem_act *a, char *detail, size_t cap);
int bbsem_act_installed(bbsem_act *a);                  /* cached metadata result (1/0) */
int bbsem_act_opted_in(bbsem_act *a);
/* explicit user action. Opting out releases the session (cancel_and_unload) and the reservation. */
int bbsem_act_set_opt_in(bbsem_act *a, int on);
/* re-read package METADATA (after install/remove); never touches the session */
void bbsem_act_refresh(bbsem_act *a);

/* Explicit FP32 request: refused with BBF_E_STATE when not opted in, BBF_E_UNAVAILABLE when not installed, BBF_E_BUSY
 * while another FP32 job runs. Otherwise submits ONE Job Center job (visible and cancellable in the Job Center) and
 * returns BBF_OK at once. `request` must stay valid until the job is done (bbsem_act_wait / state not LOADING or
 * PROCESSING). The job's result is the request's own status: never a Rules substitute. */
int bbsem_act_request(bbsem_act *a, void *request, char *err, size_t cap);
/* waits for the current FP32 job: 1 done (result in *result, message in msg), 0 timeout or no job */
int bbsem_act_wait(bbsem_act *a, int timeout_ms, int *result, char *msg, size_t cap);
int bbsem_act_cancel(bbsem_act *a);                     /* cancels the running FP32 job (Job Center row cancel too) */
/* host idle/policy hook: releases the session when retain_ms has elapsed since the last work */
void bbsem_act_tick(bbsem_act *a);
/* D3 (MAIN thread): the session and its account ended without the controller asking (the host unloaded the hosting
 * module; RA02 end listener). `reservation` 0 = whatever is held. The controller forgets the session and the
 * reservation WITHOUT calling the backend or release (nothing is left to release) and is no longer Ready. A stale
 * notification (another reservation) is ignored. */
void bbsem_act_session_ended(bbsem_act *a, uint64_t reservation);
/* memory pressure: release now if idle (BBF_OK released or nothing held, BBF_E_BUSY in use) */
int bbsem_act_memory_pressure(bbsem_act *a);
/* before removing the packages: refuses (BBF_E_BUSY) while a job runs; otherwise releases the session */
int bbsem_act_prepare_remove(bbsem_act *a);
void bbsem_act_get_stats(bbsem_act *a, bbsem_act_stats *out);

#ifdef __cplusplus
}
#endif
#endif
