# D-PACKAGES handoff — package manager, trust, distribution and update

| Field | Value |
|---|---|
| Branch / PR | `phase02/packages` → Draft PR #16 to `phase02/integration` (open, not merged) |
| Baseline | `phase02/integration@870f086f012b99eb91ea14bae1f0c9896cd197df` (contract v1.3.0 ACCEPTED/FROZEN, CR3-05), merged normally as `be6845d` (after `fbfff5d` = integration@f3d7ab4). No history rewrite |
| Contract | v1.3.0 headers; `include/**`, `src/app/**`, `src/platform/**`, `src/storage/**`, `tests/acceptance/**`, workflow unchanged by D |
| Status | **CR-003 adoption implemented (D items 1, 2, 2a, 2b, 3, 4, 5); F-38 root-caused and fixed (17/17); F-39 fixed (three-valued verification)**. Combined real-registry candidate with C @707ef64 built (review-only) |
| Last verified remote SHA | recorded in the PR comment (this file is committed inside that SHA) |

## CR-003 adoption — checkpoints on `phase02/packages`
| SHA | Content | CI |
|---|---|---|
| `47ef85f` [skip ci] | membership via `bbf_pkgreg_commit_ex`, three-valued verification, D-09/D-10 entries, resume, CR3-01 | — |
| `2a4f183` | `test_pkg_cr003`, stub coverage, D11-8 divergence recorded once | push 48166695471: debug-asserts PASS, stubs PASS, release FAIL (GCC `-Wformat-truncation` in `pkg_verify.c` vkey) |
| `210cb9f` | `test_pkg_cr003` also on REAL storage; interim post-pin re-check dropped | push run cancelled (same compile defect) |
| `c255576` | vkey fix (executable source of this round) | push 48168037610 (see "Verification") |

## F-38 — actual cause of every previously failing real-registry case (reproduced, then fixed)
Reproduced exactly (Linux, zig cc, non-authoritative) on a local normal merge of `be6845d` + `phase02/storage@d0d3ac6`
(C v1.2.0 real `bbf_pkgreg`): lifecycle 125/2, recovery 30/4, update 63/11 — the same 17 assertions E saw on Windows.
Diagnostics printed the failing status for each.
| # | Case (old line) | Actual cause | Fix |
|---|---|---|---|
| 1 | lifecycle :247 remove | `count_refs`: no reference provider in the pkgreg build → `BBF_E_UNAVAILABLE` ("no provider bound, REQ D-09") | public `bbf_pkg_bind_storage` (deep copy); provider = C `bbf_store_package_referenced` over the bound copy; suites bind via `fx_open` (composition order) |
| 2 | lifecycle :401 closure-failure rollback leaves dependency | the install rollback calls the full removal protocol (`remove_version`), refused for the same reason (UNAVAILABLE) → dependency stayed active | same binding |
| 3–6 | recovery :134, :137, :138, :139 | child `remove` returned 4 with `BBF_E_UNAVAILABLE` before R1, so the crash point `pkg.remove.committed` was never reached (exit 4 ≠ 77); :137–:139 are consequences (version still active, store present, no recovery text) | same binding (child opens through `fx_open`) |
| 7–9 | update :278, :279, :284 rollback restore | **not** a binding problem: the restore plan's first step (packages.db, present only in the pkgreg build) runs `bbf_pkgreg_restore`, which needs storage's EXCLUSIVE lock; `bbf_update_open` always holds a package manager (the test's and its own `pm`) → `BBF_E_BUSY` "packages.db is open"; steps are ordered, so the workspace restore never ran (data not restored, `restore_pending:true`) | `bbf_update_resume_restore` (pm-less) runs the plan before `bbf_pkg_open`; `bbf_update_open` never attempts the packages.db step (pending + `registry_restore_pending`); test follows §6 (close pm → resume → reopen) |
| 10–12 | update :385, :386, :387 last-known-good | fixture update manifests carried no `registry_format` (= 1, registry.json era) while the pkgreg build is format 2 → D11-8 correctly refused (`BBF_E_INCOMPATIBLE` "predates the packages.db migration"); :386/:387 follow | test fixture now signs the build's `PKG_REGISTRY_FORMAT`; D11-8 (format-1) case kept for the interim build; CR3-01 schema case added for pkgreg builds |
| 13–17 | update :405, :407, :409, :411, :420 GC / tampered recovery | cascade of #10: recovery never happened, so current/previous/version set differed from the scenario (proven: they pass once only #10 is fixed) | none beyond #10 |
After the fixes: all D suites pass on real C storage v1.2.0 (local, `review/d-cr003-f38-realstorage-v1.2-4bb37a4`) and v1.3.0 (local + Windows, below).

## v1.3.0 implementation (D)
- **Membership (item 1):** `pkg_commit` carries reset/remove/add/mark_valid → one `bbf_pkgreg_commit_ex` with the
  document/journal/fence change. Install/import commit adds; R1 removes (undo records `"member"`); R2e re-adds when it
  was a member; R3/R4 keep absent; broken / failed verification / missing manifest remove (`pkg_set_state`); recovery
  `removing:fenced` → R2e (re-add), `removing:committed` → R4 (absent). Build-time detection: `bbf_pkgreg_commit_ex` and
  `bbf_pin_add_verified` in C's sources (`BBF_PKG_MEMBERSHIP`, `BBF_PKG_HAVE_PIN_VERIFIED`); a pkgreg tree without them is
  reported `pkgreg-v1.2` (interim, never a fallback). `registry_format` = 3 with membership.
- **Adoption / migration / restore (item 2, 2a, F-39):** `pkg_membership_pass` in `bbf_pkg_open` whenever the set is
  INVALID (new db, legacy import, schema migration, restore, reset), the `verify-required` marker exists, or D11-8
  divergence (reset). `pkg_verify3`: VERIFIED → member; DEFINITIVELY INVALID (missing files, hash mismatch even while
  trust is undecided, malformed manifest/signature, invalid signature under a loaded key, revoked/class-unpermitted key,
  fixture key in production) → broken + not member; INDETERMINATE (no key / empty trust, validity window, no crypto,
  transient I/O) → files and document untouched, kept in memory (`pm->indet`), never active/loadable/pinnable/removable
  (`BBF_E_STATE`), set stays INVALID, marker kept, listed `verification_pending`. Retried after successful trust insertion,
  at next open, and before any operation on the version (`pkg_indet_gate`). `mark_valid` + marker removal only when none
  is INDETERMINATE; a commit failure while recording fails `bbf_pkg_open` (marker kept). Handle is returned otherwise.
- **Interfaces (item 4):** `bbf_pkg_bind_storage` (validation, deep copy, idempotent, `STATE` on other roots; unbound →
  `bbf_pkg_remove` `UNAVAILABLE` before any change); `bbf_pkg_reconcile_pins` (`{"stale":[{pin_id,package_id,version,reason}],"ok":N}`,
  reasons `not_installed|fenced|broken|invalid_identity|verification_pending`, fresh `bbf_pkgreg_installed`, INVALID set →
  `verification_pending`, never the pin's `installed` key, `FORMAT` for malformed input); `bbf_pkg_registry_restore`
  (static; `BUSY` if a manager is open on that root, storage lock for other processes; `STATE` with open journal/fences;
  durable marker before `bbf_pkgreg_restore`, kept on failure); `bbf_update_resume_restore` (pm-less; detects a
  launcher-driven rollback from the activation record; packages.db first via the same restore; workspace via
  `hooks->restore_data`; `ARG` when a workspace step is pending without hooks; idempotent persisted steps; `*resumed`).
  Stubs: `BBF_E_NOT_IMPLEMENTED`, `*report_json = NULL`, `*resumed = 0` (`test_pkg_stub` 12).
- **CR3-01 (item 2b):** every apply in a packages.db build takes a storage-verified backup and records
  `packages_db, packages_root, packages_db_schema, from_registry_format, registry_format, data_migration`; rollback plans
  include packages.db when the update migrated data or the target build's format is lower (`required`; a missing backup
  keeps the plan pending = quarantine); last-known-good to an older-schema build requires that backup or is refused;
  updates with a lower format are never applied. `packaging/manifests/update-manifest.v1.md` updated.
- **Verified pins (item 3):** holder path through D `bbf_pkg__pin_installed` → `bbf_pin_add_verified`. The interim
  post-pin re-check was **dropped** after verification against C @707ef64 (without `bbf_pin_add_verified` the call returns
  `UNAVAILABLE`, never a weaker pin). `bbf_pkg_pin` (v1.0.0 signature, no workspace scope) keeps registry-local pins
  inside packages.db but requires installed ∧ ¬INDETERMINATE ∧ ¬fenced ∧ fresh `bbf_pkgreg_installed == 1`, committed
  with CAS on the same database (same-database V0..V2). No D code calls legacy `bbf_pin_add`.
- Never opens SQLite; never calls `bbf_net_authorize`; network/trust/streaming code unchanged except `pkg_trust_verify3`
  (classification only; accept/reject decisions identical).

## Combined real-registry candidate (item 8) — review only, NOT for merge
Recipe: `git checkout c255576db3780f88118f5337eb3c5fc05fb87200 && git merge --no-edit 707ef64d5e7eb12377a618a9c4db72d1fd624b79`
(no conflicts) → commit `089416aaebbef534f16beebae8ca492de4f4016a`, tree `83d68e0f4fb8c4c1822c0e9db43435459198ac24`, pushed as
`review/d-cr003-combined-089416a`. CMake: `registry backend = pkgreg (packages.db via bbf_pkgreg, v1.3.0 membership)`,
membership 1, verified pins 1. C's final heavy run on 707ef64 is **pending** (owner notice).
Local (Linux, non-authoritative) on the same merge: all 19 packages tests PASS, incl. `test_pkg_cr003` on REAL storage
(63/0) and the fixture variants; `qa_cr003` 16/0 PASS; `qa_registry_real` 22 PASS / 2 FAIL / 1 OPEN (below); `test_file`
hard-link APPEND = known Linux sandbox artifact (A, see E review §1).
- `qa_registry_real` RR-01c/RR-02 FAIL: E's legacy fixture `bb.old` has manifests `"{}"`; under v1.3.0 S17/CR3-02 the
  adoption step classifies a malformed manifest as DEFINITIVELY INVALID → broken, so "active 2.0.0" no longer holds. This
  is the contract-mandated change; **E must update its fixture** (signed bb.old) — D did not touch tests/acceptance.
- CR-C-06 OPEN in qa_registry_real: E's case uses legacy `bbf_pin_add`, which keeps its v1.2.0 guarantees by contract;
  the verified path refuses it (D `test_pkg_cr003` S1/S5 on real storage). E to switch the case to `bbf_pin_add_verified`.

## S1–S19 / D11 coverage (evidence class)
| Scenario | Real storage (combined) | Fixture |
|---|---|---|
| S1/S5 removed before call, S2 never installed, S4 counted→BUSY + R2e re-add, S6 reinstall, S8 restore→refused until mark_valid, S11 concurrent, S15 (R2e re-add; R4 finish absent), S16 unbound, S18 reconcile | `test_pkg_cr003` | `test_pkg_cr003_pkgreg_fx`, `test_reg_pkgreg` |
| S3, S7/S12 (V1–V2 race injection), S9, S14 (commit fault), S19 (older-schema writer) | NOT RUN here (storage-side injection; C `test_storage_membership`) | `test_pkg_cr003_pkgreg_fx` (S3, S7, S14, S19) |
| S10 (no caller observation input) | by API shape | — |
| S13 crash between V1/V3 | storage-side (C) | — |
| S17 legacy import INVALID until adoption | `qa_registry_real` RR-01c shows adoption classifying (see above) | `test_reg_pkgreg` |
| D11-1..9 | `test_pkg_*` + `qa_registry_real` RR-05..RR-17 on real storage | `test_reg_pkgreg` |
| F-39 | `test_pkg_cr003` real: intact version INDETERMINATE without trust (untouched, inactive, STATE for pin/remove/load, `verification_pending`, marker kept), VERIFIED after trust_add; tampered → broken without trust | same |

## Verification (Windows CI, authoritative)
| Run | Source | Legs | Result |
|---|---|---|---|
| push 48168037610 | `c255576` (D tree, interim-json + fixture pkgreg) | release 147838335802 / debug-asserts 147838335340 / stubs 147838335990 | **all PASS**: 60/60 CTest (all D suites twice: own backend + `_pkgreg_fx`; `test_pkg_cr003_pkgreg_fx`), qa_packages 33/0, qa_packages_signed 19/0 (PKS-01..19), qa_pkg_isolation PASS, test_pkg_f04_artifacts PASS, cr002 126/0, cr003 17/0; DLL gate PASS with `winhttp_import=present (accepted CR-002 D-01 backend)`; qa_registry_real BLOCKED by config (no C in D's tree) |
| dispatch 48168805588 | combined `089416a` (review-only, C @707ef64 real v1.3.0) | release 147840859253 / debug-asserts 147840859384 / stubs 147840858768 | stubs PASS; release + debug-asserts: 70/71 — every D suite on the REAL pkgreg backend PASS incl. `test_pkg_cr003` (real), lifecycle/recovery/update (all 17 F-38 cases), qa_packages 33/0, packages_signed 19/0, cr002 126/0, cr003 17/0, storage 34/0, settings 13/0; only `qa_registry_real` 22/2/1 (RR-01c/RR-02 = E fixture predates S17/CR3-02; CR-C-06 OPEN = legacy `bbf_pin_add` by contract). Gate + soak NOT RUN on the combined tree (CTest stops first) |
| dispatch 48169497378 (heavy=true) | `f41415e` (= `c255576` + docs only) | release 147843320179 / debug-asserts 147843320446 / stubs 147843320555 | **all PASS** (final acceptance): 60/60, heavy soak PASS (300 cycles), DLL gate PASS `winhttp_import=present`, isolation PASS, PKS-01..19 19/0, qa_packages 33/0, cr002 126/0, cr003 17/0 |
Superseded/duplicate runs cancelled (own): 48166710859, 48167683311, 48168053638; 48168266180 failed at checkout (dispatched before the review commit was pushed).

## Composition-root requirements (A, `src/app`; D did not edit it)
1. §6 order is implementable now: step 1 `bbf_update_resume_restore(cfg, hooks{restore_data}, &n)` before any storage /
   package handle (non-OK and not NOT_IMPLEMENTED → quarantine: no `bbf_pkgreg_bind_storage`, no pm, no pins); step 2
   `bbf_pkgreg_bind_storage`; step 3 `bbf_pkg_open` → `bbf_pkg_bind_storage(pm, &store_cfg)` (bind failure → close pm).
2. `bbf_pkg_open` may return a handle with versions `verification_pending` (trust not ready): do not treat as failure;
   supply trust (none in production, DEC-009) — D retries automatically.
3. `bbf_update_health_failed` / `bbf_update_recover_last_known_good` leave a packages.db step pending when needed
   (`registry_restore_pending:true` in `bbf_update_status_json`): close UI package views → update → host → pm, call
   `bbf_update_resume_restore`, then `bbf_restart_via_launcher`; never start the older build with the step pending.
4. After every workspace restore/import: `bbf_pin_list_json` → `bbf_pkg_reconcile_pins`; offer release only for `stale`
   entries whose reason is not `verification_pending`.
5. Holders that pin installed packages use `bbf_pin_add_verified` (or D's internal `bbf_pkg__pin_installed`); no pin in a
   quarantined run (CR3-04).
6. `bbf_net_authorize` stays UI-only (D never calls it).

## Requests / open items
- **E-QA:** update `qa_registry_real` RR-01c/RR-02 legacy fixture (`bb.old` manifests `"{}"` are DEFINITIVELY INVALID
  under S17/CR3-02 — use signed packages) and move CR-C-06 to `bbf_pin_add_verified`; run S1–S19 independently on the
  combined candidate; `settings_live_writer_race` (F-37) after integration.
- **C:** final heavy run on 707ef64 pending (owner notice); D needs no further C symbol.
- Unchanged: launcher restart evidence, signed distribution, Authenticode, elevated install (TD-F32/F-33), live network.

---
# History (v1.2.0 round, superseded where it conflicts)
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
