# PH07-PUB-INT02 — Publishing adoption of the canonical private emission filter (requirements; NOT adopted)

Status: **not adopted — the shared implementation checkpoint is not available.** Publishing stops at
PUBLISHING-MODULE-CLOSURE-COMPLETE. This file is the exact adoption specification for the storage owner and for the
Publishing change that follows the checkpoint. Nothing here is a contract, a public API or an admission.

## 1. Checkpoint availability (checked 2026-12-12)

| Source | State |
|---|---|
| PR #119 head `phase03/plan-builder-w06` = `e690237f3070e1faf18bfaa4b408a1258a6a743f` (PH03-W06-I03 docs) | No emission filter. `src/storage` differs from `3c5b00ea` only by the batch functions and `bb_stg_plan_link_gate` (`bb_stg_batch.c`), called from `bb_sync_link`. No predicate on push (`CLAIM_SYNC_SQL`) or on the Phase 02 claim. `git grep -i "version_gated\|emission"` finds nothing under `src/`. |
| ADMISSION04_RECORD `7f62c014` §B.4 / overlapping responsibilities | "One storage emission filter with reasons `local_only` and `version_gated`; owner: storage" is a **resolution to be implemented**, not an implementation. A-D1 ("queued S-W06-1 plan ops not held") is listed as an unresolved #119 defect. |
| `phase03/integration` `3c5b00ea`, other branches (`git ls-remote`) | No storage emission filter branch or commit. |

So there is nothing to adopt. Publishing did not create a second filter: it consolidated its own existing predicate
into ONE call-site expression (§2), which is what the canonical filter replaces.

## 2. Publishing's emission predicate today (executable `phase07/pub-i01-publishing-composer`, INT02)

`BB_STG_PUB_EMIT_HOLD_SQL(K, I, W)` in `src/storage/bb_stg_policy.h` =
`BB_STG_LOCAL_ONLY_SQL(K, I, W) OR BB_STG_PUB_UNRESOLVED_SQL(K, I, W)`. It is used at exactly these three emission
sites and nowhere else:

| # | Site | File | Effect |
|---|---|---|---|
| E1 | `bb_sync_link` queue of never-acknowledged live entities | `src/storage/bb_stg_sync.c` | never queued |
| E2 | push claim `CLAIM_SYNC_SQL` (`bb_sync_push_begin`) | `src/storage/bb_stg_sync.c` | op held: not selected, not discarded |
| E3 | Phase 02 claim (`bbf_outbox_claim`) | `src/storage/bb_stg_outbox.c` | op held |

Inputs (Publishing classification, stay Publishing's after adoption):
- `BB_STG_LOCAL_ONLY_SQL` — a `document` any revision of which has `schema = blueberry.publication_draft.v1`; an `asset`
  with the stored ownership marker `pubown/asset/<id>` (INT01; never the registry row alone).
- `BB_STG_PUB_UNRESOLVED_SQL` (INT02) — an `asset` with no marker and no resolution record `pubown/resolution/<id>`,
  never acknowledged (`synced_rev IS NULL`), referenced through a reference field (`BB_STG_REF_COND`) by any revision of a
  local publication draft of the same workspace. Held until the user resolves it; it is never classified local-only
  without the user's choice.

Guards that are NOT emission filtering and stay Publishing's (run inside the link / write transaction, refuse as a whole,
nothing queued): `bb_stg_local_dependency_check` (`publication_local_dependency`), `bb_stg_pub_unresolved_check`
(`publication_asset_unresolved`), the write refusal `pub_boundary` (`publication_local_only`,
`publication_schema_immutable`, `publication_draft_exists`, binding and content checks), and the resolution
`bb_stg_pub_resolve_asset`.

## 3. Exact requirements on the canonical filter (storage owner, #119 / ADMISSION04 OD-6)

- **C1 One predicate, all three sites.** E1, E2 and E3 call the same filter. No site keeps its own Publishing clause.
- **C2 Reasons.** At least `local_only` and `version_gated`. Publishing registers ONE contribution under `local_only`:
  the SQL of `BB_STG_PUB_EMIT_HOLD_SQL` (or the two inputs of §2 as a disjunction), evaluated per (entity kind, entity
  id, workspace id). The unresolved legacy hold is reported under `local_only` with detail `ownership_unresolved`
  (no third reason is required; if the owner prefers a third reason `held_pending_user`, Publishing maps to it).
- **C3 Hold semantics (both reasons).** A held op is not selected, not discarded, not reordered relative to other ops of
  the same entity, and stays counted (`held_ops` in `bb_stg_local_only_json`). When the predicate stops matching (the
  user chose "Allow sync", or a later admission) the held ops become selectable in their original `seq` order with no
  rewrite. A later op of the same entity stays blocked behind a held earlier op (current claim ordering rule).
- **C4 Evaluation inside the claim statement.** The predicate is part of the claim `SELECT` (same transaction as the
  state transition to `in_flight`), not a pre-check, so a resolution racing a claim cannot send a held op.
- **C5 Link guards before queueing.** `bb_stg_plan_link_gate` (version), `bb_stg_authority_on_link`,
  `bb_stg_local_dependency_check` and `bb_stg_pub_unresolved_check` run in the link write transaction before E1. A
  refusal rolls back the link state; nothing is queued.
- **C6 Fail closed.** If the predicate cannot be evaluated (SQL error), the op is held / the link is refused, never sent.
- **C7 Scope.** Workspace scope (`W`) is passed explicitly; drafts of another workspace never hold an asset.
- **C8 Performance bound.** The Publishing contribution is EXISTS lookups on `workspace_setting` (primary key `k`) and
  `entity_revision` (index `entity_revision_scope`) plus `json_tree` over draft revisions only when `K = 'asset'`. The
  canonical filter must evaluate kind-specific contributions only for their kinds.
- **C9 Version-gated reason** stays #119's (A-D1..A-D3); Publishing neither implements nor tests it.

## 4. Exact Publishing adoption change (after the checkpoint is on the Publishing base)

1. Forward-integrate the checkpoint (expected conflicts: `bb_stg_sync.c`, `bb_stg_outbox.c`, `bb_stg_policy.h`).
2. Replace E1, E2, E3 (`" AND NOT " BB_STG_PUB_EMIT_HOLD_SQL(...)`) by the canonical filter call; register the §2
   predicate as Publishing's `local_only` contribution; delete the `BB_STG_PUB_EMIT_HOLD_SQL` macro.
   Check: `git grep -n "BB_STG_PUB_EMIT_HOLD_SQL\|LOCAL_ONLY_SQL(\"o\.\|LOCAL_ONLY_SQL(\"entity_head" src/` returns
   only the registration.
3. Keep unchanged: ownership marker and reserved `pubown/` namespace, admitted `bbf_asset_register`, `bb_stg_pub_attach`
   (atomic, idempotent on marked rows), structural references (`BB_STG_REF_TREE/COND`), recovery dispositions,
   duplicate resolution, hashtag units, the INT02 link guard and resolution.
4. Re-target the negative controls NC-B1a (E1), NC-B1b (E2) and NC-L2 (unresolved contribution) to the registration;
   they must still be detected by `test_pub_boundary`.
5. Verify: `test_pub_boundary` (all PB-, INT01-, INT02-L markers), `test_ui_publish`, `test_ui_publish_window`, the 26
   `test_storage_*` suites and `qa_int02_storage_boundary_copy` under ASan/UBSan; CI phase07-pub-i01, phase03-build,
   phase03-win-e2e, contracts-v1. Then the status becomes READY-FOR-PUBLISHING-FINAL-ADMISSION.

## 5. Pins (ADMISSION04 B.9)

Publishing changes no pinned file: `git diff bb431339..<INT02> -- contracts server` is empty. The re-pin (OD-7) does
not involve Publishing.
