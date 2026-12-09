# C-STORAGE handoff — Phase 03 storage, domain persistence and desktop sync foundation (PH03-C01)

| | |
|---|---|
| Role | C-STORAGE. Working directly for the owner, who manages cross-agent dependencies and integration |
| Branch / PR | `phase03/storage` → `phase03/integration`, **Draft PR #34** (https://github.com/hassan-anari/Blueberry/pull/34) |
| Baseline | `main@001b5419ecad1b202c7d56b09a9263e18f31ed44`. The branch starts from the accepted bootstrap `phase03/integration@823c40a62c5a132a29c6cbaee1296cb4587d6d27`, a descendant of the baseline that adds the CP-01 docs and `phase03-build.yml`. The `phase03/storage` ref was fast-forwarded (no force) |
| Frozen inputs | `contracts/v1/**` (blueberry.* 1.0.0, QA GO `80a892a`, unchanged); native contract 1.3.0 (`include/bbf/**`, unchanged); Phase 02 storage v1.3.0 as merged in main |
| Last verified remote SHA | see the newest `[PH03][C]` PR comment. This file cannot carry its own SHA |
| Status | **READY-FOR-REVIEW** at code head `cd7bd63fc751ab2cefa56bb4e1910ea2eba6077f`: Windows x64 release / debug-asserts / stubs green (§ CI). Open items are owner/F decisions (CR-C-P03-01), not unimplemented scope. Not merged |

## Owned paths (only these were written)
- `src/storage/**`
- `tests/storage/**`
- `docs/development/phase03/agents/C-STORAGE/**`

Not touched: `include/bbf/**`, root build, `cmake/**`, workflows, `contracts/**`, `tools/**`, UI, backend, and other roles' tests.

## What was built
| Area | Files | State |
|---|---|---|
| **m0005 / schema 5** (atomic step + C backfill hook in the same transaction; checksum covers the hook id; irreversible, so rollback restores the verified pre-migration backup) | `migrations/m0005_sync.h`, `bb_stg_migrate.c` (hook support), `bb_stg_entity.c` `bb_stg_m0005_backfill` | Implemented and tested |
| ContentStage `stage` + `legacy_status` (a non-stage Phase 02 status is kept verbatim; nothing dropped) | m0005, `bb_stg_content.c` mutate | Implemented and tested |
| Revisioned entity store: `entity_head` + immutable `entity_revision` keyed (kind, id, rev, sha256); RFC 8785 digests; tombstones; no resurrection (DB trigger); immutable scope | m0005, `bb_stg_entity.c`, `bb_stg_json.c` (strict I-JSON parser + JCS) | Implemented and tested |
| Projection onto the Phase 02 tables (workspace/brand/content_item + `content_revision`) in the same transaction; Phase 02 API writes are mirrored as entity revisions | `bb_stg_entity.c`, `bb_stg_content.c`, `bb_stg_workspace.c` | Implemented and tested |
| Sync metadata (link state, account/tenant/device bound once, cursor, snapshot state/watermark) | `sync_state`, `bb_stg_sync.c` | Implemented and tested |
| Outbox: reconcile fields (op_kind, sha256, base, changed_fields), exact ACK of rev **and** digest (also a DB trigger), `blocked→pending`, `conflict→failed`, Phase 03 claim predicate (resolved conflict stops blocking), revision-aware reconcile mapping | m0005, `bb_stg_outbox.c`, `bb_stg_sync.c` | Implemented and tested |
| Push batch construction (in_flight durable before the body is returned) and OpResult mapping per reader profile (an unprocessable item becomes unknown) | `bb_sync_push_begin/_result` | Implemented and tested |
| Typed conflicts + resolution (take_remote / keep_local / merged with merge.v1 policy + digest check), remote-revision cache, later unsent ops marked obsolete | `bb_conflict_*`, `remote_revision` | Implemented and tested |
| Pull: page + cursor in ONE transaction; fast-forward, duplicate replay, divergent → cached, tombstones, quarantine (unknown kind, digest, scope, dependency, resurrection) with retry; snapshot recovery | `bb_sync_apply_changes`, `bb_sync_snapshot_*`, `sync_quarantine` | Implemented and tested |
| Account separation and logout purge (remote cache + quarantined server payloads; cursor reset when quarantined items were dropped; outbox kept) | `bb_sync_logout/resume/account_check`, trigger `sync_state_account_bound` | Implemented and tested |
| Workspace/brand lifecycle (rename as revision, local archive, brand archive as revision), persistent selection with safe fallback | `bb_workspace_*`, `bb_brand_*`, `bb_selection_*` | Implemented and tested |
| Autosave drafts (no revision per save; one revision + op at commit; crash-safe) | `autosave_draft`, `bb_autosave_*` | Implemented and tested |
| Tombstone payload purge (evidence kept; acknowledged tombstones only when linked) | `bb_purge_tombstoned_payloads` | Implemented and tested |
| Public API | `src/storage/bb_storage_sync.h` (storage-private) | **Proposed** in `CR-C-P03-01.md` |

### Not done / blocked by decisions (see CR-C-P03-01 §2–3)
- **O-1:** whole-workspace deletion conflicts with D11-1.
- **O-2:** purge of Phase 02 `content_revision` snapshots needs a trigger change.
- **F-1:** terminal edge for obsoleted ops.
- **F-2:** idempotency key after a rebase is a documented convention; F should confirm it.
- **F-3:** workspace ops run in brand scope.
- **Derived-data invalidation on delete:** there is no local index or search table yet, so there is nothing to invalidate. This is noted for the phase that adds one.

## Tests (local Linux aarch64, gcc 14.2, SQLite 3.54.1; non-authoritative, Windows CI is authoritative)
Reproduce:

```
cmake -S . -B build -G Ninja -DBB_FETCH_DEPS=ON
cmake --build build
ctest --test-dir build -L storage
```

| Suite | Checks | Result |
|---|---|---|
| test_storage_core | 115 | PASS (unchanged) |
| test_storage_migrate | 92 | PASS. Only change: the expected backup name `pre-migration-v1-to-v<latest>-`. The Phase 02 rollback/downgrade scenario now runs explicitly at schema 4 (`bb_stg_test_set_target_schema(4)`), keeping its exact semantics |
| test_storage_outbox | 130 | PASS (unchanged) |
| test_storage_assets_pins | 62 | PASS (unchanged) |
| test_storage_settings | 86 | PASS (unchanged) |
| test_storage_faults | 51 | PASS (unchanged) |
| test_storage_ext | 68 | PASS (unchanged; Phase 02 JSON key sets unchanged) |
| test_storage_pkgreg | 188 | PASS (unchanged) |
| test_storage_membership | 185 | PASS (unchanged) |
| test_storage_winpaths | 36 | PASS (unchanged) |
| test_storage_measure | 15 | PASS (numbers below) |
| **test_storage_m0005** (new) | 182 | PASS |
| **test_storage_contract** (new) | 581 | PASS |
| **test_storage_sync** (new) | 150 | PASS |

**What the new suites cover:**
- **test_storage_m0005: upgrade from the actual Phase 02 schema.** The checksums of steps 1–4 in the upgraded file are asserted equal to SHA-256 values computed independently from `main@001b541`'s migration sources. It covers:
  - data preservation and the `legacy_status` mapping;
  - 12 revision digests recomputed;
  - outbox identity backfill;
  - the in-flight → unknown transition;
  - interrupted migration: the child is killed at `storage.m0005.backfill`, `storage.migrate.v5.mid` and `storage.migrate.v5.before_commit`, then durable state is checked to be exactly schema 4, then the reopen completes;
  - fail-closed handling of schema 6 and of a tampered step 5 checksum;
  - a Phase 02 DB with missing history is refused, unchanged;
  - the rollback plan names the backup, and restoring it gives back schema 4.
- **test_storage_contract: contracts/v1 fixtures.**
  - JCS digest of all 52 (data, sha256) pairs in sync fixtures and valid examples, plus edge cases (UTF-16 key order, ES numbers, escapes, big ints) and strictness refusals.
  - Exact wire identity of fixture 01's PushOps from local state.
  - All 72 recorded OpResults (60 accepted, 6 conflict, 5 rejected, 1 blocked) mapped and idempotent.
  - All 14 recorded ReconcileResults mapped per SPEC §4.6, with storage's ReconcileQuery equal to the fixture query.
  - Both recorded change pages applied and replayed idempotently, with the cursor stored.
  - `merge.v1.json` equals storage's table.
  - Every storage outbox move is a `state-machines.v1` edge.

  The golden file `tests/storage/fixtures/sync_golden.json` is generated from the contract's own reference server (`gen_sync_golden.py`; it records the input fixture hashes). CI never runs Python for this suite.
- **test_storage_sync:**
  - **Queueing:** local-only means no ops; the link queues full chains; the queue survives a restart; per-entity order is kept.
  - **Exact ACK:** storage refuses a non-exact ACK, and so does the database.
  - **Conflicts:** a resolved conflict stops blocking; merged with policy refusals (coupled stage, wrong document); take_remote; keep_local as a new revision on the server head; deleted vs update; no resurrection (API and DB); `blocked→pending`.
  - **Crashes:** a crash inside push claim leaves nothing claimed; a crash after claim recovers to unknown, then reconcile, with no automatic resend.
  - **Pull:** fast-forward with an unknown stage kept verbatim and read-only; divergent → cached; quarantine of an unknown kind or bad digest; dependency quarantine then retry; an unreadable page leaves the cursor unchanged; snapshot recovery.
  - **Account separation:** logout purge; another account is refused (API and DB trigger).
  - **Pull crash:** a crash before COMMIT leaves neither the page nor the cursor.
  - **Autosave and scope:** autosave plus a crash between revision and draft delete; cross-brand isolation; immutable fields.
  - **Purge, lifecycle and threads:** purge keeps evidence; brand archive and selection with fallback; two threads × 40 entity writes + ops.

**Other configurations:**
- **Stubs (`BB_FETCH_DEPS=OFF`):** 51/52; `test_file` fails, which is A-owned and the known sandbox hard-link case from Phase 02, unrelated.
- **mingw-w64 x86_64 cross-compile, `-Werror`, fault injection ON:** every target, including all storage tests, builds (compile only).
- **Full local ctest (real):** every suite passes except the same A-owned `test_file`. E's `qa_storage`, `qa_storage_mp`, `qa_settings`, `qa_cr002/003` and `qa_registry_real` pass unmodified.

**Measurements** (same host; reported, not tuned):

| Measurement | Phase 02 Windows | Phase 03 local |
|---|---|---|
| Empty workspace | 163,840 B | 262,144 B |
| 1,000 items + 2,000 revisions + 1,000 ops | ≈2.07 MB | 4,222,976 B |
| Open average | — | 0.067 s |
| Open with recovery | — | 0.081 s |

The size growth is the entity store keeping each revision's verbatim document beside the Phase 02 snapshot. This is a known cost; see O-2/O-3.

## CI (authoritative, exact head `cd7bd63fc751ab2cefa56bb4e1910ea2eba6077f`)
`phase03-build` push run **48235322296** (https://github.com/hassan-anari/Blueberry/actions/runs/48235322296), windows-2025, MSYS2 UCRT64 locked toolchain:

| Config (job) | CTest | Storage suites |
|---|---|---|
| release (148068855833) | 101/101 passed | all 14 PASS, incl. `test_storage_m0005` 182/0, `test_storage_contract` 581/0 (`jcs_pairs=52 mismatches=0`; push results 60/6/5/1), `test_storage_sync` 150/0, `test_storage_migrate` 92/0 |
| debug-asserts (148068856158) | 101/101 passed (fault injection on) | same, all PASS |
| stubs (148068856175) | 52/52 passed | `test_storage_seed` 37/0; real-implementation QA suites Skipped by configuration (as designed) |

- **NOT RUN by configuration (not passes):** release runs with fault injection compiled out (`settings`/`restore_disk_full`), plus the existing A/E NOT RUN items (cloud placeholder, launcher replacement, signed distribution). These are unchanged from Phase 02. Heavy dispatch was not requested.
- **Other runs:** PR run 48235327901 on the same SHA was in progress when this was recorded; see the PR comment. contracts-v1 push run 48235322336 succeeded (no contract files changed).

## Checkpoints (remote SHAs verified after each push via the Git Data API; SHAs preserved, no force-push)
| CP | Remote SHA | Content | CI |
|---|---|---|---|
| CP-01 | `b76304b4f3e53147f868953904eed342cbce51ab` | plan | `[skip ci]` |
| CP-02 | `f8e566567f3f9ec1555bd9ef5cd627c9d18bbd90` | m0005, JCS, entity store, sync storage (WIP) | `[skip ci]`, unverified |
| CP-03 | `ba6b651f18089da6802c4a0d095bd7f927db4a17` | m0005 upgrade tests, schema-aware claim | `[skip ci]` |
| CP-04 | `684d84fa71dc1064835dd7f33234486322dff976` | contract fixture mapping + golden generator | `[skip ci]` |
| CP-05 | `cd7bd63fc751ab2cefa56bb4e1910ea2eba6077f` | sync behaviour suite, rebase key rule, CR, handoff (**code candidate**) | phase03-build push run 48235322296: **success** in all three configs; contracts-v1 push 48235322336 success |
| CP-06 | see PR comment | this CI record (docs only) | `[skip ci]` |

Push method: `git` transport to github.com is unavailable from this sandbox. Commits are replayed with the GitHub Git Data API (blobs → tree → commit with the identical author, committer and message; each created SHA is asserted equal to the local SHA), then the branch ref is moved non-forced.

## Exact next action
1. Read the Windows CI result of the CP-05 head (release / debug-asserts / stubs) and fix any Windows-only failure in owned paths.
2. Owner: review `CR-C-P03-01.md` (public header; F-1..F-4; O-1..O-4).
3. On acceptance, C adds the stubs and the `test_storage_seed` assertions for the published header and renames bb_ → bbf_ 1:1.
4. Stop at READY-FOR-REVIEW. Do not merge.
