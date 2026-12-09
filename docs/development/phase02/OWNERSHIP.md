# Phase 02 — authoritative path ownership (G0)

Status: **G0-BOOTSTRAP, contract v1.0.0**. Published by A-CORE on `phase02/integration`. This file is the single
source for who may write which path. Ownership is by file/glob, not by role label. When two globs match a path the
**most specific** (longest literal prefix) wins. A path that matches no glob below is A-owned until A assigns it.

Rules
- Only A writes the `phase02/integration` branch (bootstrap commits + reviewed, non-rewriting merges).
- Each role writes only its own paths on its own branch (`phase02/core`, `phase02/native-ui`, `phase02/storage`,
  `phase02/packages`, `phase02/qa`). Read access to every branch is unrestricted.
- Public headers under `include/bbf/` are shared ABI/API. Consumers never edit them; a change is requested in a
  `[PH02][REQ]` thread, gets a `PH02-CR-NNN` id from A, and lands through A with a new contract revision.
- Inside its own paths each role has full freedom for internal APIs, private headers, file layout and tests.
- Bootstrap seed files in B/C/D/E paths (stubs, per-directory `CMakeLists.txt`, empty handoffs) were created by A at
  G0 so the tree compiles; **ownership of those files passes to the listed owner at G0 GO**. A does not edit them
  afterwards except through a concrete request to the owner, unless the owner explicitly reassigns the path.
- Frozen inputs (`docs/freeze/**`, `docs/design/**`, `docs/phase00/**`, `AGENTS.md`, `README.md`) are read-only for
  every role in Phase 02. Implementation progress is tracked in Phase 02 docs, never by editing frozen inventories.

## Path map

| Glob | Owner | Notes |
|---|---|---|
| `CMakeLists.txt`, `CMakePresets.json` | A | root build, target registration, options |
| `cmake/**` | A | toolchain, warnings, dependency lock (`cmake/BBDepsLock.cmake`), helpers |
| `.github/workflows/phase02-*.yml` | A | the only Phase 02 workflows; no other role adds workflows |
| `.gitignore` (root) | A | new build/cache outputs only |
| `include/bbf/**` | A | **shared public ABI/API**, contract v1.0.0 |
| `src/core/**` | A | status/error/memory/log/version/ids/time/crypto/JSON helpers, jobs, registry/host, capabilities |
| `src/platform/**` | A | OS seam: paths, threads, dynamic loading, filesystem, network transport, fault injection |
| `src/app/**` | A | composition root, service wiring, entrypoint `blueberry` |
| `tests/contract/**` | A | ABI/contract tests, header self-containment |
| `tests/core/**` | A | core unit, fault and lifecycle tests |
| `tests/fixtures/test_module/**` | A | injectable lightweight test module (never shipped) |
| `tools/ci/**` | A | CI helper scripts (evidence, hashing, size inventory) |
| `THIRD_PARTY_NOTICES.md` | A | notices for shipped third-party code/assets |
| `docs/development/phase02/*.md` | A | COORDINATION, TASK_BOARD, OWNERSHIP, INTEGRATION_PLAN, DECISION_LOG, SOURCE_TRANSFER_MAP, BUILD |
| `docs/development/phase02/contracts/**` | A | contract docs (reference the headers; headers are authoritative) |
| `docs/development/phase02/agents/A-CORE/**` | A | A handoff |
| `src/ui/**` | B | native CUI shell, router, theme resolver, components, UI-internal headers |
| `assets/ui/**` | B | UI fonts/icons subset/identity resources shipped in Core (licensed) |
| `assets/i18n/**` | B | FA/EN UI localization catalogs |
| `tests/ui/**` | B | UI unit/headless tests |
| `docs/development/phase02/agents/B-UI/**` | B | B handoff |
| `src/storage/**` | C | SQLite WAL store, scope enforcement, revisions, outbox, settings persistence, migrations |
| `src/storage/migrations/**` | C | schema migrations (other roles' tables are requested from C) |
| `tests/storage/**` | C | storage tests and fixtures |
| `docs/development/phase02/agents/C-STORAGE/**` | C | C handoff |
| `src/packages/**` | D | package manager, trust store/policy, safe archive extract, catalog, install/remove/rollback |
| `src/update/**` | D | core update/staging helper |
| `packaging/manifests/**` | D | package manifest schemas and release metadata fixtures |
| `tests/packages/**` | D | package/trust/update tests |
| `tests/fixtures/packages/**` | D | signed test fixtures (test keys generated at test time, never trusted by production) |
| `docs/development/phase02/agents/D-PACKAGES/**` | D | D handoff |
| `tests/acceptance/**` | E | independent acceptance tests |
| `docs/development/phase02/qa/**` | E | QA evidence and reports |
| `docs/development/phase02/agents/E-QA/**` | E | E handoff |

## Shared helpers — one implementation, one owner

| Helper | Owner / location | Public API | Consumers |
|---|---|---|---|
| Status/error, allocator, logging, versions, UUID, time | A `src/core/` | `bbf_core.h` | all |
| SHA-256, Ed25519 verify (Monocypher 4.0.2) | A `src/core/` | `bbf_core.h` | D (trust), C (fingerprints) |
| JSON (cJSON 1.7.18 build + helpers) | A `src/core/` builds the single cJSON target | cJSON headers via `bbf_third_party` target | C, D, B |
| Threads, mutex, condition variable, dynamic loading | A `src/platform/` | `bbf_platform.h` | all |
| Platform paths, disk space, temp cleanup | A `src/platform/` | `bbf_platform.h` | all |
| Network transport (loopback fixture HTTP; WinHTTP HTTPS in A1) | A `src/platform/` | `bbf_platform.h` | D |
| Fault injection (clock, disk-full, network, crash points) | A `src/platform/` | `bbf_platform.h` | all tests |
| Jobs, events, progress, cancel | A `src/core/` | `bbf_jobs.h` | all |
| Module host, registry, capability discovery | A `src/core/` | `bbf_module.h`, `bbf_host.h`, `bbf_caps.h` | B (view model), D (trust handshake) |
| SQLite 3.54.1 amalgamation build | A builds the single target; **C is the only code that opens databases** | `bbf_storage.h` | C (direct), D/B via C API |
| Safe ZIP extraction (miniz 3.0.2) | D `src/packages/` | `bbf_pkg.h` | D, update helper |
| Trust store, signature policy, manifests | D `src/packages/` | `bbf_pkg.h` | A (native entry verify), B (view) |
| Settings/theme persistence | C `src/storage/` implements; schema/keys co-owned with B through A | `bbf_settings.h` | B, A |
| Route registry and capability view model | B `src/ui/` implements | `bbf_ui.h` | A (composition) |

## Cross-owner edits recorded at Phase 02 closure (2026-12-09)

- A edited the B-owned `src/ui/bb_services.c/.h`, `bb_shell_packages.c`, `bb_shell.c`, `bb_shell_priv.h`, `bb_shell_stub.c`, `bbf_ui.c`, `bb_ui_state.c` and the i18n keys. These were minimal REQ-9 wiring edits under the owner's final-composition assignment, reviewed by E (G3_FINAL_ACCEPTANCE §3, §5).
- A applied the coupled token pins in the same commit as the owner revision PH02-DEC-026: B-owned `src/ui/tools/bb_ui_gen.py` (`EXPECTED_TOKEN_REVISION`) and `tests/ui/test_ui_tokens.c` (revision string), and E-owned `docs/development/phase02/agents/E-QA/tools/g0_baseline_check.py` (new frozen hash; the historical `main@dc5f729` hash kept). These are exactly the lines G3_FINAL_ACCEPTANCE §9 named, and no other change was made to those owners' files.
- The QA-owned `tests/acceptance/qa_cr002.c`, `qa_g3.c` and `docs/development/phase02/qa/G3_FINAL_ACCEPTANCE.md` entered through QA PR #29, with E's authored history preserved by a merge commit. A did not edit them.

