# E-QA focused acceptance: Storage PR #15, Packages PR #16, combined real registry

Date: 2026-12-08 (Asia/Tehran, UTC+03:30). Reviewer: E-QA (independent). QA-owned paths only; no production source
changed, no assertion weakened, no merge, no main/integration change, no release, no P0 waiver, no Phase 03.

## Candidates (exact)
| Item | SHA |
|---|---|
| Accepted integration baseline | `2baa1ed8a1442c7c09d9f95ecce8c192dbd9e091` (`phase02/qa` fast-forwarded to it) |
| Storage PR #15 head | `d0d3ac69872003d6c892066b87ba9328a2415fc6` (code identical to `494667cdd65a0bb6087dafffa6734d5d9a8487f5`; head adds HANDOFF only) |
| Packages PR #16 head | `d2748c020ecd9f00cb24a3fad955baa8029c66bd` (code identical to `893b80ece7b9f7d21e8e795c3751007f2e4db2ca`; head adds HANDOFF only) |
| Storage heavy CI (C) | 48118249215 on `494667c`: success, release/debug-asserts/stubs |
| Packages heavy CI (D) | 48115917902 on `893b80e`: failure at the DLL import gate only (WINHTTP.dll) |
| Combined review candidate R12e (review only, NOT for merge) | `60a1ef121b4a8898df824ca4d2bf757dd1a0a4f6`, parents `d0d3ac6`, `d2748c0`, `88cc7fa` |
| Combined tree without QA changes R12a | `2b14c5907532a02fbf6fc922329754fe8669ddbe` (tests/acceptance = integration `2baa1ed`) |
| E evidence run (final) | 48151536628 on R12e: release 147779684222, debug-asserts 147779683535, stubs 147779684104 |

**Reproducing the combined candidate.** C and D changed disjoint owned paths since `2baa1ed` (C: `src/storage`,
`tests/storage`, C docs; D: `src/packages`, `src/update`, `tests/packages`, `packaging/manifests`, D docs). A normal
`git merge` of `d2748c0` into `d0d3ac6` has no conflicts and gives tree `9b756ac6febe453537882a7947b23a7243d43e98`,
identical to R12a's tree. R12e = R12a outside `tests/acceptance` (verified by `git diff`), plus `tests/acceptance` from
`phase02/qa@88cc7fa`.

**Backend selection.** In R12e CMake prints `D-PACKAGES: registry backend = pkgreg (packages.db via bbf_pkgreg)` in both
real configurations and `interim-json` in stubs. At run time RR-00 confirms `"registry_backend":"pkgreg"`, RR-01c confirms
`packages.db` exists and holds the imported document, and RR-03 confirms `registry.json` is never written. The executable
links C's real `bb_stg_pkgreg.c`, not `tests/packages/pkgreg_fixture.c` (that fixture is linked only by `test_reg_pkgreg`).

## 1. Storage implementation verdict: **GO (Windows x64, real + stub), with recorded conditions**
| Area | Result | Evidence |
|---|---|---|
| CR-C-05 shim removal | PASS. `lp_*`, `BB_STG_LONG`, the sha256 BUSY re-mapping are gone; only private helpers with no contract equivalent keep `GetFullPathNameW` + `\\?\` at 240+ units; SQLite keeps its `win32-longpath` VFS (not a duplicate shim) | source review `bb_stg_fs.c`; `test_storage_winpaths`; `sharing_violation=checked` |
| F-34 orphan cleanup incl. live writers | PASS. Removed only if the writer pid is gone; live, access-denied, reused and own-pid temps kept (own after 1 h); legacy `.tmp`/`.bbtmp` only after 10 min | `settings_orphan_temps`, `settings_live_writer_race=checked`; qa_settings 13/0 |
| F-37 bounded retry | PASS. At most 21 attempts, 25 ms apart (about 0.5 s), on BUSY only; each attempt is a full platform atomic write | `bb_stg_write_file_atomic`; the 300 vs 300 race passes in release + debug-asserts |
| CAS, durable commits, journal, fences | PASS | `test_storage_pkgreg` (`registry_cas_processes=checked`), RR-03/04/10/12 |
| Workspace enumeration, fail-closed count | PASS | `workspace_set_fail_closed=checked`; RR-06 (pinned → BUSY), RR-07 (missing recorded DB → BUSY, nothing deleted) |
| Cross-process locking | PASS | qa_storage_mp 7/0; RR-17a (restore with another handle open → BUSY) |
| Backup, restore, registry incarnation | PASS | `registry_backup_restore`; RR-12, RR-16, RR-17 |
| Workspace schema 3, pin-state reconciliation | PASS | `test_storage_migrate` v1→v3; RR-16 (restored pin: unreleased, `state":"restored"`) |
| Stub configuration | PASS (all `bbf_pkgreg` NOT_IMPLEMENTED, `fenced` < 0) | `test_storage_seed`; stubs leg 39/39 |
| Accepted QA suites | qa_storage 34/0, qa_settings 13/0, qa_storage_mp 7/0 | R12e release + debug-asserts |

Conditions: CR-C-06 stays OPEN (contract). F-37 platform fix (`FILE_SHARE_DELETE` in A's reader) recommended; storage's
retry is a bounded workaround. F-34 header text (`bbf_platform.h:48`) is still A's. In release, the injected disk-full cases
for settings/restore are NOT RUN (fault injection is compiled out); they run in debug-asserts.

**Linux observations (relevance to the accepted Windows scope).**
- A's `test_file` hard-link APPEND failure in C's Linux sandbox: NOT REPRODUCED by E. E's sandbox (FUSE) gives correct link
  counts (2 → 1 after unlink). E's local zig build of `test_file` stops with SIGILL before printing anything. That is a
  toolchain artifact, not evidence. On Windows, `file_hardlink=checked` and the qa_cr002 FL-11/NF/AW cases PASS in every
  real-config run. **No effect on the Windows scope; POSIX hard-link behaviour on C's filesystem stays unverified.**
- Intermittent parallel reopen after the killed restore (`test_storage_ext`, one `-j8` Linux run): not seen in any
  Windows run (C 48118249215; E R12a–R12e, release + debug-asserts). Treated as an unexplained Linux-only observation.
  The diagnostic C added stays; it is not closed.

## 2. Packages independent implementation verdict: **CONDITIONAL GO on its own tree (interim-json); NOT acceptable as the production configuration**
- On D's own tree (`893b80e`, run 48115917902), every D suite and qa_packages 33/0, qa_packages_signed 19/0,
  pkg_isolation, cr002 126/0, soak PASS. The job fails only at the DLL import gate (below).
- **F-38 (P1, D; depends on A REQ D-09). NEW.** In the only configuration that ships after DEC-011 (pkgreg, with real
  storage), D's own suites FAIL on Windows in both real configs: `test_pkg_lifecycle` 125/2 (`:247` remove, `:401`
  closure-failure rollback leaves the dependency installed), `test_pkg_recovery` 30/4 (`:134`–`:139`, crash child never
  reaches `pkg.remove.committed`), `test_upd_update` 63/11 (`:278`–`:284` rollback restore, `:385`–`:387`/`:420`
  last-known-good recovery, `:405`–`:411` GC). Partly established cause: with no public reference binding (REQ D-09), the
  pkgreg build refuses every removal (`BBF_E_UNAVAILABLE`, RR-05). That explains the removal, rollback-of-dependency,
  recovery and GC failures. The cause of the updater restore/recovery failures (`:278`–`:287`, `:385`–`:387`, `:420`) is
  **not established**. D's suites were only ever run in the interim configuration. Owner: D (adapt and verify the
  pkgreg configuration) plus A (D-09).
- **F-39 (P2, D). NEW.** After a packages.db restore, deep verification runs inside `bbf_pkg_open`, before any trust key
  is available. In RR-17 the untouched `qa.keep@1.0.0` was marked broken, as were all other versions, and stays broken.
  In production, the outcome depends on compiled roots (empty under DEC-009). Fail-closed, but D11-7 cannot tell good
  versions from bad. Fix in D (verify after trust is configured, or defer the marking).
- Observation (by design, recorded): after an external packages.db commit, D's next change fails with CONFLICT
  ("registry changed (rev 17, expected 16)"), leaves nothing behind and needs a reopen (RR-04/04b PASS).
- **DLL import gate (REQ D-11, A).** `blueberry.exe` imports `WINHTTP.dll` because D's production code now calls
  `bbf_net_*`. This is the accepted CR-002 backend, but the workflow allow-list (A) does not list it. The failure stays
  **visible and unresolved** until A's approved workflow correction lands. E has not edited the workflow. In R12e the
  real jobs stop at CTest (F-38), so the gate and heavy soak are **NOT RUN** on the combined candidate. The stubs leg
  passes the gate, because the stub build does not reference WinHTTP.

## 3. Combined real-registry integration verdict: **NO-GO**
Required shared interfaces are missing: REQ D-09 (public reference binding), REQ D-10 (public reconciliation and
registry-restore entries), and CR-C-06 (`bbf_pin_add_observed` or an installed-set check). Also F-38. The E suite uses
D-internal hooks only where those interfaces are missing, and labels each such call INTERNAL.

`qa_registry_real` on R12e (release and debug-asserts, identical): **24 PASS / 0 FAIL / 1 OPEN** (verdict BLOCKED, CTest Skipped)
| ID | D11 | Result |
|---|---|---|
| RR-00 | backend | PASS: pkgreg selected |
| RR-01a/b/c | legacy | PASS: unreadable legacy journal → FORMAT (never discarded); real storage refuses import while the legacy journal is open (STATE); journal recovered, interrupted install rolled back, registry.json imported |
| RR-02 | D11-8 | PASS: a later registry.json is never re-imported; divergence reported |
| RR-03/03b | D11-3 | PASS: commits to packages.db only; journal/fences empty; backup through storage (INTERNAL) |
| RR-04/04b | CAS | PASS: stale CAS → CONFLICT; nothing partial; reopen commits |
| RR-05/05b | D11-1 | PASS: no provider → UNAVAILABLE, nothing deleted; provider bound via INTERNAL hook |
| RR-06 | D11-1 | PASS: referenced → BUSY, files kept, fence reverted |
| RR-07 | D11-1 | PASS: inaccessible recorded workspace → BUSY, nothing deleted |
| RR-08 | D11-4 | PASS: durable fence-then-count removal; fence retired |
| **CR-C-06** | D11-2 | **OPEN: REPRODUCED.** A pin of a version fully removed before the call returns `BBF_OK` |
| RR-09 | D11-9 | PASS: INTERNAL reconciliation lists that pin as `not_installed` |
| RR-10 | D11-4 | PASS: partial delete keeps fence + `removing:committed` |
| RR-11 | D11-5 | PASS: fenced version → reinstall STATE, pin STATE |
| RR-12 | D11-7 | PASS: registry restore refused while a removal is open (STATE) |
| RR-13 | D11-4 | PASS: recovery at open completes R4 |
| RR-14 | D11-2 | PASS: pin between R1 and R2 → STATE, removal proceeds, no verified pin left |
| RR-15 | D11-2 | PASS: racing pinner vs removal: no verified unreleased pin to the removed version (weak race: 3–4 pins won per run) |
| RR-16 | D11-6 | PASS: workspace restore → pin `restored`, still counted |
| RR-17a/b | D11-7 | PASS: restore exclusive (BUSY); modified version never active, listed broken. RR-17c observation → F-39 |

**CR-C-06 vs. the interleavings C fixed.** Fixed and verified on real storage: a fence present at P0 (RR-11), a fence set
between P0 and P2 / between R1 and R2 (RR-14, RR-15, C `pin_interleavings`), and a registry restored mid-pin (C). Still open:
a version whose R4 already retired the fence before `bbf_pin_add` starts. Storage cannot see the caller's registry
observation, so the pin succeeds and is stale (detected only by reconciliation, D11-9). This needs the new shared
contract (CR-C-06 / D's installed-set proposal), which is under separate development. **Not closed.**

## 4. Remaining contract dependencies
REQ D-09 (A): public reference binding. REQ D-10 (A): public `reconcile_pins` / registry restore / pm-less resume.
CR-C-06 (A+C): observed-rev or installed-set pin check. REQ D-11 (A): WINHTTP in the import allow-list. CR-C-06's additive
`bbf_pin_list_json` keys (A documents them). F-37 (A): reader `FILE_SHARE_DELETE`. F-34 (A): header text. TD-F32/F-33:
unchanged, pre-release.

## 5. Confirmed new findings
F-38 (P1, D + A/D-09) and F-39 (P2, D), above. No new storage defect.

## 6. Fixture-only evidence (not real-registry acceptance)
D `test_reg_pkgreg` 62 (fixture `bbf_pkgreg`; still links and passes in the combined tree). D update/activation: fixture
releases, no process restart. All package signing in E suites uses test-* keys in the test-trust library. Network:
loopback HTTP only.

## 7. BLOCKED / NOT RUN
- NOT RUN on R12e: DLL import gate and heavy soak in the real configs (CTest failed first, F-38).
- NOT RUN: live network/TLS/GitHub, live revocation, ONLINE_ONLY/CLOUD_PROVIDER, PW-03 (elevated), TD-F32 junction race,
  launcher restart, signed distribution.
- NOT RUN in release: injected disk-full cases for settings/restore (in debug-asserts only).
- BLOCKED (stubs, by design): qa_storage, qa_settings, qa_storage_mp, qa_packages, qa_crypto (UNAVAILABLE-BY-CONFIG),
  qa_registry_real. qa_ui BLOCKED (B).
- Linux: no authoritative E run (see § 1).

## 8. Regressions previously accepted (R12e, both real configs)
qa_cr002 126/0, qa_net_policy 69/0, qa_abi 49/0, qa_crypto 26/0, qa_platform 30/0, qa_host 28/0, qa_jobs 16/0,
qa_jobs_list 13/0, qa_version 17/0, qa_app 8/0, qa_dll PASS, qa_packages 33/0, qa_packages_signed 19/0, pkg_isolation
PASS, qa_storage 34/0, qa_settings 13/0, qa_storage_mp 7/0. Markers include `sharing_violation=checked`,
`file_hardlink=checked`. **Intact.**

## QA-side changes (tests/acceptance only)
`qa_registry_real.c` (new) and its CMake entry, which reports BLOCKED when the tree lacks both implementations, so it is
never silently absent. Iterations (all QA mistakes, fixed without weakening): locale must be `fa`; holder_kind must be
`workspace`; the CAS case moved above the downgrade floor; removal cases use non-active versions; a pin refusal now
counts only as `BBF_E_STATE` (stricter); diagnostic buffer sized for GCC. Runs: 48148127222 (R12a), 48149322856,
48150075766 (build), 48150646632, 48151536628 (final).

Evidence: `evidence/storage-packages/win-60a1ef1-{release,debug-asserts,stubs}-ctest.log`,
`win-60a1ef1-{release,debug-asserts}-qa_registry_real.log`.
