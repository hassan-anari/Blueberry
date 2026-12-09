# Native Module ABI — Phase 01R-E

Status: feasibility contract, exercised on Windows x64 CI (MinGW-w64 UCRT GCC) and Linux arm64 (GCC 14); lifecycle contract revised in remediation pass 3. Normative headers: `spikes/unified_foundation/include/bbf/bbf_module.h` (module ABI v1) and `bbf_caps.h` (capability tables v1). Source: recovered (841f03f) plus continuation changes listed in HANDOFF.md.

## 1. Binary boundaries and why they exist

| Boundary | Binary | Justification |
|---|---|---|
| Core host | `BlueberryLab.exe`, `bbf.exe` (static: core, SQLite, cJSON, miniz, Monocypher, CUI) | always loaded; one copy of each shared library |
| Media | `bbf_media.dll` + `runtime.ffmpeg-min` package (6 FFmpeg DLLs) | dependency constraint (LGPL FFmpeg must stay a replaceable DLL set) and resource isolation (unmapped when closed) |
| ASR | `bbf_asr.dll` + `engine.tinyasr` package (`bb_engine_tinyasr.dll`, Rust, static CRT) + model pack (data) | GPL-3.0 engine kept in its own optional package; 30–40 MB model only while loaded |
| Director 3D | `bbf_director.dll` adapter + `director_3d.dll` (PR #6, unchanged) | lifecycle isolation, independent engine upgrades behind `bb3d_api` |
| Templates | none (built-in logical module in core) | template packages are declarative data; a DLL would add a privilege for no benefit |
| Echo | `bbf_echo.dll` | test fixture only, never in a user runtime |

Trivial services (logging, l10n, settings, jobs, persistence, packages, time zones) are **not** separate DLLs; they live in the core and are offered to modules through `bbf_host_api`.

## 2. Entry point and versioning

- Exactly one export: `const bbf_module_desc *bbf_module_entry(uint32_t host_abi)`; returns NULL when it cannot serve `host_abi`.
- Calling convention: platform default C convention (`__cdecl` on x64 Windows is the single x64 convention), `extern "C"`, no varargs across the boundary.
- `BBF_MODULE_ABI = 1` (module ABI), `BBF_CORE_API_VERSION = 1` (host services). A descriptor declares `core_api_min..core_api_max`; the registry refuses a mismatch (state FAILED, message kept).
- Every table starts with `{ uint32_t abi; uint32_t size; }`. Minor revisions only **append** fields; a caller checks `size` before using a later field (example: `bbf_media_v1.export_mp4` appended in 1.1). A breaking change is a new capability id (`media@2`).
- Capability ids are strings with a major version: `media@1`, `asr@1`, `director.scene@1`, `subtitle.template@1`, `echo@1`.

## 3. Ownership rules

| Object | Owner | Release |
|---|---|---|
| `bbf_module_inst*` | module | `desc->destroy()` once, before `FreeLibrary` |
| capability table pointer | module (static) | valid until `destroy()`; host never caches it past unload |
| strings returned by a capability (JSON) | module allocator | the same table's `free_mem` |
| RGBA buffers (frames, renders) | module allocator | the same table's `free_mem` |
| strings/paths passed in | caller | only borrowed for the duration of the call |
| scene handles (`bbf_director_scene*`) | module | `scene_close`; open handles block unload |
| error text | caller-provided `char *err, size_t el` | none |

No CRT objects (`FILE*`, `malloc` pointers freed by the other side, C++ types, `errno`) cross the boundary. The tinyasr plugin uses the MSVC static CRT and the hosts use UCRT/MinGW: this is safe exactly because of these rules, and it ran that way on Windows CI.

## 4. Threading and callback lifetimes

- `create / destroy / query / cancel_all / active_work / resources` run on the host main thread.
- Long operations (`transcribe`, `extract_audio_wav`, `export_mp4`) run on host jobs (`bbf_registry_submit`) and receive a `bbf_progress { user, report, cancel }`. `report` may be called from that job thread; `cancel` is polled.
- A module never keeps a host callback past the call that gave it, and only calls back from inside a host call or a host job.
- `bbf_host_api` is valid from `create()` until `destroy()` returns. `host->require()` lets a module use another capability (ASR uses `media@1` for non-WAV input); the registry pins the provider loaded while the dependent is loaded. `require()` touches the registry, a main-thread object, so it must be called from a host call on the UI thread, never from a job thread (pass 3 moved the ASR module's lazy `require(media@1)` from `transcribe()` — a job — to `load_model()`).
- Module work counters read by the registry on the UI thread and changed on job threads must be atomic (ASR `active` counter, pass 3).

## 5. Lifecycle (registry states) and the unload contract

`UNAVAILABLE → INSTALLED → LOADING → READY ⇄ BUSY → CANCELLING → UNLOADING → INSTALLED`, plus `FAILED` (retry allowed).

Pass 3 separated four operations (normative text in `bbf_registry.h`):

| | Operation | API | Busy module |
|---|---|---|---|
| A | normal completion | job returns its own result | — |
| B | explicit job cancellation | `bbf_job_cancel(job)` | only that job's token; module stays loaded |
| C | eligibility check | `bbf_registry_unload_check()` / `bbf_registry_unload_if_idle()` | returns `BBF_E_BUSY` with job / module-work / dependent counts, **cancels nothing** |
| D | cancel-and-unload | `bbf_registry_unload(id, timeout_ms)` | **requests cancellation** of every owned job and calls `cancel_all()`, then waits up to the timeout; drained → `destroy()`, `FreeLibrary`, unmap check, `BBF_OK`; not drained → `BBF_E_BUSY`, **module stays loaded** and its pointers stay valid, but the delivered cancellation requests are not withdrawn; a module with loaded dependents → `BBF_E_BUSY` immediately |

After a successful D every `bbf_module_inst*` and capability-table pointer obtained before is invalid; callers re-acquire through `bbf_registry_require()` (`bbf_mod_info.loads` works as a generation number). A queued job cancelled by D completes `BBF_CANCELLED` without running its function. `bbf_registry_submit()` returns NULL for a module that is not loaded or is cancelling/unloading, and every `bbf_job_*` accessor is NULL-safe (wait → 0, result → `BBF_E_ARG`). Job completion publishes the result under the pool mutex, so observing done (via `bbf_job_done`/`bbf_job_wait`) makes the result and the job argument's contents visible.

E04's crash (run 47659556266) was D used as a busy probe: the queued ASR job was cancelled before it ran, the unload succeeded, the next submit returned NULL and `bbf_job_wait(NULL)` crashed (reproduction: `evidence/e04_repro/`). T25 now verifies A–D deterministically with test-controlled gates (no timing assumptions); T11 covers refusal while a module-owned thread is alive.

## 6. Shutdown order

1. stop accepting jobs; 2. `cancel_all()` on every loaded module; 3. wait for jobs; 4. dependents before providers (ASR before media); 5. `destroy()` then `FreeLibrary`; 6. remove DLL search directories; 7. close workspace (SQLite), package manager, logs.

## 7. DLL search policy (security)

`SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_DEFAULT_DIRS)` at startup, and every module load uses `LoadLibraryExW(abs_path, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS)`. Shared runtime packages are added with `AddDllDirectory` (e.g. `runtime.ffmpeg-min` declared in `native_search_dirs`). PATH, the working directory and project folders are never searched. The entry DLL is re-hashed against the signed inventory immediately before `LoadLibrary` (`bbf_pkg_native_entry`).

## 8. Director upgrade boundary (measured)

The adapter talks to `director_3d.dll` through PR #6's own table `bb3d_api` (symbol `bb3d_get_api`).

| Case | Windows CI (run 47657127549; re-verified in final run 47669960365) | Linux arm64 |
|---|---|---|
| A frozen adapter + frozen engine 1bb1044: open, render, edit, changed render, save, close, unload (both DLLs unmapped), reload, reopen saved scene, identical render | PASS | PASS |
| B frozen adapter + newer engine bbb9a9d dropped in | refused cleanly: "engine table has another version (adapter expects bb3d_api v1)" — no crash | same |
| C same adapter source rebuilt against bbb9a9d headers + bbb9a9d engine | PASS | PASS |

Finding: bbb9a9d is **not binary-compatible** behind the frozen adapter: it bumps `BB3D_API_VERSION` to 2 and changes the layout of `bb3d_scene` (BB3D_TEXT_LEN 320→640, new fields), which the adapter reads directly. The version check prevents silent memory corruption. It is **source-compatible**: the unchanged adapter source compiles and passes against it. The module ABI v1, `director.scene@1` and the host were unchanged in case C. Recommendation (ADR-E05): the adapter must stop reading engine structs directly and use accessor functions in `bb3d_api` so engine-internal layout changes no longer require an adapter rebuild.

## 9. Not covered

MSVC-built hosts calling MinGW modules were not tested (only the reverse mix: MinGW host + MSVC/Rust plugin). Structured exceptions crossing the boundary are not handled; a crashing module crashes the process (no out-of-process isolation, by owner decision for a lightweight app).
