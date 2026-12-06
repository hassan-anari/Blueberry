# Phase 01R-E — Handoff (remediation + final acceptance pass in progress)

## CURRENT STATUS (authoritative; replaces every older status line in this file)
- Pass 3 (remediation agent) started 2026-12-06 from verified remote HEAD `83b58942cc70c2c41431340bd610e89a83632303`.
- Last completed Windows CI before pass 3: run 47659556266 on `bd584533` — build PASS (synthetic 24/24, UI 28/28, clean start);
  integration: media/tinyasr/model load PASS, **E2E phase 1 FAIL (exit 139 in E04)**, phase 2 FAIL (phase 1 never persisted), newer Director PASS.
- **E04 root cause CONFIRMED** (reproduced, `evidence/e04_repro/`): the test used cancel-and-unload `bbf_registry_unload(asr, 50)` as a busy probe;
  the queued job was cancelled before it ran (0.00 s, empty text), the unload then succeeded (log "(OK)"), the MP4 submit returned NULL and
  `bbf_job_wait(NULL)` crashed (exit 139).
- Fixed in pass 3 (pushed): lifecycle contract A/B/C/D documented in `include/bbf/bbf_registry.h`; new non-destructive
  `bbf_registry_unload_check` + `bbf_registry_unload_if_idle`; job API NULL-safe and mutex-synchronised (result published with done);
  ASR module resolves media@1 on the UI thread (was a registry call from a job thread) and uses an atomic work counter; module JSON freed
  through the module's `free_mem`; E04 now waits for normal completion, checks native word timestamps + ordering, keeps CER < 0.35,
  invalidates pointers after unload; E07 counts fully successful cycles; phase 2 verifies the phase 1 marker; E10 checks the export reference;
  Lab UI: Close = unload-if-idle, explicit "Cancel & close" for busy modules; new deterministic synthetic **T25** lifecycle test.
- Local (Linux arm64, GCC 14.2): synthetic **25/25 PASS**, 5 consecutive runs. Not a Windows result.
- CI gate fixes: integration gate now requires director_newer and the extracted-Lab test; clean-environment UI exit code and FAIL rows now
  fail the build gate; every suite is checked by `scripts/check_summary.py` (summary present, fail=0, minimum pass count, required test ids);
  artifact uploads fail on missing files. New extracted Integration Lab test (checksums, catalogue, missing model handled, fetch_models.ps1
  import, real e2e from extracted binaries). Lab now ships OWNER_TESTING.txt, MODELS.txt, fetch_models.ps1.
- Exact next action: read the Windows CI run triggered by the gate/remediation push; fix any real E04–E10 failure; then reports + PR body.

## SUPERSEDED HISTORY (kept for traceability; statements below describe earlier checkpoints and are no longer current)

## Continuation log (replacement agent, Path A — source recovered from 841f03f)
- 2026-12-06: recovered branch/PR #9 verified (841f03f, 42 files). Rebuilt in a Linux arm64 sandbox with **GCC 14.2 (Debian 13)** instead of zig cc: synthetic suite **21 PASS / 0 FAIL** (T11 re-run after the previous fix: PASS). Evidence: `evidence/selftest_linux_arm64_gcc14_rerun.jsonl`. Linux only — not a Windows result.
- Media module now **compiles** (Linux, against Debian FFmpeg 7.1 headers as a smoke check only; the Windows build compiles it against PR #4's minimal FFmpeg n8.1.4).
- Director: QA tool `bbf_director_check` drives the real PR #6 engine through module ABI v1. Linux arm64: frozen 1bb1044 render/edit/save/unload/reload **PASS**; frozen adapter **refuses** newer engine bbb9a9d (bb3d_api v2, `bb3d_scene` layout changed: BB3D_TEXT_LEN 320→640 and inserted fields) cleanly; the unchanged adapter source rebuilt against bbb9a9d headers **PASS**. Evidence: `evidence/director_abi_check_linux_arm64.jsonl`.
- Windows CI workflow written: `.github/workflows/phase01r-e-unified-foundation.yml` (build gate + integration job).
- Known issue 6 fixed: `bbf_content_update_synced` / `bbf_content_delete_synced` commit the local change and its outbox record in ONE transaction; new T22 tests success, stale revision, enqueue failure rollback, process termination at `sync.atomic.after_change` / `after_enqueue` (both absent after reopen) and completion (both present). Linux: PASS.
- Known issue 7 fixed: `bbf_tz` presentation boundary (OS zone rules: Windows dynamic TZ via CLDR id map, POSIX TZif incl. footer rule); Lab calendar reads `display_tz` setting (default Asia/Tehran, unknown zone -> UTC fallback flagged); drag-reschedule keeps wall time across DST; storage stays UTC ms. New T23. Linux: 23/23 PASS, UI 28/28 PASS.
- First Windows CI run 47656161260 failed at compile (`_get_osfhandle` needs `<io.h>`); fixed. MinGW-w64 cross build (Linux host) of all non-media targets now links cleanly.
- New: `scripts/make_e2e_inputs.py` (FLEURS fa dev utterance 10049006222377318397.wav pinned by SHA-256), `scripts/dll_closure.py`, `scripts/size_inventory.py`, `scripts/director_newer_check.sh`, `tests/bbf_director_check.c`.


Branch `feasibility/phase01r-e-unified-foundation`, base `main` @ `04964720fe5229d01b0efa18bfacb961a6421e05`.
Frozen inputs (not merged; extracted by revision via `spikes/unified_foundation/scripts/fetch_inputs.sh`, pinned in `inputs.lock`):
PR #4 `0aa0039`, PR #6 `1bb1044`, PR #7 `03a0212` (sources); PR #2 `b35a95e`, #3 `520adf1`, #5 `f8d144a` (documents only).

*(Superseded, initial checkpoint 841f03f: "No Windows build or CI has run" — Windows CI has since run, see CURRENT STATUS.)*

## Implemented (source in `spikes/unified_foundation/`)
- `include/bbf/` — versioned C99 contracts: core services (`bbf_core.h`), module ABI v1 (`bbf_module.h`), capability tables media@1 / asr@1 / director.scene@1 / subtitle.template@1 (`bbf_caps.h`), package manager (`bbf_pkg.h`), registry (`bbf_registry.h`), workspace store (`bbf_project.h`), sync/outbox (`bbf_sync.h`), app context (`bbf_app.h`).
- `src/core/` — platform layer, errors/logging, SemVer policy, data roots, l10n (fa/en), jobs + cancellation, HTTP client + fixture server (http:// only), safe zip extraction (miniz), package manager (Ed25519 via Monocypher, SHA-256 from PR #7, staging, transactional install/update/rollback/remove, pins, crash recovery, catalogue serial replay protection), module registry (lazy load, lifecycle states, unload refusal with live work, DLL-unmap check, shared runtime search dirs), SQLite workspace store (content item as shared identity, brand isolation in API + triggers, v1→v2 migration with pre-migration backup, autosave drafts, backup/restore, media fingerprint + relink, derived cache, exports, approvals bound to content), outbox + deterministic fixture server.
- `src/modules/` — media adapter (PR #4 `bb_media.c` over minimal FFmpeg), ASR adapter (PR #7 runtime; non-WAV audio via media@1 instead of the 81 MB FFmpeg pack), Director adapter (loads PR #6 `director_3d.dll` unchanged behind `bb3d_api` v1 = upgrade boundary), built-in template module (fixture level, static ASS via PR #4 writer; NOT the advanced renderer).
- `apps/` — CUI Foundation Lab (all screens + component gallery: RTL/LTR/mixed text, Kanban on canonical content items, Jalali/Gregorian/week calendar, custom timeline, workspace shell, 10k virtual list/table/thumbnail grid) with headless `--ui-test` mode (screenshots fa/en, 100–200 % DPI, injected-input checks).
- `tests/` — synthetic suite (`bbf_tests.c`), real-engine e2e suite (`bbf_e2e.c`, **never executed**), echo fixture module.
- `tools/` — `bbf` CLI (selftest/e2e/serve/pkg/diag), `bbf_pack` (development-only signing tool).
- `scripts/make_fixtures.py` — signed catalogue + 38 test packages (valid, invalid, hostile, placeholders, real module packages when binaries are given). Keys are generated at run time and never committed.

## Exact test results (Linux arm64 sandbox, zig cc Debug build — NOT Windows)
- Synthetic suite: last full run **20 PASS / 1 FAIL** (T11 registry: assertion read a stale module-state snapshot; the read was changed to refresh first, *not re-run*). Evidence: `evidence/selftest_linux_arm64_sandbox_all_runs.jsonl` (contains all three runs, appended).
- Headless UI checks: **28 PASS / 0 FAIL**. Evidence: `evidence/ui_results_linux_arm64_sandbox.jsonl`.
- Screenshots were generated locally but are not committed.

## Unverified / NOT RUN
- Any Windows x64 build, MinGW/MSVC compile, GitHub Actions workflow (not written: `.github/workflows/phase01r-e-unified-foundation.yml` does not exist).
- Media module against real minimal FFmpeg; real Persian ASR (tinyasr + Shenava Rizeh v1.5); Director 3D via the adapter; e2e phases 1/2; module-switching measurements; native window backend; offline firewall test; physical hardware; power loss.
- Media module never compiled (needs FFmpeg prefix). ASR and Director adapters compiled on Linux only.

## Known limitations
- CUI has no accessibility tree (no screen reader support); inline IME composition is not drawn (CUI does report the caret rect for candidate placement — verified headless).
- Linux `bbf_dl_add_search_dir` is a no-op (Windows uses AddDllDirectory).
- Working-set growth after echo-module unload cycles (~8 MB) observed; attributed to allocator retention, not proven leak-free.
- HTTP client is plain http:// for the controlled fixture source only; enqueue of outbox ops is not yet in the same transaction as the local change.
- Asia/Tehran offset hard-coded for calendar display in the lab.
- Debug-build UI frame times (software renderer, arm64) are not representative.

## Remaining work
1. CI workflow (windows-2025): fetch frozen inputs, build minimal FFmpeg via PR #4 script (cached), cargo build tinyasr plugin (PR #7), build all targets, generate fixtures + dev trust, run selftest, `--ui-test`, e2e phase 1+2 with FLEURS/Shenava inputs, package core-only + integration artifacts with SHA-256.
2. Fix Windows compile issues; re-run T11.
3. Write the 19 required reports in this folder with real evidence.
4. Update this Draft PR with base/head SHAs and results.
