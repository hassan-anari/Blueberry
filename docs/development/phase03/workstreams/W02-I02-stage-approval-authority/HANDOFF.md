# PH03-W02-I02 — Stage Policy, Atomic Approval and Local Authority — HANDOFF

**Status: see Verdict (bottom).** Draft PR #81 = checkpoint, not acceptance. No merge, deployment, contract promotion,
public header/wire change, UI exposure, force-push or provider call.

## Identities

| Item | Value |
|---|---|
| Branch / PR | `phase03/content-domain-r01-r02`, Draft PR #81 → `phase03/integration` (continuation of I01) |
| Shared baseline | `21c995f507a5d31a1eed7c4160638daf6d445de3` (`phase03/integration`, W01-inclusive), forward-merged by **`047e2cbd32771e9f5cd8696f9dbc7dc30b555bca`** (normal merge, parents `1d6331b` + `21c995f`, no conflicts) |
| **Candidate executable SHA** | **`7f96d376e6876ea23b4b4bb032c0d939dc7ca65d`** (tree `43513b0c87f93e6a16ced6e2eaf2fac71eadc388`; parent `a1e959b`). Supersedes `186fba3` (Windows `phase03-build` failed there, see CI table) |
| Later commits | `a1e959b` (docs-only, isolated interface delta §5) sits *between* `186fba3` and the candidate; after the candidate only the docs-only commit of this directory (its SHA is recorded in the PR description, not here) |
| Frozen inputs | design #78 @ `5e724151`; Issue #79 body + comments (disposition, W01 tracking + carry-forward, read 2026-12-10); QA #83 @ `9a9802fb` (VERDICT F-01..F-10, probes); I01 executable `a41b6ef` / records `1d6331b` |
| Publication | GitHub Git Data API (blobs → tree → commit with identical author/committer, merge commit with both parents → ref PATCH `force:false`); every remote SHA = local SHA, read back |

## Checkpoints (remote, verified by ref read-back)

| cp | SHA | Content |
|---|---|---|
| merge | `047e2cbd32771e9f5cd8696f9dbc7dc30b555bca` | baseline `21c995f` forward merge `[skip ci]` |
| cp0 | `8f4bda8c780c4362d36d2db74f363262ed499580` | PLAN, HANDOFF skeleton `[skip ci]` |
| cp1 | `a2687adedfc60edf78bb77d00828ee9137dae324` | native gate + vectors, writer enforcement, approve/demotion, authority, brief uniqueness, test migrations `[skip ci]` |
| cp2 | `601c3c28e9d5772ee8592901f609b57805ec8dc2` | `test_storage_stage`, QA #83 probes reused (QN-04 re-targeted), W01 fixture migration, composition-root authority `[skip ci]` |
| cp3 | `b9ac17be8b6c4333fa11fe199e2d0da0cceec614` | server twin + `apply_op` enforcement + revision demotion, `test_w02_stage_policy`, QS-06 re-targeted `[skip ci]` |
| (superseded) | `186fba3d08d7d89516b4e15ceaaba4280100a075` | last two test migrations; Windows `phase03-build` FAILED (`test_ui_content_window`, `test_storage_stage`) |
| delta | `a1e959b0375a67f6cfb4a67d6501532f276193a2` | **isolated interface delta** INTERFACE_DELTA.md §5 (docs only) |
| **candidate** | **`7f96d376e6876ea23b4b4bb032c0d939dc7ca65d`** | Windows test fixes (below); final CI runs on this exact SHA |

## What was implemented

Native (`src/storage/bb_stg_policy.c/.h`, storage-private `bb_`; hooks in `bb_stg_entity.c`, `bb_stg_content.c`,
`bb_stg_revision.c`, `bb_stg_sync.c`):

- **A. Canonical stage policy.** One edge table (= `state-machines.v1.json#content_stage`) and `bb_stage_gate(from,
  to, via, linked)`; enforced inside `bb_stg_entity_write` (the one local writer, inside its BEGIN IMMEDIATE
  transaction) for every local path: `bbf_entity_create/update/delete`, Phase 02 `bbf_content_*`, autosave commit,
  restore, undo, conflict resolution. Create only `draft`; any `/stage` change outside `bb_content_stage_set` /
  `bb_content_approve` refused (`direct_stage_write`, `not_an_edge`, `event_not_client`, `unknown_stage`,
  `approval_required`, `linked_approval_unavailable`). `bb_content_stage_set` (exact base rev AND sha256,
  `stale_revision`), `bb_content_stage_check_json` (read-only verdict), `bb_content_create_staged` (draft + planned in
  one transaction). Conflict resolution may choose either valid revision's stage, never approved/scheduled/published.
- **B. Atomic approval.** `bb_content_approve`: review → approved revision + RevisionRef approval bound to that
  revision, one transaction (crash point `storage.approve.after_revision`). Any write of an approved item demotes it to
  `review` in the same revision; restore/undo onto an approved head demote (QA F-02 / F-I01-03); a brief, document or
  asset write of approved content demotes the content first (same transaction, its op queued first); revoking the
  last effective approval demotes; scheduled/published content refuses every change except archive. No equal-digest
  rebinding. `bb_content_approval_state_json` enumerates approvals truthfully (effective / stale / revoked / purged /
  unbound / deleted / stage_not_approved / linked_approval_unavailable) and flags pre-I02 `approved` heads no approval
  covers. Linked stores: approval unavailable (OD-PL-04).
- **C. Local authority.** `bb_store_set_authority` / `bb_store_authority_json` / `bb_store_authority_reclaim_local`;
  record `workspace_setting['authority/v1']` bound to the link's account + tenant + device (no migration). Unlinked =
  local owner (offline, unchanged). Linked: role from the composition root (`src/app/bbf_app_online.c`
  `refresh_authority`: `/me` membership role of the workspace's tenant on sign-in and link); `bbf_sync_link` records
  `admin` (the link proves `link_workspace`, owner/admin only) until then. Unknown (no record, other account/device,
  signed out, cache older than 30 days, unlinked without consent) → read-only (`permission_unknown`). Viewer/reviewer
  data writes refused; contributor = editor; restore/undo/stage need `write`, approve/revoke/approved→review need
  `approve`; checked before any content outcome. No implicit fallback to local owner (unlink needs `unlinked` + consent).
- **D. Brief uniqueness.** Second live brief for a content item refused (`BBF_E_CONFLICT brief_exists`) inside the
  write transaction; duplicates that pre-exist or arrive by sync are kept, editable and listed
  (`bb_brief_duplicates_json`); recovery = the user deletes one (tombstone, history kept).

Server (`server/blueberry_server/stage_policy.py` twin; `domain._check_stage_policy` inside `apply_op` after the
per-workspace `workspace_links … FOR UPDATE` lock → applies to push, PUT/DELETE and restore/undo): non-initial create,
non-edges, server-only events, `review→approved` (`linked_approval_unavailable`), edits keeping `approved`
(`approved_content_protected`), child writes of approved/scheduled content, scheduled/published changes except archive,
second live brief (`brief_exists`) → `validation_failed` + `FieldError{pointer, code}` (no wire change). `approval`
entity needs `approve`. `revision.restore/undo` demote an approved head. No route, OpenAPI or contract change.

**Migrations: none added.** Native m0001–m0009 and alembic 0001–0007 are byte-identical to I01 `a41b6ef`
(`git diff a41b6ef 186fba3 -- src/storage/migrations server/migrations` empty; QS-07a pins 0001–0006). Existing data:
pre-I02 linked workspaces have no authority record → fail closed until the app's next `/me` (tested: AU-06 `no_authority`);
pre-I02 `approved` heads are reported (`stage_claims_approved_without_approval`) and demoted by the next write (AP-09);
pre-existing duplicate briefs preserved (BU-03, server `test_brief_uniqueness`). Interruption/recovery of the new
transactions: AT-01/AT-02 (killed processes, nothing committed, then success).

### Test migrations (reviewed; necessary consequences of D-02 / P-01, none weakened)

| File | Change | Why |
|---|---|---|
| `tests/storage/test_storage_m0005.c` | Phase 02 `status:"filming"` now asserted refused (`not_an_edge`), `scripting` refused (`direct_stage_write`); mirror tested with `draft` | D-02 on the legacy writer |
| `tests/storage/test_storage_sync.c` (4 lines), `test_storage_m0006.c` (2), `qa_int02_storage_boundary_copy.c` (1), `tests/e2e/test_e2e_backend.c` (1) | incidental stage value of fixture writes kept unchanged (`planned`/`review`/`filming` → `draft`) | stage was not the subject |
| `tests/storage/test_storage_revision.c` (6 fixture writes) | wrapped in `LEGACY()` = test hook `bb_stg_test_legacy_stage_writes` (BB_STG_TEST_HOOKS only) | restore/undo vectors need histories with stage changes = pre-I02 data |
| `tests/ui/test_ui_content.c` (W01) | `set_meta` writes members with stage unchanged, then walks canonical edges via `bb_content_stage_set`; one fixture `planned`→`draft`; `rev == 2` → `rev >= 2` | fixture reached stages by direct writes |
| `server/tests/test_w02_revision_restore.py`, `test_qa_w02_r01r02.py` | `_create`/`_update` fixture helpers run under `helpers.legacy_writer()` (pre-I02 server history) | same as native |
| QA #83 probes | QN-04 and QS-06 re-targeted from characterisation to the new rule (restored approved content reads `review`); every other probe unchanged | intentionally superseded behaviour (QA §7 item 5) |

### Windows fixes in the candidate `7f96d37` (test code only; `git diff 186fba3 7f96d37` = these two files + the docs-only `a1e959b`)

| File | Change | Why (CI on `186fba3`) |
|---|---|---|
| `tests/storage/test_storage_stage.c` | crash-child mode reads its two arguments via `stg_arg()` (UTF-8 argv on Windows) instead of raw `argv[1..2]` | AT-01/AT-02 child processes received ANSI-codepage paths on Windows; the parent already used `stg_arg` |
| `tests/ui/test_ui_content_window.c` (W01, Windows-only) | fixture no longer writes `/stage` with `bbf_entity_update` (refused since D-02); members written with stage unchanged, then canonical edges via `bb_content_stage_set`, `approved` via `bb_content_approve`; the `scheduled` card becomes `approved` (scheduled is server-only) | same D-02 migration already applied to `test_ui_content.c`; no assertion weakened |

## Test evidence

Local (Linux aarch64, GCC 14, Debug + BB_ASSERTS + fault injection, locked SQLite; PostgreSQL 17 + Redis, no S3):

| Command | Result |
|---|---|
| `test_storage_stage` | PASS 172/0 (PV 1690 gate rows 0 mismatches; BU-05 race exit codes `0 10 10`) |
| `test_storage_revision` / `test_qa_w02_r01r02` (QA #83 native probes) | PASS 215/0 / 55/0 |
| storage suites m0005 184/0, m0006 243/0, m0007 118/0, m0008 279/0, sync 150/0, migrate 92/0, ext 68/0, qa_int02 20/0, contract, core, outbox, settings, assets_pins, pkgreg, membership, winpaths | PASS |
| `test_ui_content` (W01) 154/0, `test_ui_content_bounds`, other UI suites run | PASS |
| `test_ui_content_window` (Windows-only, not buildable here) | NOT RUN natively on Linux. Its storage fixture (everything before the window self-test) was compiled into a Linux harness against `bbf_app` and passed 145/0; the full test ran only on Windows CI (147/0, table below) |
| stub configuration (`BB_FETCH_DEPS=OFF`) ctest | 65/66; `test_file` = pre-existing sandbox-only failure (I01 HANDOFF; passes on Windows) |
| `pytest test_w02_stage_policy.py` | 6/6 PASS |
| `pytest test_w02_revision_restore.py test_qa_w02_r01r02.py` | 15 passed, 1 skipped (QS-08 needs S3) |
| rest of `server/tests` + `qa_validation/tests` | PASS; S3 tests skipped; `test_sweep_expires_…` fails locally on S3 connection refused (environment, as in I01) |

CI on the candidate **`7f96d376e6876ea23b4b4bb032c0d939dc7ca65d`** (read via the Actions API 2026-12-10). The push run
checks out the candidate SHA itself. The PR-triggered runs check out `refs/pull/81/merge` =
**`936305c639fe868b4006ccfa37ab4dd82b6592b1`** (parents: base `phase03/integration` @ `1b9270d0e1011bf7f86df5ca2b210d786cdddd20`
plus the candidate). The base moved past `21c995f` (31 commits, Phase 05 Director). `git diff 21c995f 1b9270d` only **adds**
files under `engines/director/`, `tools/director/`, `docs/development/phase05/`, `tests/qa-validation/phase05/` and three
`phase05-director*` workflows. The root build is unchanged, so the Phase 03 executables and suites built by the PR runs are
the candidate's sources. The PR runs' tree differs from the candidate tree only by those additions.

| Workflow / job | Event · ref built | Result | Run / job | Artifacts (GitHub artifact-zip SHA-256) |
|---|---|---|---|---|
| phase03-build · Windows x64 **release** (MinGW-w64 UCRT64) | push · `7f96d37` | **PASS**: ctest 146/146; `test_ui_content_window` 147/0, `test_storage_stage` 172/0 | [run 48595278449](https://github.com/hassan-anari/Blueberry/actions/runs/48595278449) / [job 149326073582](https://github.com/hassan-anari/Blueberry/actions/runs/48595278449/job/149326073582) | **Deliverable** (engineering build, unsigned) [`blueberry-ph03-win64-7f96d376e687`](https://github.com/hassan-anari/Blueberry/actions/runs/48595278449/artifacts/16428793250): artifact zip `81410a8920e3f7f81fbb6bf3936b334f9c2df89569a5547813f1291d70656cdc`; inner `blueberry-ph03-win64-7f96d376e687.zip` `c7d4ba7ea5f36a1a9b866a82a90a2f70a2b7d0b20ba33c111cd558f13754a155`; `blueberry.exe` `45237210f4caf216dc3c59d337c7a2b16cea516e9d083f97c3ef8c9d4dfd147b`. **Evidence** (separate) [`blueberry-ph03-evidence-release-1`](https://github.com/hassan-anari/Blueberry/actions/runs/48595278449/artifacts/16429728569) `94443bce319a560d7b8a4d955488546003fff23cd44559721e21bbc05c3772ff` |
| phase03-build · Windows x64 **debug-asserts** | push · `7f96d37` | **PASS**: ctest 146/146; `test_ui_content_window` 147/0, `test_storage_stage` 172/0 | [job 149326073165](https://github.com/hassan-anari/Blueberry/actions/runs/48595278449/job/149326073165) | evidence [`blueberry-ph03-evidence-debug-asserts-1`](https://github.com/hassan-anari/Blueberry/actions/runs/48595278449/artifacts/16429057745) `bf04ac2903f85182728dda760c8e1c9b8510ac2b59619ed64106e8beb8f9d4fb` |
| phase03-build · Windows x64 **stubs** | push · `7f96d37` | **PASS**: ctest 65/65 | [job 149326072559](https://github.com/hassan-anari/Blueberry/actions/runs/48595278449/job/149326072559) | evidence [`blueberry-ph03-evidence-stubs-1`](https://github.com/hassan-anari/Blueberry/actions/runs/48595278449/artifacts/16429031745) `d9fb66c97a650d9cc5846c973071d39d698fe195fd3b5c84ee1d3e8a11639a29` |
| phase03-win-e2e · Windows desktop ↔ real backend over TLS | pull_request · `936305c` | **PASS**: `test_e2e_backend` 112/0, `test_e2e_ui` 81/0 | [run 48595297585](https://github.com/hassan-anari/Blueberry/actions/runs/48595297585) / [job 149326134525](https://github.com/hassan-anari/Blueberry/actions/runs/48595297585/job/149326134525) | evidence [`phase03-win-e2e-evidence`](https://github.com/hassan-anari/Blueberry/actions/runs/48595297585/artifacts/16427942719) `c38ffe1d2e469a5439444b34321d5d2559006f13794b29d596d032872c8a636e` |
| phase03-e2e · e2e (Linux) | pull_request · `936305c` | **PASS**: `test_e2e_backend` 112/0, `test_e2e_ui` 74/0, storage m0005–m0008, sync, migrate, outbox, link lifetime, app recovery | [run 48595297591](https://github.com/hassan-anari/Blueberry/actions/runs/48595297591) / [job 149326134140](https://github.com/hassan-anari/Blueberry/actions/runs/48595297591/job/149326134140) | evidence [`phase03-e2e-evidence`](https://github.com/hassan-anari/Blueberry/actions/runs/48595297591/artifacts/16429781221) `f385f908fdd83e3f0bf3dcdd43d762c62cdb1c2791288909c8d847c1ab0532ec` |
| server-ci · test | pull_request · `936305c` | **PASS**: pytest 193 passed, 1 skipped | [run 48595297655](https://github.com/hassan-anari/Blueberry/actions/runs/48595297655) / [job 149326135033](https://github.com/hassan-anari/Blueberry/actions/runs/48595297655/job/149326135033) | evidence [`server-ci-evidence`](https://github.com/hassan-anari/Blueberry/actions/runs/48595297655/artifacts/16428822371) `ceac0e9da4af5d975c22c8a5d076b4fd012025139a1dc0bbdeeaacf5cf2e0432` |
| server-ci · compose | pull_request · `936305c` | **PASS** | [job 149326134600](https://github.com/hassan-anari/Blueberry/actions/runs/48595297655/job/149326134600) | [`server-compose-log`](https://github.com/hassan-anari/Blueberry/actions/runs/48595297655/artifacts/16426714402) `b2c7b37deec7eeaa3446427fd7acba0658896d3f79f72b736a183758f9eb4fc6` |
| qa-phase03-backend-validation · qa | pull_request · `936305c` | **PASS**: pytest 50 passed | [run 48595297389](https://github.com/hassan-anari/Blueberry/actions/runs/48595297389) / [job 149326133571](https://github.com/hassan-anari/Blueberry/actions/runs/48595297389/job/149326133571) | evidence [`qa-phase03-backend-validation-evidence`](https://github.com/hassan-anari/Blueberry/actions/runs/48595297389/artifacts/16429116405) `0f11dfa4194e60d08e65cce7c789bdf140d5656637440d3b526ea915fbbb6b47` |
| contracts-v1 · contracts | pull_request · `936305c` | **PASS**: contract v1 3994 assertions, 0 failed, 13 checks | [run 48595297540](https://github.com/hassan-anari/Blueberry/actions/runs/48595297540) / [job 149326135024](https://github.com/hassan-anari/Blueberry/actions/runs/48595297540/job/149326135024) | [`contracts-v1-report`](https://github.com/hassan-anari/Blueberry/actions/runs/48595297540/artifacts/16429636249) `c311b4e729daf01ab907eee8b9b2a2f224bb22a64559a81794d753cd041ce582` |
| contracts-v1 · contracts | push · `7f96d37` | **PASS** | [run 48595278105](https://github.com/hassan-anari/Blueberry/actions/runs/48595278105) / [job 149326060518](https://github.com/hassan-anari/Blueberry/actions/runs/48595278105/job/149326060518) | [`contracts-v1-report`](https://github.com/hassan-anari/Blueberry/actions/runs/48595278105/artifacts/16429430432) `6a9fd64cabaede93b0cca38a356baf3206973b1f50b3e3e9f1dd468d3c9d8c47` |
| phase03-build (duplicate) | pull_request · merge ref | **CANCELLED** by this workstream to save capacity, because the push run builds the candidate SHA itself (same practice as on `186fba3`). Its three partial evidence uploads (988–1562 bytes) are not evidence | [run 48595297692](https://github.com/hassan-anari/Blueberry/actions/runs/48595297692) | n/a |

Historical (kept): on the superseded `186fba3`, push [run 48592743416](https://github.com/hassan-anari/Blueberry/actions/runs/48592743416)
FAILED: release and debug-asserts 144/146 (`test_ui_content_window`, `test_storage_stage`), stubs 65/65. The fixes are in
`7f96d37` (above). The PR workflows on `186fba3` were green.

## QA #83 findings — disposition

| ID | Disposition | Scope / gate |
|---|---|---|
| F-01 | **Tracked (deferred)**: I02 adds no public header; N-1..N-13 stay proposals | admission/move of `include/bbf/bbf_storage_revision.h` and N-7..N-13 in the coordinated native contract version; blocks any UI/Agent consumer |
| F-02 | **RESOLVED** native + server: restore/undo/edits/child writes demote, revoke demotes, approval enumeration truthful; QN-04/QS-06 re-targeted | A-8 |
| F-03 | **Tracked (open)**: offline restore/undo still sync as plain updates without provenance; undo compare-and-apply is local. Mitigation now: the server re-runs the stage/approval/brief rules on every synced op and conflict resolution cannot invent approved/scheduled/published | W-4 + rule "conflicted restore/undo never auto-resolved keep_local/merged"; blocks linked restore/undo and Agent Undo exposure |
| F-04 | **RESOLVED**: native authority; restore/undo/stage/approve need their action; linked unknown fails closed | A-13 |
| F-05 | **Tracked (open)**: Agent `revert_ops` (outside baseline) not compare-and-apply; any revert reaching `apply_op` is now stage-gated | S-02 in the Agent integration workstream (AGENT_CALLER_REQUIREMENTS §3) |
| F-06 | **Tracked**: W-1 (purged ≠ tombstone, digest on the wire) | before UI shows server history |
| F-07 | **Tracked**: m0009 one-way; I02 adds no schema step | release decision on schema 9 |
| F-08 | **Tracked**: no server runtime schema guard; I02 adds no alembic step | release runbook |
| F-09 | **Closed (documented)**: `expect_prev` rev-only / digest-only forms are both enforced (QN-07); stated in INTERFACE_DELTA N-6 | — |
| F-10 | **Closed**: undo of a create needs `delete` (every write role has it); I02 additionally requires `approve` for `approval` entities | — |

## Remaining gaps (finite)

| ID | Gap | Gate |
|---|---|---|
| G-01 | Linked (server-authoritative) approval does not exist; linked `approve` is unavailable | W-5 (INTERFACE_DELTA §5), OD-PL-04 |
| G-02 | Native authority covers every entity writer, autosave, approvals, conflict resolution, restore/undo, stage, approve; Phase 02 non-entity tables (asset events, content refs, pins, settings) are not authority-gated | next storage slice; no UI exposes them on linked stores |
| G-03 | `permission_cache_max_age` = 30 days and the link-derived `admin` role (until `/me`) are proposals | owner decision with P-01 admission |
| G-04 | Duplicate-brief resolution is data-level (list + delete one); no merge/choose UI | UI slice (W01 shows the lock today) |
| G-05 | Server refusals use FieldError codes, not dedicated problem codes | wire contract later |
| G-06 | Pre-I02 clients pushing an edit that keeps `approved` get `approved_content_protected` (visible failed op, no silent loss) | release notes |

## Next product-exposure handoff

What UI/Agent workstreams may expose **after** the coordinated contract admits N-7..N-13 (+ N-1..N-6, F-01), and not
before: PLAN-01 stage moves (stage_check verdict + stage_set; refusal reasons as `cnt.reason.<code>`), PLAN-04 Approve
for **unlinked** workspaces only (approve + approval state), authority-driven disabling from the P-02 view
(`bb_store_authority_json`), the duplicate-brief warning with "keep one", Compare/Restore/Undo for **unlinked**
workspaces. Preconditions: contract admission (F-01), release decision on schema 9 (F-07); for linked workspaces
additionally W-1/W-4/W-5 (F-03, F-06, G-01); for the Agent additionally S-02 (F-05). Finite acceptance for that slice:
B-10 (refusal reasons, no write), B-12 (approved items protected), FA/EN × Dark/Light evidence, Windows CI on the exact
head, physical owner test separately.

## Verdict

**READY-FOR-CONTENT-DOMAIN-I02-ACCEPTANCE**. Candidate executable `7f96d376e6876ea23b4b4bb032c0d939dc7ca65d`: Windows
x64 release / debug-asserts / stubs and every PR workflow (server-ci, phase03-e2e, phase03-win-e2e, qa-backend,
contracts-v1) PASS. The deliverable and the evidence are published as separate artifacts (engineering build, unsigned, not a
release). Open, not waived: F-01, F-03, F-05..F-08 and G-01..G-06 (tracked above), the physical owner GUI test
(G-OWNER), and the owner's independent acceptance. This is a checkpoint, not acceptance. No merge.

---

## R01 — Final Content Domain blocker remediation (B-1..B-3) — PH03-W02-I02-R01

Inputs: executable `7f96d37`, records `90012da`, QA02 verdict PR #83 `241fa0b` (NOT ACCEPTED: B-1..B-3), Issue #79.
Details, dispositions, G-02 check and test migrations: `R01_REMEDIATION.md`. Owner decision D-1: `OWNER_DECISION_D1.md`.
Proposed contract text for the admitted functions whose behaviour changed: INTERFACE_DELTA.md §6 (not adopted).

### Identities

| Item | Value |
|---|---|
| **Candidate executable SHA** | **`823c1d83b73752a0319fb661964a9e5673d23b4b`** (tree `e6ba0035d7110ec9bec97c16d80c847e062376f3`; parent `8c11111`) |
| Commits (forward only, each pushed when made, remote SHA = local SHA) | `af9111e` cp1 code+tests `[skip ci]` · `8117f73` records (superseded candidate: its push did not trigger the path-filtered Windows push build; its PR runs FAILED, fixed in `823c1d8`) · `8c11111` test R2-02b (superseded: no workflow run was created for it) · **`823c1d8`** CI migrations = candidate · records commit (this section, docs only `[skip ci]`) |
| Latest promoted baseline | `phase03/integration` = **`ac7f57bfc85978a27d2343b7bb54ac5f97ef0c0c`** (Media/ASR GH-INT01 on Subtitle INT01 `8fbe9f6`) |
| Combined merge ref | GitHub `refs/pull/81/merge` = **`7fe269ccd4cff4585222d9a8636f8c51fda3db29`** (parents `ac7f57b` + `823c1d8`), tree `b3dc25502df32ed1aa8803fd8c1fb5eed9adeccf` = local trial merge (`git merge-tree --write-tree ac7f57b 823c1d8`, clean) |

### Dispositions

| Blocker | Disposition | Regression (QA probe) |
|---|---|---|
| B-1 conflict resolution | **RESOLVED**: resolved stage = remote stage, or a local side's stage reachable from it by a client edge (C/Python twin, 4732 shared vectors, server agreement); refusal leaves head, outbox, conflict row, op and cached remote revision unchanged | R1-01..R1-04 (QP-01a/b), server RS-VEC/RS-AGREE/RS-PUSH (SQ-01) |
| B-2 authority integrity | **RESOLVED**: reserved `authority/*` namespace (public writer refuses; restore drops); link = unknown until `/me`; reclaim bound to workspace+account+device with consent, re-validated; future-dated and clock rollback fail closed | R2-01..R2-06 (QP-02a/b), AU-02/AU-07 |
| B-3 linked approvals | **RESOLVED**: legacy + 1.4.0 grant and check `linked_approval_unavailable` on sync-active stores; approval entity create refused; history kept, revoke unchanged; server-authoritative approval still unavailable pending W-5 | R3-01..R3-04 (QP-03a/b/c), e2e linked step |

### CI on the candidate (Actions API, 2026-12-10; nothing cancelled, nothing unexecuted counted)

| Workflow / job | Event · ref built | Result | Run / job | Artifacts (GitHub artifact digest) |
|---|---|---|---|---|
| phase03-build · Windows x64 **release** | push · **exact head `823c1d8`** | **PASS** ctest 147/147; PV-02 1690 rows 0 mismatches; RV-02 4732 rows 0 mismatches; `test_storage_i02r01` 107/0; `test_storage_stage` 178/0 | [run 48619648452](https://github.com/hassan-anari/Blueberry/actions/runs/48619648452) / [job 149414098832](https://github.com/hassan-anari/Blueberry/actions/runs/48619648452/job/149414098832) | **Runnable** (engineering build, unsigned) [`blueberry-ph03-win64-823c1d83b737`](https://github.com/hassan-anari/Blueberry/actions/runs/48619648452/artifacts/16444220115) `81127724496834889f16ee22a8e1397d39f77db02506934b2f4867f54b416d79`; inner zip `bdde3e8ce999ecfd10cc3fc7bca0dfc26dd1ce3736be28abe6822474259e4203`; `blueberry.exe` `cd70ca70b117c7043c1e0858672a2a962ba55c12fcb087bedaf0b095887aefb5`. **Evidence** (separate) [`blueberry-ph03-evidence-release-1`](https://github.com/hassan-anari/Blueberry/actions/runs/48619648452/artifacts/16444235118) `959efedc0708ae4d73c9e95802ed0d2e9d38df6311830f326349903f12e9de42` |
| phase03-build · Windows x64 **debug-asserts** | push · `823c1d8` | **PASS** ctest 147/147; same vector/suite lines | [job 149414098988](https://github.com/hassan-anari/Blueberry/actions/runs/48619648452/job/149414098988) | evidence [`blueberry-ph03-evidence-debug-asserts-1`](https://github.com/hassan-anari/Blueberry/actions/runs/48619648452/artifacts/16442970928) `3a1eff430c54f313278e557c29f334c9bc21743dce569b1eae033ede294f6fdf` |
| phase03-build · Windows x64 **stubs** | push · `823c1d8` | **PASS** ctest 65/65 | [job 149414098179](https://github.com/hassan-anari/Blueberry/actions/runs/48619648452/job/149414098179) | evidence [`blueberry-ph03-evidence-stubs-1`](https://github.com/hassan-anari/Blueberry/actions/runs/48619648452/artifacts/16441260135) `63a53ba4b84844fd15272ce3509e47a0507ddbf98c947ab5a3aa2e31853fe802` |
| phase03-build · release / debug-asserts / stubs (**combined Windows root build**, closes QA O-5) | pull_request · merge ref `7fe269c` | **PASS** 147/147 · 147/147 · 65/65 (not cancelled) | [run 48619663143](https://github.com/hassan-anari/Blueberry/actions/runs/48619663143) / jobs 149414151566 · 149414151095 · 149414151392 | runnable [`blueberry-ph03-win64-7fe269ccd4cf`](https://github.com/hassan-anari/Blueberry/actions/runs/48619663143/artifacts/16442406962) `e59df79972be8337479a801ae244243d05e81606bcbccac45ca5e06cc6398675`; evidence release `c2a9c822…98b0e2` (16443016189), debug-asserts `d9d7d4bd…50c197` (16442381411), stubs `72703b6e…a07bd8` (16441127134) |
| phase03-win-e2e · Windows desktop ↔ real backend over TLS | pull_request · `7fe269c` | **PASS** `test_e2e_backend` 111/0, `test_e2e_ui` 81/0 | [run 48619663191](https://github.com/hassan-anari/Blueberry/actions/runs/48619663191) / job 149414148513 | evidence [`phase03-win-e2e-evidence`](https://github.com/hassan-anari/Blueberry/actions/runs/48619663191/artifacts/16442780651) `1944edee44d29b85ca9a1e82d0e6fea0f6c42cc78cf2f4c1c52ba7ec521a6edb` |
| phase03-e2e · backend E2E (Linux) | pull_request · `7fe269c` | **PASS** `test_e2e_backend` 111/0, `test_e2e_ui` 74/0 | [run 48619663168](https://github.com/hassan-anari/Blueberry/actions/runs/48619663168) / job 149414148607 | evidence [`phase03-e2e-evidence`](https://github.com/hassan-anari/Blueberry/actions/runs/48619663168/artifacts/16440821919) `8e2417660af9682b95a6e1104368be4d59e194838fec4436d836f2d4fed9f169` |
| server-ci · test (real PostgreSQL 17) | pull_request · `7fe269c` | **PASS** pytest 196 passed, 1 skipped (junit 197; incl. `test_w02_resolution` ×3, `test_w02_stage_policy` 1690-row parity) | [run 48619663117](https://github.com/hassan-anari/Blueberry/actions/runs/48619663117) / job 149414148549 | evidence [`server-ci-evidence`](https://github.com/hassan-anari/Blueberry/actions/runs/48619663117/artifacts/16439208990) `e33b95ef0936046e0a0c01b8eaba1f99dc224731ec5a0ea34d0638de22dc31de` |
| server-ci · compose | pull_request · `7fe269c` | **PASS** | job 149414149240 | [`server-compose-log`](https://github.com/hassan-anari/Blueberry/actions/runs/48619663117/artifacts/16441405855) `3403494c9fdd3a03055c179b49c93f2e5631936884e42a49fac2fddbaf00d9ef` |
| qa-phase03-backend-validation · qa | pull_request · `7fe269c` | **PASS** pytest 50 passed | [run 48619663186](https://github.com/hassan-anari/Blueberry/actions/runs/48619663186) / job 149414148857 | evidence `2cb47af294d9548c0904004cdd44b1fe767eb3d03b8c4d0656afd74fbb92f6ea` (16438919772) |
| contracts-v1 · contracts | pull_request · `7fe269c` / push · `823c1d8` | **PASS** 0 failed, 13 checks (both) | [run 48619663345](https://github.com/hassan-anari/Blueberry/actions/runs/48619663345) / [run 48619648542](https://github.com/hassan-anari/Blueberry/actions/runs/48619648542) | `contracts-v1-report` `74ead268…a5bd` (16438434410) / `f302ab12…7b22` (16439233802) |

Historical (superseded, not counted): `8117f73` PR runs on merge ref with `8fbe9f6` — phase03-build (release/debug-asserts
FAILED: `test_ui_content_bounds` implicit declaration), phase03-e2e and phase03-win-e2e FAILED (`test_e2e_backend` 4 checks
of the linked RevisionRef approval step, the intended B-3 change), server-ci / qa-backend / contracts PASS; fixed in `823c1d8`.

### Remaining owner decisions and open items (not waived)

- **D-1** cached-authority ceiling: 30 days (I02 proposal) unchanged; 7 days proposed, not approved (`OWNER_DECISION_D1.md`).
- **D-2**: applied in the fail-closed form required by this task (unknown/read-only until `/me`); owner confirmation of
  the policy wording at P-01 admission.
- Carry-forward unchanged: F-01 (N-1..N-13 proposals incl. INTERFACE_DELTA §6), F-03, F-05..F-08, G-01 (W-5), G-04..G-06,
  QA O-1 (Phase 02 non-entity writers, local-only), O-2 server side (client `approval` entity accepted by the server,
  never effective; W-5), O-4 (8 memberships), G-OWNER physical test.

### R01 verdict

**READY-FOR-CONTENT-DOMAIN-I02-DELTA-ACCEPTANCE**. Candidate executable `823c1d83b73752a0319fb661964a9e5673d23b4b`;
exact-head Windows release / debug-asserts / stubs PASS; combined merge ref `7fe269c` on the latest promoted baseline
`ac7f57b` PASS for the Windows root build, Windows and Linux backend E2E, server-ci (real PostgreSQL), qa-backend and
contracts-v1; no cancelled or unexecuted job counted. Runnable and evidence artifacts are separate. Not merged, not signed,
not deployed; no contract/ABI/wire admission and no new product control.
