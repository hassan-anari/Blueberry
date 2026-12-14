# BB-PRODUCT-INT05 — Shared Resource Admission: verified state and bounded handoff (Personal V1, optional Semantic)

Scope: instruction G of BB-PRODUCT-INT05. Read against `docs/development/phase06/agents/J-MODEL/SEMANTIC_ACTIVATION_CHECKLIST.md`
(row 7.1 says the shared Resource Admission is "delivered with BB-PRODUCT-INT05"). Binding architecture: PR #31 comment
7655409679 (Lightweight Core and On-demand Engine Lifecycle) and Issue #105 comment 7655376728 (no eager model
initialization). This is a handoff only: no code is added here, no parallel resource manager is proposed.

## 1. Finding: no shared Resource Admission component exists in the combined product

Verified on the INT05 candidate tree (source search of `src/`, `include/bbf/`, `engines/`), not assumed:

- There is **no** product-level admission API: no `bbf_*admission*` / `bbf_res*` / budget function in `include/bbf/`, no
  memory, GPU or concurrency budget shared across modules, no admission record in the host.
- INT05 adds none (it delivers Canonical Sync, PLAN-03, Discovery, Analytics, Publishing, Agent persistence and the
  native 1.7.0 admission). Checklist row 7.1's "delivered with BB-PRODUCT-INT05" is therefore **incorrect** and is
  corrected by this record.

What exists today (reuse; each is component- or module-local):

| Mechanism | Where | What it does | Shared? |
|---|---|---|---|
| Semantic component admission | `engines/semantic/include/bbsem.h` `bbsem_model_services_spec.min_available_mib` / `min_total_mib`, `bbsem_admission_required()`, `bbsem_system_memory_mib()` | refuses the services-route model load (`BBSEM_E_NOMEM`) before any byte or lease when OS available/total memory is below the caller's thresholds (product: 2048 / 7168 MiB; mandatory in product variants, `BBSEM_E_ARG` without them) | no — inside the Semantic component, evaluated only for its own load |
| Job pool | `include/bbf/bbf_jobs.h`, `src/app/bbf_app.c` step 6 | ONE bounded pool for the whole app (`workers = 3`, bounded queue, `BBF_E_BUSY` when full), per-owner cancel, `bbf_jobs_list` for the Job Center; "startup schedules nothing" | yes — the only shared executor (Director, Subtitle, Media, packages, online trackers all submit to it) |
| Job Center (OV-03) | `src/ui/bb_shell_jobs.c` (BB-CORE-011) | lists jobs, per-row cancel | yes (UI) |
| Module lifecycle | `include/bbf/bbf_host.h` `bbf_host_load` / `bbf_host_require` (lazy, on first use) / `bbf_host_unload_check` / `bbf_host_unload_if_idle` / `bbf_host_submit` | lazy load, idle unload (Media/ASR after work, Director when hidden), unload refused while work or dependants exist | yes (host) |
| Package leases | `src/packages/pkg_lease.c` (`bbf_pkg_lease_count`) | remove / install of a leased package -> `BBF_E_BUSY` | yes (package manager) |
| Declared module threading | engine manifests `threading.max_concurrent_jobs`, `uses_gpu` (validated by `src/packages/pkg_engine.c`) | declaration only | **not enforced** by the host or the pool |
| Semantic concurrency | component limit 2 (T16), cancel within 1 s (C2) | per context | no |

Consequence: two heavy operations of different modules (for example a Media/ASR transcription and an FP32 Semantic
load) are admitted independently today; nothing accounts for their combined memory, and the 3-worker pool bounds
only the count of concurrent jobs, not their weight.

## 2. Minimal missing shared coordination (bounded scope, no parallel manager)

Build it **inside the existing host / job layer**, as an extension of `bbf_host_submit` / `bbf_jobs`, not as a new
subsystem:

| # | Item | Bound |
|---|---|---|
| RA-1 | A heavy-job admission hook on the existing submit path (`bbf_host_submit` -> `bbf_job_submit`): the caller declares a resource class and an estimate (memory MiB; GPU yes/no) and the host checks it against OS-reported memory (reuse `bbsem_system_memory_mib`'s platform query, moved to `src/platform`) **plus** the estimates of admitted heavy jobs still running. Refusal = truthful `BBF_E_BUSY`/`BBF_E_NOMEM` state in the Job Center, never a silent queue or a fallback. | one function pair (admit/release) bound to the job lifetime; released on job done/cancel |
| RA-2 | Enforce the declared `threading.max_concurrent_jobs` per module at `bbf_host_submit` (today declaration only). | counter per module id in the host |
| RA-3 | Semantic first-use load (`bbsem_ctx_load_model_services`) submitted as a Job Center job through RA-1 with class "model" and the measured estimate (about 1.6 GB peak while analysing, CI M1 1 564.0 MiB; M4 1 752.0 MiB is calculated and must not be shown as measured); the component's own `min_available_mib`/`min_total_mib` check stays as the last line of defence (unchanged). | Subtitle Studio / Media call sites only |
| RA-4 | Release policy wiring (PR #31): unload on disable, shutdown and memory-pressure through the existing `bbsem_ctx_unload_if_idle` / `bbsem_ctx_cancel_and_unload` and `bbf_host_unload_if_idle`; no universal idle timeout until the owner decides one. | host policy only |
| RA-5 | Startup proof (#105 A-row): launches with and without the package, with a persisted FP32 preference and a restored workspace, show no runtime/plugin load, model read/map/hash, session, lease or warmup before an explicit user action. | test only |

Not in scope: a second scheduler, a resource daemon, GPU memory accounting, any change to admitted contracts
(an admission API exposed to modules would be a native contract change and needs owner admission), any change to
`bbf_asset_register` or the Semantic engineering identities.

## 3. Remaining Personal V1 optional-Semantic obligations (finite; owner-run items marked)

1. RA-1..RA-5 above (engineering).
2. Activation gate in product builds (checklist 2.3, owner E4) — today product builds refuse every runtime plugin and
   Rules is the only active provider.
3. Personal-use trust: signing key/ceremony (owner E1/E2), new signed manifest identity of the same two DLLs, re-pin of
   `BBSEM_PIN_ORT_STATIC_PACKAGE_*` (checklist 2.2).
4. `semantic@1` capability admission (owner E3) and consumer provider selection in Subtitle Studio / Media (3.1, 3.2).
5. Installer path: user-initiated acquisition of `runtime.semantic-ort` (production successor of 1.32.0-bb.2) and a
   locally built model package from the pinned upstream acquisition (weights never in GitHub; #105 C1/D4), disk and
   size disclosure with a free-space check, removal refused while loaded (A8), opt-in control with persisted preference
   and module states Not Installed / Installed-Inactive / Loading / Ready / Processing / Insufficient Resources / Error
   (checklist 1.x, 4.x), EN and FA copy.
6. Owner-run acceptance: physical 8 GB RD-A/RD-B (#105 A1–A10, incl. A5 measured concurrent peak), Persian human review
   (#105 B1 / #58), licensing C1–C3, release E5. Historical QA4 stays FAIL and M4 stays calculated until then.
