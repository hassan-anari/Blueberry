# PH03-W02-I01 — Exact Revision and Safe Restore Implementation — HANDOFF

**Status: READY-FOR-CONTENT-DOMAIN-R01-R02-ACCEPTANCE (declared scope; see Verdict).** Draft PR = checkpoint, not acceptance. No merge, deployment, engine activation,
contract version bump, edit of the accepted 1.5.0 layout, force-push or provider call.

## Identities

| Item | Value |
|---|---|
| Branch | `phase03/content-domain-r01-r02`, created from `c2572623458c30697067e02d8f22e0acbda2e91a` (`phase03/integration`, Foundation 1.5.0; unchanged at handoff) |
| Draft PR | #81 → `phase03/integration`: https://github.com/hassan-anari/Blueberry/pull/81 |
| Candidate executable SHA | `a41b6efd60dc278c90b6a8420205af4d6aefaf68` (tree `a91e1a6546bdd9b49e7a167eb0369272a0419c25`) |
| Later commits | docs-only (this directory); recorded in the PR description |
| Frozen inputs | design #78 @ `5e724151dec5343f04133c0f41a89dfe7549b4b2`; Issue #79 disposition + W01 comment (read 2026-12-10); W01 #73 executable `7a0fa41` / records `a5a3e35` (context only, not modified) |
| Publication path | GitHub REST Git Data API (blobs → tree → commit with identical author/committer → ref PATCH `force:false`); every remote SHA equals the local SHA ("MATCH") and was read back |

## Checkpoints (remote, verified by ref read-back)

| cp | SHA | Content |
|---|---|---|
| cp0 | `e32b738bf954f845fda5d3b3672114cbba935156` | PLAN.md, HANDOFF skeleton `[skip ci]` |
| cp1 | `904ef6b5f00f60a7b3f9564772d07c22f1e18caa` | native m0009, `bb_stg_revision.c` (read/state/restore/undo/head check), shared vectors, m0008 suite pinned to step 8 `[skip ci]` |
| cp2 | `b5d21eb1c50607c17a9eff26839fc2ab6c362574` | `test_storage_revision` `[skip ci]` |
| cp3 | `1b649c8586b709609b69b14457973178000f5804` | server alembic 0007, `blueberry_server/revision.py`, `test_w02_revision_restore.py`, f1 head 0007 `[skip ci]` |
| cp4 | `5f6d6771c82c3451074fa0ae846ab9b91441a11d` | R-02 as additive `bb_entity_history_ex_json` `[skip ci]` |
| delta | `1a726d8d46079638ed8ae4f88518228d96b014ed` | **isolated interface delta** (opt-in public header, stubs, public/stub tests, INTERFACE_DELTA.md) `[skip ci]` |
| candidate | `a41b6efd60dc278c90b6a8420205af4d6aefaf68` | `phase03-build.yml` push trigger for this branch (head-exact Windows runs) |

## What was implemented

Native (`src/storage`, storage-private `bb_`; public form proposed only):

- `m0009_revision_provenance` (schema 9, forward-only): append-only `entity_revision_provenance`
  (new revision ref, action restore|undo, source ref, base ref, actor, kept_fields, op_id), FK to `entity_revision`,
  reference trigger (source/base stored revisions of the same entity, base = parent), no-update/no-delete triggers.
- `bb_entity_revision_get_json` / `bb_entity_revision_state`: exact read by (kind,id,rev,sha256); states
  available/tombstone/purged/mismatched/unavailable; digest re-verified on read; acknowledged true/false/null by walking
  the synced chain; provenance.
- `bb_entity_history_ex_json` (R-02 additive; `bb_entity_history_json` 1.5.0 output unchanged).
- `bb_entity_head_check` (compare primitive).
- `bb_entity_restore`: one BEGIN IMMEDIATE transaction; exact base check; source must be available; immutable fields
  equal; `/stage` + `/legacy_status` kept from the head; `no_change`; workspace/brand/approval unsupported; writes via
  the one entity writer (revision row, Phase 02 projection, head, outbox op when linked) + provenance; crash point
  `storage.restore.after_revision`.
- `bb_entity_undo`: compare-and-apply against the applied result (`target_changed_since_apply`), `expect_prev`
  (`previous_mismatch`), create → tombstone, delete `not_undoable`, `nothing_to_undo`, provenance action undo.

Server (`server/`), baseline writers only, no route/OpenAPI/contracts change:

- alembic `0007_revision_provenance` (forward-only; RLS `bb_visible`, append-only with the `app.purge` escape, reference
  trigger, FK cascade with the entity purge).
- `blueberry_server/revision.py`: `get_revision_exact`, `revision_state`, `restore_entity`, `undo_entity` (head row lock,
  exact base, `authz.check(write)` before content outcomes, write through `domain.apply_op`, provenance with
  actor account + device, `RevisionRefused` codes).

Migration ids: native **m0009** (`0009_revision_provenance`, checksum `c020d3180f84240b74d937689e4c88969f4ddd40de0d6e3d69de38e962d1ef5d`);
server alembic **0007**. m0001–m0008 and alembic 0001–0006 unchanged.

Adapted existing tests (necessary consequences of the new forward steps, not weakened): `tests/storage/test_storage_m0008.c`
pinned to target schema 8 (`M8`, as m0006/m0007 suites are pinned to theirs); `server/tests/test_f1_bootstrap.py`
head `0006`→`0007` and `revision_provenance` added to the RLS coverage list.

## Test evidence

Local (Linux aarch64 sandbox, GCC 14, Debug + asserts + fault injection, locked SQLite; PostgreSQL 17 + Redis local):

| Command | Result |
|---|---|
| `ctest -R test_storage_revision` (build `-DBB_FETCH_DEPS=ON -DBB_ASSERTS=ON -DBB_FAULT_INJECTION=ON -DBB_WERROR=ON`) | PASS 215 checks / 0 failed |
| all 20 storage suites incl. m0005..m0008, qa_int02 boundary copy | 20/20 PASS |
| UI/qa subsets (`test_ui_*` 22 suites run, `qa_storage`, `qa_storage_mp`, `qa_ui`, `qa_app`) | PASS (e2e suites self-skip without backend) |
| stub configuration (`-DBB_FETCH_DEPS=OFF`): `test_storage_revision_stub`, `test_storage_seed`, `test_stubs` | 3/3 PASS |
| `test_file` (core) | FAIL 276/1 — **pre-existing, sandbox-only**: identical failure at line 140 on the untouched baseline `c2572623` built in the same sandbox; unrelated to this change; passes on Windows CI |
| `pytest server/tests/test_w02_revision_restore.py` | 7/7 PASS |
| other server files | PASS; S3-dependent tests skipped (no SeaweedFS locally), `test_sweep_expires_idempotency_and_purges_tombstone_payloads` fails locally on S3 connection refused (environment) |

CI on the candidate (`a41b6efd60dc278c90b6a8420205af4d6aefaf68`):

Head-exact (push; checkout and `source_sha` = candidate):

| Workflow / job | Platform | Run / job | Result |
|---|---|---|---|
| phase03-build · Windows x64 release | windows-2025, MinGW-w64 UCRT64 locked | [https://github.com/hassan-anari/Blueberry/actions/runs/48561929829/job/149206306629](https://github.com/hassan-anari/Blueberry/actions/runs/48561929829/job/149206306629) | **PASS** 141/141 ctest, skipped 0; `test_storage_revision` 215/0; `test_storage_m0008` 279/0 |
| phase03-build · Windows x64 debug-asserts | same, Debug + BB_ASSERTS + fault injection | [https://github.com/hassan-anari/Blueberry/actions/runs/48561929829/job/149206307303](https://github.com/hassan-anari/Blueberry/actions/runs/48561929829/job/149206307303) | **PASS** 141/141, skipped 0; `test_storage_revision` 215/0 |
| phase03-build · Windows x64 stubs | same, BB_FETCH_DEPS=OFF | [https://github.com/hassan-anari/Blueberry/actions/runs/48561929829/job/149206307383](https://github.com/hassan-anari/Blueberry/actions/runs/48561929829/job/149206307383) | **PASS** 65/65 (skipped 8 = the stub-only configuration's own skips); `test_storage_revision_stub` 6/0 |
| contracts-v1 | ubuntu-24.04 | [https://github.com/hassan-anari/Blueberry/actions/runs/48561929946/job/149206306260](https://github.com/hassan-anari/Blueberry/actions/runs/48561929946/job/149206306260) | **PASS** |

Pull request runs (checkout `refs/pull/81/merge` = `441c36fbb10d6cc7dbd12a4f1b5c664f3696e956`, whose tree
`a91e1a65…` is **identical** to the candidate tree; base unchanged at `c2572623`):

| Workflow / job | Platform | Run / job | Result |
|---|---|---|---|
| server-ci · test (PostgreSQL 17, Redis, SeaweedFS TLS, uvicorn) | ubuntu-24.04 | [https://github.com/hassan-anari/Blueberry/actions/runs/48561946091/job/149206362637](https://github.com/hassan-anari/Blueberry/actions/runs/48561946091/job/149206362637) | **PASS** 178 passed, 1 skipped (baseline `c2572623`: 171 passed; +7 = `test_w02_revision_restore.py`) |
| server-ci · compose | ubuntu-24.04 | [https://github.com/hassan-anari/Blueberry/actions/runs/48561946091/job/149206362218](https://github.com/hassan-anari/Blueberry/actions/runs/48561946091/job/149206362218) | **PASS** |
| phase03-win-e2e · Windows desktop ↔ real backend over TLS | windows | [https://github.com/hassan-anari/Blueberry/actions/runs/48561946073/job/149206362566](https://github.com/hassan-anari/Blueberry/actions/runs/48561946073/job/149206362566) | **PASS** |
| phase03-e2e | ubuntu-24.04 | [https://github.com/hassan-anari/Blueberry/actions/runs/48561945865/job/149206362408](https://github.com/hassan-anari/Blueberry/actions/runs/48561945865/job/149206362408) | **PASS** |
| phase03-build (PR duplicate of the push run) | windows-2025 | [https://github.com/hassan-anari/Blueberry/actions/runs/48561946314](https://github.com/hassan-anari/Blueberry/actions/runs/48561946314) | **PASS** (release, debug-asserts, stubs) |
| qa-phase03-backend-validation | ubuntu-24.04 | [https://github.com/hassan-anari/Blueberry/actions/runs/48561946436/job/149206364609](https://github.com/hassan-anari/Blueberry/actions/runs/48561946436/job/149206364609) | **PASS** |
| contracts-v1 (PR) | ubuntu-24.04 | [https://github.com/hassan-anari/Blueberry/actions/runs/48561946083](https://github.com/hassan-anari/Blueberry/actions/runs/48561946083) | **PASS** |

Artifacts (separate deliverable vs evidence, produced by the existing workflows; engineering/test-only, unsigned):

| Kind | Artifact | Digest |
|---|---|---|
| Deliverable: Windows x64 portable engineering build (release, candidate SHA) | `blueberry-ph03-win64-a41b6efd60dc` — https://github.com/hassan-anari/Blueberry/actions/runs/48561929829/artifacts/16413663148 | `sha256:5944bf5ad05e952642c48284e753cbc69050677cafed560339a56d509c91d98e` |
| Evidence: release | `blueberry-ph03-evidence-release-1` — https://github.com/hassan-anari/Blueberry/actions/runs/48561929829/artifacts/16413688034 | `sha256:5008ac9d5907f5b8e55149148f4d5bc1430da45ad9575aca6f449a8e05305841` |
| Evidence: debug-asserts | `blueberry-ph03-evidence-debug-asserts-1` — https://github.com/hassan-anari/Blueberry/actions/runs/48561929829/artifacts/16414370839 | `sha256:b03ea2789c95afb6296a5ea7e711625d33efa94e569560895e732680d6a66450` |
| Evidence: stubs | `blueberry-ph03-evidence-stubs-1` — https://github.com/hassan-anari/Blueberry/actions/runs/48561929829/artifacts/16413402191 | `sha256:446e5cb51ed6f687b73b997e6fc3e4709826453bc31875dccd0eec0260b90f45` |
| Evidence: Windows E2E (PR merge-ref run) | `phase03-win-e2e-evidence` — https://github.com/hassan-anari/Blueberry/actions/runs/48561946073/artifacts/16412553274 | `sha256:a21943965478ae3d7b1cba5c27d884f5ee6f2903218df34989e20024d9b074a6` |

The digests are the Actions artifact (ZIP) digests reported by the GitHub API. No UI is changed by this slice, so no
FA/EN × Dark/Light screenshots are produced; physical owner test: NOT RUN (not applicable to a storage/server slice).

## Findings / known gaps (finite, tracked)

| ID | Finding | Disposition |
|---|---|---|
| F-I01-01 | Server `GET …/revisions/{rev}` answers a purged payload with `410 entity_deleted` (same as a tombstone read) and takes no digest | proposed W-1 in INTERFACE_DELTA.md; wire unchanged here; non-blocking |
| F-I01-02 | Native storage has no acting authority (P-01): permissions are enforced on the server only; native `actor` is recorded, not authenticated | next slice (stage/approval/permission) |
| F-I01-03 | Restore keeps `/stage` by exclusion; it does not demote an `approved` item to `review` (design §3 note) — approval *validity* is exact-ref so the restored head is never treated as approved (RS-04/05), but the stored `stage` value can still read `approved` (pre-existing F-CD-03) | next slice D-01/D-02 |
| F-I01-04 | Acknowledgement of pulled rows is `null` when the pulled row has no parent digest (adopt path stores none) | truthful by design; improve when the pull path records parent digests |
| F-I01-05 | Restore/undo provenance is local evidence; an offline desktop restore syncs as a plain update (no server provenance) | proposed W-4 |
| F-I01-06 | One live brief per content item (W01 tracking comment on #79) is not addressed by this slice | stage/integrity slice |

## Verdict

**READY-FOR-CONTENT-DOMAIN-R01-R02-ACCEPTANCE** for the declared scope: exact revision read + truthful state,
safe manual restore, compare-and-apply undo primitives and provenance, native storage + server domain, with local
and Windows/Linux CI evidence on the exact candidate. Not claimed: wire exposure (W-1..W-4 proposed only), public
native ABI adoption (isolated proposal), stage/approval/authority enforcement, Agent Undo integration, UI controls
(PLAN-04 Compare/Restore stay `available:false` until the UI slice consumes N-1..N-6).

## Next action

Owner/independent review of PR #81 for R-01/R-02 acceptance (focused delta review: `src/storage/bb_stg_revision.c`,
`m0009`, `server/blueberry_server/revision.py`, alembic 0007, the two suites, INTERFACE_DELTA.md). Then the next finite
slice (proposal in the final report and PR description): stage gate + atomic approval + local authority.

## Proposed next finite slice — PH03-W02-I02 "Stage gate, atomic approval and local authority"

Scope (native storage + server, same pattern: storage-private first, isolated public/wire delta):
D-01 one canonical `content_stage` evaluator (C + Python, shared vector file `content_stage_vectors.json`) with
`stage_check`/`stage_set` (exact base, `stale_revision`); D-02 direct `/stage` writes refused at every admitted writer
(`bb_entity_update/create`, Phase 02 `bbf_content_update`, sync pull/merge adoption rules, server `apply_op` S-01) with
the listed test migrations; D-03 `content_approve` binding the revision that carries `stage=approved` (no equal-digest
rebinding) and edit → `review` demotion in the same revision (closes F-CD-01/03 and F-I01-03); D-06 approval list;
P-01 `bbf_authority` (linked store without authority fail-closed for mutations; viewer/reviewer data writes refused;
restore/undo require write) closing F-I01-02; linked approved-stage writes stay unavailable (#79 OD-PL-04).
Acceptance: #78 ACCEPTANCE_MATRIX B-01..B-05, B-09; parity vectors pass in both suites; every admitted writer refuses
non-edges with nothing written and no outbox op; approval/stage atomicity and crash interruption tested; m0010 / alembic
0008 forward-only if needed; Windows CI green on the exact head; existing suites unchanged except reviewed test
migrations. Out: UI (PLAN-01/04 controls), Agent, Calendar, Plan Builder, team enablement.
