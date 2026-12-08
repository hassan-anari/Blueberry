# C-STORAGE handoff — Phase 02 storage & domain foundation

| | |
|---|---|
| Role | C-STORAGE |
| Branch / PR | `phase02/storage` → `phase02/integration`, Draft PR #15 |
| Baseline | `0b499421cc89db648535dce2583aa41826ffb998` (G0 GO) |
| Contract | v1.0.0, `include/bbf/bbf_storage.h` + `include/bbf/bbf_settings.h` — **unchanged** (no header edits) |
| Last verified remote SHA in this file | `af65b5bbc33b56abc3cff98bff0e4bd7e8c613a7` (checkpoint 3); the current head is in the latest PR comment |
| Status | G1 candidate for review (source + local tests). **Windows runtime NOT RUN** (see Gates) |

## Owned paths (only these were written)
`src/storage/**` (incl. `src/storage/migrations/**`), `tests/storage/**`, `docs/development/phase02/agents/C-STORAGE/**`.
No edits to `include/bbf/**`, `cmake/**`, root `CMakeLists.txt`, workflows, other roles' paths, frozen docs or the 267-item inventory.

## What is real vs contract-only vs not implemented
| Area | State |
|---|---|
| SQLite 3.54.1 WAL store, one DB per workspace, FK on, `synchronous=FULL`, `trusted_schema=OFF`, bounded busy timeout | **Implemented + tested** |
| Versioned migrations (registry + checksums + `user_version`), verified pre-migration backup, crash-atomic steps | **Implemented + tested** |
| Workspace / brand identity (UUID v4), scope on every statement, cross-brand + cross-workspace refusal | **Implemented + tested** |
| Canonical content item, immutable revision chain (`rev = parent_rev + 1`), tombstones, exact-revision approvals, typed refs | **Implemented + tested** (primitives; no Phase 03 workflows) |
| Transactional outbox: atomic change+op, idempotency, exact ack, typed outcomes, conflicts, per-entity ordering, restart recovery, reconcile | **Implemented + tested against a deterministic fake remote only**. Live sync (TB-009) = Phase 03, NOT tested |
| External asset registry: SHA-256 fingerprint, ok/stale/missing/mismatch, verified relink, history; never touches user files | **Implemented + tested** (synthetic files) |
| Package-version pins + cross-workspace GC guard (fail-closed) for D | **Implemented + tested** (storage side). D integration NOT done |
| App settings (`bbf_settings.h`): versioned JSON, safe fallback, no rewrite on read, preserved copy, atomic write | **Implemented + tested**. B's contrast validation is B's |
| Workspace-scope settings | Implemented (`bb_ws_setting_*`, storage-private API) |
| Backup / restore / rollback plan / reversible downgrade for D's updater | **Implemented + tested** |
| Extended API (`src/storage/bb_storage_ext.h`) | Real code, but **storage-private** until A publishes it as a contract revision (CR-C-01) |
| Timezone / calendar conversion | Boundary only: storage keeps UTC int64 ms (STRICT tables reject text dates); IANA tz name + Jalali/Gregorian presentation is UI (B) per `bbf_contract.h` |

## Build modes (src/storage/CMakeLists.txt)
1. Target `bbf_sqlite3` exists (A's future single target) → used.
2. `BB_FETCH_DEPS=ON` → locked amalgamation via A's `bb_fetch()` (URL + SHA-256 from `cmake/BBDepsLock.cmake`), compiled as storage-private `bb_stg_sqlite3` (interim, CR-C-02).
3. Otherwise → the G0 seed stub (all calls `BBF_E_NOT_IMPLEMENTED`). The current `phase02-build.yml` uses `BB_FETCH_DEPS=OFF`, so **Windows CI today compiles only the stub path**.

SQLite compile options: `SQLITE_DQS=0 DEFAULT_FOREIGN_KEYS=1 THREADSAFE=1 DEFAULT_WAL_SYNCHRONOUS=2 OMIT_LOAD_EXTENSION OMIT_DEPRECATED LIKE_DOESNT_MATCH_BLOBS DEFAULT_MEMSTATUS=0 USE_URI=0 MAX_EXPR_DEPTH=1000 ENABLE_API_ARMOR`. License: public domain (already listed in SOURCE_TRANSFER_MAP; notices are A's file).

## Schema (migrations are never edited after release; checksum verified on every open)
- **0001_identity** (irreversible base): `meta`, `schema_migration`, `workspace`, `brand`, `content_item`, `content_revision`, `approval`. Composite FKs `(workspace_id, brand_id[, content_id])` enforce scope in the DB; triggers make revisions/approvals append-only, content/brand non-deletable and non-movable, revision numbers monotonic. All tables `STRICT`.
- **0002_operations** (reversible only while its data tables are empty): `pending_operation` (outbox, durable `seq`, `idempotency_key UNIQUE`, `acked_rev = entity_rev` check, succeeded is final, identity immutable), `conflict`, `asset`, `asset_event`, `content_ref`, `package_pin` (exact version, release-once, no delete), `workspace_setting`.
- Layout: `<user_root>/workspaces/<id>/workspace.db`; backups `<backups_root>/<id>/`; media stays outside the DB. Workspace creation is staged in `.creating-<id>` and published by rename.
- Extension points: new feature tables arrive as new migrations; `content_ref.ref_kind` and `package_pin.holder_kind` are the typed hooks for transcript/template/export/publication records.

## Rollback / recovery policy (for D's updater)
- Upgrade of an existing workspace ⇒ verified pre-migration backup first; no backup ⇒ no migration.
- Downgrade only when every step above the target is reversible without data loss; otherwise restore the pre-migration backup. `bb_store_rollback_plan_json` reports which and names the backup. Downgrade also snapshots first.
- Restore: verifies integrity, workspace identity and schema ≤ build before touching the live DB, keeps a `pre-restore-*` snapshot, refuses (`BBF_E_BUSY`) while any in-process handle is open.
- Open: quick_check → schema/ checksum verify → migrate → recovery (in-flight ops → `unknown`; `*.bbtmp` swept from workspace, backups and temp dirs) → report (`bbf_store_open_report`).

## Tests and results (local, non-authoritative)
Reproduce: `cmake -S . -B build -G Ninja -DBB_FETCH_DEPS=ON && cmake --build build && ctest --test-dir build -L storage -V`

| Suite | Checks | Result (Linux arm64, gcc 14.2, SQLite 3.54.1) |
|---|---|---|
| test_storage_core | 115 | PASS |
| test_storage_migrate | 92 | PASS |
| test_storage_outbox | 130 | PASS |
| test_storage_assets_pins | 61 | PASS |
| test_storage_settings | 47 | PASS |
| test_storage_faults | 50 | PASS |
| test_storage_measure | 15 | PASS |

Crash tests re-run the test binary as a child with `BBF_CRASH_AT=<point>` and require exit code 77 before inspecting durable state. Disk full uses a fault-injecting SQLite VFS and a file-write injection hook — never a real full disk. All fixtures are synthetic; test roots contain Persian text and spaces.
Also: `BB_FETCH_DEPS=OFF` build 8/8 unchanged; mingw-w64 x86_64 cross-compile of every storage target with `-Werror` succeeds (compile only).
Known/expected: with real storage enabled, A's `tests/contract/test_stubs.c` lines 73-76 fail because they assert storage is still a stub (CR-C-03).

Measurements (same host; reported, not tuned): empty workspace 163,840 B; 1,000 items + 2,000 revisions + 1,000 ops ≈ 2.07 MB; open avg 0.016 s; open with recovery of 200 in-flight ops + un-checkpointed WAL 0.022 s; bounded busy wait 0.251 s at 0.250 s timeout; 4 threads × own handle: 240 creates + 160 contended updates, no lost update.

## Gates
| Gate item | State |
|---|---|
| Source + local Linux tests | PASS (above) |
| Windows x64 runtime (Unicode/spaces/long path/open handles/WAL on NTFS) | **NOT RUN — BLOCKED** on CR-C-02 (CI never compiles real storage with `BB_FETCH_DEPS=OFF`) |
| Long paths on Windows | Asset I/O uses `\\?\`; SQLite DB under > 260-char root is printed as EVIDENCE by test_storage_core — unverified on Windows |
| TB-009 live sync | Phase 03, NOT RUN |
| A/E independent review | Requested in PR #15 |

## Requests (recorded here and in PR #15; owner coordinates)
- **CR-C-01 (A)** Publish the storage extension as contract v1.1 (additive): `bb_storage_ext.h` functions (outbox lifecycle, assets, pins, approvals/refs, backup/restore/rollback, ws settings). Until then no other role may include it.
- **CR-C-02 (A)** Provide the single `bbf_sqlite3` target (DEC-011) and a CI configuration that builds real storage on Windows (`BB_FETCH_DEPS=ON` or the target), so `-L storage` runs on windows-2025. C will drop the interim `bb_stg_sqlite3` then.
- **CR-C-03 (A)** Update `tests/contract/test_stubs.c` storage/settings assertions when real storage is enabled (they currently require `NOT_IMPLEMENTED`).
- **CR-C-04 (A)** When A1 lands platform FS/RNG/UUID, C forwards `bb_stg_fs.c` helpers to `bbf_platform.h` / `bbf_uuid_v4` (no duplicate public symbols today; all helpers are `bb_stg_`-prefixed and private).
- **D** Pins/GC guard and backup/rollback APIs above are the agreed single DB/service boundary; D's own package tables (if any) arrive as a C-owned migration on request (DEC-011 layout decision still open).
- **B** Settings keys and palette roles follow `bbf_settings.h`; any new key schema comes through A.

## Provenance
| File | Source | Adaptation |
|---|---|---|
| `bb_stg_db.c`, `bb_stg_workspace.c`, `bb_stg_migrate.c` | PR #9 `spikes/unified_foundation/src/core/bbf_project.c` @ `e078bf7` (statement helper, integrity-first open, pre-migration backup, crash point, recovery) | rewritten for opaque handle, registry + checksums, staged creation, open registry |
| `bb_stg_outbox.c` | PR #9 `src/core/bbf_sync.c` @ `e078bf7` (op states, idempotency key, in-flight → unknown) | durable seq, exact ack, idempotent re-enqueue, per-entity ordering; fixture server kept out of production (tests only) |
| `migrations/m0001`, `m0002` | PR #9 schema v1/v2 tables (subset) | composite FKs, STRICT, append-only triggers; feature tables deferred |
| `bb_stg_settings.c` | PR #9 `bbf_app.h` settings.json idea | versioned schema, fallback, preservation; defaults from `docs/design/DESIGN_TOKENS.json` |
| everything else | new for Phase 02 | — |

## Next action
Owner/A: CR-C-02 so the storage suites run on the Windows runner; then E reviews the exact head. C resumes on review findings or CR dispositions.

## F-20 disposition (review PR #17) — 2026-12-08

**Finding.** On Windows the crash-recovery suites `test_storage_migrate` and `test_storage_outbox` failed: child
processes exited 2 where 77 (crash point fired) or 0 (clean run) was expected (run 47974756342, job 147169305802,
`phase02/core@5fe18f3e`).

**Root cause (test harness, Windows only).** The tests re-run their own executable as a child, passing the test root on
the command line. That root intentionally contains Persian text and a space. `stg_child()` launches the child through
`_wsystem`, so the UTF-16 command line is correct. The child's narrow `main(int, char **)` receives `argv` converted to
the ANSI code page, where the Persian characters become `?`. The child cannot open `<root>/wsid.txt` / `fx.txt` and
returns 2 before opening any database. The clean child (`outbox.c:138`, expected 0) failed identically. So the crash
injection was never reached, and neither crash injection nor recovery was faulty. Production storage paths were
already UTF-8 to UTF-16 (`bb_stg_fs.c`) and are unchanged.

**Fix (`tests/storage/**` only).** `stg_arg()` reads arguments through `GetCommandLineW` + `CommandLineToArgvW` and
converts them to UTF-8. If the UTF-16 command line cannot be read, a child exits 9 (a distinct code, never 0 or 77), and
a failed fixture read prints the path. Test executables link `shell32`. Expected exit codes, crash points (`_Exit(77)`
inside the transaction) and every durable-state assertion after reopen are unchanged; nothing is skipped or simulated.

**Integration alignment.** `src/storage/CMakeLists.txt` now links A's single SQLite target `bb_dep_sqlite3`
(cmake/BBDeps.cmake, A1, PH02-DEC-011) and no longer fetches or builds its own copy. This closes the build part of
CR-C-02. The approved integration `298c089` was merged into `phase02/storage` (merge commit `7cc0d356`, no force-push).

**Windows evidence.** Commit `f9d8986889e8dec31e3a8ab9943e6d006920d75d`, run 47977706128, job 147179114274 (debug-asserts,
windows-2025, MSYS2 UCRT64 gcc 16.2.0, BB_FETCH_DEPS=ON, sqlite=3.54.1, fault_injection=on):

| Suite | Result |
|---|---|
| test_storage_core | PASS 115/0 |
| test_storage_migrate | PASS 92/0 (crash children exit 77, recovery verified) |
| test_storage_outbox | PASS 130/0 (crash children exit 77, clean child 0) |
| test_storage_assets_pins | PASS 61/0 |
| test_storage_settings | PASS 47/0 |
| test_storage_faults | PASS 50/0 |
| test_storage_measure | PASS 15/0: empty workspace 163,840 B; 1,000 items 2,064,384 B; open 0.0179 s; recovery open 0.0215 s |

The job is red because of three tests outside C's paths:
- `test_stubs` (contract, A): L56–59 still require NOT_IMPLEMENTED from storage/settings, so they fail once real storage is linked (CR-C-03).
- `qa_storage` OUT-01..04, PER-02: QA test defects already fixed in QA PR #18; not yet on integration. No production change made.
- `qa_settings` SET-02: contract clarification (F-19), handled separately.

The release job of that run was cancelled by matrix fail-fast after debug-asserts failed. So release-config Windows
evidence for this head is NOT RUN. That is a shared-CI configuration limit; C does not edit the workflow.

## Remaining integration work (not done by C)
1. A: update `tests/contract/test_stubs.c` L56–59 for a real-storage build (CR-C-03).
2. Integrate QA PR #18 so OUT-01..04 / PER-02 run the corrected tests.
3. A: SET-02 / F-19 contract text on `fell_back` for a missing settings file. C follows the clarified contract.
4. A: publish `bb_storage_ext.h` as contract v1.1 or reject it (CR-C-01). Other roles must not include it before then.
5. CR-C-04: forward `bb_stg_fs.c` helpers to A1 platform FS/RNG once A states the API is stable.
6. Release-config Windows run on the integrated head, once items 1–3 make the matrix green.
7. Still unverified on Windows: paths >260 chars and open-handle (sharing-violation) behaviour, which need dedicated tests. Unicode and space paths are now exercised by every suite above.

## v1.1.0 adoption (CR-001 r4) — 2026-12-08

Baseline: `phase02/integration@299f3f8` (A2 PR #17 @ 70e762d, contract v1.1.0, CR-001 r4) merged into
`phase02/storage` by a normal merge, merge commit `4a88475` (parents `aed0c78`, `299f3f8`). **QA PR #20 is NOT merged into
integration** (open at `252ef3b`; it only touches `qa_net_policy.c` and E docs), so it is not part of this baseline.
F-20 harness correction (`stg_arg`, UTF-8 child argv) is preserved unchanged.

| Item | Status | Where / evidence |
|---|---|---|
| `bbf_storage_ext.h` in the real configuration | implemented, every function | `src/storage/*.c`; `test_storage_ext` |
| stub configuration | every v1.1.0 function `BBF_E_NOT_IMPLEMENTED`, owned NULL + err, out-params cleared | `bbf_storage_ext_stub.c`; `test_storage_seed` |
| test hooks / raw `sqlite3*` private | hooks only in OBJECT lib `bb_storage_testhooks` (`BB_STG_TEST_HOOKS`) linked by tests/storage; `libbb_storage.a` has 0 `bb_stg_test_*` symbols (nm) | `src/storage/CMakeLists.txt` |
| single SQLite (CR-C-02) | links `bbf_sqlite3` only; no fetch/build in storage | same |
| CR-C-04 forwarding | join/exists/mkdirs/remove/rename/read/atomic write, sha256, random, uuid → platform; disk-full tests via `bbf_fault_set`. Private per table: stat, list_dir, copy_file, rmdir. **Interim:** Windows paths ≥ 240 bytes use C's `\\?\` shim (platform helpers have no long-path support), and a `BBF_E_IO` from `bbf_sha256_file` is re-classified (sharing violation → `BBF_E_BUSY`) — both requested from A as CR-C-05 | `bb_stg_fs.c` |
| settings `fell_back` 0/1/2 (F-19) | done | `test_storage_settings`; E `qa_settings` 13/0 |
| `ui.*` schema (B REQ-5) | known keys validated on set (`BBF_E_ARG`), invalid stored value reads as default, ≤ 256 bytes printable UTF-8, unknown `ui.*` preserved | `bb_stg_settings.c` |
| cross-process restore/downgrade exclusion (F-18.3) | `workspace.lock`, LockFileEx/flock, never waits; handles hold shared, restore/downgrade exclusive before any file access; GC guard fails closed on a locked workspace | `test_storage_ext`; E `qa_storage_mp` 7/0 |
| asset path policy (F-18.2) | `bbf_path_is_local` immediately before every stat/hash in register, quick/deep check, relink; refusals record and change nothing | `test_storage_ext` |
| pin identity (F-13/F-18.4) | `bbf_version_package_valid` + byte-exact match | `test_storage_ext` |
| JSON shapes (F-18.1) | exact key sets asserted for every `*_json` | `test_storage_ext` |
| package registry for D (PR #16, REQ D-03) | storage-private proposal `bb_storage_pkgreg.h` (packages.db, migration 1, CAS document, journal, atomic commit + retire, legacy `registry.json` import, fail-safe on pending file journal). **Not a contract**: D cannot call it until A publishes it (CR-C-05); DEC-011 layout still open for C+D | `test_storage_pkgreg` |
| long Unicode paths, sharing violation, disk full, crash, rollback, backup integrity | Windows-verified (see evidence) | `test_storage_winpaths`, `test_storage_migrate`, `test_storage_faults` |

### Requests raised
- **CR-C-05 (A):** (1) long-path (`\\?\`) support in `bbf_mkdirs`/`bbf_rename`/`bbf_remove`/`bbf_read_file`/
  `bbf_write_file_atomic`/`bbf_sha256_file` (1024-byte buffers, no prefix today); (2) `bbf_sha256_file` to map
  `ERROR_SHARING_VIOLATION` to `BBF_E_BUSY` like `map_win_err`; (3) publish the package-registry persistence interface
  (`bb_storage_pkgreg.h` as proposed, or a revision) for D. C deletes its shims when (1)–(2) land.
- **F-23 (E):** `tests/acceptance/qa_storage_mp.c:90` fails `-Werror=format-truncation` (`rel[700]` ← `ready[700]` +
  ".release") as soon as `QA_HAVE_STORAGE_EXT=1`, i.e. once storage implements `bbf_store_restore`. This breaks the
  release and debug-asserts builds of `phase02/storage` (run 48066211801: jobs 147476801613, 147476801317; stubs
  147476800838 passed). C does not edit E's file on this branch. For evidence only, branch `phase02/storage-evidence`
  carries a two-character widening (`rel[720]`, no logic change) on top of the storage head; it is not for merge.

### Windows evidence (windows-2025, MSYS2 UCRT64, locked toolchain)
| Head | Run | Job (config) | Result |
|---|---|---|---|
| `phase02/storage@4dc4887` (checkpoint 2) | 48067679646 | 147481891812 stubs | **success** (test_storage_seed: every v1.1.0 function NOT_IMPLEMENTED) |
| same | 48067679646 | 147481891248 release / 147481891728 debug-asserts | **failure: build** — F-23, E's `qa_storage_mp.c:90` `-Werror=format-truncation`; no test ran |
| `phase02/storage-evidence@9dd9d9e` (= 4dc4887 + F-23 widening only) | 48067726928 | 147482056450 release | **success**, 41/41 (skipped 2: qa_packages, qa_ui BLOCKED on D/B) |
| same | 48067726928 | 147482056561 debug-asserts | **success**, 41/41 (fault_injection=on: settings_disk_full, restore_disk_full checked) |
| same | 48067726928 | 147482056939 stubs | **success**, 31/31 |

Release and debug-asserts on the evidence head: all 10 C suites pass (core, migrate, outbox, assets_pins, settings,
faults, ext, pkgreg, winpaths, measure); E `qa_storage` 34/0, `qa_settings` 13/0, `qa_storage_mp` 7/0 (two-process,
killed-holder lock release); `long_path_db_utf16_units=384`, `sharing_violation=checked`. Release has no fault injection,
so its disk-full cases print NOT RUN (they are not counted as passes). The evidence head differs from the storage head only by
E's file; the storage branch itself stays red in release/debug-asserts until E fixes F-23.

### Remaining dependencies
1. E: fix F-23 (`qa_storage_mp.c` buffer), then rerun release/debug-asserts on the integrated head.
2. A: CR-C-05 (long-path platform helpers, sharing-violation mapping in `bbf_sha256_file`, publish the package-registry
   interface); C removes its shims after (1)–(2).
3. C+D: DEC-011 final layout (`packages.db` vs one file); D moves `pkg_registry.c` onto the published interface.
4. QA PR #20 is not integrated (not a storage dependency).
5. Live sync (TB-009) stays Phase 03; outbox verified against the deterministic fake remote only.
