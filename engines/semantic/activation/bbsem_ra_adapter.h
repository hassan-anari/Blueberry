/* PH06-SEM-ACT03 — host adapter: Semantic activation controller <-> shared Resource Admission (BB-CORE-RA01/RA02).
 *
 * Owner: J-MODEL (ACT side of the final adapter contract, docs/development/product/bb-core-ra01/
 * SEMANTIC_INTEGRATION_INTERFACE.md). In-tree product code only (it includes the INTERNAL src/core/bbf_admission.h;
 * no public ABI, no module-side service). It implements no accounting: every figure and decision is RA's.
 *
 *   admit    bbf_adm_reserve(host, module, {klass "model", mem_mib 1564, retain_module/retain_key, retain_mib,
 *            refusal_title "sem.job.fp32"}) on the MAIN thread before any heavy step; keeps the ONE pending ticket;
 *            the controller's reservation = bbf_adm_ticket_id(ticket).
 *   submit   (D2) bbf_host_submit_admitted(host, &pending, title, fn, arg): the job is a host job of the hosting
 *            module, bound to the reservation. Reservation 0 (a resident session reused) = bbf_host_submit (light).
 *   release  pending unsubmitted ticket with that id -> bbf_adm_ticket_drop; otherwise bbf_adm_release_id (idempotent:
 *            in flight -> DONE never retains it; retained -> ended; already ended -> BBF_E_NOT_FOUND, nothing happens).
 *   held     (D3) bbf_adm_reservation_state != ENDED (no OS query).
 *   end listener (D3) bbf_adm_set_end_listener: the host unloaded the hosting module -> bbsem_act_session_ended.
 * Values (D1): module "bb.subtitle", retain_key "semantic.session"; mem_mib = BBSEM_ACT_ESTIMATE_MIB (CI M1 1 564.0 MiB,
 * measured); retain_mib 661 (the recorded loaded-session figure 660.2 MiB, rounded up). M4 1 752.0 MiB is calculated
 * and is never passed. */
#ifndef BBSEM_RA_ADAPTER_H
#define BBSEM_RA_ADAPTER_H
#include "bbsem_act.h"
#include "bbf/bbf_host.h"

#define BBSEM_RA_MODULE "bb.subtitle"
#define BBSEM_RA_RETAIN_KEY "semantic.session"
#define BBSEM_RA_RETAIN_MIB 661

typedef struct bbsem_ra_adapter bbsem_ra_adapter;
/* module_id NULL = BBSEM_RA_MODULE (tests pass their hosting module). Registers the end listener on the host (one per
 * host). */
bbsem_ra_adapter *bbsem_ra_adapter_new(bbf_host *host, const char *module_id);
/* fills cfg->admission (admit, release, submit, held); call before bbsem_act_new */
void bbsem_ra_adapter_bind(bbsem_ra_adapter *ad, bbsem_act_config *cfg);
/* after bbsem_act_new: the controller the end listener notifies */
void bbsem_ra_adapter_attach(bbsem_ra_adapter *ad, bbsem_act *act);
/* removes the listener (if still ours) and drops a pending ticket; call after bbsem_act_free */
void bbsem_ra_adapter_free(bbsem_ra_adapter *ad);
/* tests: counters */
typedef struct bbsem_ra_adapter_stats { int reserves, refusals, submits, drops, release_calls, release_ok, release_noop, listener_calls; } bbsem_ra_adapter_stats;
void bbsem_ra_adapter_stats_get(bbsem_ra_adapter *ad, bbsem_ra_adapter_stats *out);
#endif
