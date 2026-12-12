/* Shared heavy-job resource admission (BB-CORE-RA01: RA-1 + RA-2). Owner: A-CORE.
 *
 * INTERNAL interface - NOT public ABI. Nothing in include/bbf/ changes: Native 1.7.0 contracts, bbf_jobs.h v1.2.0,
 * bbf_host.h and the module ABI are byte-identical. In-tree product code (src/ui, src/app, tests, and the Semantic
 * activation work PH06-SEM-ACT01) includes this header as "../core/bbf_admission.h"; modules loaded through the native
 * ABI cannot reach it (an admission API exposed to modules would be a native contract change: see
 * docs/development/product/bb-core-ra01/ABI_EXTENSION_PROPOSAL.md - proposed, NOT implemented).
 *
 * Built inside the existing host + job pool, not beside them: the admission state belongs to the bbf_host, a ticket is
 * bound to exactly one bbf_jobs job, and the job's DONE (any result: OK, error, cancelled while queued or running,
 * dropped at pool shutdown) releases it. There is no scheduler, daemon, timer or background sampler.
 *
 * ---------------------------------------------------------------- accounting model (see ADMISSION_MODEL.md)
 * RA-1 memory. A HEAVY request declares a conservative peak estimate mem_mib (> 0). Admission is atomic (one
 * admission mutex around probe + decision + reservation) and evaluates, with OS memory read on demand at that moment:
 *
 *     admit  <=>  os_available_mib - pending_mib  >=  need_mib
 *
 *   need_mib      the request's estimate, less what an already-RETAINED session of the same (module, session key)
 *                 holds (a reused session is resident and already outside os_available), and less what an in-flight
 *                 ticket of the same session key already reserved (they share one session: counted once, at the max).
 *   pending_mib   in-flight heavy reservations not yet visible in os_available:
 *                 inflight_mib - realised_mib, realised_mib = clamp(epoch_baseline - os_available, 0, inflight_mib).
 *                 epoch_baseline = os_available when the in-flight heavy set became non-empty; every reservation that
 *                 leaves the in-flight set lowers it by that reservation's full estimate (so departures never make the
 *                 remaining reservations look more realised than they can be). The epoch ends when the set is empty.
 *                 => memory already consumed by our own heavy work is not subtracted twice, and an unrealised
 *                    reservation is never forgotten.
 *   retained      sessions that outlive their job (loaded model, open Director session): accounted (stats, diag) and
 *                 NOT subtracted from os_available again - they are resident, so the OS figure already holds them.
 *                 Completion of a job whose request named retain_module/retain_key therefore does NOT read as "all
 *                 released": the estimate moves to the retained account until bbf_adm_retain_release(), the module's
 *                 unload (bbf_host_unload*, do_unload) or host shutdown.
 * No GPU memory is accounted or claimed: uses_gpu is recorded for diagnostics only. No headroom floor is invented
 * (0 MiB); component-local last-line checks (Semantic min_available_mib / min_total_mib) stay unchanged and still run.
 * An unreadable OS figure refuses a heavy request (fail closed, BBF_E_UNAVAILABLE).
 *
 * RA-2 concurrency. Every job submitted through bbf_host_submit / bbf_host_submit_admitted occupies a RUNNING slot of
 * its owner module (and of each module named in also_modules) while it runs. A module's limit is its signed engine
 * manifest's threading.max_concurrent_jobs (read from the verified binding when the module loads; a module without a
 * signed declaration - builtin or test modules - has no limit, 0). A job whose slots are full stays QUEUED (Job Center:
 * queued, cancellable) and starts when a slot frees; it is never refused or silently dropped for concurrency.
 *
 * Lock order: host mutex -> pool mutex -> admission mutex. The admission mutex is never held while calling into the
 * pool or the host.
 */
#ifndef BBF_ADMISSION_H
#define BBF_ADMISSION_H
#include "bbf/bbf_host.h"
#include "bbf/bbf_jobs.h"
#include <stdint.h>

typedef struct bbf_adm_ticket bbf_adm_ticket;

/* why a request was refused (bbf_adm_reserve *reason); the stage key of the Job Center refusal row in parentheses */
enum bbf_adm_reason {
    BBF_ADM_ADMITTED = 0,
    BBF_ADM_REFUSED_MEMORY = 1,           /* BBF_E_BUSY        ("adm.refused.memory")  */
    BBF_ADM_REFUSED_MEMORY_UNKNOWN = 2,   /* BBF_E_UNAVAILABLE ("adm.refused.unknown") OS figure unreadable: fail closed */
    BBF_ADM_REFUSED_STATE = 3             /* BBF_E_STATE       ("adm.refused.state")   host shutting down */
};
#define BBF_ADM_MAX_ALSO 3

typedef struct bbf_adm_request {
    uint32_t abi, size;                   /* abi = 1, size = sizeof (internal versioning, same convention as bbf_api) */
    const char *klass;                    /* diagnostics label: "asr", "director", "model" (<= 31 chars) */
    int64_t mem_mib;                      /* conservative peak estimate; > 0 = HEAVY (memory admission). 0 = light:
                                           * no OS query, only RA-2 slots */
    int uses_gpu;                         /* recorded only (no GPU memory accounting) */
    const char *also_modules[BBF_ADM_MAX_ALSO];   /* other declared modules this work drives (RA-2 slots), NULL-ended */
    const char *retain_module;            /* non-NULL with retain_key: on BBF_OK completion the reservation becomes the  */
    const char *retain_key;               /* retained session (retain_module, retain_key) instead of being released     */
    const char *refusal_title;            /* non-NULL: a refusal is recorded as a Job Center row (owner module_id) */
} bbf_adm_request;

/* RA-1: reserve. Atomic against every concurrent reserve. On BBF_OK *out is a ticket that already counts against
 * later admissions - reserve BEFORE any heavy initialisation (module load, model open, session create), then bind it
 * to the job with bbf_host_submit_admitted or give it back with bbf_adm_ticket_drop. module_id need not be loaded yet.
 * Refusal: BBF_E_BUSY (memory), BBF_E_UNAVAILABLE (OS figure unknown), BBF_E_STATE (host shutting down); *reason
 * says which, err carries domain "admission" and the figures; *out stays NULL and nothing was reserved.
 * BBF_E_ARG for a NULL host/module/request/out, an abi/size mismatch or a negative estimate. Thread: any. */
int bbf_adm_reserve(bbf_host *h, const char *module_id, const bbf_adm_request *rq, bbf_adm_ticket **out, int *reason,
                    bbf_error *err);

/* Gives back a ticket that was not submitted (caller error path before submit). NULL-safe. Thread: any. */
void bbf_adm_ticket_drop(bbf_adm_ticket *t);

/* bbf_host_submit for an admitted ticket. *t is consumed in EVERY case (set to NULL): on success it is bound to the
 * job and released (or converted to retained) when the job is DONE; on failure (module not loaded / unloading /
 * quarantined, queue full, pool stopping) it is released before this returns. The job is owned by the ticket's module
 * (module_id of bbf_adm_reserve) exactly as with bbf_host_submit. Thread: any. */
bbf_job *bbf_host_submit_admitted(bbf_host *h, bbf_adm_ticket **t, const char *title, bbf_job_fn fn, void *arg,
                                  bbf_error *err);

/* Ends a retained session account (the component released its session: Semantic bbsem_ctx_unload_if_idle /
 * cancel_and_unload, Director close). BBF_E_NOT_FOUND when none is held. A module unload ends all of its retained
 * accounts by itself. Thread: any. */
int bbf_adm_retain_release(bbf_host *h, const char *module_id, const char *retain_key);

/* Snapshot. probe = 1 reads the OS figure now (on demand), 0 reports the last probed figure (-1 if never). */
typedef struct bbf_adm_stats {
    uint32_t abi, size;                   /* abi = 1 */
    int64_t os_total_mib, os_available_mib;
    int64_t inflight_mib;                 /* heavy reservations of tickets not yet DONE (shared session keys once) */
    int64_t realised_mib, pending_mib;    /* per the model above, at the probed figure */
    int64_t retained_mib;
    int inflight_tickets, heavy_tickets, retained_sessions;
    uint64_t admitted, refused_memory, refused_unknown, probes;   /* counters since host creation */
} bbf_adm_stats;
int bbf_adm_stats_get(bbf_host *h, int probe, bbf_adm_stats *out);

/* RA-2 view: running jobs holding a slot of module_id and its declared limit (0 = none declared). Thread: any. */
int bbf_adm_module_slots(bbf_host *h, const char *module_id, int *running, int *limit);

/* Retained estimate of one session (BBF_E_NOT_FOUND when not retained). Thread: any. */
int bbf_adm_retained_mib(bbf_host *h, const char *module_id, const char *retain_key, int64_t *mib);

/* ---------------------------------------------------------------- tests only (deterministic, no real OS memory) */
void bbf_adm__set_memory_probe(int (*fn)(void *user, int64_t *total_mib, int64_t *available_mib), void *user);
int bbf_adm__set_module_limit(bbf_host *h, const char *module_id, int limit);

/* ---------------------------------------------------------------- host-internal (bbf_host.c only) */
struct bbf_adm;
struct bbf_adm *bbf_adm__new(void);
void bbf_adm__host_gone(struct bbf_adm *a);                         /* bbf_host_free: retained ended, refs dropped */
void bbf_adm__module_limit(struct bbf_adm *a, const char *module_id, int limit);   /* load: signed threading */
void bbf_adm__module_unloaded(struct bbf_adm *a, const char *module_id);           /* do_unload: retained ended */
/* plain bbf_host_submit: a light ticket for module_id (cannot be refused except BBF_E_STATE / BBF_E_INTERNAL) */
bbf_adm_ticket *bbf_adm__light_ticket(struct bbf_adm *a, const char *module_id, bbf_error *err);
const char *bbf_adm__ticket_module(const bbf_adm_ticket *t);
void bbf_adm__ticket_hooks(bbf_adm_ticket *t, void *hooks_out);     /* fills a bbf_job_hooks */
#endif
