# PH03-W02-I02-R01 — Final Content Domain blocker remediation (B-1, B-2, B-3)

Finite remediation of FINAL-CONTENT-DOMAIN-I02-VERDICT (QA PR #83 @ `241fa0b76acb90de0bfe94b86b31d2958a99aefc`) on Draft
PR #81, forward commits only. Accepted R01/R02 and I02 work is not repeated. No merge, signing, deployment, product
control, contract/ABI/wire admission (N-1..N-13, W-1..W-5, S-02 stay proposals).

## Inputs

| Item | Identity |
|---|---|
| Executable candidate before R01 | `7f96d376e6876ea23b4b4bb032c0d939dc7ca65d` |
| Records head before R01 | `90012da19dc88e5d371bd5bc70e963536340d801` |
| QA verdict | PR #83 `241fa0b76acb90de0bfe94b86b31d2958a99aefc` (B-1..B-3, O-1..O-5, D-1/D-2) |
| Issue | #79 (approved direction, OD-PO-01..05, OD-PL-04) |
| Promoted baseline during R01 | `1b9270d` → `8fbe9f6da1a6635c669bf7589eaf3d89b60f6f83` (Subtitle + Rules INT01) → **`ac7f57bfc85978a27d2343b7bb54ac5f97ef0c0c`** (Media/ASR GH-INT01); both promotions touch only `engines/`, `integrations/media_asr/`, workflows of other phases and docs (disjoint from every R01 path) |
| **R01 candidate executable** | **`823c1d83b73752a0319fb661964a9e5673d23b4b`** (tree `e6ba0035d7110ec9bec97c16d80c847e062376f3`) |

## B-1 — Conflict resolution (QP-01): RESOLVED

Rule (native `bb_stage_resolution_gate`, Python twin `stage_policy.resolution_gate`, one vector file run by both):
the stage a `keep_local`/`merged` resolution writes is the remote stage, or the stage of a local revision of the
conflict (the conflicting op's revision or the local head) **and** reachable from the remote stage by a client edge
(`gate(remote, resolved, sync_op)` = exactly what the server's `check_content_op` applies to the pushed resolution op,
which is an ordinary update based on the remote revision). Otherwise refused before anything is written:
`approval_required` (approved), `event_not_client` (scheduled/published), `not_an_edge` (a third stage no side chose,
or a local stage the server could not accept from the remote stage = not representable under the admitted sync
contract), `unknown_stage`. `take_remote` is unchanged.

- Native: `bb_conflict_resolve` records the local sides' stages (`resolve_sides`) for the write hook; the refusal happens
  inside the resolve transaction after the remote head was adopted, so the rollback restores the local head.
- Agreement: `content_resolution_vectors.json` (4732 rows = 13 remote × 14 local (incl. none) × 13 resolved × linked 0/1)
  C 0 mismatches, Python 0 mismatches; server test RS-AGREE: every native-ok row (resolved ≠ remote) is accepted by
  `check_content_op` (30), every server-refused row is refused natively (1428). The 1690-row `content_stage_vectors.json`
  is untouched.
- Atomic rollback and both conflict records: R1-01/R1-03 compare a snapshot of the head (rev, sha256, stage), revision
  count, every outbox op (state, resolution), the conflict row (resolved_ms, remote rev/sha) and the cached remote
  revisions before/after each refusal (identical), and then resolve the same conflict validly.

## B-2 — Authority integrity (QP-02): RESOLVED (D-1 ceiling still open)

| Requirement | Implementation |
|---|---|
| Internal authority records protected from public mutation | `bbf_ws_setting_set` refuses keys `authority/*` (`BBF_E_FORBIDDEN reserved_setting`); writes only via `bb_store_set_authority`, `bb_stg_authority_on_link`, `bb_store_authority_reclaim_local`. `bbf_store_restore` drops `authority/*` rows from the staged copy before activation (a backup never revives an earlier/revoked role). Other app settings unchanged |
| Local-owner only after validated binding + explicit unlink consent | `bb_store_authority_reclaim_local(s, account_id, device_id, consent)`: link_state `unlinked`, recorded account/device valid and equal to the caller's, consent; the record binds workspace + account + device and is re-validated on every read (forged/unbound/other-workspace record = `unlink_unconfirmed`) |
| Future-dated records / clock rollback | set refuses `as_of_ms` after the device clock (`future_dated`); read: record dated > 5 min ahead = `future_dated`; device time > 5 min below the high-water mark `authority/clock` = `clock_rollback`; a live `/me` confirmation re-anchors. Fail closed (read-only) |
| Linked before verified `/me` = unknown/read-only | `bbf_sync_link` records `pending_membership` (reason `awaiting_membership`) instead of the link-derived `admin`; the composition root's `refresh_authority` (`/me` membership of the link's tenant) sets the role. D-2 applied in its fail-closed option as instructed |
| 7-day ceiling | **not applied**: `BB_AUTHORITY_MAX_AGE_MS` unchanged (30 days, proposal); `OWNER_DECISION_D1.md` keeps it separately reviewable |

## B-3 — Linked approvals (QP-03): RESOLVED

On a sync-active (linked or paused) store: `bbf_approval_grant` (legacy), `bbf_approval_grant_ref` (1.4.0) and
`bb_content_approve` refuse with `BBF_E_UNSUPPORTED linked_approval_unavailable`; `bbf_approval_check` and
`bbf_approval_check_ref` never return `BBF_OK` (same refusal; `check_ref` still reports the bound ref);
`bbf_entity_create("approval")` refused (no client approval assertion is queued: QA O-2 on the client side).
`bb_content_approval_state_json` reports every live bound approval of a linked store as `linked_approval_unavailable`.
Historical records: nothing deleted or rewritten; revoke remains available. Unlinked behaviour unchanged (QP-03a).
Server-authoritative linked approval stays unavailable pending W-5 (server `review→approved` = `linked_approval_unavailable`, unchanged).

## Finite associated checks (G-02, authority-sensitive / externally observable only)

| Entry point | Finding | Action |
|---|---|---|
| `bbf_ws_setting_set` | authority bypass (B-2) | reserved namespace |
| `bbf_store_restore` | revives the backup's authority | authority rows dropped from the restored copy |
| `bbf_entity_create("approval")` on linked | client approval assertion queued for the server | refused (B-3) |
| `bbf_store_downgrade` below schema 5 | would read as local owner | not reachable: m0005 is irreversible (linked data), unchanged |
| `bbf_content_ref_add`, `bbf_pin_add`, `bbf_ws_setting_set(app.*)`, asset events | local-only, nothing queued for sync (QP-04d), no authority/approval effect | unchanged, tracked as QA O-1 (no Phase 02 table redesign) |
| `/me` beyond 8 memberships (O-4) | fails closed | unchanged (app slice) |

## Reviewed test migrations (necessary consequences of B-2/B-3; none weakened)

| File | Change | Why |
|---|---|---|
| storage tests linking a fixture (`test_storage_sync`, `contract`, `m0006`(+m0007/m0008), `revision`, `stage`, `qa_w02_r01r02`), UI fixtures (`test_ui_content`, `_bounds`, `_window`) | after `bbf_sync_link`, record the role as the composition root does (`bb_store_set_authority(…, "admin", live)`) | link alone is now unknown/read-only (B-2); `admin` = the role the I02 link recorded, so the fixtures keep their meaning |
| `test_storage_stage` AU-02 | asserts `awaiting_membership` + refused write after link, then the `/me` role | new rule; AU-07 uses the bound reclaim signature |
| `test_storage_m0006` (rebase, OD-1/OD-4 public, m0005→m0006 migration), `test_storage_m0008` (populate), `test_storage_revision` (RS fixture), `qa_int02_storage_boundary_copy` (OD-4) | first assert the linked refusal, then characterise the approval **binding layer** on linked fixtures with test hook `bb_stg_test_linked_approval_primitives` (BB_STG_TEST_HOOKS only) = records a pre-R01 build wrote there; the migrated m0005 approval now asserts `linked_approval_unavailable` | the binding/stale semantics (O-3, OD-4, F-INT-05) stay covered; the product build always refuses |

## Validation

Local (Linux aarch64, Zig cc (clang) Debug + BB_ASSERTS + fault injection, BB_UI_NATIVE=OFF; no PostgreSQL in this
environment, real-PostgreSQL evidence is CI `server-ci`):

| Run | Result |
|---|---|
| `test_storage_i02r01` | PASS 107/0 (RV-02 4732 rows 0 mismatches; R1/R2/R3 QP-01..QP-03 regressions) |
| `test_storage_stage` | PASS 178/0 (PV-02 1690 rows 0 mismatches) |
| storage suites m0006/m0007/m0008, revision, sync, contract, qa_w02_r01r02, qa_int02 copy | PASS |
| full ctest (127 registered) | 125 PASS, `qa_ui` skipped (needs a display), `test_file` FAIL (known sandbox-only, I01/I02 HANDOFF; passes on Windows) |
| Python twin over both vector files; RS-AGREE | 0 / 0 mismatches; 30 accepted / 1428 refused agree |

Two further reviewed migrations came from CI on the superseded `8117f73` (merge ref on `8fbe9f6`, runs 48614443616 /
48614443756 / 48614443854, all FAILED, kept as history): `tests/e2e/test_e2e_backend.c` — the RevisionRef approval step
runs on a LINKED workspace, so it now asserts `linked_approval_unavailable` at the displayed head and after the pulled
revision (the binding semantics stay covered natively); `tests/ui/test_ui_content_bounds.c` — prototype moved out of the
platform `#if` (Windows implicit declaration). Fixed in `823c1d8`.

CI evidence for the candidate: HANDOFF.md, section "R01".
