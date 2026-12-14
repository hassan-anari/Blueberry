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
- Windows CI evidence: see PH03-A02 section below (exact heads, all three configs green).
- Integration obligations: B grant migration in `bb_shell_packages.c`; C outbox/reconcile consumption; contract
  version 1.4.0 with F (validate.py) and E (qa_cr003); E independent QA.
- PH03-CR-002 interop preparation (doc only; nothing enabled before N-12 acceptance).

## PH03-A02 — targeted Core QA remediation (QA-PH03-01, QA-PH03-02) — status READY-FOR-DELTA-REVIEW
Inputs: candidate `d39267b3ac8f8039598fc47ca212c729f497ec14` (verified as remote HEAD before work); independent QA PR #37
`phase03/qa-core` `d61a5dfe17d64f3ab81bb477466fc09afe4516dd` (report `docs/development/phase03/qa/PH03_CORE_REVIEW.md`);
QA Windows run [48235148780](https://github.com/hassan-anari/Blueberry/actions/runs/48235148780) (RF-01, ORG-07, ORG-08 FAIL).

### Changes (only `src/net/bbf_api.c` and A-CORE tests; no header, contract, backend, CI or QA-owned file changed)
- **R-1 / QA-PH03-01 (High) — resolved.** `refresh_tokens()`: immediately after the single-flight wait loop, still under
  `a->mu` and before `a->refreshing = 1`, a cancelled request (`r->cancel` set, client not closing) unlocks and returns
  `BBF_CANCELLED`. It never claims refresh ownership, never re-presents the refresh token and never touches
  `refreshing`/tokens, so the in-flight owner rotates once and wakes the remaining waiters as before. Shutdown
  (`closing`) keeps its existing outcome (checked first, unchanged path). `run_json()`: on `BBF_CANCELLED` from the refresh
  the request ends `BBF_CANCELLED` with `stop_reason=cancelled` (no replay). Refresh failure, session_revoked/reuse
  handling, rotation and replay rules unchanged.
- **R-2 / QA-PH03-02 (Low) — resolved.** `origin_ok()` now parses the authority canonically: host = lowercase
  `[a-z0-9.-]` label run (no leading/trailing `.`/`-`) or a bracketed IPv6 literal, then optionally `:port` (decimal
  1..65535, no leading zero, ≤5 digits) and nothing else. Plaintext `http://` is accepted only when the host is exactly
  `127.0.0.1`, `localhost` or `[::1]`. Applies to `api_origin` and every storage origin. `bbf_net_url_policy`, HTTPS
  requirements, storage-origin matching and credential isolation are unchanged (stricter only).
- Tests: `tests/net/test_api_transport.c` cancelled-waiter case (owner + waiter, refresh delayed 1.2 s, waiter cancelled
  while waiting: waiter `BBF_CANCELLED` < 0.6 s, owner `BBF_OK`, refresh calls = 1, no overlapping refresh, still signed
  in, rotated token keeps serving; marker `refresh_cancel_waiter=`); new `tests/net/test_api_origin.c` (12 valid loopback/
  https origins accepted incl. ports; 51 refused incl. ORG-07 `http://127.0.0.1.evil.invalid`, ORG-08
  `http://localhost.evil.invalid:8080`, other suffixes, userinfo, paths, empty/zero/leading-zero/out-of-range/non-numeric/
  double ports, malformed IPv6; storage origins; marker `api_origin=checked`).

### Commits (`phase03/core`, fast-forward, no force)
- `330b059b18ee1e38725686b89a823de90aca95b5` source fix (R-1, R-2) [skip ci, pushed before CI]
- `1cd0c21218e4975ba307707659efa5d52e100d3b` regression tests — **final executable source revision**
- this HANDOFF update: docs-only [skip ci]; final remote SHA in the PR #36 checkpoint comment.

### Validation ref (temporary, isolated, not for merge)
`validation/ph03-a02-core-qa` = `3e30a8395a222a20cc8f2a514a5b5f9d073b60e3`: parent `1cd0c21` + exactly the QA-only files
from `d61a5df` (`tests/acceptance/qa_ph03_core.c`, `tests/acceptance/CMakeLists.txt`,
`docs/development/phase03/qa/PH03_CORE_REVIEW.md`, `docs/development/phase03/agents/E-QA/HANDOFF.md`), byte-identical
(`git diff d61a5df 3e30a83 -- <those paths>` is empty). QA assertions not modified. PR #37/#38 and their branches untouched.

### Results (Windows x64, windows-2025, locked MinGW-w64 UCRT64, backend=winhttp)
| Run | Source | release | debug-asserts | stubs |
|---|---|---|---|---|
| [48237777749](https://github.com/hassan-anari/Blueberry/actions/runs/48237777749) dispatch, validation ref | `3e30a83` | [PASS 105/105](https://github.com/hassan-anari/Blueberry/actions/runs/48237777749/job/148077054120) | [PASS 105/105](https://github.com/hassan-anari/Blueberry/actions/runs/48237777749/job/148077055791) | [PASS 59/59](https://github.com/hassan-anari/Blueberry/actions/runs/48237777749/job/148077053707) |
| [48237707173](https://github.com/hassan-anari/Blueberry/actions/runs/48237707173) PR #36 (merge ref `9873f3d`) | `1cd0c21` | [PASS 104/104](https://github.com/hassan-anari/Blueberry/actions/runs/48237707173/job/148076826459) | [PASS 104/104](https://github.com/hassan-anari/Blueberry/actions/runs/48237707173/job/148076827269) | [PASS 58/58](https://github.com/hassan-anari/Blueberry/actions/runs/48237707173/job/148076825892) |
| [48237708057](https://github.com/hassan-anari/Blueberry/actions/runs/48237708057) contracts-v1 (PR) | `1cd0c21` | PASS | | |

- Independent suite, all three configs: `QA-SUMMARY suite=ph03_core pass=63 fail=0 blocked=0 open=0
  unavailable_by_config=0 verdict=PASS`; RF-01 PASS (`qa_refresh_cancel_waiter calls=1 reuse=0 r1=BBF_OK r2=BBF_CANCELLED
  signed_in=1`); ORG-07 PASS, ORG-08 PASS (BBF_E_ARG).
- A-CORE: `test_api_transport` 591/0, `refresh_single_flight=5/5 calls=1`, `refresh_cancel_waiter=checked calls=1
  max_concurrent=1 waiter=BBF_CANCELLED` (cancel latency 0.006–0.016 s); `test_api_origin` 68/0; all PH03 marker gates held.
  Phase 02 E suites cr002 126/0 and cr003 17/0 PASS. Contract 1.3.0 unchanged (`header_contract=1.3.0`).
- Artifacts (Actions digests): validation `blueberry-ph03-win64-3e30a8395a22` (id 16252729507)
  `sha256:72caccb1ae48d1b525afe31b9f6f191969f55a7700872b2469da7daa1bfbc1b9`; PR `blueberry-ph03-win64-9873f3d25e38`
  (id 16253248530) `sha256:4277e2b044117c48b6201b2c54e466b8f205c489d663f78ecf491e2ee2850484`. Unsigned, NOT A RELEASE.
- Local: Linux aarch64 clang (zig cc) compile of the full tree incl. QA suite: PASS, no warnings in changed files
  (BB_WERROR=OFF locally only because clang flags an unused variable in the unmodified QA file; MinGW GCC builds it with
  -Werror). Local execution NOT RUN (sandbox toolchain traps on every pre-existing test as well). No Linux-only claim.
- Publication note: pushes were made through the GitHub git-data REST API (blobs/trees/commits + non-forced ref update)
  because HTTPS git push was not available in the agent sandbox; history is linear on `d39267b`.

### Remaining integration obligations (unchanged by this task; see PH03_CORE_REVIEW §5)
B per-action grant migration in `bb_shell_packages.c` (N-11 for the UI) and `bbf_api_poll`/recovery-driver composition;
C outbox consumption of `bbf_api_reconcile_decide`; A+F+E contract 1.3.0 → 1.4.0 in one commit; N-12 single pm owner
(D+A); PH03-CR-002 preparation only. The temporary `validation/ph03-a02-core-qa` ref may be deleted after delta review.

### Next action
Independent delta review of `d39267b..1cd0c21` (plus this docs commit) by E-QA. PR #36 stays Draft and unmerged.

## PH03-INT01 integration update (2026-12-09)
Owner decisions OD-1/4/6/8/9 adopted into 1.4.0 on `phase03/integration-candidate` (PR #55). A-owned additions:
`include/bbf/bbf_storage_sync.h` (header), `bbf_ui.h` context ops + singleton note, `bbf_app_packages_resume`, and the
composition online services `src/app/bbf_app_online.{h,c}` (bbf_api client, sync engine, scope stream recovery,
verified export, Job Center trackers) with the desktop-to-backend E2E `tests/e2e` (workflow `phase03-e2e`). Open:
OD-10 (UI entry points for link/sync now/live/export), O-OD2. See `../integration/HANDOFF.md`.
