# PH03-W02-I02 — Acceptance matrix (finite)

Candidate executable **`7f96d376e6876ea23b4b4bb032c0d939dc7ca65d`** (supersedes `186fba3`; the delta is two test files, see
HANDOFF). Local = Linux aarch64 sandbox (GCC 14, Debug + asserts + fault injection, locked SQLite; PostgreSQL 17 + Redis,
no S3). CI = exact-head runs on `7f96d37`: Windows x64 release / debug-asserts / stubs (push run
[48595278449](https://github.com/hassan-anari/Blueberry/actions/runs/48595278449)) and the PR workflows on merge ref
`936305c`. URLs, artifacts and SHA-256 are in the HANDOFF CI table.

**Disposition: all 23 criteria PASS locally and on CI for the declared I02 scope.** Open items that are tracked rather
than waived: HANDOFF F-01, F-03, F-05..F-08, G-01..G-06, G-OWNER.

| # | Criterion (source) | Test | Local result | CI (`7f96d37`) |
|---|---|---|---|---|
| A-1 | One canonical stage policy; C and Python identical on a shared vector file generated from `state-machines.v1.json` (D-01, B-01) | `test_storage_stage` PV-01..05 (1690 gate rows, 13 create rows, 35 edges, roles.v1 table, policy sha256 freshness); `test_w02_stage_policy::test_shared_stage_vectors_parity` | PASS / PASS | PASS (Win `test_storage_stage` 172/0 ×2; server-ci) |
| A-2 | Exact-base transitions; stale rev or digest → `stale_revision`, nothing written, no op (B-03) | ST-02 | PASS | PASS (Win ctest 146/146; server-ci) |
| A-3 | Direct `/stage` writes refused at every native writer: entity update, Phase 02 `bbf_content_update`, autosave commit, restore, undo; create only as draft (D-02, B-02) | ST-01, ST-04, m0005 migrated case | PASS | PASS (Win ctest 146/146; server-ci) |
| A-4 | Invalid transition creates no revision and no outbox op (linked store) | ST-01/02 `counts()` fingerprints; ST-06 invalid `create_staged` writes not even the draft | PASS | PASS (Win ctest 146/146; server-ci) |
| A-5 | Atomic draft creation + valid planned transition (OD-CD-02 B), crash = nothing | ST-06; AT-01 (`storage.create_staged.after_draft`) + recovery | PASS | PASS (Win ctest 146/146; server-ci) |
| A-6 | Server refuses non-edges, server-only events, non-initial creates on push and PUT; nothing written (S-01, B-05) | `test_pushed_transitions` | PASS | PASS (server-ci) |
| A-7 | Approval + stage transition atomic, bound to the exact resulting revision (D-03, B-04) | AP-01/02, AT-02 (`storage.approve.after_revision`) + recovery | PASS | PASS (Win ctest 146/146; server-ci) |
| A-8 | Edits, restore, undo, child brief/document writes and revoke never leave misleading effective approval (OD-CD-04 amended; QA F-02 / F-I01-03) | AP-03, AP-05, AP-06, AP-07, AP-09; QN-04 re-targeted; server `test_approved_and_scheduled_protection`, QS-06 re-targeted | PASS | PASS (Win ctest 146/146; server-ci) |
| A-9 | No equal-digest rebinding (OD-RU-01 A) | AP-04 | PASS | PASS (Win ctest 146/146; server-ci) |
| A-10 | Truthful approval enumeration | AP-02/03/05/08/09 (`bb_content_approval_state_json` states) | PASS | PASS (Win ctest 146/146; server-ci) |
| A-11 | Linked approved-stage writes unavailable until server-authoritative approval (OD-PL-04) | AP-11 (native), `test_pushed_transitions` (server `linked_approval_unavailable`) | PASS | PASS (Win ctest 146/146; server-ci) |
| A-12 | Scheduled/published changed only by archive (no silent change of external effects) | AP-10; server scheduled block | PASS | PASS (Win ctest 146/146; server-ci) |
| A-13 | Unlinked local owner works offline; linked unknown/stale/other-account/signed-out fail closed; viewer/reviewer data writes refused before content outcomes; contributor = editor; restore/undo/stage/approve need their action; no implicit local-owner fallback (P-01, B-09; QA F-04) | AU-01..07; server `test_authority_on_server_writes` | PASS | PASS (Win ctest 146/146; server-ci) |
| A-14 | Account/device/scope binding of authority; reconciliation from `/me` | AU-03, AU-06 (device mismatch); composition root `refresh_authority` (exercised by Windows/Linux E2E link flow) | PASS (local) / CI | PASS (Win + Linux E2E link flow) |
| A-15 | One live brief per content item at the transactional layer; second create refused; concurrent creators → exactly one (Issue #79) | BU-01, BU-05 (3 processes); server `test_brief_uniqueness_concurrent` (4 rounds × 3 devices) | PASS | PASS (Win ctest 146/146; server-ci) |
| A-16 | Pre-existing duplicates preserved, editable, listed; recovery; never discarded | BU-03/04; server `test_brief_uniqueness` | PASS | PASS (Win ctest 146/146; server-ci) |
| A-17 | I01 R-01/R-02 regression | `test_storage_revision` 215/0; `test_w02_revision_restore` 7/7; QA probes `test_qa_w02_r01r02` 55/0 native, server QS-01..07 pass (QS-08 S3: CI) | PASS | PASS (Win `test_storage_revision` 215/0, `test_qa_w02_r01r02` 55/0; server-ci; QA backend) |
| A-18 | W01 regression | `test_ui_content` 154/0 (fixture migrated), `test_ui_content_bounds`, `test_ui_content_window` (Windows-only; locally only its storage fixture, 145/0) | PASS (fixture) | PASS (Win `test_ui_content` 154/0, `_bounds` 1277/0, `_window` 147/0) |
| A-19 | Foundation/storage regression | storage suites (core, migrate, outbox, settings, assets_pins, ext, pkgreg, membership, contract, m0005..m0008, sync, seed, winpaths, qa_int02) | PASS (`test_file` core: pre-existing sandbox-only failure, unchanged) | PASS (Win ctest 146/146 release + debug-asserts, 65/65 stubs; Linux e2e storage) |
| A-20 | Server regression | server suite + qa_validation | PASS except `test_sweep_expires_…` (S3 unreachable locally; environment) | PASS (server-ci 193 passed / 1 skipped; QA backend 50 passed) |
| A-21 | Migrations: previous bytes preserved; forward only | no new migration (no schema object needed): `git diff a41b6ef 7f96d37 -- src/storage/migrations server/migrations` empty, so m0001–m0009 and alembic 0001–0007 (incl. I01 m0009/0007) are byte-identical; QS-07a pins 0001–0006 | PASS | n/a (verified by git diff) |
| A-22 | No Compare/Restore/Undo UI exposure; no public header/wire change | `git diff a41b6ef 7f96d37 -- include contracts server/blueberry_server/routes` and `git diff 21c995f 7f96d37 -- src/ui` empty | PASS | PASS (contracts-v1 3994/0) |
| A-23 | Exact-head Windows CI and backend workflows | HANDOFF.md CI table | n/a | **PASS**: all jobs green (HANDOFF) |
