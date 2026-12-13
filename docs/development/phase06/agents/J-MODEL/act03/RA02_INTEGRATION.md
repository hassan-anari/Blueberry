# PH06-SEM-ACT03 — Resource Admission integration (BB-CORE-RA02 final adapter contract), implemented

Status: **implemented on the engineering path, tested in CI.** Mechanism owner: BB-CORE-RA01/RA02 (PR #133); ACT
implements no accounting and no second resource manager. PM decisions applied: **D1** `bb.subtitle` owns the retained
Semantic account; **D2** ACT-side admitted-submit adapter; **D3** reconciliation on actual module/session release
without periodic OS probing. Lazy lifecycle and the no-fallback policy are unchanged.

## Ancestry

RA is integrated by a **merge commit** into `phase06/semantic-personal-activation` (PR #135, merge
`15b77f3e58df51f6bdbc7e02c27010cc102fb201`, parents `b4792e43` (ACT02 records) and `d7dcf7d8` (the RA branch head at
merge time: RA01 executable `c221161a` + records `35f64620` + the RA02 commit "conservative admission accounting and
final Semantic adapter contract"). **The final accepted RA02 records are not yet published**; when they are, they are
merged the same way (genuine ancestry, never a copy) and the RA-side numbers in this record are re-read from them.
No RA-owned file is edited on this branch (`src/core/bbf_admission.{h,c}`, `bbf_jobs*`, `bbf_host.c`,
`bb_shell_jobs.c`, `adm.refused.*`).

## Mapping (as built)

| Step | Where | Call |
|---|---|---|
| admit (main thread, before prepare, before any job) | `bbsem_act_request` → `bbsem_ra_adapter` | `bbf_adm_reserve(host, "bb.subtitle", {klass "model", mem_mib 1564, retain_module "bb.subtitle", retain_key "semantic.session", retain_mib 661, refusal_title "sem.job.fp32"})`; reservation = `bbf_adm_ticket_id` |
| refusal | controller | INSUFFICIENT_RESOURCES with RA's message; nothing loaded; no job; never Rules |
| prepare | Studio backend | lazy `bbf_host_load("bb.subtitle")` on the explicit request only |
| submit (D2) | adapter | `bbf_host_submit_admitted` (ticket consumed in every case); a reused resident session submits light (`bbf_host_submit`), no second heavy reservation |
| work | job worker | subtitle@1 compose with provider `model` through the host (signed-feature gate → engine → services → runtime) |
| DONE | RA | failed/cancelled → released; OK with the session resident → retained account (bb.subtitle / semantic.session, 661 MiB) |
| release (owner decides) | controller (`release_on_main`) | retention 0: next tick on the main thread unloads `bb.subtitle` (session ends with the module); `bbf_adm_release_id` is idempotent (`BBF_E_NOT_FOUND` when already ended) |
| host unload (D3) | RA end listener → adapter | `bbsem_act_session_ended(reservation)`: not Ready, no backend call, no release call |
| reconciliation (D3) | controller `get_state` | `bbf_adm_reservation_state != ENDED` (no OS query, only when the state is read) |
| RA-5 | probe O02/O03 | `bbf_adm_stats_get(host, 0)`: probes 0, in flight 0, retained 0 at launch and restore |

Estimates: `mem_mib` 1564 = CI M1 1 564.0 MiB (measured, rounded); `retain_mib` 661 = the recorded loaded-session figure
660.2 MiB (rounded up). M4 1 752.0 MiB is calculated and is never passed or shown as measured.

## Guarantees and their tests

| Guarantee | Unit (in-memory RA) | Real host + RA02 + bb.subtitle variant |
|---|---|---|
| reserve before the job exists / admitted submit | U18 | O04 |
| no duplicate reservations or releases | U03, U18–U21 | O07 (one reserve, listener ended it, no release call), O08 (reuse: no second reserve) |
| no retained account after actual session release | U20 | O06 → O07 (retained while resident, ended by the unload) |
| queued cancellation releases the unused reservation | U19 | O11 (FP32 job queued behind bb.subtitle's signed RA-2 limit 4, cancelled) |
| host unload never leaves a stale Ready | U22 (notification), U23 (reconciliation) | O09 (listener), O10 (reconciliation without listener) |
| startup / restore: zero heavy init, zero probes | U01 | O02, O03 |
| a failed request is never retained | U21 | O06 (ort) |
