# Unified Architecture — Phase 01R-E

Status: feasibility prototype (`spikes/unified_foundation/`), C99, built on Windows x64 CI (MinGW-w64 UCRT GCC) and Linux arm64 (GCC 14). This describes what exists and was exercised; it is a proposal for Phase 02, not a frozen architecture. Final evidence: see GATE_REGISTER.md.

## 1. Process and binaries

One process. One host executable (`BlueberryLab.exe` GUI, `bbf.exe` CLI/test driver) links the core statically. Optional native modules are DLLs inside signed packages, loaded lazily and unloaded when closed.

```
BlueberryLab.exe / bbf.exe  (core, static: SQLite 3.54.1, cJSON 1.7.18, miniz 3.0.2, Monocypher 4.0.2, CUI 0b8113f)
 ├─ bbf_app      wires paths, package manager, jobs, registry, workspace (no network at startup)
 ├─ bbf_pkg      signed catalogue, dependency resolution, staging, transactional install/update/rollback/remove, pins
 ├─ bbf_registry module states, lazy LoadLibrary, ABI/core-API negotiation, capability lookup, safe unload (contract §4)
 ├─ bbf_jobs     fixed worker pool, per-job cancel token, owner accounting (registry refuses unload while owned jobs live)
 ├─ bbf_project  SQLite workspace: content items, brands, assets, transcriptions, captions, scenes, exports, approvals
 ├─ bbf_sync     outbox + idempotency + reconciliation against a deterministic fixture server
 ├─ bbf_tz/l10n  presentation time zones (UTC storage), fa/en strings
 └─ templates    built-in logical module (subtitle.template@1, fixture-level static ASS) — no DLL
optional packages (each its own signed package, installed on demand):
 module.media      bbf_media.dll  ──uses── runtime.ffmpeg-min (6 FFmpeg n8.1.4 DLLs, PR #4 minimal build)
 module.asr        bbf_asr.dll    ──uses── engine.tinyasr (bb_engine_tinyasr.dll, Rust, PR #7) + asr.fa.shenava-rizeh-v1.5 (data)
                                  ──uses── media@1 for non-WAV input (shared FFmpeg; no 81 MB generic pack)
 module.director3d bbf_director.dll + director_3d.dll (PR #6 @ 1bb1044, unchanged, behind bb3d_api v1)
 template.*, font.*, asset.*  declarative data packages
```

## 2. Identity and data
- One canonical **content item** (UUID) is the shared identity across Kanban, calendar, media assets, transcriptions, captions, Director scenes, exports and approvals (PROJECT_DATA_MODEL.md).
- Brand isolation is enforced twice: API scope checks and SQLite triggers (T14).
- External media is referenced (path + fingerprint), never copied or deleted (T16).

## 3. Capabilities
Modules export one entry symbol and serve versioned capability tables (`media@1`, `asr@1`, `director.scene@1`, `subtitle.template@1`). A module may require another capability through the host (`asr` → `media@1`); the registry records the dependency and refuses to unload the provider while a dependent is loaded. NATIVE_MODULE_ABI.md holds the binary rules.

## 4. Module lifecycle contract (fixed in remediation pass 3)
| Operation | API | Effect |
|---|---|---|
| A normal completion | job runs to its own result | nothing interferes |
| B explicit cancellation | `bbf_job_cancel(job)` | that job's token only |
| C eligibility check | `bbf_registry_unload_check`, `bbf_registry_unload_if_idle` | never cancels, never changes state; BUSY + counts |
| D cancel-and-unload | `bbf_registry_unload(id, timeout)` | cancels owned jobs + `cancel_all`, bounded wait; drained → destroy + FreeLibrary + unmap check (all pointers invalid); timeout → BUSY, module stays loaded, delivered cancel requests stay |

The Lab follows it (Close = C; busy module shows explicit "Cancel & close" = D). T25 verifies it deterministically; E04 now completes real inference before unloading.

## 5. Threads
UI/main thread owns the registry, package manager UI calls and the workspace connection. Long work runs on `bbf_jobs` (2 workers by default) and reports progress; engines may spawn their own threads only inside a call (tinyasr) and report them through `active_work`. A module never calls the registry from a job thread (the ASR module's lazy `require(media@1)` was moved to `load_model` on the UI thread in pass 3).

## 6. Security boundaries
Ed25519-signed catalogue and manifests (dev root / content key classes; content key may not sign native code), SHA-256 inventories re-verified before LoadLibrary, safe ZIP extraction (traversal, absolute, drive, UNC/device, symlink, reserved names, ADS, bombs, executables in data), `SetDefaultDllDirectories` + `LoadLibraryExW` with explicit search dirs, plain HTTP loopback-only (production HTTPS via a registered transport, T24). PACKAGE_LIFECYCLE_REPORT.md.

## 7. What is deliberately not here
Production sync server, live AI providers, publishing, the advanced Subtitle Intelligence renderer, Director GPU backend, out-of-process module isolation, an accessibility framework, an installer.
