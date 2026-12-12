# PH06-SEM-ACT01 ↔ BB-CORE-RA01 — Resource Admission integration seam

Status: **record reconstructed in PH06-SEM-ACT02** from the committed seam and the RA01 handoff. ACT01 implements **no
resource manager**. RA-1 / RA-2 belong to BB-CORE-RA01 (Draft PR #133, branch `phase03/resource-admission-ra01`,
head `c221161a` when read, handoff `docs/development/product/bb-core-ra01/SEMANTIC_INTEGRATION_INTERFACE.md`).
Approved policy retained: lazy lifecycle (nothing at launch), truthful refusal, **no fallback** for an explicit FP32
request.

## 1. The ACT01 seam (committed, unchanged in ACT02)

`engines/semantic/activation/bbsem_act.h`:

```c
typedef struct bbsem_act_admission {          /* RA-1, owned by BB-CORE-RA01; NULL admit = hook absent */
    void *user;
    int  (*admit)(void *user, const char *owner, const char *res_class, int64_t estimate_mib,
                  uint64_t *reservation, char *msg, size_t cap);   /* BBF_OK | BBF_E_BUSY | BBF_E_UNAVAILABLE */
    void (*release)(void *user, uint64_t reservation);
} bbsem_act_admission;
```

Controller behaviour (U02–U17): `admit` is called inside the first-use job **before** any load; a refusal ends in
Insufficient Resources with the reason, nothing loaded, no Rules substitute (U06); the component's own
`min_available_mib` 2048 / `min_total_mib` 7168 check stays the final defence (U07); the reservation is held for the
**session lifetime** and released exactly once after the session is released (U03, U05, U08, U09, U12–U15); with the
hook absent the load proceeds with zero admission calls (U17). In this build the hook is absent (product gate E4).

## 2. RA01 mechanism (as published)

`bbf_adm_reserve(host, owner, rq, &ticket, &why, &err)` before heavy init → `bbf_host_submit_admitted(host, &ticket,
title, fn, arg, &err)` binds the ticket to the job (consumed always) → at the job's DONE the in-flight estimate is
released, or, for an OK completion with `retain_module` + `retain_key`, moved to a retained account → ended by
`bbf_adm_retain_release(host, retain_module, retain_key)`, by unload of `retain_module`, or host shutdown.
`bbf_adm_ticket_drop` for an unused ticket. Refusals: `BBF_E_BUSY` (memory), `BBF_E_UNAVAILABLE` (OS figure unreadable,
fail closed), `BBF_E_STATE` (shutdown).

## 3. Exact mapping and lifetime ownership (proposed for agreement on PR #133)

| Concern | Owner | Mapping |
|---|---|---|
| Accounting (in-flight, retained, OS probe, atomicity) | **RA01** | `bbf_admission.c`; ACT01 never computes or caches free memory |
| Estimate | ACT01 | `mem_mib` = 1 564 (CI M1, measured); M4 1 752.0 MiB is calculated and is never passed or shown as measured |
| `klass` / `retain_key` | ACT01 | `"model"` / `"semantic.session"` |
| `retain_module` / owner | **open (D-1)** | under Option A the session lives in `bb.subtitle` ≥ the new version → `"bb.subtitle"`; no hosting module exists in this build |
| Job submission | **change needed (D-2)** | ACT01 submits its first-use job with `bbf_job_submit`; RA01 binds the ticket only through `bbf_host_submit_admitted`. Seam change: add an optional `submit` hook to `bbsem_act_config` (default `bbf_job_submit`), the host adapter supplies `bbf_host_submit_admitted` |
| `admit` | adapter | `bbf_adm_reserve` with `refusal_title = "sem.job.fp32"`; the ticket handle becomes `*reservation` |
| End of a successful session | ACT01 decides **when** | `release` → `bbf_adm_retain_release(host, "bb.subtitle", "semantic.session")` (retention expiry, opt-out, memory pressure, removal, shutdown) |
| Failed / cancelled load | RA01 | released at job DONE automatically; the adapter's `release` must then be a **no-op** (idempotent), never a second release |
| Unload of `bb.subtitle` by the host | RA01 releases | the controller must learn it (D-3): the adapter calls `after_release` / `bbsem_act_refresh` so the state is not left Ready |
| Startup proof (RA-5) | ACT01 asserts | `bbf_adm_stats_get(host, 0, &s)`: `probes == 0 && inflight_tickets == 0 && retained_sessions == 0` after launch and restore (extends U01/H11/R11) |
| Job Center rows | RA01 renders | `adm.refused.memory` / `adm.refused.unknown` (EN/FA, RA01 i18n); ACT01 keeps `sem.state.insufficient_resources` in the Studio card |

## 4. Open items to settle on PR #133 (no edits to RA01 files from this branch)

- **D-1** `retain_module` id for the Semantic session (expected `bb.subtitle` under Option A).
- **D-2** the optional `submit` hook (ACT01 side) vs. a `bbf_adm_bind(job, ticket)` call (RA01 side); ACT01 prefers the
  hook, because it changes no RA01 file.
- **D-3** a notification when the host unloads `retain_module` and so ends the retained account.
- Overlapping files (`src/core/bbf_admission.{h,c}`, `bbf_jobs*.c/h`, `bbf_host.c`, `bb_shell_jobs.c`, `adm.refused.*`)
  are **not** touched by ACT01/ACT02.

**Remaining RA dependency:** wiring (adapter + RA-5 assertions) waits for RA01's acceptance and D-1…D-3; until then the
hook stays absent and the component check is the only gate, which is truthful and already tested (U07, U17).
