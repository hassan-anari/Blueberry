# FINAL-CONTENT-DOMAIN-R01-R02-VERDICT

PH03-W02-QA01 — independent, targeted acceptance of PR #81 (Content Domain R-01/R-02). QA-only Draft PR #83, not for
merge. No fix of reviewed code, no contract promotion, no shared-baseline merge, no deployment.

## 1. Verdict

| Question | Verdict |
|---|---|
| **Internal implementation acceptance** (storage-private `bb_` functions, server domain module, m0009, alembic 0007) | **ACCEPTED** for the declared scope, as the internal base of PH03-W02-I02 |
| **Product feature availability** (Compare / Restore / Undo reachable by users, the Agent or another device) | **NOT AVAILABLE — blocked** by B-1..B-7 (§5). PLAN-04 Compare/Restore stay `available:false` |
| Native public form N-1..N-6 (`include/bbf/bbf_storage_revision.h`) | **NOT APPROVED** as contract: a proposal only (§4) |
| Wire form W-1..W-4 | **NOT APPROVED**: proposal only; no route/OpenAPI/`contracts/v1` change exists (§4) |
| Integration with the W01 promoted baseline | **CLEAN**: zero overlapping files, conflict-free trial merge; CI on the merge ref (§3) |

No finding blocks internal acceptance. No silent ABI or wire-contract approval is given.

## 2. Provenance

| Item | Value | Verified how |
|---|---|---|
| Executable candidate | `a41b6efd60dc278c90b6a8420205af4d6aefaf68` (tree `a91e1a65…`) | fetched; `git diff a41b6ef 1d6331b` = 4 docs files only |
| Docs head / PR #81 head | `1d6331b2b89dd742623c33ce586e5563c5756d5e` | `git ls-remote` of `phase03/content-domain-r01-r02` |
| Foundation | `c2572623458c30697067e02d8f22e0acbda2e91a` | ancestor of candidate and of W01 |
| W01 promoted baseline | `21c995f507a5d31a1eed7c4160638daf6d445de3` = `phase03/integration` = `phase03/w01-integration` | `git ls-remote` |
| Author CI runs | phase03-build 48561929829 (push, head `a41b6ef`), server-ci 48561946091, phase03-win-e2e 48561946073, phase03-e2e 48561945865, qa-phase03-backend-validation 48561946436, contracts-v1 48561929946 — all `success`, head_sha `a41b6ef…` | GitHub Actions REST API |
| Author artifacts | win64 `16413663148` sha256:5944bf5a…; evidence release `16413688034` sha256:5008ac9d…; debug-asserts `16414370839` sha256:b03ea278…; stubs `16413402191` sha256:446e5cb5… | API digests equal HANDOFF.md values; not expired |
| QA branch | `phase03/qa-content-domain-r01-r02`: `1d6331b` + QA commits `6b20c12`, `d442c77` (QA files only) + this report | PR #83 |

Note: the author's PR runs built `refs/pull/81/merge` while the base was still `c2572623`; the base has since moved to the
W01 baseline. The QA PR's runs therefore are the first CI evidence of candidate + W01 together.

## 3. Evidence executed by QA

### 3.1 Author suites re-run independently (different toolchain)

Local, Linux aarch64, **Zig/Clang 22** (author used GCC 14), Debug + `BB_ASSERTS` + `BB_FAULT_INJECTION`, locked SQLite 3.54.1:

| Suite | Result |
|---|---|
| `test_storage_revision` | PASS 215 / 0 |
| `test_storage_m0008` | PASS |
| `server/tests/test_w02_revision_restore.py` + `test_f1_bootstrap.py` (PostgreSQL 17, Redis) | 13 passed |

### 3.2 Independent QA regression set (new, QA-only)

Native `tests/storage/test_qa_w02_r01r02.c` — local PASS 54 / 0:

| ID | What | Result |
|---|---|---|
| QN-01 | (rev, sha256) of entity A never resolves as source/base/applied of entity B; nothing written | PASS |
| QN-02 | undo of a restore returns the pre-restore document; provenance chain restore→undo exact; rev 1 and rev 3 share a digest but stay distinct identities | PASS |
| QN-03 | later user edit on a second handle: undo → `target_changed_since_apply`, restore → `stale_base`, head_check CONFLICT; nothing written; user edit kept | PASS |
| QN-04 | effective approval after restore (characterisation, F-I01-03) | PASS — head reads `stage: approved` on restored content; the ref-bound approval stays stale (rev 2), never rebound |
| QN-05 | linked restore queues a plain `update` on the exact base; no provenance column/member on the wire (F-I01-05) | PASS (characterisation) |
| QN-06 | provenance forgery (cross-entity source; base ≠ parent) refused by trigger | PASS |
| QN-07 | `expect_prev` partial forms (digest-only, rev-only) are checked; negative rev = ARG | PASS |
| QN-08 | delete never undone; restore onto a tombstone refused; nothing written | PASS |

Server `server/tests/test_qa_w02_r01r02.py` — local (PostgreSQL 17 + Redis, no S3) 8 passed, 1 skipped (QS-08 needs S3):

| ID | What | Result |
|---|---|---|
| QS-01 | undo racing a concurrent user push on the same applied head, 4 rounds: exactly one commits; loser writes nothing; provenance only when undo won | PASS |
| QS-02 | viewer with stale base / no-change / moved target / wrong expect_prev → `forbidden` (authorisation before every content outcome; no oracle) | PASS |
| QS-03 | undo of a restore; provenance chain | PASS |
| QS-04 | later user change never overwritten by restore or undo | PASS |
| QS-05 | cross-entity digest never resolves | PASS |
| QS-06 | effective approval after restore (characterisation): `/stage` "approved" kept on a digest no approval was bound to | PASS (characterisation) |
| QS-07a | alembic 0001–0006 bytes equal Foundation (sha256 pinned); only 0007 added | PASS |
| QS-07b | fresh DB 0006 → injected failure inside 0007 → still 0006, no table → recovery upgrade → 0007, RLS forced → re-run idempotent → downgrade refused (`NotImplementedError`) → older scripts (no 0007) refuse the DB (`CommandError`) | PASS |
| QS-08 | workspace deletion job succeeds with provenance rows present and removes them (FK cascade under `app.purge`) | PASS (CI, with S3) |

### 3.3 CI on the QA PR (merge ref = candidate + W01 + QA tests)

Head `d442c77d60df622e08284a353c71ce83eec1ba22`; checkout `refs/pull/83/merge` = **`ae7615e59ed326f51296f83af301f1c9f8edb759`**
(parents `21c995f` W01 baseline + `d442c77`; tree `5b280d47…` equals the QA-local `git merge-tree` result; `git diff a41b6ef
ae7615e -- src/storage server/blueberry_server server/migrations include` is empty, so the reviewed executable code
is byte-identical inside the merge).

| Workflow / job | Platform | Run / job | Result |
|---|---|---|---|
| phase03-build · Windows x64 release | windows-2025, MinGW-w64 UCRT64 | [https://github.com/hassan-anari/Blueberry/actions/runs/48577174400/job/149260928694](https://github.com/hassan-anari/Blueberry/actions/runs/48577174400/job/149260928694) | **PASS** 145/145 (141 candidate + W01 UI suites + QA); `test_storage_revision` 215/0; `test_qa_w02_r01r02` 54/0 |
| phase03-build · Windows x64 debug-asserts | same, Debug + asserts + fault injection | [https://github.com/hassan-anari/Blueberry/actions/runs/48577174400/job/149260928440](https://github.com/hassan-anari/Blueberry/actions/runs/48577174400/job/149260928440) | **PASS** 145/145; `test_storage_revision` 215/0; `test_qa_w02_r01r02` 54/0 |
| phase03-build · Windows x64 stubs | same, BB_FETCH_DEPS=OFF | [https://github.com/hassan-anari/Blueberry/actions/runs/48577174400/job/149260928455](https://github.com/hassan-anari/Blueberry/actions/runs/48577174400/job/149260928455) | **PASS** 65/65 (storage QA suite is real-store only) |
| server-ci · test (PostgreSQL 17, Redis, SeaweedFS TLS) | ubuntu-24.04 | [https://github.com/hassan-anari/Blueberry/actions/runs/48577174180/job/149260939224](https://github.com/hassan-anari/Blueberry/actions/runs/48577174180/job/149260939224) | **PASS** 187 passed, 1 skipped (= author 178 + 9 QA incl. QS-08 with S3; the 1 skip is pre-existing) |
| server-ci · compose | ubuntu-24.04 | [https://github.com/hassan-anari/Blueberry/actions/runs/48577174180/job/149260940022](https://github.com/hassan-anari/Blueberry/actions/runs/48577174180/job/149260940022) | **PASS** |
| phase03-win-e2e (Windows desktop ↔ real backend, TLS) | windows | [https://github.com/hassan-anari/Blueberry/actions/runs/48577174265](https://github.com/hassan-anari/Blueberry/actions/runs/48577174265) | **PASS** |
| phase03-e2e | ubuntu-24.04 | [https://github.com/hassan-anari/Blueberry/actions/runs/48577174329](https://github.com/hassan-anari/Blueberry/actions/runs/48577174329) | **PASS** |
| qa-phase03-backend-validation | ubuntu-24.04 | [https://github.com/hassan-anari/Blueberry/actions/runs/48577174311](https://github.com/hassan-anari/Blueberry/actions/runs/48577174311) | **PASS** |
| contracts-v1 (PR + push) | ubuntu-24.04 | [https://github.com/hassan-anari/Blueberry/actions/runs/48577174114](https://github.com/hassan-anari/Blueberry/actions/runs/48577174114) · [https://github.com/hassan-anari/Blueberry/actions/runs/48577159068](https://github.com/hassan-anari/Blueberry/actions/runs/48577159068) | **PASS** |

QA-run artifacts (engineering/test-only, unsigned; digests from the Actions API):

| Artifact | Id | Digest |
|---|---|---|
| `blueberry-ph03-win64-ae7615e59ed3` (release, merge ref) | 16420178592 | `sha256:8c6a544e754dc3e3d94e2a174a48d57673e1cdd187045c192b94439dea892c07` |
| `blueberry-ph03-evidence-release-1` | 16421946135 | `sha256:26938ef4186621fe20111ae1bb48a66895c6d2ad3e3a093953278382681ed5e0` |
| `blueberry-ph03-evidence-debug-asserts-1` | 16422505025 | `sha256:0aa43ec8b4beab1777a8aed30e999ed57d576465785cedf6584d6347a182762e` |
| `blueberry-ph03-evidence-stubs-1` | 16420129224 | `sha256:76b5e519556010a45339c88ada14ae9a2631a681d6be50f1ca6ef5a037027602` |

The QA artifacts are builds of the merge ref (candidate + W01 + QA tests), not a deliverable of the candidate; the
candidate's own deliverable remains `blueberry-ph03-win64-a41b6efd60dc` (§2).

### 3.4 Older native build refusal (real binaries)

Local: a helper linked against the **Foundation `c2572623` storage engine** and the same helper linked against the
**candidate** engine.

| Step | Result |
|---|---|
| candidate creates a workspace | schema 9 |
| Foundation build opens it | refused `BBF_E_INCOMPATIBLE` (-7) "workspace schema 9 is newer than this build (8): update the app"; database file sha256 identical before/after |
| Foundation creates a schema-8 workspace; candidate opens it | upgraded to 9; `backups/<ws>/pre-migration-v8-to-v9-*.db` written |
| Foundation reopens that workspace | refused (-7) — one-way upgrade (B-6) |

## 4. Interface assessment (ABI / wire)

- **Implemented private behaviour**: `bb_entity_revision_get_json`, `bb_entity_revision_state`,
  `bb_entity_history_ex_json`, `bb_entity_head_check`, `bb_entity_restore`, `bb_entity_undo` (storage-private,
  `src/storage/bb_storage_sync.h`), and `blueberry_server.revision` (domain functions, no route).
- **Proposed public form (not admitted)**: `include/bbf/bbf_storage_revision.h` + `bbf_storage_revision.c` (N-1..N-6).
  Checked: no existing struct, enum, function or `BBF_STORAGE_SYNC_ABI` (=1) changed; `bbf_entity_history_json` 1.5.0
  output unchanged; `BBF_API` is empty (static core, no DLL export); contracts-v1 native ABI 1.5 check passes; header
  self-contained. Therefore **no ABI change of contract 1.5.0 occurs**. However the header sits in the public
  `include/bbf/` tree and its implementation is compiled into the real `bb_storage` library, and no inventory guards
  which public headers are admitted (QA-F-01). It is a proposal, not a contract; **not approved here**.
- **Wire**: nothing changed (no OpenAPI / `contracts/v1` / errors change; server-ci contract pin unchanged).
  W-1..W-4 are proposals; **not approved here**.

## 5. Findings

| ID | Severity | Finding | Internal slice | Product / integration |
|---|---|---|---|---|
| QA-F-01 | Medium | Non-adopted header in public `include/bbf/` and compiled into `bb_storage`; no admitted-header inventory | acceptable | **blocks** any consumer (UI, Agent, modules) until the coordinated contract version admits or moves it |
| QA-F-02 (= F-I01-03) | High for product | Restore/undo keep `/stage` by exclusion: an `approved` head stays `approved` on restored content (QN-04, QS-06). Native ref-bound approval stays stale (correct); server has no approval binding at all | acceptable (no consumer reads stage as approval today; grep: only the stage enum) | **blocks** exposure until I02 D-02/D-03 (demotion + exact binding) |
| QA-F-03 (= F-I01-05, extended) | High for Agent/sync | Offline restore/undo syncs as a plain update without provenance (QN-05). The compare-and-apply guarantee of undo is local only: on a sync conflict the existing resolution (`keep_local` / `merged`) can still apply the undone document onto a server head that moved, without the undo refusal and without server provenance | acceptable (no caller) | **blocks** Agent Undo / restore on linked workspaces until W-4 with server re-verification, or a rule that a conflicted restore/undo op is never resolved `keep_local`/`merged` automatically |
| QA-F-04 (= F-I01-02) | High for product | Native has no acting authority: `actor` is recorded, not authenticated; any local caller can restore/undo (server still enforces on push via `apply_op`) | acceptable, declared | **blocks** exposure until I02 P-01 |
| QA-F-05 | Medium for Agent | Server revert path: the Agent `revert_ops` (phase04, outside baseline) is not compare-and-apply and does not exclude stage fields (S-02, AGENT_CALLER_REQUIREMENTS §3) | N/A (not in baseline) | **blocks** Agent integration until S-02 reuses `undo_entity` |
| QA-F-06 (= F-I01-01) | Low | Wire `GET …/revisions/{rev}` answers purged as `410 entity_deleted` and takes no digest | acceptable | fix with W-1 before UI shows server history |
| QA-F-07 | Medium (release) | m0009 is one-way: the first open by any build containing it upgrades the workspace to 9 and every 1.5.0 build then refuses it (verified with real binaries; v8 backup kept) | acceptable on internal lines | **blocks** shipping a build containing m0009 to users until the coordinated release accepts the schema step |
| QA-F-08 | Low | Server has no runtime schema-version guard: an older server build runs against a 0007 database (only `migrate` refuses). Harmless here (additive table; purge/account/workspace deletion cascade under `app.purge`) | acceptable | note for release runbook |
| QA-F-09 | Info | `expect_prev` accepts rev-only or digest-only forms; both are enforced when given (QN-07). Document in N-6 | acceptable | doc |
| QA-F-10 | Info | Server undo of a create needs `delete`, checked inside `apply_op` after content checks; every role with `write` also has `delete` (roles.v1), so no exposure | acceptable | none |

No data-integrity defect was found in the implemented scope: stale bases, moved targets, mismatched/purged/tombstone
sources and cross-entity refs are refused with nothing written; restore/undo/provenance/outbox are one transaction;
later user changes are never overwritten; scope and server permissions hold.

## 6. Required follow-ups

Before product exposure (in order): I02 D-01/D-02/D-03 (closes QA-F-02), I02 P-01 (QA-F-04), contract decision on
N-1..N-6 incl. header placement/inventory (QA-F-01), W-1..W-4 incl. W-4 server re-verification and the conflict rule
of QA-F-03, release decision on m0009/0007 (QA-F-07, QA-F-08). Before Agent integration: S-02 (QA-F-05) + QA-F-03.

## 7. Finite handoff to PH03-W02-I02 ("Stage gate, atomic approval and local authority")

Base: the accepted R-01/R-02 internals (`a41b6ef`, schema 9 / alembic 0007) on top of the W01 baseline.

1. D-01 one canonical `content_stage` evaluator (C + Python, shared vectors).
2. D-02 refuse direct `/stage` writes at every admitted writer, **including `bb_entity_restore` / `bb_entity_undo` and
   `revision.restore_entity` / `undo_entity`**: a restore/undo of an `approved`/`scheduled`/`published` head must demote
   (or refuse) in the same revision; add a vector proving QN-04 / QS-06 now yield a non-approved stage.
3. D-03 `content_approve` bound to the exact revision carrying `stage=approved`; no equal-digest rebinding (keep RS-05).
4. P-01 `bbf_authority`: restore/undo require `write` locally (closes QA-F-04); viewer/reviewer refused with nothing
   written; fail closed for linked stores without authority.
5. Keep QN-01..QN-08 and QS-01..QS-08 green (re-target QN-04/QS-06 from characterisation to the new rule).
6. Out of I02: UI controls, wire W-1..W-4, Agent S-02, contract adoption of N-1..N-6.
