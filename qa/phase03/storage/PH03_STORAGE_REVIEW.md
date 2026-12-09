# PH03-E04: independent Storage, Domain and Sync acceptance of PR #34 (E-QA)

| Field | Value |
|---|---|
| Reviewed candidate HEAD | `aa6727f70318d71e01d7eacc243bce090ec916ed` (`phase03/storage`, PR #34). It differs from the executable only in `docs/development/phase03/agents/C-STORAGE/HANDOFF.md` |
| Tested executable | `d43e07c68b6f89d29663f192f68cb4f9d7909330` |
| Accepted baseline | `001b5419ecad1b202c7d56b09a9263e18f31ed44` (branch base `823c40a`) |
| QA branch / Draft PR | `phase03/qa-storage` → `phase03/storage`, Draft PR #43 (do not merge) |
| QA validation SHA | `e1dff7d904377c530398606bd7917530ff335149`. This is the candidate plus `qa/phase03/storage/**` and a 4-line E-QA hook in `tests/acceptance/CMakeLists.txt`. `git diff d43e07c <QA SHA> -- src include CMakeLists.txt cmake tools .github contracts tests/storage` is empty |
| Date | 2026-12-09 |
| **Verdict** | **FINAL-QA-VERDICT: GO for integrating PR #34 at `aa6727f` (executable `d43e07c`). Component acceptance of Storage/Domain/Sync only, NOT final Phase 03 acceptance** |

## 1. Evidence classes

| Class | Meaning in this report |
|---|---|
| **W** | Real Windows x64 execution in `phase03-build` (MSYS2 UCRT64, real SQLite) on the exact SHA |
| **L** | Local Linux run with real SQLite. Non-authoritative, used only before the Windows dispatch |
| **S** | Source inspection only |
| **F** | Future integration requirement: needs a desktop or backend that does not exist in this tree yet |

### 1.1 Author CI (verified, not accepted by itself)

All runs are on head `d43e07c` and all succeeded:

| Run | Event | Jobs | Notes |
|---|---|---|---|
| phase03-build 48244312255 | push | release 148098877103, debug-asserts 148098877266, stubs 148098877274 | Artifacts re-downloaded; digests match the API values: win64 `sha256:4796924d…`, debug-asserts evidence `sha256:434199be…`, stubs evidence `sha256:1d8b466a…` |
| phase03-build 48244319784 | PR | — | — |
| contracts-v1 48244312238 | push | — | — |
| contracts-v1 48244319793 | PR | — | — |

The ctest logs, all with `source_sha=d43e07c…`, match the reported figures:
- release and debug-asserts: 102/102, skipped=0;
- stubs: 52/52 with 8 BLOCKED/skip by configuration.

Storage suite results:

| Suite | Result |
|---|---|
| m0006 | 171/0 |
| m0005 | 182/0 |
| contract | 581/0 |
| sync | 150/0 |
| membership | 185/0 |
| E-QA Phase 02 suites | unchanged and PASS |

## 2. Independent evidence

### 2.1 Phase 02 fixture written by the baseline build

`qa/phase03/storage/fixtures/gen_phase02_db.c` was compiled and run against the **accepted baseline `001b541`**, using only its public API. The resulting `fixtures/phase02/workspace.db` (schema 4, SHA-256 `9fb99ffc…08f0`) holds:
- a Persian workspace name;
- 3 brands;
- 4 items across 2 brands, with 9 revisions, one deleted;
- approvals: one valid, one stale, one revoked;
- one content reference and one workspace setting;
- 7 legacy outbox ops, one in each state: pending, succeeded, retry_wait, unknown, conflict, failed and blocked, plus a conflict row.

The schema_migration checksums 1–4 in the file are the baseline's own. The WAL was checkpointed into the file; no row was edited.

### 2.2 Independent suite `qa_ph03_storage`

`qa/phase03/storage/qa_ph03_storage.c` is a new suite, not a copy of the author's tests. It has 75 cases, uses real SQLite, and the interruption cases kill a child process. Results:

| Run | Result |
|---|---|
| Linux (L) | 75/0, run twice |
| Windows (W) | `phase03-build workflow_dispatch **48250589885** (ref `e1dff7d`): release 148119712423 **103/103**, debug-asserts 148119712665 **103/103**, stubs 148119712697 **53/53** (9 skips by configuration; `qa_ph03_storage` BLOCKED there by design, never PASS); `qa_ph03_storage` **75/0** in release and debug-asserts; every author storage suite PASS again on the same run (m0005 182/0, m0006 171/0). Evidence digests: win64 `sha256:6e47d2ef…`, debug-asserts `sha256:9265a5d0…`, stubs `sha256:6a56e036…`` |

## 3. Results by area

| Area | Cases | Result | Notes |
|---|---|---|---|
| **Migration** | MIG-01..16 | **PASS** (W) | See below |
| **Persistence** | MIG-10, PER-01..06 | **PASS** (W) | See below |
| **Revision handling** | MIG-09, ACK-07, KEY-04, O3-01..03, PUL-01..02 | **PASS** (W) | See below |
| **Outbox** | ACK-01..07, KEY-01..04, F1-01..10, F2-01..03, F3-01..06 | **PASS** (W) | See below |
| **Sync storage** | PUL-01..07, O2-01..06, KEY-01..03 | **PASS** (W) | Storage side only; see below |
| **Conflict resolution** | F1-02..10, F2-01..03 | **PASS** (W) | See below |

**Migration**
- The baseline-written schema-4 file upgrades 4→5→6 in one open.
- Checksums 1–4 are byte-equal to the baseline's.
- Phase 02 rows are byte-identical: revisions, items, approvals, refs, ops, conflicts, brands and settings.
- `foreign_key_check` is empty, `foreign_keys` is ON and the integrity check is ok.
- Effect backfill is conservative: only the never-claimed op is `unsent`.
- Legacy content ops gain the identity of an existing entity revision; other legacy ops keep `op_kind NULL`.
- Rollback plan to 4: irreversible, and it names the `pre-migration-v4-to-v6` backup. Restoring it gives schema 4 with identical rows, which then upgrades again.
- Kill at `v5.mid` leaves schema 4. Kill at `v6.mid` or `v6.before_commit` leaves schema 5 with Phase 02 rows unchanged. Each next open completes with FKs back on.
- A schema-7 file is refused with `BBF_E_INCOMPATIBLE` and is byte-unchanged.
- Every schema-5 trigger and index survives m0006. The only exception is the documented `content_revision_immutable_upd` → `content_revision_purge_only`.

**Persistence**
- Brand isolation holds after the upgrade.
- Autosave drafts survive a reopen with no revision per save.
- Commit makes exactly one revision.
- Commit on a moved head is refused and the draft is kept.
- An archived brand cannot be selected; restore falls back to the live brand and reports `fell_back`.

**Revision handling**
- RFC 8785 digests: a mismatching accepted digest becomes unknown.
- A RevisionRef-bound approval becomes invalid after a remote adoption.
- Approvals granted on a remotely adopted head are bound to a RevisionRef too.
- Divergent pulls are cached and local data is untouched.

**Outbox**
- Exact ACK:
  - pending is refused;
  - wrong rev or digest → CONFLICT;
  - missing digest → ARG;
  - a repeat is idempotent;
  - a different digest after success → CONFLICT;
  - the database refuses a digest-less success.
- The legacy ACK of a revision-aware op is refused while linked **and after logout/pause**, so there is no bypass.
- Crash → unknown/uncertain, never resent before reconcile. `not_applied` → pending, and the resend is a byte-equal PushOp.
- Workspace ops use NULL scope, and the workspace-scope push sends `brand_id:null`. There is no synthetic brand, and scope is immutable.

**Sync storage** (storage side only)
- The cursor is stored with its page, and a malformed item never applies.
- The snapshot watermark and resume cursor are atomic.
- Another account is refused.
- Purge:
  - unacknowledged and unknown deletes are not purged;
  - after the exact ACK, payloads are purged with digest evidence kept;
  - approvals are invalidated in `derived_invalidation`;
  - purge is idempotent;
  - there is no resurrection by API, remote live revision or raw SQL.

**Conflict resolution**
- A later uncertain op blocks the resolution with `BBF_E_STATE`, and nothing changes: ops, conflict and heads are byte-equal.
- A raw-SQL obsolete of an uncertain op is refused.
- After reconcile `not_applied` the op is `no_effect` and the resolution proceeds:
  - the conflicted op → failed;
  - later proven ops → `blocked/obsolete`;
  - only the replacement is sendable;
  - obsolete ops cannot be unblocked, ACKed, reconciled or reopened by raw SQL.
- `take_remote` adopts the server digest.
- Replacement keys are `<plain>:<op_id>` and immutable, with `replaces_op_id` set. A second generation does not stack keys, all keys are unique and ≤191, and it sends and ACKs exactly.

## 4. PH03-C02 corrections

| Item | Disposition | Evidence |
|---|---|---|
| F-1 proven-only obsolete, reconcile before resolution | **ACCEPTED (interim)** | F1-02..10 (W). The DB triggers are the backstop (S). The state-machine amendment S-2 is still open |
| F-2 replacement keys, immutable identity | **ACCEPTED** | F2-01..03, KEY-04 (W) |
| F-3 explicit workspace scope | **ACCEPTED** | F3-01..06, MIG-06 (W) |
| O-2 tombstone payload purge, evidence kept | **ACCEPTED** | O2-01..06 (W). The backup-retention boundary is documented by the author: restoring an old backup brings old payloads back. This is a documented boundary, not a defect |
| O-3 approval bound to RevisionRef | **ACCEPTED (storage side)** | O3-01..03, MIG-08 (W). RevisionRef-native API S-4 is not published, so the gate stays OPEN |
| O-4 exact ACK and legacy boundary | **ACCEPTED** | ACK-01..07 (W) |
| O-1 workspace deletion | **DEFERRED by owner**. Not a defect | — |

### 4.1 Same-millisecond pin ordering correction (`d43e07c`)

Only `tests/storage/test_storage_membership.c:580-588` changed (S). The old check asserted list order between two pins created in the same millisecond, and the order is `created_ms, id` with random ids. The new check asserts the same facts per pin object:
- pin 1 is verified and installed;
- pin 2 is not installed.

The bound used for each object can only make the check stricter. `bb_stg_pins.c` and `bb_stg_pkgreg.c` are unchanged from baseline `001b541` (empty `git diff`), so **no behavioural regression was hidden**.

## 5. Shared amendments S-1..S-5

**S-1: public `bbf_storage_sync.h` (1.4.0).** **Sufficient**, with one clarification to add to the published text:
- workspace-entity ops are served in **every brand scope** and in the workspace scope, for both push and reconcile (F3-06; this preserves fixture-01 identity);
- so the transport must treat one op appearing in several scope requests as normal and idempotent.

Compatibility and required changes:
- Additive.
- It renames the private `bb_rev_ref`/`bb_pull_stats` into size-gated structs, which is an ABI addition, not a change.
- It needs the coordinated contract bump: header, validate.py and contract QA in one commit.
- C must add the `bbf_` symbols, size checks, stubs and seed asserts in the same change.
- A, the transport, consumes push, reconcile, pull and snapshot. B consumes the editor, autosave, conflict UI and brand switcher.

Blocks **feature activation** and **final Phase 03 acceptance**, not component integration.

**S-2: F-1 state-machine transitions (pending|blocked → failed, `obsoleted_by_resolution`).** **Sufficient.**
- The guard text matches the implemented evidence model.
- Storage then needs a one-statement switch plus one migration step that moves `blocked/obsolete` rows to failed.
- contracts-v1 fixtures and reference tests must take the two new edges.
- Optionally, `failed` becomes terminal for revision-aware ops.

Until then the interim (`blocked` + `resolution='obsolete'`) is safe (F1-05..08). Blocks final Phase 03 acceptance only.

**S-3: SPEC §4.3 opaque-key sentence.** **Sufficient.**
- `<plain>:<op_id>` matches `IdempotencyKey` `^[A-Za-z0-9._:-]{1,191}$`.
- The backend scopes keys per account and device and does not parse them (author's PR #32 reading, S).
- No wire change. Documentation only.

Blocks nothing for integration; it is needed for final contract consistency.

**S-4: RevisionRef-native approval API.** **Sufficient as proposed** (`bbf_approval_grant_ref` / `bbf_approval_check_ref`).
- Additive.
- B must approve the exact RevisionRef it displayed.
- The storage enforcement already exists (O3-01..03).

**The approvals gate stays OPEN.** It blocks activation of the approval feature on RevisionRef and final Phase 03 acceptance, not component integration.

**S-5: D11-1 deletion-marker contract.** **Not reviewable as an implementation.** O-1 is deferred by the owner and its requirements are documented in CR §6. It blocks only the workspace deletion feature. No other blocking.

## 6. Findings

**Material defects: none**

Non-blocking observations:
- **OBS-1:** workspace-entity ops appear in every brand-scope push and reconcile, in addition to workspace scope (by design). Document this in S-1 (§5).
- **OBS-2:** m0005 gives legacy Phase 02 **content** ops a revision identity. A never-linked workspace keeps the legacy ACK; once linked, those ops require the exact ACK. This is consistent with O-4.
- **OBS-3:** the author's local `test_storage_ext` flake under `ctest -j3` was not seen in any Windows run reviewed (author runs and E-QA runs).
- **QA note:** E-QA run 48249325885 failed **to build** the QA test in debug-asserts. This was an E-QA test bug (`-Wformat-truncation` on a 16-byte case-id buffer), fixed in `e1dff7d`. It was not an implementation issue.

## 7. Remaining integration obligations (open)

- Publish S-1 with the coordinated contract 1.4.0 bump (header + validate.py + contract QA in one commit). C adds the `bbf_` symbols, size checks, stubs and seed asserts.
- Apply S-2, then the storage switch and migration step. S-3 SPEC sentence.
- S-4 and the approvals-on-RevisionRef gate (B).
- S-5 / O-1 workspace deletion (deferred).
- **A transport and B desktop composition:** `bbf_storage_sync` is not consumed by any desktop or transport code in this tree. Real end-to-end sync against the PR #32 backend is **NOT RUN** (class F). This acceptance covers the storage component only.
- Derived-data invalidation for a future local index or search (none exists yet).
