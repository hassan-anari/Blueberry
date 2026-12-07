# Phase 02 — build and CI

A-owned. Authoritative build definition: root `CMakeLists.txt`, `cmake/`, `.github/workflows/phase02-build.yml`.

## Local cheap build (any host with CMake >= 3.24, Ninja, a C99 compiler)

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release        # BB_FETCH_DEPS=OFF: no downloads at G0
cmake --build build
ctest --test-dir build --output-on-failure -LE heavy             # labels: contract core ui storage packages acceptance heavy
./build/stage/Blueberry/blueberry --version
./build/stage/Blueberry/blueberry --status                       # every service with its real status
```

Run one owner's suite: `ctest --test-dir build -L storage`. A non-Windows host is a cheap contract check only; it is
never evidence for a Windows result.

Windows (MSYS2 UCRT64 shell), same as CI:

```sh
pacman -S --needed mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_EXE_LINKER_FLAGS=-static
cmake --build build && ctest --test-dir build --output-on-failure -LE heavy
```

## Targets (contract v1.0.0)

See `INTEGRATION_PLAN.md` → Build targets. Owners add sources inside their own directory `CMakeLists.txt`; new
top-level targets or link-interface changes go through A.

## CI design (`phase02-build.yml`)

| Aspect | Rule |
|---|---|
| Runner / toolchain | `windows-2025`, MSYS2 UCRT64 GCC, CMake, Ninja; versions recorded in `evidence/toolchain.txt` (PH02-DEC-010) |
| Actions | pinned by full commit SHA (checkout v4.2.2, setup-msys2 v2.34.0, upload-artifact v4.6.2) |
| Triggers | push to `phase02/**` and PRs to `phase02/integration`, path-filtered to build inputs; `workflow_dispatch` with `ref` (exact head) and `heavy` |
| Concurrency | one group per event+ref, superseded runs of the same ref cancelled |
| Fail fast | configure → build → tests → smoke → imports → package; any failing step fails the job; tests cannot pass with fewer than 8 cases |
| Heavy tests | separate `heavy` job, dispatch only; G0 has none (NOT RUN) |
| Artifact | `blueberry-ph02-g0-win64-<sha12>` = engineering ZIP + `evidence/` (toolchain, configure/build/ctest logs, JUnit, smoke, imports, `SHA256SUMS.txt`, `size_inventory.json`), 30-day retention, unsigned |
| Secrets | none; `permissions: contents: read` |
| Required checks | none configured (owner decision); gate evidence cites the exact run URL |
| Dependencies | `BB_FETCH_DEPS=OFF` at G0; later the download cache is keyed by toolchain + `cmake/BBDepsLock.cmake` hash |

E can run the same commands independently or dispatch the workflow on an exact SHA (`ref` input).
