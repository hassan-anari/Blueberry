# BB-CORE-RA01 — Shared Resource Admission: accounting model, estimates and boundaries

Implements RA-1 (shared heavy-job admission and release accounting) and RA-2 (enforced per-module
`threading.max_concurrent_jobs`) of `docs/development/product/bb-product-int05/RESOURCE_ADMISSION_HANDOFF.md`, inside the
existing host (`bbf_host_submit`, module lifecycle) and job pool (`bbf_jobs`, Job Center). No scheduler, resource
daemon, timer, background sampler or public ABI change. Interface: `src/core/bbf_admission.h`; integration handoff for
RA-3 … RA-5: `SEMANTIC_INTEGRATION_INTERFACE.md`.

## 1. Where it lives

| Piece | File | Role |
|---|---|---|
| Admission state | `src/core/bbf_admission.c` | one ref-counted object per host (host ref + one per live ticket, so a job finishing after `bbf_host_free` — the app frees the host before it joins the pool — still releases into valid memory) |
| Pool hooks | `src/core/bbf_jobs.c`, `src/core/bbf_jobs_internal.h` | internal `bbf_job__submit_hooked`: `try_start` (claim running slots) and `on_done` (release), both under the pool mutex; `on_done` runs exactly once before DONE is observable; `bbf_jobs__record_refused` writes a terminal Job Center row |
| Host wiring | `src/core/bbf_host.c` | every `bbf_host_submit` job carries a light ticket (slots only, no OS query); `bbf_host_submit_admitted` binds a heavy ticket; load reads the signed threading from the verified binding; `do_unload` ends the module's retained accounts; `bbf_host_free` ends all; diag JSON gains `"admission"` |
| Signed limit | `src/packages/pkg_engine.c` | the already-validated manifest `threading` block is carried into `bbf_pkg_native_binding_json` |
| OS figure | `src/platform/bbf_platform.c` `bbf__system_memory_mib` | same OS facts as `bbsem_system_memory_mib` (Windows `GlobalMemoryStatusEx`, Linux `/proc/meminfo` MemAvailable); queried only during a heavy admission or an explicit `stats(probe=1)` |
| Call sites | `src/ui/bb_media_run.c` (transcription), `src/ui/bb_director.c` (scene open/close) | heavy paths; every other job stays light |
| Truthful refusal | `src/ui/bb_shell_jobs.c`, `assets/i18n/{en,fa}.json` | Job Center row "Failed. Not enough free memory …" (`adm.refused.memory`) / "… could not be checked" (`adm.refused.unknown`) |

Lock order: host mutex → pool mutex → admission mutex. The admission mutex is never held while calling the pool or
the host (the refusal row is written after unlocking).

## 2. Memory accounting (RA-1)

```
admit  <=>  os_available − pending  ≥  need
pending  = inflight − realised
realised = clamp(baseline − os_available, 0, inflight)
```

* **inflight**: estimates of heavy tickets not yet DONE. Tickets that share a retained-session key count once, at their
  largest effective estimate (they share one session: seven queued transcriptions reuse one ASR model).
* **baseline**: the OS figure when the in-flight heavy set became non-empty (epoch start). Every reservation that leaves
  the set lowers it by that reservation's full share, so the remaining reservations are never treated as more realised
  than they can be — whether the departed job freed its memory or left it resident (retained). The epoch ends when the
  set is empty.
* **need**: the request's estimate, minus a retained session of the same (module, key) it reuses, minus what an
  in-flight ticket of the same key already reserved.
* **retained**: sessions that outlive their job are accounted (stats, diagnostics) but **not** subtracted from
  `os_available` again: they are resident, the OS figure already holds them. This is the "no double counting" rule
  for OS consumption vs. reservations, in both directions:
  - memory a running heavy job already allocated is in the OS figure and is removed from `pending` via `realised`;
  - memory a heavy job has reserved but not yet allocated stays in `pending` until the OS figure shows it.
* **Conservative choices**: estimates are the largest recorded figures, rounded up, "MB" read as MiB (§4); a departure
  lowers the baseline by its full estimate; an unreadable OS figure refuses heavy work (fail closed). Known limit
  (documented, not hidden): memory another process allocates during an epoch also lowers `os_available`; `realised`
  may attribute up to that much of it to our in-flight work. The component's own last-line checks (Semantic
  `min_available_mib`/`min_total_mib`) still run at load and are unchanged.
* **No floor is invented** (0 MiB headroom); no idle timeout; no GPU memory accounting (`uses_gpu` is recorded only).
* **Refusal** is a status, never a queue or a substitute: `BBF_E_BUSY` (memory), `BBF_E_UNAVAILABLE` (figure unknown),
  domain `admission`, message with the figures; with `refusal_title` a terminal Job Center row is added.

## 3. Concurrency (RA-2)

A host job takes one running slot of its owner module and of every `also_modules[]` entry when a worker starts it and
returns them at DONE. The limit is the signed `threading.max_concurrent_jobs` of the module's engine package, read once
per load generation from the verified binding (`bbf_pkg_native_binding_json` now includes `"threading"`). Builtin and
test modules declare none (limit 0 = unlimited). At the limit the job **stays QUEUED** (visible and cancellable in the
Job Center); later queued jobs of other modules may start first; a cancelled queued job is finished by the next free
worker as before. Declared limits today: Media 4, ASR 1, Director 2, Subtitle 4. Because the transcription job is owned
by `module.media` but drives ASR, it names `module.asr` in `also_modules`, so ASR's limit 1 is enforced; the component's
internal serialisation stays as it was.

## 4. Estimates (no new benchmarks)

| Operation | Estimate | Source (accepted evidence in this repository) |
|---|---|---|
| Media → ASR transcription (`ma.job.transcribe`) | **268 MiB** | H-ASR `TEST_EVIDENCE.md`: 60-min Q170 peak private 267.9 MB (largest recorded). Also: GH-MEDIA-ASR run 48585386164 peak WS 126 MiB (the 128 MiB allowance of J-MODEL03_CRITERIA); Media decode alone ≤ 53.5 MiB |
| Director scene session (`Director Studio: open scene`) | **288 MiB** | M-DIRECTOR `GPU_ADOPTION_M_GPU01.md` §4.2, run 48591720667: per-session peak 264–285 MB (largest recorded); gate figure on the installed package: private peak 99.4 MB |
| Semantic first-use load (RA-3) | owned by PH06-SEM-ACT01 | handoff: CI M1 1 564.0 MiB measured; M4 1 752.0 MiB calculated (must not be shown as measured) |

Light (no memory admission, slots only): Media probe/frame/waveform/pre-check, import fingerprinting (pool job, not a
host job), Director render/pick/edit/commit/close (inside the admitted session), Subtitle and package jobs, online
trackers. These paths make no OS query.

## 5. Release on every path

| Path | Mechanism | Test |
|---|---|---|
| job OK / error | `on_done` at DONE | `test_admission` §8 |
| cancel while running | `on_done` (result BBF_CANCELLED) | §8 |
| cancel while queued (incl. waiting for a slot) | worker finishes it without running → `on_done` | §8, §9 |
| submit refused: not loaded / unloading / quarantined | ticket dropped inside `bbf_host_submit_admitted` | §8 |
| queue full / pool stopping | ticket dropped when `bbf_job__submit_hooked` returns NULL | §8 |
| caller error before submit (e.g. engine require failed) | `bbf_adm_ticket_drop` | Media call site |
| retained session ends | `bbf_adm_retain_release`, module unload, host shutdown | §10, §13 |
| shutdown with jobs left in the pool | tickets keep the admission object alive; `bbf_jobs_free` finishes them | §13 + sanitizer run |

## 6. Startup

Creating the host allocates the admission object only: no reservation, no OS query, no module load. Asserted in
`test_admission` §1 and in `test_app_compose` after the composition starts and a workspace is opened/restored
(`probes == 0`, no ticket, no retained session, no loaded module).

## 7. Out of scope (unchanged)

Semantic activation, model acquisition and its UI (PH06-SEM-ACT01); GPU memory accounting; any universal idle timeout;
public ABI/contract changes (see `ABI_EXTENSION_PROPOSAL.md`); a full 26-workflow matrix.
