# D-PACKAGES handoff — package manager, trust, distribution and update

| Field | Value |
|---|---|
| Branch / PR | `phase02/packages` → Draft PR #16 to `phase02/integration` (not merged) |
| Baseline | `phase02/integration@2baa1ed8a1442c7c09d9f95ecce8c192dbd9e091` (CR-002 r2 accepted, contract v1.2.0; E-QA PR #24), merged normally as `b4665dd` (parents `2dd15b1`, `2baa1ed`; no history rewrite). Earlier baselines: `299f3f8` via `60e328f`, `389e203` |
| Contract | v1.2.0 headers at the baseline; `include/bbf/**`, `src/app/**`, `src/platform/**`, `src/storage/**`, `tests/acceptance/**`, `tests/core/**` unchanged by D |
| Status | **D1 r3 on v1.2.0**: all independent adoption done; stops at the C-STORAGE dependency boundary (real `bbf_pkgreg` and `bbf_store_package_referenced` implementations) |
| Last verified remote SHA | recorded in the PR body/comment (this file is committed inside that SHA) |

## Owned paths touched
`src/packages/**`, `src/update/**`, `tests/packages/**`, `packaging/manifests/**`, this file.
`src/update/*.c` is compiled into D's own targets from `src/packages/CMakeLists.txt` (root CMake not edited).

## v1.2.0 adoption (r3)
| Item | D change | Evidence class |
|---|---|---|
| D-01 network | `pkg_net.c` is the only network seam: `bbf_net_get` (bounds 256 KiB manifest / 16 KiB sig / 4 MiB catalogue / 1 MiB releases, all ≤ `BBF_NET_GET_MAX`) and `bbf_net_download` with `max_bytes` = the **exact signed size** (never `BBF_NET_ADAPTER_DOWNLOAD_MAX`), streamed to disk; post-download size gate (> signed = removed, < signed = resumable). Authorization, URL policy per hop, TLS/revocation, redirects, timeouts, cancellation are A's. Fixture transport injection exists **only** in the test-trust library | `test_pkg_net` runs through the real `bbf_net` (loopback HTTP, POSIX backend / WinHTTP): unauthorized → FORBIDDEN with zero requests, oversized body cut at the signed size (UNSAFE), truncated body refused, honest 3 MiB package installed, revocation applies to the next request. Fixture-signed; no TLS/GitHub |
| D-02 files | extraction reads the archive through a forward-only `bbf_file` cursor (no whole-archive read) and inflates each entry into a **new** no-follow `bbf_file` bounded by its declared size; executable signature checked on the first bytes before any write; all earlier checks kept (traversal, absolute/drive/device, ADS, symlink/reparse attrs, case-dup, bombs, limits, exec-in-data, exact inventory) | all D suites + E PKS-01..19 |
| D-05 trust gate | private `bbf_pkg__trust_gate` removed; A's public `bbf_pkg_trust_gate` (`src/app/bbf_pkg_gate.c`) is used unchanged. D added a live-handle registry so a closed/foreign/fake `bbf_pkgmgr*` reaching D through an adapter is refused, never dereferenced (A's `test_trust_gate` passes a fake handle in real builds) | `test_pkg_lifecycle`, A `test_trust_gate` 20/0 |
| D-07 update | `bbf_update.h` implemented in `src/update/bbf_update.c`; private `bbu_update.h`/`bbu_*` removed (`bbf_update_internal.h` keeps `bbf_update__gc` and the test-only transport hook) | `test_upd_update` 74 |
| D-08 activation | apply → `bbf_activation_set_pending`; launcher `bbf_activation_select` counts attempts and rolls back; `health_ok` → `bbf_activation_confirm`; `health_failed` → `bbf_activation_fail`; last-known-good → `bbf_activation_recover_previous`. D mirrors current/previous from the record and reacts to ROLLED_BACK/RECOVERED. Update `entry` must equal `BBF_ACTIVATION_ENTRY` | FIXTURE: the test drives `bbf_activation_select` as the launcher; no process is replaced or restarted |
| DEC-011 registry | backend selected at build time: **pkgreg** (`bbf_pkgreg` only; one `bbf_pkgreg_commit` per state change = CAS + document + journal + fence) when C's storage implements it, else the documented **interim-json** configuration (reported as `registry_backend` in `bbf_pkg_list_json`; never chosen at run time; no fallback). PKGREG: legacy `journal.json` recovered and emptied **before** `bbf_pkgreg_open`; an unreadable legacy journal refuses migration (`BBF_E_FORMAT`, never discarded); storage imports `registry.json` once; D records `registry_format: 2` + `legacy_import_sha256` and detects a later change (D11-8 divergence: reported, recorded, never imported). No JSON registry write exists in the pkgreg build | `test_reg_pkgreg` 62 against the TEST-ONLY fixture `tests/packages/pkgreg_fixture.c` — **fixture evidence, not real registry acceptance** |

## Removal protocol and D11-1..9 (Packages-owned parts)
- R1 `commit{fence_set, journal "removing:fenced" (+undo: active/previous/state), version state "removing", active falls back}` → crash point `pkg.remove.fenced`
- R2 count = D registry pins + reference provider (C: `bbf_store_package_referenced`, all workspaces). Provider error/negative count → **revert** (R2e: restore doc, retire, clear fence) + `BBF_E_BUSY`; count > 0 → revert + `BBF_E_BUSY`; **no provider bound in the pkgreg build → `BBF_E_UNAVAILABLE`, nothing removed** (D11-1)
- R3 `commit{version dropped, journal "removing:committed"}` (fence kept) → crash point `pkg.remove.committed`
- R4 delete files, **confirm absence**, then `commit{retire, fence_clear}`; a partial delete (sharing violation) keeps both and returns `BBF_E_BUSY`; recovery repeats R4 (D11-4)
- Recovery at open: `removing:fenced` → revert; `removing:committed` (or legacy `removing`) → finish R4
- Fenced (or fence state unknown, `< 0`) → install, reinstall, rollback-to and removal are refused (D11-5)
- D11-6/D11-9: `bbf_pkg__reconcile_pins(pm, bbf_pin_list_json output)` lists every unreleased pin that names a version not installed, fenced, broken or invalid (an absent fence is not proof of installation); nothing is released or resurrected by D
- D11-7: `bbf_pkg__registry_restore` refuses while journal entries or fences are open, writes a durable `verify-required` marker, restores through storage; the next open re-verifies every installed version against its signed inventory (failures → broken, never active) and removes the marker
- D11-8: updater refuses recovery to a version whose signed `registry_format` is lower than the installation's
- D11-2/D11-3 are storage-side (fresh read in P2, durability) — C's implementation; emulated by the fixture's `fx_storage_pin_add`

### Race review (what the accepted interfaces cannot express)
1. **Pin after fence retirement.** After R4 retires the fence, `bbf_pin_add` for that (now removed) version succeeds, because P2 only reads the fence and storage does not interpret the registry document. Result: a stale pin (harmless: nothing installs or loads from it; listed by `bbf_pin_list_json`; reported by D's reconciliation). Not preventable with v1.2.0 without a tombstone that would also block legitimate reinstall. **Proposed contract change (CR to A/C):** let `bbf_pin_add` take a caller-supplied "installed" predicate result or consult a storage-maintained `installed(id, version)` set that D commits with the document, so P2 can refuse pins to versions that are not installed.
2. **Workspace restored during R2.** A workspace restore needs exclusive access; `bbf_store_package_referenced` opens every workspace, so a concurrent restore makes the count fail (`BBF_E_BUSY`) → revert, fail closed. A restore *after* R3 brings back pins that never passed P2 → D11-6 reconciliation. Requires the composition root to call `bbf_pkg__reconcile_pins` after every workspace restore/import (see below).
3. **Reference provider binding.** v1.2.0 has no public way for the composition root to give D the `bbf_store_config` that `bbf_store_package_referenced` needs. **REQ D-09 (A):** a public `bbf_pkg_bind_storage(bbf_pkgmgr*, const bbf_store_config*)` (or a `bbf_pkg_config` extension). Until then the pkgreg build refuses every removal (`BBF_E_UNAVAILABLE`) — fail closed, never weakened.

## Composition-root requirements (A, `src/app`; D did not edit them)
1. Open order at startup: `bbf_pkg_open` (runs D recovery and, in the pkgreg build, the legacy migration) → `bbf_pkgreg_bind_storage(packages_root)` (C, so `bbf_pin_add` honours fences) → REQ D-09 binding → `bbf_pkg_trust_gate` into `bbf_host_config.trust` (NULL gate = no native module loads).
2. A packages.db restore step of an updater rollback needs no open registry handle: `bbf_update_open` resumes the persisted restore plan; when it reports `restore_pending` (`BBF_E_BUSY` because the package manager is open), close the package manager and reopen it after the plan finished (or open the update manager before the package manager once a pm-less resume entry is added to `bbf_update.h`).
3. `bbf_net_authorize(1, reason)` only on the user's explicit Check/Download/Install action; D never calls it.
4. After a workspace restore/import: `bbf_pin_list_json` → `bbf_pkg__reconcile_pins` → show stale pins; release through storage on the user's decision (needs a public reconciliation entry: REQ D-10).
5. Updater: `bbf_update_open(cfg, hooks, pm)` with hooks `active_jobs`, `save_work`, `backup_data`/`restore_data` (C backup/restore), `version_in_use` (needed for retention; without it nothing is deleted); after `bbf_update_apply` offer `bbf_restart_via_launcher`; a trial calls `bbf_update_health_ok/failed`.

## What is real vs fixture
| Area | State |
|---|---|
| Manifest schema v1, versions via shared `bbf_version_package_valid/identical/range_valid` | implemented, tested |
| Trust: EMPTY production roots, runtime insertion forbidden, test keys only in test-trust libraries, separate native/data/catalog/update permissions, domain separation, revocation | implemented, tested; artifact isolation: `test_pkg_f04_artifacts` + E `qa_pkg_isolation` |
| Safe streaming extraction | implemented, tested |
| Catalogue / resolution / install / import / remove / rollback / verify / pin / native entry, crash recovery | implemented, tested (crash injection incl. E PKS-17..19) |
| Registry: interim JSON (current production build) / pkgreg adapter | interim: real; pkgreg: **FIXTURE only — real Storage integration NOT RUN (C implementation absent from the accepted baseline)** |
| Network | shared `bbf_net`; loopback HTTP results only. **Live GitHub / TLS: NOT RUN (no live network authorized)** |
| Update + activation | public contract implemented over Core activation; FIXTURE releases. **Real process restart via the launcher, signed distribution, Authenticode, elevated install, clean-machine acceptance: BLOCKED / NOT RUN** (non-elevated only until TD-F32/F-33) |
| Production trust | fail-closed; signing authority undecided (PH02-DEC-009) |

## Tests (label `packages`)
| Test | Links | Notes |
|---|---|---|
| `test_pkg_production` | production `bb_packages` via `bbf_app` | production behaviour |
| `test_pkg_f04_artifacts` | CMake string scan | production lib + staged exe free of fixture trust |
| `test_pkg_schema` / `test_pkg_trust` / `test_pkg_fuzz` | test-trust lib | schema, trust, mutation fuzz |
| `test_pkg_lifecycle` / `test_pkg_recovery` | test-trust lib + loopback fixture transport | lifecycle, fence protocol (interim backend), crash points |
| `test_pkg_net` | test-trust lib + **real `bbf_net`** + loopback HTTP server | bounded streaming, authorization |
| `test_reg_pkgreg` | `bb_packages_testtrust_pkgreg` + **fixture** `bbf_pkgreg` | DEC-011 adapter, D11-1..9 |
| `test_upd_update` | test-trust lib + fixture releases + Core activation | update/activation transitions |
| `test_pkg_stub` | stub configuration (`BB_FETCH_DEPS=OFF`) | fail-closed contract incl. `bbf_update_*` |

## Verification on source `893b80ece7b9f7d21e8e795c3751007f2e4db2ca`
Windows CI run `48115917902` (workflow_dispatch, heavy=true; windows-2025, locked MSYS2 UCRT64):
| Leg | CTest | D suites | E QA | Heavy | Job verdict |
|---|---|---|---|---|---|
| release | 50/50 PASS | production 13, f04, fuzz 457, lifecycle 127, net 16, recovery 34, schema 72, trust 33, update 74, reg_pkgreg 62 | packages 33/0, packages_signed 19/0 (PKS-01..19), pkg_isolation PASS (PKG-10d), cr002 126/0 | soak PASS | FAIL only at the A-owned "DLL imports" gate: `blueberry.exe` now imports `WINHTTP.dll` (REQ D-11) |
| debug-asserts | 50/50 PASS | same, fuzz 455, lifecycle 129 (disk-full fault compiled in) | same | soak PASS | same gate only |
| stubs | 38/38 PASS (`test_pkg_stub`) | — | cr002 126/0; packages BLOCKED by config (stub) | — | PASS |
Artifacts: release `16192657019`, debug-asserts `16192991635`, stubs `16193880492`.
Local (linux): Debug+FI, Release, ASan/UBSan/LSan D suites clean; stub config; mingw-w64 cross-compile of D tests.

## Requests
- **REQ D-11 (A, `.github/workflows/phase02-build.yml`):** add `WINHTTP` to the DLL import allow-list. It is the accepted
  production backend of `bbf_net` (CR-002 D-01); it appears in the executable now because D's production code calls
  `bbf_net_get/bbf_net_download` (before, nothing referenced it and the linker dropped it). D cannot edit the workflow.
- **C:** real `bbf_pkgreg` (D11-2/D11-3 inside `bbf_pin_add`) and `bbf_store_package_referenced`; then D's pkgreg build becomes production automatically (build-time detection) and real-registry acceptance can run.
- **REQ D-09 (A):** public storage binding for the reference count (see race review 3).
- **REQ D-10 (A):** public entry for pin reconciliation and packages.db restore (`bbf_pkg__reconcile_pins`, `bbf_pkg__registry_restore` are D-internal today), and a pm-less restore-plan resume in `bbf_update.h`.
- **Contract proposal (A/C):** installed-set check in `bbf_pin_add` (race review 1).
- **D-08 / TD-F32 / F-33:** launcher restart and Windows replacement evidence, elevated install — owner scheduling.

## Release decisions still open
Signing authority/custody, Authenticode, release asset names (proposal in `packaging/manifests/update-manifest.v1.md`),
cadence/channel policy, physical upgrade on clean Windows (Phase 09).
