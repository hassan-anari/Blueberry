# PH03-W02-I01 — Interface delta (PROPOSED, NOT ADOPTED)

Status: **proposal for the next coordinated native contract change and a later wire/contract minor** (issue #79:
"Combine reviewed native additions in one coordinated subsequent contract version, not CR-002/OD-10; use exact
guards and provenance"). Nothing here bumps or promotes a shared contract version, edits the accepted native 1.5.0
layout, changes `contracts/v1`, the OpenAPI document, `BBF_STORAGE_SYNC_ABI` (stays 1) or `bbf_rev_ref`.

This file and the native public form (`include/bbf/bbf_storage_revision.h`, `src/storage/bbf_storage_revision.c`,
`src/storage/bbf_storage_revision_stub.c`, `tests/storage/test_storage_revision_stub.c`, `test_public` in
`tests/storage/test_storage_revision.c`) are one isolated commit so the delta can be reviewed, reverted or carried
alone. The behaviour itself is implemented behind storage-private `bb_` functions and server domain functions in the
preceding commits and does not depend on this commit.

## 1. Native public functions (N-1 … N-6)

Opt-in header `include/bbf/bbf_storage_revision.h` (not included by any other public header). Each `bbf_<x>` is the
1:1 public form of the storage-private `bb_<x>` (normative text: `src/storage/bb_storage_sync.h`, section
"PH03-W02-I01").

| ID | Declaration | Result / status codes |
|---|---|---|
| N-1 (R-01) | `char *bbf_entity_revision_get_json(s, sc, kind, id, const bbf_rev_ref *ref, err)` | JSON `{kind,id,rev,sha256,parent_rev,parent_sha256,op,origin,op_id,origin_device_id,created_at,changed_fields,state,payload,data,is_head,acknowledged,provenance}`; `state` ∈ available/tombstone/purged (data null for the last two); unavailable → `BBF_E_NOT_FOUND`; mismatched → `BBF_E_VERIFY`; other brand → `BBF_E_FORBIDDEN`; workspace scope / malformed ref → `BBF_E_ARG` |
| N-2 | `int bbf_entity_revision_state(s, sc, kind, id, const bbf_rev_ref *ref, char out_state[16], err)` | `BBF_OK` + token available / tombstone / purged / mismatched / unavailable |
| N-3 (R-02) | `char *bbf_entity_history_ex_json(s, sc, kind, id, err)` | rows of `bbf_entity_history_json` + `"payload"` + `"provenance"` |
| N-4 | `int bbf_entity_head_check(s, sc, kind, id, const bbf_rev_ref *expect, bbf_rev_ref *out_head, err)` | `BBF_OK` exact live head; `BBF_E_CONFLICT` (`stale_base`); `BBF_E_STATE` (tombstone) |
| N-5 | `int bbf_entity_restore(s, sc, kind, id, const bbf_rev_ref *source, const bbf_rev_ref *base, const char *actor, bbf_rev_ref *out, char out_op_id[37], err)` | `BBF_OK` new revision `base.rev+1`; `BBF_E_CONFLICT` stale_base; `BBF_E_NOT_FOUND` unavailable; `BBF_E_STATE` purged / tombstone / deleted / immutable_differs / no_change / schema < 9; `BBF_E_VERIFY` mismatched; `BBF_E_UNSUPPORTED` workspace/brand/approval; `BBF_E_ARG` |
| N-6 | `int bbf_entity_undo(s, sc, kind, id, const bbf_rev_ref *applied, const bbf_rev_ref *expect_prev /*NULL*/, const char *actor, bbf_rev_ref *out, char out_op_id[37], err)` | as N-5 plus `BBF_E_CONFLICT` target_changed_since_apply / previous_mismatch; `BBF_E_STATE` not_undoable / nothing_to_undo / previous_unknown |

Guards (all exercised by tests):

- Size gate on every `bbf_rev_ref` argument: `abi == BBF_STORAGE_SYNC_ABI (1)` and `size >= sizeof(bbf_rev_ref)` as
  compiled by the caller, else `BBF_E_ARG` and nothing is read or written (`test_public`); NULL required input →
  `BBF_E_ARG`.
- Out-parameters cleared on every path (`out`, `out_op_id`, `out_state`, `out_head`).
- Stub configuration (no SQLite): exactly `BBF_E_NOT_IMPLEMENTED`, NULL results, cleared outs
  (`test_storage_revision_stub`, stubs CI matrix leg).
- Header self-containment: compiled alone as C99 `-Wpedantic -Werror` and as C++11 by the existing
  `tests/contract` glob over `include/bbf/*.h`.
- No new struct, no change of an existing struct size, enum or function; `bbf_entity_history_json` keeps its 1.5.0
  shape (asserted in `test_storage_revision` RS-03).

R-02 choice: the design (#78 INTERFACE_REVIEW R-02) adds `"payload"` to `bbf_entity_history_json` rows. To avoid
editing the accepted 1.5.0 function in place, this slice adds N-3 instead. At the coordinated version the owner may
either (a) keep N-3, or (b) add the members to `bbf_entity_history_json` (additive JSON members; readers ignore
unknown keys) and drop N-3.

## 2. Storage schema (implemented here; compatibility note)

`m0009_revision_provenance` (workspace schema 9) is a forward-only step (steps 1..8 bytes/checksums unchanged, pinned
by `test_storage_revision` MG-03; step 9 checksum pinned `c020d318…62d1ef5d`). Consequence to accept at the
coordinated version: a workspace opened by a build containing m0009 is upgraded to 9 (pre-migration backup v8 kept,
verified), and a 1.5.0 build then refuses it as `newer_schema` (the existing fail-closed rule, as for m0006..m0008).
`bbf_store_schema_version` reports 9. Reads (N-1..N-4) work from schema 5; restore/undo need 9.

## 3. Server (implemented without wire change) and proposed wire delta (W-1 … W-4, not implemented)

Implemented: alembic `0007_revision_provenance` (forward-only; 0001..0006 unchanged; RLS `bb_visible`, append-only,
reference trigger, purge escape) and `blueberry_server/revision.py` (`get_revision_exact`, `revision_state`,
`restore_entity`, `undo_entity`) writing through `domain.apply_op`. No route, OpenAPI or `contracts/v1` change
(`server-ci` pins `contracts/v1` to the accepted baseline + P-1/P-2).

Proposed wire additions for a later contract minor (need `contracts/v1` OpenAPI + `errors.v1` changes and the
`server-ci` contract pin update; owner decision):

| ID | Proposal | Responses |
|---|---|---|
| W-1 | `GET /entities/{kind}/{id}/revisions/{rev}?sha256=<hex>` (sha256 REQUIRED for the exact form) returning the revision envelope + `state`, `payload`, `provenance` | 200 (available / purged / tombstone, data null unless available); 404 `not_found` (unavailable or out of scope, no oracle); new problem `revision_payload_mismatch` (mismatched) |
| W-2 | `POST /entities/{kind}/{id}/restore` body `{source:{rev,sha256}, base:{rev,sha256}}`, `Idempotency-Key` required | 200 Entity + `provenance`; 409 `revision_conflict` with `current` (stale_base); 422 `validation_failed` pointer `/source` codes `purged` / `tombstone` / `immutable_differs` / `no_change`; 404 / 403 per authz order |
| W-3 | `POST /entities/{kind}/{id}/undo` body `{applied:{rev,sha256}, expect_prev?:{rev,sha256}}` | 200; 409 new code `target_changed_since_apply` (+ `current`); 422 `not_undoable` / `nothing_to_undo` / `previous_mismatch` |
| W-4 | optional `PushOp.provenance {action, source:{rev,sha256}|null, base:{rev,sha256}}` so an offline desktop restore/undo is server-visible; server re-verifies source/base against its own history before recording | additive member; server never trusts it as authorization |

Truthfulness finding on the current wire (no change made): `GET …/revisions/{rev}` answers a **purged** payload with
`410 entity_deleted`, the same code as a tombstoned entity read, and does not accept a digest (server revs are unique
once accepted, so rev alone is exact on the server, but the desktop cannot ask for "rev N with digest S"). W-1
resolves both. Finding id: **F-I01-01** (tracked in HANDOFF.md, non-blocking for this slice).

Mapping of `blueberry_server.revision.RevisionRefused.code` when W-1..W-3 are adopted:
`stale_base`→409 `revision_conflict`; `target_changed_since_apply`→409 (new code); `unavailable`→404 `not_found`;
`mismatched`→`revision_payload_mismatch` (new); `purged`/`tombstone`/`immutable_differs`/`no_change`/`nothing_to_undo`/
`not_undoable`/`previous_mismatch`/`previous_unknown`/`deleted`→422 `validation_failed` with that code;
`unsupported_kind`→422; `invalid_ref`→400 `invalid_request`.

## 4. Not in this delta

Stage gate D-01/D-02 (restore keeps stage by exclusion today, it does not run the stage machine), approvals D-03/D-06,
authority P-01/P-02, Agent `revert_ops` change S-02 (owned by the Agent integration workstream; requirements in
AGENT_CALLER_REQUIREMENTS.md), `ui.navigate` reason codes (OD-AG-01).

## 5. PH03-W02-I02 additions (PROPOSED, NOT ADOPTED; isolated commit)

Implemented storage-private (`src/storage/bb_stg_policy.h`, prefix `bb_`, no `include/bbf/` header, no ABI or
`BBF_STORAGE_SYNC_ABI` change) and server-internal (`blueberry_server.stage_policy`, no route/OpenAPI/`contracts/v1`
change). Each item is a candidate for the coordinated native contract version after 1.5.0; none is adopted here and no
consumer (UI, Agent, modules) may call them until admitted (QA F-01 applies equally).

| Id | Proposed public form | Storage-private implementation | Notes |
|---|---|---|---|
| N-7 | `bbf_content_stage_check_json(s, sc, content_id, base, to_stage, err)` (design #78 CONTENT_DOMAIN §3) | `bb_content_stage_check_json` | read-only verdict `{allowed, from, to, event, via, head, reasons[]}`; reasons from the closed list incl. `stale_revision`, `forbidden`, `permission_unknown` |
| N-8 | `bbf_content_stage_set(s, sc, content_id, base, to_stage, out, out_op_id, err)` | `bb_content_stage_set` | the only path that changes `/stage` for `user`/`user_restore` (and `approved→review` revocation, action `approve`); exact base (rev AND sha256) |
| N-9 | `bbf_content_approve(s, sc, content_id, displayed, approver, out_ref, out_approval_id, out_op_id, err)` | `bb_content_approve` | review→approved revision + RevisionRef approval bound to it, one transaction; `BBF_E_UNSUPPORTED linked_approval_unavailable` on linked stores (OD-PL-04) |
| N-10 | `bbf_content_create_staged(s, sc, data, to_stage, out_id, out, err)` | `bb_content_create_staged` | OD-CD-02 B: draft revision + one user transition in one transaction (planned for plan instantiation) |
| N-11 | `bbf_content_approval_state_json` (D-06 approval list) | `bb_content_approval_state_json` | per approval `state` ∈ effective/stale/revoked/purged/unbound/deleted/stage_not_approved/linked_approval_unavailable; `stage_claims_approved_without_approval` flag for pre-I02 data |
| N-12 | `bbf_store_set_authority` / `bbf_store_get_authority` (P-01) and the P-02 `permissions_json` view | `bb_store_set_authority`, `bb_store_authority_json`, `bb_store_authority_reclaim_local` | role string (contributor→editor), `live` flag, account binding; record `workspace_setting['authority/v1']` (no migration); proposed `permission_cache_max_age` = 30 days |
| N-13 | `bbf_brief_duplicates_json` | `bb_brief_duplicates_json` | duplicates that exist are listed, never discarded |

Behaviour changes of ADMITTED 1.5.0 functions (owner-approved direction OD-CD-07 A; test migrations listed in the
W02-I02 HANDOFF): `bbf_entity_create("content_item")` accepts only `draft`; `bbf_entity_update`/`bbf_content_update`/
autosave commit/restore/undo refuse a `/stage` change (`direct_stage_write`, `not_an_edge`, ...); writes to an approved
item (or its brief/document/asset) demote it to `review` in the same transaction; writes to scheduled/published items
are refused (`publication_active`, `published_content_protected`) except archive; `bbf_approval_revoke` of the last
effective approval demotes; every write API refuses with `BBF_E_FORBIDDEN` (`forbidden:<action>` /
`permission_unknown:`) when the store authority lacks the action (unlinked stores: local owner, unchanged);
a second live brief for one content item is `BBF_E_CONFLICT brief_exists`.

Server (no wire change; refusals use the existing `validation_failed` + `FieldError{pointer, code}`): `apply_op`
refuses non-edges, server-only events, `review→approved` (`linked_approval_unavailable`), edits keeping `approved`
(`approved_content_protected`), child writes of approved/scheduled content, scheduled/published changes except archive,
non-initial creates (`not_initial`), a second live brief (`brief_exists`); an `approval` entity needs `approve`.
Proposed for the wire contract later: dedicated problem codes for these reasons (today carried as FieldError codes),
and **W-5** server-authoritative linked approval (exact-ref approval op validated atomically with the
`review→approved` transition, offline queue/reconnect, stale/rejected outcomes) — required before linked approval exists.

## 6. PH03-W02-I02-R01 behaviour of admitted functions (QA02 B-1..B-3; PROPOSED contract text, NOT ADOPTED)

No header, signature, struct, ABI, schema or wire change. These sentences are what the coordinated contract must state
when N-7..N-13 are admitted (QA02 VERDICT §8); nothing here admits N-1..N-13, W-1..W-5 or S-02.

- `bbf_conflict_resolve` (1.5.0): for a `content_item`, the stage the resolution writes is the remote stage, or the stage
  of a local revision of the conflict (the conflicting op's revision or the local head) that is reachable from the remote
  stage by a client edge (`gate(remote, resolved, sync_op)`); otherwise `BBF_E_STATE` with `approval_required`,
  `event_not_client`, `unknown_stage` or `not_an_edge`, and nothing changes (head, outbox, conflict row, conflicting op,
  cached remote revision). Shared vectors: `tests/storage/fixtures/content_resolution_vectors.json` (C and Python).
- `bbf_ws_setting_set` (1.1.0 ext): keys beginning `authority/` are reserved for storage's authority management:
  `BBF_E_FORBIDDEN reserved_setting`. `bbf_ws_setting_get` is unchanged.
- `bbf_sync_link`: the linked workspace's authority is unknown/read-only (`permission_unknown`, reason
  `awaiting_membership`) until the composition root records the verified `/me` membership role.
- `bbf_store_restore`: the restored copy carries no authority record (`authority/*` rows dropped before activation).
- `bbf_approval_grant`, `bbf_approval_grant_ref` (grant) and `bbf_approval_check`, `bbf_approval_check_ref` (validity) on a
  sync-active (linked/paused) store: `BBF_E_UNSUPPORTED linked_approval_unavailable`; `check_ref` still fills
  `out_bound` (provenance). Existing approval records are kept; `bbf_approval_revoke` is unchanged.
  `bbf_entity_create("approval")` on a sync-active store: `BBF_E_UNSUPPORTED linked_approval_unavailable`.
- N-12 additions (storage-private): `bb_store_authority_reclaim_local(s, account_id, device_id, consent)`; authority
  reasons `awaiting_membership`, `future_dated`, `clock_rollback`; `bb_store_set_authority` refuses `as_of_ms` after the
  device clock. `permission_cache_max_age` stays a proposal (owner decision D-1, `OWNER_DECISION_D1.md`).
