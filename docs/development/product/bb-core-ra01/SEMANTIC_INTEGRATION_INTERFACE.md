# BB-CORE-RA01 → PH06-SEM-ACT01: Shared Resource Admission integration interface (RA-3 … RA-5)

Status: **published for independent implementation.** Owner of the mechanism: BB-CORE-RA01 (A-CORE, host/job layer
only). Owner of RA-3 … RA-5: PH06-SEM-ACT01. Binding policy: PR #31 comment 7655409679, Issue #105 comment 7655376728,
`docs/development/product/bb-product-int05/RESOURCE_ADMISSION_HANDOFF.md` §2.

This is the whole surface the Semantic activation work needs. It is **internal** (not public ABI, no change to
`include/bbf/`, Native 1.7.0 unchanged): product code includes `src/core/bbf_admission.h` as
`"../core/bbf_admission.h"` from `src/ui/` (same pattern as `bbf_jcs.h`). Modules cannot call it through the native
ABI; the Semantic component (`engines/semantic`) keeps its own `min_available_mib` / `min_total_mib` check unchanged as
the last line of defence.

## 1. Calls

```c
#include "../core/bbf_admission.h"

/* 1) reserve BEFORE any heavy step (runtime plugin acquire, model read/map/hash, ORT session) */
bbf_adm_request rq;
memset(&rq, 0, sizeof rq);
rq.abi = 1; rq.size = (uint32_t)sizeof rq;
rq.klass         = "model";                 /* diagnostics label */
rq.mem_mib       = <Semantic's own estimate>;   /* RA-3 decides: handoff names CI M1 1 564.0 MiB measured;
                                               * M4 1 752.0 MiB is CALCULATED and must not be presented as measured */
rq.uses_gpu      = 0;
rq.retain_module = "<module that owns the bbsem_ctx>";   /* e.g. the Subtitle module id the call site uses */
rq.retain_key    = "semantic.session";      /* one key per session the component keeps */
rq.refusal_title = "<Job Center title / i18n key of the load job>";
bbf_adm_ticket *tk = NULL; int why = 0; bbf_error e;
int rc = bbf_adm_reserve(host, "<owner module id>", &rq, &tk, &why, &e);
if (rc != BBF_OK) {
    /* why: BBF_ADM_REFUSED_MEMORY (rc BBF_E_BUSY) | BBF_ADM_REFUSED_MEMORY_UNKNOWN (BBF_E_UNAVAILABLE, fail closed)
     *      | BBF_ADM_REFUSED_STATE (BBF_E_STATE, shutting down).
     * Nothing was reserved, nothing loaded. A Job Center row (stage "adm.refused.memory" / "adm.refused.unknown") was
     * written when refusal_title was set. Show Insufficient Resources and offer Rules (existing policy);
     * never substitute silently for an explicit FP32 request. */
}

/* 2) bind it to the Job Center job that performs the first-use load (bbsem_ctx_load_model_services) */
bbf_job *j = bbf_host_submit_admitted(host, &tk, title, load_fn, arg, &e);   /* tk consumed in every case */

/* 3) when the component releases its session (disable, memory pressure, bbsem_ctx_unload_if_idle /
 *    bbsem_ctx_cancel_and_unload, shutdown path that does not unload the module) */
bbf_adm_retain_release(host, "<retain_module>", "semantic.session");
```

Read-only helpers: `bbf_adm_stats_get(host, probe, &stats)` (in-flight / pending / retained MiB, counters, last OS
figure; `probe = 1` reads the OS now), `bbf_adm_retained_mib()`, `bbf_adm_module_slots()`.
Deterministic tests: `bbf_adm__set_memory_probe(fn, user)` replaces the OS query; `bbf_adm__set_module_limit()`.

## 2. Guarantees the mechanism gives RA-3 … RA-5

| Concern | Behaviour |
|---|---|
| Atomicity | probe + decision + reservation under one admission mutex: two concurrent first-use loads (Semantic + ASR transcription + Director open) cannot both pass on the same free memory |
| Combined memory | admits when `os_available − pending ≥ need`; pending = in-flight estimates not yet visible in the OS figure (epoch baseline; ADMISSION_MODEL.md §2) |
| Release | the ticket is released at the job's DONE for **every** result (OK, error, cancelled queued or running, dropped at pool shutdown), on submit failure (not loaded, unloading, quarantined, queue full) and by `bbf_adm_ticket_drop` for an unused ticket |
| Retained session | `retain_module` + `retain_key`: an OK completion moves the estimate to a retained account (not "all released"); a failed/cancelled load leaves none. Ended by `bbf_adm_retain_release`, by the unload of `retain_module`, and at host shutdown. A later request on the same key needs only `max(0, estimate − retained)` (the resident session is already outside the OS figure) |
| Concurrency | the job takes a running slot of its owner module (and of each `also_modules[]`); the limit is the module's signed `threading.max_concurrent_jobs`. At the limit the job stays QUEUED (cancellable), never refused. The component's own limit 2 (T16) is unchanged |
| Startup | creating the host/app and restoring a workspace reserves nothing and reads no OS figure (`test_admission` §1, `test_app_compose`) — RA-5 can assert `stats.probes == 0 && stats.inflight_tickets == 0 && stats.retained_sessions == 0` before the first explicit request |
| Idle timeout | none. Retention ends only by the calls above (owner decision on any timeout is open) |
| GPU | `uses_gpu` is a recorded flag only; no GPU memory is accounted or claimed |

## 3. What stays with PH06-SEM-ACT01

RA-3 call-site wiring in Subtitle Studio / Media, the Semantic estimate and its evidence wording, RA-4 release policy
(disable / shutdown / memory pressure through the existing `bbsem_ctx_*` and `bbf_host_unload_if_idle`), RA-5 startup
proof, activation gate, module-state UI (Not Installed / Installed–Inactive / Loading / Ready / Processing /
Insufficient Resources / Error) and its EN/FA copy. The Job Center already renders `adm.refused.memory` /
`adm.refused.unknown` rows in EN and FA (`assets/i18n`).

## 4. Overlapping files (coordinate before editing)

`src/core/bbf_admission.{h,c}`, `src/core/bbf_jobs_internal.h`, `src/core/bbf_host.c`, `src/core/bbf_jobs.c`,
`src/ui/bb_shell_jobs.c` (refusal line), `assets/i18n/{en,fa}.json` (keys `adm.refused.*`). RA-3 needs **no** change to
these; request any interface change on the RA01 Draft PR instead of editing them in parallel.
