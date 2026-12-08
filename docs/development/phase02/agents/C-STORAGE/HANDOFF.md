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
