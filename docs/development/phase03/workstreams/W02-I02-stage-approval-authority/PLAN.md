# PH03-W02-I02 — Stage Policy, Atomic Approval and Local Authority — PLAN

Continuation of PR #81 (`phase03/content-domain-r01-r02`). Frozen inputs: design #78 @ `5e724151`, Issue #79 (disposition
D-01/D-02/D-03, P-01, OD-PL-04, W01 brief-uniqueness obligation), QA #83 @ `9a9802fb` (F-01..F-10), I01 executable
`a41b6ef` / records `1d6331b`, shared baseline `21c995f` (forward-merged as `047e2cb`).

| Item | Native (storage-private `bb_`) | Server (`blueberry_server`) |
|---|---|---|
| A. Stage policy | `bb_stg_policy.c`: one edge table + `bb_stage_gate`; enforced inside `bb_stg_entity_write` (every local writer: entity API, Phase 02 `bbf_content_*`, autosave commit, restore, undo, conflict resolution); `bb_content_stage_set` (exact base), `bb_content_stage_check_json`, `bb_content_create_staged` (draft + planned transition, one transaction) | `stage_policy.py` twin; enforced in `domain.apply_op` (push, PUT/DELETE, restore/undo) |
| Shared vectors | `tests/storage/fixtures/content_stage_vectors.json` (generated from `state-machines.v1.json`), run by both suites | same file |
| B. Atomic approval | `bb_content_approve` (review→approved revision + exact binding, one transaction; refused on linked stores); approved head demoted to `review` in the same revision by any edit, restore, undo or child (brief/document/asset) write; revoke demotes; `bb_content_approval_state_json` | approved-stage writes refused (`linked_approval_unavailable`); edits of approved/scheduled content must demote/are refused; child writes of approved content refused; restore/undo demote |
| C. Authority | `bb_store_set_authority` / `bb_store_authority_json`, persisted `authority/v1` bound to account+tenant+device; unlinked = local owner; linked unknown/stale/other account/logged out = read-only; contributor→editor | existing `authz.check`; `approval` kind needs `approve` |
| D. Brief uniqueness | refused inside the write transaction (BEGIN IMMEDIATE lock) at the one local writer; duplicates that arrive by sync are kept and listed (`bb_brief_duplicates_json`) | checked under the per-workspace `workspace_links … FOR UPDATE` lock in `apply_op`; existing duplicates kept |
| E. QA | F-02, F-04 resolved; others dispositioned | |

No public header, contract, OpenAPI or UI change. No migration is planned (no new tables needed); if one becomes
necessary it is forward-only (native m0010 / alembic 0008).
