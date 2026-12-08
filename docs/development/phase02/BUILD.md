# Phase 02 — build and CI

A-owned. Authoritative build definition: root `CMakeLists.txt`, `cmake/`, `.github/workflows/phase02-build.yml`.

## Local cheap build (any host with CMake >= 3.24, Ninja, a C99 compiler)

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DBB_FETCH_DEPS=ON   # verified pinned deps (OFF: no downloads, Ed25519 NOT_IMPLEMENTED)
cmake --build build
ctest --test-dir build --output-on-failure -LE heavy             # labels: contract core ui storage packages acceptance heavy
./build/stage/Blueberry/blueberry --version
./build/stage/Blueberry/blueberry --status                       # every service with its real status
```

Run one owner's suite: `ctest --test-dir build -L storage`. A non-Windows host is a cheap contract check only; it is
never evidence for a Windows result.

Windows (MSYS2 UCRT64 shell), same as CI:

```sh
bash tools/ci/msys2_install_locked.sh tools/ci/msys2-ucrt64.lock ~/msys2-pkg-cache   # exact locked toolchain (PF-03)
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DBB_FETCH_DEPS=ON -DCMAKE_EXE_LINKER_FLAGS=-static
cmake --build build && ctest --test-dir build --output-on-failure -LE heavy
```

## Targets (contract v1.0.0)

See `INTEGRATION_PLAN.md` → Build targets. Owners add sources inside their own directory `CMakeLists.txt`; new
top-level targets or link-interface changes go through A.

## CI design (`phase02-build.yml`)

| Aspect | Rule |
|---|---|
| Runner / toolchain | `windows-2025`; MSYS2 base = setup-msys2 v2.34.0's pinned installer 2026-11-20 (SHA-256 `4f6dadfd…5897` verified by the action), `update: false`, full `pacman -Q` recorded with its hash (F-10); UCRT64 toolchain installed **only** from `tools/ci/msys2-ucrt64.lock` (58 packages, SHA-256 + size verified, installed versions must equal the lock; GCC 16.2.0-7, CMake 4.5.1, Ninja 1.13.2, Python 3.14.10) (PH02-DEC-010, PF-03) |
| Actions | pinned by full commit SHA (checkout v4.2.2, setup-msys2 v2.34.0, cache v4.2.3, upload-artifact v4.6.2) |
| Configurations | `release` (Release, `BB_FETCH_DEPS=ON`, real implementations present in the tree, artifact), `debug-asserts` (Debug, deps, `BB_ASSERTS`, `BB_FAULT_INJECTION`; must print `asserts=on`, `fault_injection=on` — F-03), `stubs` (Release, `BB_FETCH_DEPS=OFF`: explicit stub-only configuration, `config real_storage=0 real_packages=0 real_ui=0`, `qa_crypto` excluded pending E-REQ-A2-01). `stage/Blueberry/BUILD_CONFIG.txt` records which owner implementations are compiled |
| Triggers | push to `phase02/**` and PRs to `phase02/integration`, path-filtered to build inputs; `workflow_dispatch` with `ref` (exact head) and `heavy` |
| Concurrency | one group per event+ref, superseded runs of the same ref cancelled |
| Fail fast | configure → build (F-07 compile-time ABI asserts) → tests (full output in the console and `evidence/ctest.log`, failing tests listed as `::error::` — F-11) → [heavy] → smoke (native UI self-test when `ui_native=1`, else exit 3) → imports (system + GUI allow-list) → package (exe, `BUILD_CONFIG.txt`, `licenses/`); per-config minimum test counts; Ed25519 marker required with deps |
| Heavy tests | `workflow_dispatch` with `heavy=true` runs CTest label `heavy` (lifecycle soak) in both configs; otherwise NOT RUN |
| Artifact | `blueberry-ph02-win64-<sha12>` = engineering ZIP + `evidence/` (toolchain, configure/build/ctest logs, JUnit, smoke, imports, `SHA256SUMS.txt`, `size_inventory.json`), 30-day retention, unsigned |
| Secrets | none; `permissions: contents: read` |
| Required checks | none configured (owner decision); gate evidence cites the exact run URL |
| Dependencies | `BB_FETCH_DEPS=ON` since A1: SHA-256-verified downloads from `cmake/BBDepsLock.cmake`, cached by lock hash; targets `bb_dep_monocypher` (core), `bb_dep_sqlite3` + `bb_dep_cjson` (C), `bb_dep_miniz` + `bb_dep_cjson` (D) in `cmake/BBDeps.cmake`. Consumers link targets; option changes via PH02-CR to A |

E can run the same commands independently or dispatch the workflow on an exact SHA (`ref` input).
