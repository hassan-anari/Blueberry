# D-PACKAGES handoff — package manager, trust, distribution and update

| Field | Value |
|---|---|
| Branch / PR | `phase02/packages` → Draft PR #16 to `phase02/integration` (not merged) |
| Baseline | `phase02/integration@389e203ed8a3635651739eafe5afedc3a0745a88` (contains A1 `e3de6c7` via merge `f7d700e` and E-QA PR #12; G0 `0b49942` is an ancestor) |
| Contract | v1.0.0 headers at the baseline; `include/bbf/**` unchanged by D |
| Status | **D1 CANDIDATE** (package manager + update manager implemented and tested with fixtures); release gates open |
| Last verified remote SHA | recorded in the PR body/comment (this file is committed inside that SHA) |

## Owned paths touched
`src/packages/**`, `src/update/**`, `tests/packages/**`, `packaging/manifests/**`, this file. No A/B/C/E path edited.
`src/update/*.c` is compiled into D's own targets from `src/packages/CMakeLists.txt` (root CMake not edited).

## What is real vs fixture
| Area | State |
|---|---|
| Manifest schema v1, strict SemVer gate (F-08, D-local validator; ordering via shared `bbf_version_*`) | implemented, tested |
| Trust: compiled-in EMPTY production roots, runtime insertion forbidden, test keys only in `bb_packages_testtrust`, separate native/data/catalog/update permissions, domain separation, rotation windows, revocation, multi-sig | implemented, tested (F-04) |
| Safe ZIP extraction (miniz 3.0.2 target), traversal/absolute/drive/device/ADS/symlink/reparse attr/case dup/bomb/limits/executable-in-data | implemented, tested + E's 13 hostile archives PASS |
| Catalogue: signed, serial anti-replay, expiry, revocations, offline cache | implemented, tested |
| Resolution: closure, dedupe, cycle/missing/conflict/incompatible/downgrade, incremental size | implemented, tested |
| Install/import/remove/rollback/verify/pin/native entry, journal + crash recovery, disk preflight, cancel, no partial activation | implemented, tested (incl. crash injection at 5 points) |
| Registry persistence | **interim** JSON + atomic writes behind a seam (no second DB; PH02-DEC-011 open) — REQ D-03 |
| Network | only through A's URL policy + an injected `bbf_transport`; **production has no transport accessor → BBF_E_UNAVAILABLE** — REQ D-01. All network results are loopback FIXTURE results |
| Core update manager (GitHub Releases discovery, signed update manifest, staging, job deferral, trial boot, health, rollback + data restore, last-known-good) | implemented against FIXTURE releases; **real EXE/DLL replacement, restart helper, Authenticode, live GitHub: BLOCKED/NOT RUN** — REQ D-08 |
| Production trust | fail-closed; signing authority undecided (PH02-DEC-009) |

## Tests (label `packages`)
| Test | Links | Cases |
|---|---|---|
| `test_pkg_production` | production `bb_packages` via `bbf_app` | 13 |
| `test_pkg_schema` | test-trust lib | 73 |
| `test_pkg_trust` | test-trust lib | 33 |
| `test_pkg_lifecycle` | test-trust lib + loopback transport | 119 |
| `test_pkg_recovery` | test-trust lib, child processes killed via `BBF_CRASH_AT` | 34 |
| `test_pkg_fuzz` | test-trust lib, deterministic mutation (3000 manifests, 3000 envelopes, 400 archives) | 442 |
| `test_upd_update` | test-trust lib + fixture releases | 51 |

Commands: `cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DBB_FETCH_DEPS=ON -DBB_FAULT_INJECTION=ON &&
cmake --build build && ctest --test-dir build -L packages --output-on-failure`. Also run locally: Release `-O3`,
ASan+UBSan+LSan (all D tests clean), mingw-w64 cross-compile (clean). E's `qa_packages`: 30 PASS / 0 FAIL /
PKG-10 OPEN / PKG-11 BLOCKED (E's suite still marks the signed lifecycle as pending; D's own suites cover it).

Windows CI: see PR for the run on the exact head. On `3e9ede5`, run 47974202067 (debug-asserts, windows-2025,
locked MSYS2 UCRT64): every D test PASS; the job fails only on A-owned `tests/contract/test_stubs.c` (REQ D-06); the
release matrix leg was cancelled by fail-fast.

## Requests (owner decides; D did not edit other owners' paths)
- **REQ D-01 (A)** public transport accessor/calls for D (e.g. `bbf_net_get_small` / `bbf_net_download` using the
  registered transport) + response headers/status (ETag, rate-limit reset). Until then D uses the private
  `bbf_pkg__set_transport` seam; production fetch returns `BBF_E_UNAVAILABLE`.
- **REQ D-02 (A)** public streaming file API (UTF-8 open/write/close) and `bbf_path_is_link`; extraction currently
  reads the archive into memory (capped at `max_total_bytes + 1 MiB`) and writes each entry atomically.
- **REQ D-03 (C via A)** published storage extension (C PR #15 `bb_storage_ext.h`, CR-C-01): package pins, GC guard,
  backup/restore for update migration rollback, and a C-owned package-registry migration; D consumes none of C's
  private headers today.
- **REQ D-04 (A)** `bbf_path_is_local` (GetDriveTypeW / UNC) for F-09; D refuses UNC/device/URL forms lexically,
  mapped network drive letters are **BLOCKED**.
- **REQ D-05 (A)** contract API to obtain the host trust gate from a package manager (D provides
  `bbf_pkg__trust_gate`), and composition-root wiring in `src/app`.
- **REQ D-06 (A)** update `tests/contract/test_stubs.c` lines 67/71: they assert the G0 package stub
  (`bbf_pkg_open` NOT_IMPLEMENTED, `bbf_path_component_safe` always 0) and now fail by design.
- **REQ D-07 (A)** public `bbf_update.h` contract (D's interface is private `src/update/bbu_update.h`).
- **REQ D-08 (A)** launcher / restart helper and Windows evidence for versioned activation of EXE/DLL; D provides
  `bbu_boot_select`, `bbu_health_ok/failed`.
- **F-08 (A)** shared lenient SemVer correction (D refuses non-canonical input before comparison).
- **E** extend `qa_packages` PKG-10/PKG-11 against this schema and the test-trust library.

## Release decisions still open
Signing authority/custody, Authenticode, release asset names (proposal in `packaging/manifests/update-manifest.v1.md`),
cadence/channel policy, physical upgrade on clean Windows, interrupted real network/disk recovery (Phase 09).

## Next action
Owner review of PR #16; resolve REQ D-01/D-03/D-06 to integrate; then rerun Windows CI on the integration candidate.
