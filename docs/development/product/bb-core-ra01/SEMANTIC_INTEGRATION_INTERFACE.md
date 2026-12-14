# BB-CORE-RA01/RA02 → PH06-SEM-ACT03: final Semantic adapter contract (RA-3 … RA-5)

Status: **final (RA02)**. Owner of the mechanism: BB-CORE-RA01/RA02 (A-CORE, host/job layer only). Owner of RA-3 … RA-5
and of the adapter: PH06-SEM-ACT0x (#134). PM decisions applied: **D1** `bb.subtitle` owns the retained Semantic
account (Option A); **D2** ACT-side optional admitted-submit adapter; **D3** narrow lifecycle notification plus
explicit per-session reconciliation, no periodic OS probing. Coordination thread: PR #133 comment 7662143366.

The interface is internal (`src/core/bbf_admission.h`, included as `"../core/bbf_admission.h"`): no public ABI,
no Native 1.7.0 change, no module-side service, no new public status. The Semantic component's own
`min_available_mib` 2048 / `min_total_mib` 7168 check stays the final defence, unchanged.

## 1. Values

| Field | Value | Owner |
|---|---|---|
| reserve `module_id` (job owner) | `"bb.subtitle"` — the job is a host job of the module that hosts the `bbsem_ctx`, so the host keeps it loaded while the job runs (unload waits/cancels it) | D1 |
| `klass` | `"model"` | ACT |
| `mem_mib` (peak transient) | `1564` (CI M1, measured). M4 1 752.0 MiB is calculated: never passed or shown as measured | ACT |
| `retain_mib` (resident session) | ACT's resident figure, ≤ `mem_mib`; `0` = use `mem_mib` (conservative). The recorded loaded-session figure is 660.2 MiB (J-MODEL HANDOFF); choosing it is ACT's decision | ACT |
| `retain_module` / `retain_key` | `"bb.subtitle"` / `"semantic.session"` | D1 |
| `refusal_title` | `"sem.job.fp32"` (Job Center row `adm.refused.memory` / `adm.refused.unknown`, EN/FA from RA01) | ACT |
| ACT `reservation` (uint64) | `bbf_adm_ticket_id(ticket)` — never 0, never reused | adapter |

## 2. Lifecycle (exact order)

All of 1–3 run on the **main thread inside `bbsem_act_request`, before any heavy step and before the job exists**.
Admission inside an already-submitted job is not allowed (that job would run unaccounted while it waits).

1. **admit** → `bbf_adm_reserve(host, "bb.subtitle", &rq, &ticket, &why, &err)`.
   Refused (`BBF_E_BUSY` memory / `BBF_E_UNAVAILABLE` figure unreadable / `BBF_E_STATE` shutdown): nothing reserved, nothing
   loaded, no job → `INSUFFICIENT_RESOURCES` with the message; Rules offered under existing policy, never substituted.
   Admitted: the adapter keeps the one pending `ticket`, `*reservation = bbf_adm_ticket_id(ticket)`.
2. **prepare** (backend, main thread: make `bb.subtitle` available). Failure → `release(reservation)` (step 6 drops
   the unsubmitted ticket).
3. **submit** (new optional `bbsem_act_config.submit`, D2) → `bbf_host_submit_admitted(host, &ticket, "sem.job.fp32",
   fn, arg, &err)`. The ticket is consumed in every case: on `NULL` (module not loaded/unloading/quarantined, queue full)
   it is already released — the adapter forgets it, ACT reports the error. Hook absent → today's `bbf_job_submit`
   (no admission; component check only).
4. **job** (worker): `load` → `run` → retention policy. The reservation counts in full while the job is queued or
   running.
5. **DONE** (RA owned): failed or cancelled load → released; ACT's later `release` is a no-op (`BBF_E_NOT_FOUND`).
   `BBF_OK` with the session still loaded → it becomes the retained account (`bb.subtitle`, `semantic.session`,
   `retain_mib`), state `BBF_ADM_RES_RETAINED`.
6. **release(reservation)** — every session end ACT decides (retention expiry `tick`, memory pressure, opt-out,
   removal, shutdown, and a release **inside the job before DONE**, e.g. `retain_ms == 0`):
   - pending unsubmitted ticket with that id → `bbf_adm_ticket_drop(ticket)`;
   - otherwise `bbf_adm_release_id(host, reservation)`: in flight → marked, DONE releases it and **never** creates a
     retained account; retained → ended now; already ended → `BBF_E_NOT_FOUND` (no-op). A second call never
     releases twice (`BBF_E_STATE` / `BBF_E_NOT_FOUND`).
7. **unload of `bb.subtitle` by the host** (D3): the module's destroy ends the session; RA ends the retained account
   and calls the listener registered with `bbf_adm_set_end_listener(host, fn, user)` — `fn(user, "bb.subtitle",
   "semantic.session", reservation, BBF_ADM_END_MODULE_UNLOADED)` on the main thread, no lock held. The adapter then
   runs `bbsem_act_refresh` / its after-release path so the controller does not stay Ready. Reconciliation without
   the listener: `bbf_adm_reservation_state(host, reservation)` (`ENDED` / `RESERVED` / `IN_FLIGHT` / `RETAINED`) —
   a list walk under the admission mutex, no OS query; call it only when ACT reads its state, never on a timer.
8. **host shutdown**: all accounts end, the listener is not called (the host is going away); `bbsem_act_free` runs
   its own release (step 6 answers `BBF_E_NOT_FOUND`, harmless).

RA-5 startup proof: `bbf_adm_stats_get(host, 0, &s)` after launch and restore → `s.probes == 0 &&
s.inflight_tickets == 0 && s.retained_sessions == 0` (RA side already asserted in `test_app_compose`).

## 3. Accounting the adapter can rely on (RA02)

- `os_available − Σ in-flight mem_mib ≥ mem_mib`; every in-flight reservation in full, never merged by session key;
  no OS drop credited to admitted work. A refusal while another heavy job runs may be **temporary**: it means "not
  now", not an exact attribution of memory.
- Retained accounts are one per (module, key), at `retain_mib`, not subtracted from the OS figure again (resident).
- Records are allocated at reserve time; finishing or retaining cannot fail or drop accounting.
- No idle timeout, no background sampler, no GPU memory claim.

## 4. Files (coordinate before editing)

RA owned, not edited by ACT: `src/core/bbf_admission.{h,c}`, `src/core/bbf_jobs_internal.h`, `src/core/bbf_jobs.c`,
`src/core/bbf_host.c`, `src/ui/bb_shell_jobs.c`, `assets/i18n/{en,fa}.json` (`adm.refused.*`).
ACT owned: `engines/semantic/activation/*` (move `admit` out of the job to the request path, add the optional
`submit` hook, make `release` idempotent as above, register the listener), the host adapter that fills the hooks,
RA-5 assertions.
