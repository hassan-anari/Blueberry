# FINAL-CONTENT-DOMAIN-I02-VERDICT — PH03-W02-QA02

**Engineering verdict: NOT ACCEPTED — 3 finite blockers (B-1..B-3).** Every other targeted criterion is **ACCEPTED** on
independent evidence (table §3). Re-acceptance is a targeted delta review of B-1..B-3 only (§5); no broad QA is reopened.
QA-only record. No change to the reviewed implementation, no merge, no feature activation, no ABI/wire admission.

## 1. Evidence identities

| Item | Identity |
|---|---|
| Implementation PR | #81 `phase03/content-domain-r01-r02` (Draft, open), head = records `90012da19dc88e5d371bd5bc70e963536340d801` |
| Executable candidate | `7f96d376e6876ea23b4b4bb032c0d939dc7ca65d` (tree `43513b0c87f93e6a16ced6e2eaf2fac71eadc388`); `git diff 7f96d37 90012da` = 2 docs files only |
| I02 delta reviewed | `047e2cb..7f96d37` (33 files, +4293/−35); I01 R01/R02 evidence of QA01 (`9a9802fb`) reused, not re-audited |
| Previous QA | PR #83 `9a9802fb87885dc021d1a38d1fc3073213cfdd7b` (F-01..F-10) |
| Promoted baseline | `phase03/integration` = `1b9270d0e1011bf7f86df5ca2b210d786cdddd20` (W01 `21c995f` + Director CPU M-INT01 `e6e6785`) |
| Later integration (not promoted) | `integration/subtitle-rules-int01` = `8fbe9f6` (Subtitle + Rules on `1b9270d`) |
| QA trial merge T1 | `1b9270d` + `90012da`, clean, tree **`5b298a6063935d5a6e17169e883798340b56d433`** = tree of GitHub `refs/pull/81/merge` `ba82fe6e909909351fbce37247a8838128fba07b` (byte-identical) |
| QA trial merge T2 | `8fbe9f6` + `90012da`, clean, tree `67270c0648f7e1ca2f62b14e01d294e656cbd720`; subtitle delta touches only `engines/subtitle`, `engines/semantic` and their records (disjoint from every I02 path) |
| QA probes | native `qa_i02_probe.c` sha256 `241ec26e…9014a6`; server `test_qa02_probe.py` sha256 `f0ed97e7…fa0e` (in `probes/`) |

### 1.1 Provenance — exact head vs merge ref (kept separate)

| Evidence | Event · ref built | Result | Verified by QA |
|---|---|---|---|
| Windows `phase03-build` run **48595278449** (release 149326073582, debug-asserts 149326073165, stubs 149326072559) | push · **exact head `7f96d37`** | success; release/debug 146/146, stubs 65/65 | run head_sha = `7f96d37`; evidence artifact 16429728569 downloaded, sha256 `94443bce…3772ff` = recorded; `build_config` `source=7f96d376…`; ctest log: `PV-02 gate vectors: 1690 rows, 0 mismatches`, `test_storage_stage 172/0`, `test_ui_content_window 147/0`; deliverable artifact 16428793250 digest `81410a89…656cdc`, inner zip `c7d4ba7e…`, `blueberry.exe` `45237210…` (SHA256SUMS) |
| `phase03-win-e2e` 48595297585, `phase03-e2e` 48595297591, `server-ci` 48595297655, `qa-phase03-backend-validation` 48595297389, `contracts-v1` 48595297540 | pull_request · **merge ref `936305c`** (= `1b9270d` + `7f96d37`) | all success | run head_sha `7f96d37`, conclusion success (Actions API). These are **merge-ref backend/combined** evidence, not exact-head evidence. `936305c` is superseded on GitHub by `ba82fe6` (same tree as T1 apart from the 2 records docs) |
| Windows `phase03-build` on the merge ref (48595297692) | pull_request | **cancelled** | ⇒ no Windows *root build* exists on any merge tree; combined Windows evidence = win-e2e only |

## 2. Independent QA execution (Linux x86-64, GCC 14, Debug + BB_ASSERTS + fault injection; PostgreSQL 17 + Redis, no S3)

| Run | Result |
|---|---|
| Candidate `7f96d37`: `test_storage_stage` / `test_qa_w02_r01r02` / `test_storage_revision` / `test_storage_sync` | 172/0 · 55/0 · 215/0 · 150/0 (BU-05 race `10 0 10`; MG-03 m0009 checksum `c020d318…`) |
| Vectors: Python twin over all **1690** gate rows + 13 create rows; independent QA oracle written from `state-machines.v1.json` | 0 / 0 mismatches; set complete (13 × 13 × 5 vias × 2); policy sha256 `a1fa5d3e…` fresh; C edge table == policy (35/35) |
| Trial T1 full native ctest (-j6) | 141/144: `test_file` (known sandbox-only, I01 HANDOFF), `test_storage_ext` and `test_ui_overlay` failed only under parallel load — both PASS re-run alone (ext 4×, overlay 135.9 s). All I02-relevant suites PASS (stage, revision, qa_w02, sync, m0005–m0008, migrate, ui_content, ui_content_bounds, app_*) |
| Trial T1 server pytest (real PostgreSQL, FORCE RLS) | 163 passed, 30 skipped (S3), 1 failed = `test_sweep_expires_…` S3 connection refused (environment, as recorded in I01/I02) |
| QA probes | native 14/0 checks (findings printed), server 2/2 (§4) |
| Migrations | `git diff a41b6ef 7f96d37 -- src/storage/migrations server/migrations` empty: native m0001–m0009, alembic 0001–0007 identities unchanged |

## 3. Targeted acceptance

| Criterion | Result | Basis |
|---|---|---|
| C/Python stage parity, 1690 vectors | **ACCEPTED** | §2 (Linux C + Windows C + Python + QA oracle) |
| Enforcement at every admitted writer | **NOT ACCEPTED (B-1)** | entity create/update/delete, Phase 02 `bbf_content_*`, autosave, restore, undo: enforced (ST-*, AU-04). Conflict resolution: `keep_local` with a caller document writes a non-edge stage (QP-01b) |
| Atomic draft→planned creation | ACCEPTED | `bb_content_create_staged`, one transaction; AT-01 crash = nothing |
| Exact resulting-revision approval binding | ACCEPTED | AP-02 binding = approved revision (rev + sha256) |
| Invalidation after content/brief/document/asset mutation | ACCEPTED | demotion in the same transaction; `content_id` immutable for children (merge.v1), so a child cannot be moved off approved content |
| No equal-digest rebinding | ACCEPTED | binding requires rev AND sha256; restore/undo demote (QN-04 evidence) |
| Scheduled/published protection | ACCEPTED | native + server (archive only) |
| Linked approval unavailable until W-5 | **NOT ACCEPTED (B-3)** | `bb_content_approve` refuses; admitted 1.4.0 `bbf_approval_grant_ref`/`check_ref` and Phase 02 `bbf_approval_grant`/`check` grant and validate on a linked store (QP-03b/c) |
| Missing / stale / signed-out / mismatched authority | ACCEPTED for the storage-private path (AU-06) | but see B-2 |
| Viewer/reviewer refusal, contributor = editor | ACCEPTED | AU-04/05; server SP-AZ |
| No implicit local-owner fallback | **NOT ACCEPTED (B-2)** | public `bbf_ws_setting_set` writes the reserved `authority/v1` record (QP-02b) |
| Concurrent + cross-device brief uniqueness, reconnect, conflict | ACCEPTED | BU-05 3-process race; server 3-device race ×4; sync-arrived duplicates kept; server re-check on reconnect push |
| Existing duplicates preserved | ACCEPTED | BU-03, server SP-BU; recovery = user deletes one (tombstone, history kept) |
| Rollback, migration identities, compatibility | ACCEPTED | §2; pre-I02 linked stores fail closed until `/me`; pre-I02 approved heads flagged and demoted on next write |

## 4. Findings

### Blockers (genuine, finite)

**B-1 — Conflict resolution bypasses the stage gate.** `bb_conflict_resolve`/`bbf_conflict_resolve(…, "keep_local", data_json)`
runs the write with `stage_via = "resolve"`, which refuses only `approved/scheduled/published`. A caller document is not
restricted to either side's stage. QP-01b: both sides `draft`, resolution document `review` → **accepted**, local head
`review` (non-edge; neither revision's stage). The server refuses the resulting op (SQ-01 `not_an_edge`), so there is no
server corruption, but the local head diverges and the op fails. *Fix:* under `resolve`, `neu` must equal the stage of
the local op revision or of the remote revision (else `not_an_edge`); test with keep_local+document, merged, take_remote.

**B-2 — The authority record is writable through admitted public ABI.** `bbf_ws_setting_set` (bbf_storage_ext.h) accepts
any key, including `authority/v1`, with no authority check. QP-02a: a `viewer` writes `{"role":"owner", as_of +10 y}` →
authority `linked_cached owner`, data writes accepted (never stale). QP-02b: on an `unlinked` store without consent,
writing `{"basis":"local_owner_reclaimed"}` restores local owner — bypasses OD-PO-04. No in-tree product caller passes
a variable key today (only `app.default_brand`), so this is an ABI-boundary defect, not a live UI path. *Fix:* reserve the
`authority/` prefix in `bbf_ws_setting_set` (refuse `BBF_E_FORBIDDEN`); writes only through `bb_store_set_authority` /
`bb_store_authority_reclaim_local`; regression test.

**B-3 — Admitted approval ABI asserts linked approvals.** On a linked store, `bbf_approval_grant_ref` and legacy
`bbf_approval_grant` succeed (only `approve` authority is checked) and `bbf_approval_check_ref` / `bbf_approval_check`
return `BBF_OK`, while `bb_content_approval_state_json` reports `stage_not_approved`/not effective (QP-03b/c). A consumer of
the admitted check would treat a client assertion as a valid approval — contrary to OD-PL-04. No ops are queued (local
only) and no in-tree consumer exists. *Fix:* on a sync-active store both grant paths return
`BBF_E_UNSUPPORTED linked_approval_unavailable` and both checks return not-valid with that reason; regression test. (The
unlinked stage-independent result of `check_ref`, QP-03a, is the documented provenance-primitive semantics: not a blocker,
but PLAN-04 must read effectiveness only from the approval-state verdict.)

### Non-blocking (tracked)

| ID | Observation | Gate |
|---|---|---|
| O-1 (G-02 answer) | Phase 02 non-entity writers have no authority gate: viewer `bbf_content_ref_add` and `bbf_ws_setting_set(app.*)` accepted (QP-04b/c); `bbf_pin_add` reachable only with the package registry bound. Nothing is queued for sync (QP-04d = 0), the server is unaffected, and no product path reaches content refs. **No reachable bypass of the content/authority policy** apart from B-2 | next storage slice; before any UI exposes these on linked stores |
| O-2 | Server accepts a pushed `approval` entity on a linked workspace (SQ-02, owner, stage stays `review`): non-authoritative record, never effective | W-5 admission must define/refuse client approval entities |
| O-3 | `bb_store_authority` accepts a future `as_of_ms` and trusts the device clock (rollback extends the cache) | owner decision D-1 |
| O-4 | `refresh_authority` reads at most 8 `/me` memberships (fails closed beyond) | next app slice |
| O-5 | No Windows root build on any merge tree (PR run cancelled) | closure step 3 |

## 5. Integration closure plan

1. Implementation fixes B-1..B-3 on PR #81 (storage-private + the three admitted functions' behaviour; no header/signature
   change), with regression tests; new exact head.
2. QA02 targeted delta review of B-1..B-3 only; QA probes QP-01..03 re-run must turn into refusals.
3. CI on the new exact head: Windows `phase03-build` (release/debug-asserts/stubs) **push** run; PR merge-ref workflows
   (server-ci, phase03-e2e, phase03-win-e2e, qa-backend, contracts-v1) **not cancelled**, plus Windows `phase03-build` on the
   merge ref against `phase03/integration` at that time (closes O-5).
4. Integration record: merge PR #81 into `phase03/integration` (`1b9270d` or successor) as a normal merge, record tree
   equality with the verified merge ref; if Subtitle INT01 (`8fbe9f6`) is promoted first, re-run step 3's merge-ref set
   (T2 shows no textual or path overlap).
5. Carry-forward unchanged: F-01, F-03, F-05..F-08, G-01..G-06, G-OWNER, Issue #79 W01 obligations.

## 6. Owner decisions required (not approved by this QA)

| ID | Decision | Options |
|---|---|---|
| D-1 | Cached-authority ceiling (proposed 30 days, G-03) | (a) 30 days; (b) 7 days; (c) other N days — plus clock rule: refuse `as_of` in the future / on detected clock rollback (recommended with any option) |
| D-2 | Link-time role before `/me` (proposed `admin`) | (a) `admin` until `/me` (link proves `link_workspace`); (b) **unknown/read-only until `/me`** (fail closed, QA recommendation); (c) `editor` |

## 7. Product-exposure handoff (PLAN-01 / PLAN-04), finite

Allowed only after B-1..B-3 close **and** the coordinated native contract admits the needed proposals:
- PLAN-01 stage moves: `stage_check` verdict + `stage_set`, refusal reasons as `cnt.reason.<code>`; atomic create-as-planned.
- PLAN-04 Approve: **unlinked workspaces only**; effectiveness read solely from the approval-state verdict; edit/restore/
  undo/child-write demotion shown; linked workspaces show "approval unavailable" until W-5.
- Authority-driven disabling from `bb_store_authority_json`; duplicate-brief warning with "keep one".
- Acceptance: B-10 (refusal reasons, nothing written), B-12 (approved protected), FA/EN × Dark/Light, Windows CI on exact
  head, G-OWNER physical test separately.

## 8. Coordinated native-contract admission requirements

N-1..N-6 (I01) and N-7..N-13 (I02) stay **proposals**, separately tracked; none admitted here. Admission requires: one
coordinated contract version bump; public header (`include/bbf/bbf_storage_revision.h` + stage/approval/authority/brief
functions) with `{abi,size}` structs; documented refusal codes; the B-2/B-3 behaviour of the already-admitted
`bbf_ws_setting_set` and approval functions stated in the contract; stub parity; contracts-v1 + native ABI tests; release
decision on schema 9 (F-07) and server schema guard (F-08). No wire change: W-1..W-5 separate.

## 9. Dependencies kept separate

| Track | Status | Blocks |
|---|---|---|
| W-1 purged ≠ tombstone, digest on wire (F-06) | open | UI showing server history |
| W-4 restore/undo provenance on the wire (F-03) | open | linked restore/undo, Agent Undo |
| W-5 server-authoritative approval (G-01, O-2) | open | any linked approval |
| W-2/W-3 | proposals | — |
| Agent S-02 `revert_ops` compare-and-apply (F-05) | open | Agent revert exposure |
| Authority D-1/D-2, O-3/O-4 | owner decision / app slice | P-01 admission |
