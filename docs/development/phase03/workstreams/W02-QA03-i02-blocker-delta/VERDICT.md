# FINAL-CONTENT-DOMAIN-I02-DELTA-VERDICT (PH03-W02-QA03)

**Verdict: ACCEPTED — B-1, B-2 and B-3 closed.** No new blocker. Scope: the QA02 blockers and their directly associated
hardening only; accepted revision, restore and stage-policy audits were not repeated. No implementation change, contract
admission, merge or activation by QA.

## 1. Identities

| Item | Value |
|---|---|
| Candidate (executable) | `823c1d83b73752a0319fb661964a9e5673d23b4b`, tree `e6ba0035d7110ec9bec97c16d80c847e062376f3` |
| Records | `1da60031fdad5993124018e52caa25362cf2230d` = candidate + 2 docs files (HANDOFF.md, R01_REMEDIATION.md), no executable change |
| Delta reviewed | `7f96d37..823c1d8`: 31 files (+5925/−77); executable: `bb_stg_policy.c/.h`, `bb_stg_content.c`, `bb_stg_sync.c`, `bb_stg_backup.c`, `bb_stg_workspace.c`, `bb_stg_internal.h`, `server/blueberry_server/stage_policy.py`; tests/fixtures as §5 |
| Previous QA | `241fa0b` (FINAL-CONTENT-DOMAIN-I02-VERDICT, NOT ACCEPTED B-1..B-3) |
| Latest promoted baseline | `phase03/integration` = `ac7f57bfc85978a27d2343b7bb54ac5f97ef0c0c` (Media/ASR GH-INT01 on Subtitle INT01 `8fbe9f6`) |
| CI merge ref | `7fe269ccd4cff4585222d9a8636f8c51fda3db29` (parents `ac7f57b` + `823c1d8`), tree `b3dc25502df32ed1aa8803fd8c1fb5eed9adeccf` = QA `git merge-tree --write-tree ac7f57b 823c1d8` (clean) |
| Current GitHub merge ref | `cac1fd0` (`ac7f57b` + `1da6003`), tree `26ca532a…` = QA `merge-tree ac7f57b 1da6003`; differs from `7fe269c` by docs only |

## 2. Provenance (exact head vs merge ref)

**Exact head `823c1d8` (push):** phase03-build run 48619648452 — release 149414098832, debug-asserts 149414098988,
stubs 149414098179, all success. QA downloaded evidence `blueberry-ph03-evidence-release-1` (16444235118, sha256
`959efedc…2e9de42`, verified): `source=823c1d83…`, ctest 147/147, `PV-02 1690 rows 0 mismatches`, `RV-02 4732 rows 0
mismatches`, `test_storage_i02r01 107/0`, `test_storage_stage 178/0`. Runnable artifact `blueberry-ph03-win64-823c1d83b737`
(16444220115) sha256 `81127724…16b79` (verified); `blueberry.exe` `cd70ca70…87aefb5` (verified). contracts-v1 push run
48619648542 success.

**Merge ref `7fe269c` (pull_request), combined/backend evidence, not exact-head:** phase03-build run 48619663143 (release
149414151566, debug-asserts 149414151095, stubs 149414151392, all success, none cancelled — **closes QA02 O-5**); QA
verified evidence release (16443016189) sha256 `c2a9c822…98b0e2`, `source=7fe269cc…`, 147/147, RV-02 4732/0. phase03-win-e2e
48619663191, phase03-e2e 48619663168, server-ci 48619663117, qa-phase03-backend-validation 48619663186, contracts-v1
48619663345: all `success`, head_sha `823c1d8`, event `pull_request`.

Superseded candidates `8117f73`/`8c11111` (failed or no runs) are not counted.

## 3. Blocker closure

### B-1 Conflict resolution stage gate — CLOSED
- `bb_stage_resolution_gate(remote, local, resolved, linked)` (twin `stage_policy.resolution_gate`): resolved = remote, or
  = a local side's stage (conflicting op's revision or local head) reachable from remote by a client edge; approved →
  `approval_required`, scheduled/published → `event_not_client`, third stage → `not_an_edge`. Applied in
  `bb_stg_policy_write` under `via=resolve`, after the earlier protection rules.
- Negative controls: **QP-01a** keep_local→approved refused `approval_required`; **QP-01b** both sides draft, document
  review refused `not_an_edge`, head stays draft.
- Atomicity: the refusal occurs after the remote head is adopted inside the same transaction and is rolled back.
  Candidate R1-01..R1-03 snapshot head, revisions, outbox (op state/resolution), conflict row and remote revisions before
  and after each refusal (unchanged); QA QX-06 independently confirms unchanged head/revisions/outbox/conflict.
- Parity, 4732 vectors (13 remote × 14 local incl. none × 13 resolved × linked 0/1, incl. a future stage): file complete
  and generated against policy sha256 `a1fa5d3e…a8a2db` (fresh); Python twin 0 mismatches (QA); native 0 mismatches
  (exact-head Windows, merge-ref Windows, QA Linux). QA semantic oracle against the server's own `check_content_op`: no
  row where native refuses a local-side stage the server accepts; the only "ok" rows the server refuses are the 28 rows
  resolved = remote ∈ {scheduled, published}, which native refuses earlier by the protection rule (`publication_active` /
  `published_content_protected`) — confirmed natively by QX-06 (keep_local refused unchanged, take_remote accepted).
  Effective native/server parity holds. Server `test_w02_resolution` + `test_w02_stage_policy`: 9 passed (QA, PG 17).

### B-2 Protected authority — CLOSED
- `bbf_ws_setting_set` refuses the `authority/` namespace (`BBF_E_FORBIDDEN reserved_setting`) on every store state.
  Only writers of `workspace_setting` in `src/`: the public setter (guarded), `setting_put` (trusted authority entry
  points), the restore reset. **QP-02a** viewer forging owner +10y: rc −15, role stays viewer, write still forbidden;
  **QP-02b** unlinked forged reclaim: rc −15, `unlink_unconfirmed`. Reads (`bbf_ws_setting_get`) unchanged.
- Confirmed unlink: reclaim requires `link_state=unlinked`, recorded account+device equal to the caller's, and consent; the
  record binds workspace, account, device and is re-validated on every read (wrong workspace/device → unknown).
- Unknown/read-only before /me (D-2 fail-closed): link writes `pending_membership`; QA QX-01
  `{"basis":"unknown","reason":"awaiting_membership","actions":["read"]}`; QX-02 grant before /me → `permission_unknown`.
- Future timestamps: set refuses `as_of_ms > now` (`future_dated`); a stored future record (>now+5 min) fails closed.
- Clock rollback: `authority/clock` high-water mark (advanced on cached authz, ≤1/min; re-anchored only by a live
  confirmation); device time >5 min below it → `clock_rollback`; a cached re-set does not clear it (R2-04).
- Backup restore: staged copy drops `authority/*` before activation (failure aborts the restore); linked restore →
  unknown/`no_authority`, unlinked → reclaim consent needed again; other settings untouched (R2-05).
- D-1 ceiling unchanged at 30 days (`BB_AUTHORITY_MAX_AGE_MS`), recorded as open in OWNER_DECISION_D1.md.

### B-3 Linked approvals — CLOSED
On a sync-active store, QA-verified on the corrected candidate:

| Entry point | Result |
|---|---|
| `bbf_approval_grant_ref` (QP-03b) / legacy `bbf_approval_grant` (QP-03c) | `BBF_E_UNSUPPORTED linked_approval_unavailable`, nothing recorded or queued |
| `bbf_approval_check_ref` / `bbf_approval_check` on an existing (pre-R01) record | `BBF_E_UNSUPPORTED linked_approval_unavailable` |
| `bb_content_approve` | `linked_approval_unavailable` |
| `bb_content_stage_check_json(→approved)` | allowed false, `linked_approval_unavailable` |
| approval entity create (`bb_entity_create kind=approval`) | `linked_approval_unavailable` (no client approval op is emitted; closes the native side of O-2) |
| `bb_content_approval_state_json` | effective false, record state `linked_approval_unavailable` (precedes stale/stage) |
| `bbf_approval_revoke` | still available (rc 0); approval/outbox counts unchanged by refusals |
| viewer | `forbidden:approve` before the linked refusal (authority first) |

Unlinked `check_ref` stage-independence (QP-03a) is unchanged documented provenance semantics, not a blocker.

## 4. QA execution
Linux GCC, Debug + asserts + fault injection; PostgreSQL 17 + Redis, no S3.
- Candidate: `test_storage_i02r01` 107/0, stage 178/0, qa_w02_r01r02 56/0, revision 217/0, sync 151/0, m0006 253/0,
  m0007 124/0, m0008 295/0, contract 591/0, ext 68/0, migrate 92/0.
- QA probe `probes/qa_i03_probe.c` (sha256 `a1132b34af13bb9f88cbf3c186847788745d25778ea723f75fb9468e086f0628`): QP-01..QP-04
  negative controls + QX-01..QX-06, **38/0** on the candidate and on the merge tree `b3dc255`.
- Merge tree `7fe269c` local build: ctest subset storage/qa/ui_content/app/e2e **55/55**.
- Server pytest (candidate): 166 passed, 30 skipped, 1 failed `test_sweep_expires_idempotency_and_purges_tombstone_payloads`
  (S3 connection refused, environment; same as QA01/QA02). CI server-ci on merge ref: 196 passed, 1 skipped.

## 5. Fixtures and test-only hooks
- `BB_STG_TEST_HOOKS` is defined only on `bb_storage_testhooks` (tests link it); `libbb_storage.a` has no test-hook
  symbols; the exact-head `blueberry.exe` contains the R01 refusal strings and no `bb_stg_test_*` strings.
- `bb_stg_test_linked_approval_primitives` bypasses only `linked_unavailable` and sits after `bb_stg_authz`: no product
  authority check is bypassed. Every assertion site that uses it first asserts the product refusal, except fixture
  record creation in m0008 `populate_at` and the QA-INT02 OD-4 copy (records a pre-R01 build could have written).
- ~20 linked fixtures add `bb_store_set_authority(admin, live)` after link, mirroring the composition root's /me step;
  authority checks still run (AU-02 strengthened to assert read-only before /me). The linked E2E approval step became a
  refusal check before and after a pulled revision; RevisionRef binding semantics remain covered by m0006/revision via
  the hook and by unlinked paths. Coverage preserved; no assertion weakened beyond the intended B-3 semantics.

## 6. Observations (non-blocking, tracked)
- O-6: resolution vectors are gate-level; for remote scheduled/published the protection rule decides. State this layering
  in the admitted contract text (§3 B-1).
- O-7: `bb_stg_authz` advances `authority/clock` also from read-only verdict paths (e.g. stage_check) and ignores that
  write's error; no correctness effect found. Document or move to write paths at admission.
- O-8: `BB_AUTHORITY_MAX_AGE_MS` is `#ifndef`-overridable at compile time; no build defines it today. Admission should pin
  it or add a CI assertion.
- O-9: D-2 at link uses the session's /me membership already held by the composition root; the owner admission should
  state that a same-session /me counts as "verified /me".
- Carried: O-1 Phase 02 non-entity writers (QP-04b/c still accepted; nothing queued); O-2 server-side acceptance of a
  pushed approval entity (native no longer emits) → W-5; O-4 `/me` 8-membership read limit. O-3 closed by future/rollback
  handling. O-5 closed.

## 7. Owner decisions
- D-1 cached-authority ceiling: **pending** — current 30 days, proposed 7 days; one constant + AU-06; QA recommends the
  future/rollback rules (now implemented) regardless of option.
- D-2 link-time role: **implemented fail-closed (unknown/read-only until /me)**; needs coordinated owner admission (with O-9).

## 8. Integration / admission handoff (finite)
1. Owner records D-1 (30 or 7 days or N) as its own commit; if changed, re-run exact-head Windows phase03-build. D-2 admitted
   together with N-7..N-13.
2. Normal merge of `823c1d8` (or records `1da6003`) into `phase03/integration` at `ac7f57b`; record result tree equal to
   `b3dc255` (or `26ca532` with records). If the baseline moves first, re-run the merge-ref workflows (incl. Windows
   phase03-build, uncancelled) and record tree equality.
3. Native-contract admission (separate, one coordinated version bump): N-1..N-13 proposals plus the R01 behaviour of
   admitted functions (`bbf_ws_setting_set` reserved namespace; `bbf_approval_grant/check/_ref` linked refusal; resolution
   refusal codes), O-6..O-8 wording, stub parity, contracts-v1 and native ABI tests, F-07/F-08 release decisions.
4. Product exposure (PLAN-01/04) only after 3: linked UI shows "approval unavailable"; authority-driven disabling incl.
   `awaiting_membership`, `future_dated`, `clock_rollback`, `unlink_unconfirmed`; Phase 02 writers gated before linked UI (O-1).
5. Separately tracked, unchanged: N1–N13, W-1..W-5 (W-5 also server refusal of approval entity, O-2), Agent S-02,
   F-01, F-03, F-05..F-08, G-01..G-06, G-OWNER, Issue #79 W01 obligations.
