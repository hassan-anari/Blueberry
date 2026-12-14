# C-STORAGE handoff — Phase 03 storage, domain persistence and desktop sync foundation (PH03-C01, PH03-C02)

| | |
|---|---|
| Role | C-STORAGE. Working directly for the owner, who manages cross-agent dependencies and integration |
| Branch / PR | `phase03/storage` → `phase03/integration`, **Draft PR #34** (https://github.com/hassan-anari/Blueberry/pull/34) |
| Baseline | `main@001b5419ecad1b202c7d56b09a9263e18f31ed44`. The branch starts from the accepted bootstrap `phase03/integration@823c40a62c5a132a29c6cbaee1296cb4587d6d27`, a descendant of the baseline that adds the CP-01 docs and `phase03-build.yml`. The `phase03/storage` ref was fast-forwarded (no force) |
| Frozen inputs | `contracts/v1/**` (blueberry.* 1.0.0, QA GO `80a892a`, unchanged); native contract 1.3.0 (`include/bbf/**`, unchanged); Phase 02 storage v1.3.0 as merged in main |
| Last verified remote SHA | see the newest `[PH03][C]` PR comment. This file cannot carry its own SHA |
| Status | **READY-FOR-INDEPENDENT-REVIEW** (PH03-C02) at code head `d43e07c68b6f89d29663f192f68cb4f9d7909330`. Windows x64 release, debug-asserts and stubs are all green (see the PH03-C02 CI section). Shared amendments S-1..S-5 are open with the owner. Not merged, not deployed |

## PH03-C02: storage contract resolution (owner decisions on CR-C-P03-01)
Scope was kept narrow: one new migration, m0006 (`migrations/m0006_corrections.h`, schema 6), plus targeted code and test changes. The PH03-C01 implementation was not reopened. Accepted Phase 02 steps 1-4 and Phase 03 step 5 are unchanged; their checksums are asserted byte-equal across the upgrade.

| Decision | Final state | Where |
|---|---|---|
| Public API | Approved in principle for 1.4.0. Prepared: prototypes, ABI and ownership rules, size-gated structs, workspace-scope convention, stub requirements, consumer mapping (A transport, B editor, B brand switcher and selection, conflict UI, approvals, retention). **Not published** (shared header is the owner's) | CR §1, `bb_storage_sync.h` |
| F-1 obsolete ops | **Interim implemented**, with no new transition: obsolete = existing `pending→blocked` + `resolution='obsolete'` + reason `obsoleted_by_resolution`. Only for ops proven `unsent`/`no_effect` (new `effect` evidence column, triggers). Uncertain later ops block the resolution (`BBF_E_STATE`, reconcile first). DB triggers refuse an unproven obsolete and any reopen. Exact state-machine amendment and regression cases prepared | m0006, `bb_conflict_resolve`, CR §2 |
| F-2 rebase keys | **Implemented.** A replacement or re-numbered op gets key `<plain key>:<op_id>` plus immutable `replaces_op_id`. Existing keys are copied unchanged. A retry keeps key and payload (asserted). Validated against PR #32 `idem.claim`/`release` (released on conflict/reject/retry; scope account+device). No wire amendment; one SPEC §4.3 sentence proposed | `bb_stg_enqueue_rev`, CR §3 |
| F-3 workspace scope | **Implemented.** Nullable `brand_id` for workspace-entity ops and conflicts, with a CHECK and an FK to workspace. Existing workspace ops are moved with identity unchanged. Workspace scope = `bbf_scope.brand_id ""`. A brand-scope push still carries workspace ops (fixture 01 identity preserved); a workspace-scope push sends `brand_id:null` (schema-allowed). Validated against PR #32 `_target_brand`/`authz.check`. No synthetic brand; authorization untouched | m0006, `bb_stg_sync.c`, CR §4 |
| F-4 unknown stages | Unchanged (approved) | — |
| O-1 workspace deletion | **Not implemented** (decision). Archive/unarchive kept; D11-1 untouched. Future deletion contract requirements documented. The product requirement stays open | CR §6 |
| O-2 legacy purge | **Implemented.** `content_revision_meta` side table (digest, entity binding, purge mark; m0001 column sets unchanged). The m0001 trigger is replaced by a purge-only rule for tombstoned items. Purge is atomic, idempotent, retention-gated (acknowledged tombstones when linked). Approvals and content refs are invalidated append-only (`derived_invalidation`); no resurrection. Backup-retention boundary documented | m0006, `bb_purge_tombstoned_payloads`, CR §7 |
| O-3 RevisionRef | **Implemented.** `approval_binding` (frozen at grant, backfilled where exact). `bbf_approval_check` also requires the entity head to equal the bound RevisionRef. Legacy counters are projection only. RevisionRef-native approval calls proposed; **integration gate stays OPEN** | m0006, `bb_stg_content.c`, CR §8 |
| O-4 exact ACK | **Implemented.** `bb_outbox_ack_exact(rev, sha256)`: mismatch → CONFLICT, no change; repeat → OK; missing digest → ARG. `bbf_outbox_ack` refuses revision-aware ops of a linked workspace; legacy-only use is unchanged | `bb_stg_sync.c`, `bb_stg_outbox.c`, CR §9 |

Engine: steps can now declare `fk_off`. Foreign keys are switched off around the step's transaction, `PRAGMA foreign_key_check` must be clean before COMMIT, and keys are switched back on after commit or rollback. A crash reopens with keys on (tested). New SQL function `bb_jcs_sha256(text)` on every connection.

### Shared amendments still open (owner applies; C edits none of these)
S-1 publish `bbf_storage_sync.h` (1.4.0) · S-2 F-1 transitions in `state-machines.v1.json` · S-3 SPEC §4.3 opaque-key sentence · S-4 RevisionRef approval API (**gate open**) · S-5 D11-1 deletion-marker contract. Details and exact text: CR-C-P03-01 §10.

### PH03-C02 tests (local Linux aarch64, non-authoritative)
- `test_storage_m0006` (new): **171 passed, 0 failed**. Covers:
  - upgrade from a populated schema 5: op identity byte-equal, steps 1-5 checksums equal, workspace ops moved, effect/evidence/binding backfill, FKs on and clean;
  - interrupted at `v6.mid` and `v6.before_commit` (schema stays 5, ops unchanged, reopen completes);
  - F-3: no brand, multiple brands, archived brand, brand-restricted rejection, DB refusal of brand-less rows, brand list and selection;
  - F-1 and F-2 (`test_rebase`);
  - O-4: match, wrong rev, wrong digest, missing digest, repeat, unknown→ACK, tombstone, legacy refusal, legacy-only success;
  - O-2: ineligible live items, cutoff, interrupted purge, evidence kept, derived invalidation, repeat, no resurrection, linked retention boundary, recovery after unknown;
  - O-3: binding at grant, stale after a local edit and after take_remote, rebind.
- All 15 storage suites PASS, including `test_storage_m0005`. That suite is pinned to target schema 5 so m0005 behaviour stays tested as released; the only edit is the "newer schema" probe, moved from 6 to 7. `test_storage_contract` (fixture 01 wire identity) and `test_storage_sync` run at schema 6.
- Full CTest 99/100. The only failure is A-owned `test_file` (known sandbox hard-link case, green on Windows). Stubs 51/52, same `test_file` only. mingw-w64 `-Werror` cross-build with fault injection: OK.
- Windows CI on `9babd33` (PR run 48243163169): release and stubs were green; debug-asserts failed one check in `test_storage_membership:584`. The cause was in the Phase 02 test, not new code: it assumed list order between two pins created in the same millisecond (`ORDER BY created_ms, id` with random ids). The check now inspects each pin's own object; pins code is unchanged.
- `test_storage_ext` failed once under `ctest -j3` load locally and passed on rerun and alone. Watch for this on Windows; it is not yet reproduced.

### PH03-C02 CI (authoritative, exact code head `d43e07c68b6f89d29663f192f68cb4f9d7909330`)
| Run | Result |
|---|---|
| phase03-build push **48244312255** | release (148098877103): **102/102**; debug-asserts (148098877266): **102/102**; stubs (148098877274): **52/52** |
| phase03-build PR **48244319784** | release / debug-asserts / stubs: success |
| contracts-v1 push 48244312238, PR 48244319793 | success (no contract file changed) |

Storage suites on release and debug-asserts: `test_storage_m0006` 171/0, `test_storage_m0005` 182/0, `test_storage_contract` 581/0, `test_storage_sync` 150/0, `test_storage_membership` 185/0, and every other storage suite PASS. NOT RUN by configuration is unchanged from PH03-C01 (release fault injection compiled out; the existing A/E items). The earlier head `9babd33` (PR run 48243163169) failed debug-asserts on the same-millisecond pin-order check, which was fixed in `d43e07c`.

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

### Not done / blocked by decisions (PH03-C01 list, superseded by PH03-C02 above)
- **O-1:** whole-workspace deletion is not implemented, by owner decision.
- **O-2, F-2, F-3, O-4:** implemented in PH03-C02.
- **F-1:** interim implemented; the state-machine amendment (S-2) is open.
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
1. Done: Windows CI of the final head is recorded above.
2. Owner: independent review of m0006 and CR-C-P03-01 §2-§10; apply S-1..S-5 in the shared integration.
3. After S-1: C adds the `bbf_` symbols, size checks, stubs and `test_storage_seed` assertions (CR §1.5). After S-2: C ships the one-statement switch plus a migration step that moves blocked/obsolete ops to failed (CR §2).
4. Stop at READY-FOR-INDEPENDENT-REVIEW. Do not merge.

## PH03-INT01 integration update (2026-12-09)
OD-1 published `include/bbf/bbf_storage_sync.h` (1:1 `bbf_` renames, size-gated `bbf_rev_ref`/`bbf_pull_stats`,
outs cleared; `src/storage/bbf_storage_sync.c` + `bbf_storage_sync_stub.c`; seed asserts). OD-4 added
`bbf_approval_grant_ref` / `bbf_approval_check_ref` (exact rev + sha256 of the current entity head) in
`bb_stg_content.c`, tested in `test_storage_m0006::test_public_od1_od4`. OD-2 is NOT switched: interim F-1 kept; the
coordinated m0007 + statement change waits for F's amendment (`../integration/OD2_F1_DELTA.md`, obligation O-OD2).

## Integration-authored storage code (F-INT-03, recorded by PH03-INT02)
Storage is C-STORAGE-owned. The following storage code was written on `phase03/integration-candidate` by integration, not
on `phase03/storage`, and was not covered by component QA #43:
- `da03137` (PH03-INT01, OD-4): `bb_approval_grant_ref` / `bb_approval_check_ref` in `src/storage/bb_stg_content.c`, the
  `bbf_` wrappers in `src/storage/bbf_storage_sync.c` and the stub in `bbf_storage_sync_stub.c`. Independently tested by
  E-QA on PR #61 (OD4-01…14 PASS, E2E step 9, mutation M2 killed).
- PH03-INT02 R1 (F-INT-01): committed-only outs in `bb_sync_quarantine_retry`, `bb_purge_tombstoned_payloads`,
  `bb_sync_push_result`, `bb_sync_reconcile_result` and their `bbf_` wrappers; `test_storage_m0006::test_f_int_01`.
- PH03-INT02 R3 (O-OD2): migration m0007 and the `bb_conflict_resolve` obsolete statement (see
  `docs/development/phase03/integration/REMEDIATION_INT02.md` §R3).

**Ownership obligation (open, C-STORAGE to confirm):** C-STORAGE takes ownership of the code above as part of the storage
boundary and confirms it in this file (or records objections) before Phase 03 storage is declared closed. No code change
is requested by this obligation.

## PH03-C03 C-STORAGE ownership review and acknowledgement (2026-12-10, branch `phase03/storage-closure`)
This acknowledgement is made **now**, by C-STORAGE in PH03-C03. Nothing above records an earlier acknowledgement: until this
section, the F-INT-03 obligation was open (P03-D-29, ODR-INT02-06). Reviewed at the exact base `ae1ebf1`; full record:
`STORAGE_CLOSURE.md` (this directory).

**Reviewed and accepted as C-STORAGE code (storage boundary, C-STORAGE responsible from this point):**
- `da03137` OD-4 RevisionRef approvals — `bb_approval_grant_ref` / `bb_approval_check_ref` (`bb_stg_content.c`), `bbf_` wrappers
  (`bbf_storage_sync.c`) and stub. Grant: scope check, schema >= 6 gate, argument checks, then ONE write transaction
  (`bb_stg_wbegin`/`wend`) that compares the live `entity_head` (rev, sha256, not deleted) with the requested ref, requires a
  non-purged `content_revision_meta` row carrying exactly that ref, inserts, and re-reads `approval_binding` to prove the
  trigger-frozen binding equals the request; `out_id` cleared on every failure. Check: a single read statement (one snapshot),
  bound ref published whenever the approval exists, stale on any rev or digest difference, refused when revoked, unbound
  (legacy), purged or the head is gone. Wrapper size-gates `bbf_rev_ref` and requires a terminated sha. No objection.
- INT02 R1 (`980b528`) committed-only outputs — `bb_sync_push_result`, `bb_sync_reconcile_result` (all three exits),
  `bb_sync_quarantine_retry` (error mapped before finalize), `bb_purge_tombstoned_payloads` and their wrappers publish
  `out_state` / counts only after `bb_stg_wend` succeeded, cleared otherwise. No objection. Observation (no change): when the
  caller already holds a transaction (`bbf_tx_begin`), "committed" means committed into the caller's transaction (SAVEPOINT
  released), as documented by the storage transaction convention.
- INT02 R3 (`8e6a590`) m0007 and the `bb_conflict_resolve` schema-dependent obsolete statement — single
  BEGIN IMMEDIATE step, no rebuild, converts only `blocked/obsolete` rows with `op_kind` and proven `unsent|no_effect`; the
  statement chooses the interim form on schema 6 and `failed` on schema >= 7. No objection to m0007 itself.
- **Concrete defect inherited (not an objection to the integration work):** QA02-F1 (m0006-era): `unknown -> failed` was
  accepted and `pending_operation_effect_none` then derived `no_effect`. Remediated in PH03-C03 by the forward step m0008
  (below); m0006/m0007 bytes and checksums unchanged. The m0007 header sentence that overstated the invariant is corrected
  in the m0008 header, not by editing m0007.

**F-INT-03: CLOSED by C-STORAGE (2026-12-10)**, subject to the targeted independent storage delta review of this branch.

## PH03-C03 QA02-F1 remediation — schema step 8 `0008_unknown_exit`
- Trigger `pending_operation_unknown_exit`: `unknown` leaves only for `succeeded` (exact ACK, still bound by
  `pending_operation_exact_ack`), `pending` (proven not applied) or `conflict` — exactly the outbox_op policy exit set. No row
  is rewritten; no API or public contract change.
- Step identity (engine `step_sum`): `c23fa21bc26322697e853f7685995bc32ae6b07ee5055729365f79e5c0952bca`; header file sha256
  `4821406286489ba41e0d87306a1b36f8c7cc9d9b6cd6a51e873a40c2842d8ea9`. Released steps 1..7 recorded checksums unchanged and
  pinned in `test_storage_m0008`.
- Trust boundary: defence in depth for the application's own connections only; it does not authenticate privileged SQL
  writers (a writer of the database file can drop triggers).
- Evidence, SHAs, mutation controls and CI status: `STORAGE_CLOSURE.md`.
