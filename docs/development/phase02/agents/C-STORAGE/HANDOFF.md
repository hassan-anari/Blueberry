# C-STORAGE handoff — Phase 02 storage & domain foundation

| | |
|---|---|
| Role | C-STORAGE |
| Branch / PR | `phase02/storage` → `phase02/integration`, Draft PR #15 |
| Baseline | `0b499421cc89db648535dce2583aa41826ffb998` (G0 GO) |
| Contract | v1.3.0 (PH02-CR-003 r2, frozen at `870f086`): `bbf_storage.h`, `bbf_settings.h`, `bbf_storage_ext.h`, `bbf_pkgreg.h` — implemented incl. installed-version membership; **no header edits by C** |
| Last verified remote SHA in this file | see § v1.2.0 final candidate (the newest PR #15 comment carries the current head) |
| Status | Phase 02 Storage final candidate (v1.3.0, CR-003 §7 C adoption) for independent acceptance. See § v1.3.0 final candidate |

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

> **Superseded statements (2026-12-08, v1.2.0 sync).** QA PRs #20, #21, #23 and #24 are merged into integration and are
> part of baseline `2baa1ed`. F-23 is fixed upstream; `phase02/storage-evidence` is obsolete and must not be merged.
> CR-C-05 is accepted and C's shims are removed. The storage-private `bb_storage_pkgreg.h` is replaced by the public
> `bbf_pkgreg.h`. The current state is § v1.2.0 final candidate.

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

## v1.2.0 final candidate (contract v1.2.0, CR-002 r2, DEC-011) — 2026-12-08

### Baseline sync
`phase02/integration@2baa1ed8a1442c7c09d9f95ecce8c192dbd9e091` ("PH02 CR-002 r2 ACCEPTED", tree `12752dad`) was merged by a
normal, non-rewriting merge: merge commit `7bb650a02ac91093bf8e57b6443f64b87e1d3a59` (parents `599fdae`, `2baa1ed`).
There were no conflicts, and the merge changed no storage-owned file. Windows CI on the merge (run 48108352756) was green
in all three configs.

### What changed (storage-owned paths only)
| Item | Implementation | Tests |
|---|---|---|
| CR-C-05 adoption | The `lp_*` long-path shim, `is_long`/`BB_STG_LONG` and the `bbf_sha256_file` BUSY re-classification are deleted from `bb_stg_fs.c`. Every forwarded call goes to the platform at any path length. Private helpers with no contract equivalent (stat, list_dir, rmdir, OS lock, temp-orphan check) apply exactly the platform rule: drive paths of 240+ UTF-16 units use `GetFullPathNameW` plus `\\?\`, and rooted forms pass through verbatim. `bb_stg_sqlite_open` keeps its `win32-longpath` VFS selection: that is SQLite's own file layer, which the platform helpers do not cover. It is not a duplicate of the shim. | `test_storage_winpaths` (long Persian root; db, settings, pkgreg backup/restore), sharing violation, disk full, `test_storage_faults`, `test_storage_migrate` |
| F-34 settings cleanup | `bb_stg_tmp_orphan`: a `<t>.<pid hex>-<n hex>.tmp` is removed only when its writer process no longer exists. A live process (including access-denied, reused pids and this process) keeps its temp; this process's own temps are removed only after 1 h. Legacy `<t>.tmp`/`.bbtmp` are removed only after 10 min. Used by settings open (limited to `settings.json.*`) and the workspace/backups/temp sweep. `.restoring` is swept only in the workspace directory, under the shared lock. | `test_storage_settings`: dead-pid orphan removed, live other-process and own-process temps kept, legacy fresh temp kept, a 300-save vs 300-open two-process race with no lost save, and no temp left after disk full. `test_storage_faults`: sweep |
| DEC-011 `bbf_pkgreg.h` | `bb_stg_pkgreg.c`. One `packages.db`, migrations 1→2 (fences, append-only fence history with commit rev, incarnation, legacy decision), synchronous=FULL, quick_check first. CAS commit of doc + journal put/retire + fence set/clear in ONE transaction. `bbf_pkgreg_fenced` is a fresh read. 2 s bounded BUSY. `packages.lock` shared per handle; restore takes it exclusive without waiting. Verified online backup. Restore verifies identity (VERIFY), damage (VERIFY), newer schema (INCOMPATIBLE) and open journal/fences (STATE). It keeps `packages.db.pre-restore-<ms>`, sets rev above both histories and renews the incarnation. Idempotent legacy import. `bbf_pkgreg_bind_storage` (once; test hook to rebind). Stubs in `bbf_pkgreg_stub.c` (all NOT_IMPLEMENTED; `fenced` < 0). `bb_storage_pkgreg.h` is deleted. | `test_storage_pkgreg` (189 checks), `test_storage_seed` (stub) |
| Pin protocol | `bbf_pin_add`: P0 fresh probe → P1 durable pin commit (state `pending` + epoch) → P2 fresh probe on a NEW connection after the commit → P3 release with a reason, or P4 verified. Refused inside an explicit transaction (D11-3) and while unbound (`BBF_E_UNAVAILABLE`). | interleavings via test hook: fence set, fence retired before P2, registry restored |
| Workspace schema 3 | `0003_pin_verify`: `package_pin_state(pin_id, state pending/restored/released, epoch, reason)`. Reversible when empty. Pin rows stay immutable. | `test_storage_migrate` (v1→v3, rollback plans) |

### D11-1..D11-9: storage-owned parts and D-owned obligations
| | Storage (implemented) | D obligation (documented, not implemented by C) |
|---|---|---|
| D11-1 | Persistent set `<user_root>/workspace-set/<id>`, written durably at create and on open; pre-existing workspaces are recorded on the first reference check. `bbf_store_package_referenced` counts every workspace directory plus every recorded workspace. A recorded workspace that is missing, locked (restore/downgrade), unreadable or of an unknown schema → error (fail closed). Storage never removes a marker; there is no workspace-delete API. | Treat any error from `bbf_store_package_referenced` as R2e (revert, delete nothing). |
| D11-2 | P2 opens a new SQLite connection after P1's commit returned, and reads fence + epoch in one fresh transaction under the shared `packages.lock`. An epoch change between P0 and P2 also refuses. **Residual before P0 → CR-C-06.** | Interim post-pin re-check (CR-C-06). |
| D11-3 | Both databases run synchronous=FULL in WAL. `bbf_pkgreg_commit` and `bbf_pin_add` are durable at return. `bbf_pin_add` refuses inside an explicit transaction. | Run R1/R3/R4 as separate commits, in order. |
| D11-4 | Fences are cleared only by an explicit `fence_clear`; journal entries persist until `journal_retire`; both survive crash and reopen. | Clear the fence and retire `removing:committed` only after every file is confirmed deleted; keep both on a partial delete. |
| D11-5 | `bbf_pkgreg_fenced` (fresh read, < 0 = fenced). A duplicate `fence_set` → `BBF_E_CONFLICT`. Pins of a fenced version are refused. | Refuse install/reinstall while `bbf_pkgreg_fenced` != 0. |
| D11-6 | Workspace restore writes `pins.reconcile` before activation. The next open marks unreleased pins `restored` (still counted, listed with `fenced`). Never verified implicitly, never released or collected silently. | Reconcile restored pins against the registry; release the stale ones with `bbf_pin_release`. |
| D11-7 | `bbf_pkgreg_restore` refuses while journal entries or fences are open (STATE), keeps the replaced DB, moves rev forward and renews the incarnation (stale CAS fails; straddling pins refuse). Identity/damage/schema checks. | Verify installed versions against signed inventories after a restore; mark missing/partial versions not installed. packages.db first, then workspaces, as resumable steps. |
| D11-8 | The legacy decision is recorded once (`legacy_checked`, sha256). A `registry.json` written later (rollback to a pre-DEC-011 build) is recorded (`legacy_divergence_*`), reported in `info.report` on every open, and never re-imported. Schema-1 (proposal) databases migrate to 2 without import. | Block rollbacks below DEC-011, or reconcile on the divergence report. |
| D11-9 | `bbf_pin_list_json` additive keys: `state` (verified/unverified/restored/released), `fenced` (true/false/null), `released_reason`. Pending/restored pins are counted and releasable. Storage releases only inside `bbf_pin_add`'s own P3, and records the reason. | Present stale pins; offer removal. |

### Contract request raised
**CR-C-06** (`CR-C-06.md`, to A): `bbf_pin_add` cannot exclude a version that was completely removed **before** the call,
because the caller's registry observation is not an input. The reproducible case is in `test_storage_pkgreg`
("OBSERVED CR-C-06 residual ... BBF_OK"). It proposes the additive `bbf_pin_add_observed(..., observed_rev, ...)`;
storage already records the commit rev of every fence event. It also asks A to document the three additive
`bbf_pin_list_json` keys. No semantics were invented beyond the accepted header: the residual is reported, not hidden.

### Downstream adoption (D and A)
1. A (composition root): call `bbf_pkgreg_bind_storage(<packages_root>)` once at startup, before any `bbf_pin_add`.
2. D: replace `pkg_registry.c` file persistence with `bbf_pkgreg_open/get/commit`. Finish legacy `journal.json`
   recovery first (open returns `BBF_E_STATE` while it holds entries). Removal: R1 commit {fence_set, journal_put
   "removing:fenced", doc}; R2 `bbf_store_package_referenced` (error or > 0 → revert); R3; R4 delete, then
   {journal_retire, fence_clear}. Never open SQLite.
3. D: check `bbf_pkgreg_fenced` before install; apply the interim post-pin re-check until CR-C-06.
4. Consumers of `bbf_pin_list_json` must ignore unknown keys (only additive keys were added).

### Checkpoints (remote SHAs, verified after each push)
| Commit | Content | Windows CI |
|---|---|---|
| `7bb650a02ac91093bf8e57b6443f64b87e1d3a59` | merge of `2baa1ed` | push run 48108352756, PR run 48108372531: release / debug-asserts / stubs **success** |
| `68d1314e1cfb9ade5c720c117e3274a76516c73e` | checkpoint 1: public `bbf_pkgreg`, CR-C-05, F-34, D11 | runs 48113372225 / 48113390752 / 48113430473: **build failure** in release + debug-asserts (`test_storage_pkgreg.c:55`, `-Werror=unused-but-set-variable`, runner GCC); stubs success |
| `0024cf090f164df480754ba2051d4a403a3d7fa7` | checkpoint 2: warning fix, CR-C-06, HANDOFF | runs 48115357843 / 48115360562 / 48115370154: release + debug-asserts **1 failure**: `test_storage_settings` live-writer race, saves 101–102 of 300 → BBF_E_BUSY (F-37 below); stubs success |
| `494667cdd65a0bb6087dafffa6734d5d9a8487f5` | checkpoint 3: bounded retry on BUSY in atomic writes | **success, all configs**: push 48118245884 (jobs 147661417515 release, 147661416700 debug-asserts, 147661417269 stubs); PR 48118260189 (147661468874, 147661469465, 147661469360); heavy dispatch 48118249215 (147661438506 release, 147661438054 debug-asserts, 147661438547 stubs) |

### Verified evidence: `494667c`, heavy dispatch run 48118249215
| Config (job) | CTest | Storage suites | E QA (accepted suites, unmodified) | Heavy |
|---|---|---|---|---|
| release (147661438506) | 48/48 passed; 2 **Skipped**: qa_packages, qa_ui (E BLOCKED on D/B, not storage) | all 10 pass | qa_storage 34/0, qa_settings 13/0, qa_storage_mp 7/0, verdict PASS | test_lifecycle_soak 1/1 (8/0, 300 cycles) |
| debug-asserts (147661438054) | 48/48 passed; same 2 Skipped | all 10 pass, with fault injection | same, PASS | 1/1 |
| stubs (147661438547) | 38/38 passed; Skipped: qa_crypto, qa_storage, qa_settings, qa_packages, qa_ui, qa_storage_mp (BLOCKED by stub configuration, as designed) | test_storage_seed incl. `bbf_pkgreg` stubs (all NOT_IMPLEMENTED, fenced < 0) | n/a (stub) | NOT RUN (the workflow runs heavy only in non-stub configs) |

Storage markers on Windows (release and debug-asserts): `registry_basics`, `registry_crash`, `registry_cas_processes` (4
processes × 50 CAS increments, no lost update), `registry_disk_full`, `registry_legacy`, `registry_refusals`,
`restore_busy_other_process`, `registry_backup_restore`, `pin_interleavings` (fence set / fence retired before P2 /
registry restored), `pin_stale_reporting`, `pin_restore_reconcile`, `workspace_set_fail_closed`, `pkgreg_long_path`,
`settings_orphan_temps`, `settings_live_writer_race`, `asset_path_policy`, `cross_process_lock`, long workspace DB path
318 units, `sharing_violation=checked` (A's long-path suite). The `OBSERVED CR-C-06 residual ... BBF_OK` line prints in both
configs; it is an observation, not a pass.

### Skipped / BLOCKED / NOT RUN (listed separately, never counted as passes)
- **Release:** `settings_disk_full` and `restore_disk_full` (settings, winpaths, pkgreg) are NOT RUN, because fault
  injection is compiled out. They run and pass in debug-asserts. The SQLite-VFS disk-full cases (`registry_disk_full`,
  `test_storage_faults`) run in every config.
- qa_packages (3 BLOCKED) and qa_ui (1 BLOCKED): E suites waiting on D/B; not storage.
- Stubs: every real-implementation QA suite is BLOCKED by configuration; heavy NOT RUN.
- `reason_online_only` / CLOUD_PROVIDER: NOT RUN (A's suite; needs a real cloud placeholder).
- Long paths with live sharing violations on the *same* long path: covered only by A's `test_longpath`
  (`sharing_violation=checked`), not by a storage-specific long-path sharing case.
- Local Linux (non-authoritative): A's `test_file` fails one hard-link APPEND case in this sandbox (A-owned, unrelated). One
  `-j8` run showed a single failed reopen after the killed restore in `test_storage_ext`; it did not reproduce in 10 further
  parallel runs or on Windows, and a diagnostic message is now printed if it recurs.

### F-37 (to A, P3): platform reader blocks rename-over
`bbf__read_chunks` (`bbf_read_file`, `bbf_sha256_file`) opens with `FILE_SHARE_READ | FILE_SHARE_WRITE`, without
`FILE_SHARE_DELETE`. So `bbf_write_file_atomic`'s final `MoveFileExW` fails (BUSY) while another process reads the
target. No data is lost. Storage retries up to 20 × 25 ms (`bb_stg_write_file_atomic`). Suggested fix (A): add
`FILE_SHARE_DELETE` to the reader. Evidence: run 48115357843, `test_storage_settings` "save 101: settings not saved".

### Candidate
Storage candidate head for acceptance: `494667cdd65a0bb6087dafffa6734d5d9a8487f5` (code). The HANDOFF-only commit after it
is `[skip ci]` and changes no code. Nothing has been merged; no main/integration change, release, deployment, waiver or
Phase 03 work.

## v1.3.0 final candidate (contract v1.3.0, CR-003 r2 §7 C adoption) — 2026-12-09

### Baseline sync
- Verified before syncing: PR #26 (`514ca1f`) merged into `phase02/integration` as `b4bfb861f4d9ee16937ecd70570faf16230b6621`,
  QA PR #25 (`ca81fb1e`) as `f3d7ab4e5f719333048a5f0e8c4b2bb66979702b`; accepted/frozen record `870f086f012b99eb91ea14bae1f0c9896cd197df`.
- Normal merge of `phase02/integration@870f086` into `phase02/storage@d0d3ac6`: remote merge commit
  `82731c3a54760aec220e061deedeb6e497c41bb8` (no conflicts). The storage change after it touches only C-owned paths
  (`git diff 870f086..HEAD` outside `src/storage/**`, `tests/storage/**`, C docs: empty). No shared header, workflow or
  QA-owned test was modified. Accepted v1.2.0 behaviour (storage, settings, locking, backup, migration, recovery,
  legacy `bbf_pin_add`, F-34 sweep, D11-1/6/8/9) is unchanged; its suites pass unmodified apart from the expected
  schema numbers (packages.db 3, workspace 4) and the new `installed` pin-list key.

### What changed (storage-owned paths only)
| §7 C item | Implementation |
|---|---|
| C1 membership | `packages.db` tables `pkgreg_member` (authoritative installed set, never derived from the document), append-only `pkgreg_member_event` (add/remove/reset/valid/invalid with commit rev and a note), meta `membership_valid`. `bbf_pkgreg_commit_ex`: one SQLite transaction in the header order (CAS, document, journal put, journal retire, fence clear, reset, remove, add, fence set, mark_valid), then the invariant check "no fenced member" over the resulting state (`BBF_E_STATE`, nothing changed). Add of a fenced pair `BBF_E_STATE` (D11-5), remove absent `NOT_FOUND`, add present `CONFLICT`, bad change abi/size `INCOMPATIBLE`. `bbf_pkgreg_commit` = `commit_ex(m = NULL)`. `bbf_pkgreg_installed`: one autocommit statement (new read transaction), `BBF_E_STATE` while INVALID. `bbf_pkgreg_membership_json`: `{"valid","rev","installed":[{package_id,version,since_rev}]}` ordered by id, version. INVALID on create, schema migration, legacy import, restore and reset. |
| C1a schema increment (CR3-01) | Schema 3 = registered migration; `pkgreg_migration` stores the SHA-256 of every step's SQL and is verified at every open (mismatch `BBF_E_FORMAT`). An existing schema 1/2 registry migrates only after a verified pre-migration backup beside it (`packages.db.pre-migration-s<from>-<ms>`: online snapshot, integrity check, registry identity, source schema re-read); without it nothing is migrated. A newer schema is refused (`BBF_E_INCOMPATIBLE`) by a read-only header peek before WAL setup, integrity check, migration or any write; the membership/fence probes and backup verification refuse it too. A restored older backup is migrated on the staged copy (the backup file stays untouched) with the set INVALID. S19 test included. `registry_changed` is a distinct release reason. |
| C2 `bbf_pin_add_verified` | V0..V4 (`bb_stg_pins.c`, probe `bb_stg_member_probe`): fresh probes on a new connection with the shared `packages.lock`; epoch `<incarnation>:<max fence seq>:<max membership seq>` over ALL versions; V2 order: new incarnation → `registry_changed`, INVALID → `membership_invalid`, fenced → `fenced`, not a member → `not_installed`, any other event → `registry_changed`, unreadable → `registry_unreadable` (status BUSY/UNAVAILABLE). V4 deletes the pending state and writes the immutable historical proof in one transaction. A registry not yet migrated to schema 3 reads as INVALID. |
| C2 `installed` key | Workspace schema 4 (`m0004_pin_installed.h`, reversible while empty): `package_pin_installed(pin_id, epoch, verified_ms)`, update/delete refused by triggers. `bbf_pin_list_json` adds `"installed": true` only for V4 pins; legacy pins and every other pin `false`. Historical only (CR3-03). |
| C2 legacy | `bbf_pin_add` unchanged (per-version fence epoch, P0..P4); documented in code as never proof of installation. |
| C3 binding | `bbf_pkgreg_bind_storage` already copied the path, same path `BBF_OK`, other path `BBF_E_STATE`; now tested (buffer reuse). |
| C4 stubs | `bbf_pkgreg_commit_ex`, `bbf_pkgreg_installed` (`BBF_E_NOT_IMPLEMENTED`, "not installed"), `bbf_pkgreg_membership_json` (NULL + err), `bbf_pin_add_verified` (out_pin_id cleared); `test_storage_seed` asserts them. |
| C5 tests | New `tests/storage/test_storage_membership.c` (S1..S19 storage side). `test_storage_pkgreg`: the CR-C-06 print is kept as an observation of the documented legacy guarantee and followed by a passing assertion that `bbf_pin_add_verified` refuses the same version. |
| C6 F-37 | The bounded atomic-write retry (20 × 25 ms on `BBF_E_BUSY`) is kept until E re-runs `settings_live_writer_race` on the integrated tree. |

### Scenario matrix (storage side; `test_storage_membership`, markers in the CI log)
| | Where | Result |
|---|---|---|
| S1 | removed R1..R4 before the call | V0 `BBF_E_STATE`, nothing written (legacy `bbf_pin_add` still `BBF_OK`: observation) |
| S2 | never installed | V0 `BBF_E_STATE`, nothing written |
| S3 | hook R1 between V1 and V2 | released `fenced`, `BBF_E_STATE` |
| S4 | verified pin counted by `bbf_store_package_referenced` | count includes it (R2 reverts) |
| S5 | fence retired (R4) | still not a member, refused |
| S6 | reinstall after R4 | accepted |
| S7 | removal + reinstall between V0 and V2 | released `registry_changed` |
| S8 | restored / INVALID set | refused until `mark_valid`; restored members kept for D (`valid:false`) |
| S9 | restore between V0 and V2 | released `registry_changed` (new incarnation) |
| S10 | no caller observation is an input | by construction (signature) |
| S11 | 2 processes × 15 verified pins of one version | all 30 succeed, counted 30 |
| S12 | membership or fence event on another version between V0 and V2 | released `registry_changed` |
| S13 | crash after V1 (`storage.pinv.after_commit`) | pending, `unverified`, `installed:false`, counted, releasable |
| S14 | crash inside `commit_ex` (`storage.pkgreg.commit.before_commit`) | nothing of document/journal/fence/membership/events applied; without the crash all of it |
| S15 | R1 → R2e (re-add) and R1 → R3/R4 (stays absent) | as specified |
| S16 | unbound / locked registry / unreadable at V2 | `UNAVAILABLE` / `BUSY`, nothing kept (V2: released `registry_unreadable`) |
| S17 | legacy import, first v1.3.0 open of a schema-2 registry | INVALID (`legacy_import` / `migrated` events) |
| S18 | workspace restore with a verified pin | `state:restored`, unreleased, counted |
| S19 | schema-2 writer removes a version after the v1.3.0 registry had it as member | refused while schema 2; re-migrated INVALID (second pre-migration backup); after `mark_valid` refused `not installed` |
| also | newer schema byte-for-byte unchanged, no WAL; checksum mismatch refused; pre-migration backup failure → no migration; crash inside migration 3 → still schema 2; invariant/ordering/reset/mark_valid; append-only history | pass |

D11-1..9: D11-1 (persistent set, unchanged code), D11-2 (V2 fresh read on a new connection after V1), D11-3 (V1 durable,
commit_ex durable, refusal inside an explicit transaction), D11-4 (unchanged), D11-5 (membership add of a fenced pair
refused), D11-6 (restored pins, unchanged), D11-7 (restore INVALID), D11-8 (legacy decision never re-imported,
unchanged), D11-9 (`installed` key, nothing collected silently) — all exercised by the existing suites plus the matrix above.

### Checkpoints (remote SHAs, verified after each push)
| Commit | Remote SHA | Evidence |
|---|---|---|
| merge `870f086` | `82731c3a54760aec220e061deedeb6e497c41bb8` | (built as part of the next) |
| checkpoint 1 (code) | `707ef64d5e7eb12377a618a9c4db72d1fd624b79` | push run 48165273659 (jobs debug-asserts 147828340727, stubs 147828341333, release 147828342258), PR run 48165286695 (stubs 147828391118, release 147828391752, debug-asserts 147828391814): all green |
| final heavy (dispatch `heavy=true`, ref `707ef64`) | same | run 48165957933: release 147830820160, debug-asserts 147830820011 (heavy step ran: label `heavy` = `test_lifecycle_soak` 8/0, 1/1), stubs 147830819606 (heavy skipped by design); all green |

Windows evidence on `707ef64` (push run): release and debug-asserts 51/51 CTest, stubs 40/40; `test_storage_membership`
185/0 in both real configs; `test_storage_pkgreg` 192/0 (debug-asserts) and 188/0 (release: fault injection compiled out);
qa_cr003 17/0, qa_storage 34/0, qa_storage_mp 7/0 (stubs: BLOCKED by configuration), `settings_live_writer_race=checked`.
qa_registry_real BLOCKED (needs D's test-trust library in the same tree).

### Combined tree for Packages
D can consume the real implementation by merging `phase02/storage@707ef64` (or later) into a test branch with PR #16.
No D file is touched here; `bbf_pkg_*` / `bbf_update_resume_restore` remain D's (§7 D).

### Open / not done (explicit)
- Combined C+D acceptance (qa_registry_real, D's adoption step, verified pins for every holder) needs D's implementation.
- F-37: retry stays; E re-runs `settings_live_writer_race` on the integrated tree.
- Release-config disk-full fault injection: NOT RUN (compiled out), passes in debug-asserts.
- Local Linux (non-authoritative): `test_storage_ext` killed-restore reopen can report BUSY under parallel ctest load in
  this sandbox (also on the merged tree before this change); serial runs and Windows pass.
- CR-C-06 is superseded by CR-003 (membership, proposal D); `CR-C-06.md` marked accordingly.

### Candidate
Storage v1.3.0 candidate head for acceptance: `707ef64d5e7eb12377a618a9c4db72d1fd624b79` (code). The HANDOFF-only commit
after it is `[skip ci]` and changes no code. Nothing has been merged; no main/integration change, release, deployment,
waiver or Phase 03 work. The "heavy" CI label in this tree is A's lifecycle soak; the combined C+D heavy (G3) waits for D.
