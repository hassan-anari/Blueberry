# A-CORE — Phase 03 handoff

| Field | Value |
|---|---|
| Baseline | `001b5419ecad1b202c7d56b09a9263e18f31ed44` (main, verified unchanged before branching) |
| Integration | `phase03/integration` — bootstrap `178aa2e8308133d7a8e6744cf7b5ea80e3d61366`, CI `823c40a62c5a132a29c6cbaee1296cb4587d6d27`; umbrella Draft PR #31 → `main` |
| Working | `phase03/core` — Draft PR #36 → `phase03/integration` |
| Last verified remote SHA | in the latest `[PH03][A][CP-NN]` PR comment (a commit cannot embed its own SHA) |

## Done (this branch)
- N-11 grants (`bbf_net.h`, `src/platform/bbf_net.c`), N-7 revoke-first shutdown (`src/app/bbf_app.c`).
- PH03-CR-001 `include/bbf/bbf_api.h` + `src/net/*` (client, SSE, recovery, reconcile, credentials, JSON).
- Backend seam extension (WinHTTP + fixture backend) without changing Phase 02 package behaviour.
- Tests `tests/net/*` (label `net`), vectors `tests/net/vectors/reconcile_v1.json` (`tools/ci/gen_reconcile_vectors.py`).
- CI `phase03-build.yml` with PH03 markers. CR record `docs/development/phase03/contracts/PH03-CR-001.md`.

## Local commands (Linux, fixture backend; never a Windows PASS)
```
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DBB_FETCH_DEPS=ON -DBB_WERROR=ON && cmake --build build -j8
ctest --test-dir build -L net --output-on-failure
# sanitizers
cmake -S . -B asan -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCMAKE_C_FLAGS="-fsanitize=address,undefined" -DCMAKE_EXE_LINKER_FLAGS="-fsanitize=address,undefined"
# vectors (contract toolchain venv): python tools/ci/gen_reconcile_vectors.py
```
Results: Linux gcc 14 debug: all `net` tests PASS; ASan/UBSan (leaks on): PASS. mingw-w64 cross-compile of the full
tree: PASS (compile only). Windows runtime: see CI links in the PR checkpoint comments.

## Open / next
- Windows CI evidence for the exact head (phase03-build release/debug-asserts/stubs) and the engineering ZIP.
- Integration obligations: B grant migration in `bb_shell_packages.c`; C outbox/reconcile consumption; contract
  version 1.4.0 with F (validate.py) and E (qa_cr003); E independent QA.
- PH03-CR-002 interop preparation (doc only; nothing enabled before N-12 acceptance).
