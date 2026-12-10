# PH03-W02-D — Historical revision payloads, compare, restore and undo (REQ-W01-04)

Status: **proposal; delta R-01 not adopted.**

## 1. What exists — the payloads are already stored

| Fact | Source (`3a6f727`) |
|---|---|
| Every local entity revision is an immutable row `entity_revision(kind, id, rev, sha256, parent_rev, parent_sha256, workspace_id, brand_id, op, data, deleted, payload_purged, origin, op_id, origin_device_id, changed_fields, created_ms)` | `src/storage/migrations/m0005_sync.h` l.84–117 |
| Primary key is `(kind, id, rev, sha256)` because "a rev number is only unique once acknowledged" (unacknowledged local revisions can be rebased) | m0005 comment l.37–38; `common.v1.json#RevisionRef` |
| Rows change only by payload purge (`entity_revision_purge_only`) and are never deleted (`entity_revision_no_delete`) | m0005 l.109–117 |
| Tombstoned payloads are purged after `retention.tombstone_payload_days` (`bbf_purge_tombstoned_payloads`); evidence (identity, digest) stays | `bbf_storage_sync.h` "retention (O-2)"; SPEC §7 |
| Approvals bind `(rev, sha256)`; a purged payload cannot be approved and invalidates derived approvals | `bb_stg_content.c` `bb_approval_grant_ref` l.332+; m0006 O-2 |
| `bbf_entity_history_json` lists revisions **without** `data` | `bb_stg_entity.c` l.556 |
| Remote divergent heads are cached in `remote_revision` (purged at logout) | m0005 l.173 |
| Server proposal undo: `proposals.decide` records `undo_ops` (previous `data` of updated entities, delete for created ones); `revert_ops` builds a **new pending proposal** bound to current heads (CP-K6) | `origin/phase04/agent-backend` `server/blueberry_server/agent/proposals.py` l.140–207; SPEC §6 "Revert (since 1.1.0)" |

So REQ-W01-04 needs a **read** of rows that already exist, not a new revision store.

## 2. Proposed interface (delta R-01, additive, `include/bbf/bbf_storage_sync.h`)

```c
/* REQ-W01-04. Exact read of one stored revision of one entity in the caller's scope.
 * sha256 is REQUIRED (rev alone is ambiguous before acknowledgement). Scope: same rules as bbf_entity_get_json
 * (other brand -> BBF_E_FORBIDDEN; unknown, other workspace or no such (rev, sha256) -> BBF_E_NOT_FOUND).
 * Returns owned JSON:
 * {"kind","id","rev","sha256","parent_rev"|null,"parent_sha256"|null,"op":"create"|"update"|"delete",
 *  "origin":"local"|"remote"|"merge"|"migrated","created_ms","changed_fields":[...]|null,
 *  "payload":"present"|"purged"|"tombstone", "data":{...}|null,
 *  "is_head":bool, "acknowledged":bool   (rev <= entity_head.synced_rev on the same chain) }
 * data is the stored document verbatim (unknown members kept), present only when payload == "present".
 * Never reconstructs, never reads remote_revision, never contacts the server. */
BBF_API char *bbf_entity_revision_get_json(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id,
                                           int64_t rev, const char *sha256, bbf_error *err);
```

Implementation sketch (C-STORAGE): one `SELECT … FROM entity_revision WHERE kind=? AND id=? AND rev=? AND sha256=?`
after the existing scope check (`locate`). ~60 lines + tests. No migration, no schema change, no wire change.

History: `bbf_entity_history_json` rows already carry `rev` and `sha256` (W01 D8 uses them), so the UI can pass both.
Optional additive member `payload` in history rows (D-R-02) lets the UI disable Compare on purged rows without a read.

## 3. Behaviour

| Topic | Rule |
|---|---|
| Permissions | `read` (effective permission, PERMISSIONS_AND_OFFLINE.md). No extra role; same scope as head read. |
| Revision identity | `(kind, id, rev, sha256)`; the UI shows `r<rev>` + digest prefix (W01 D3). A link or Agent ref without sha256 resolves only to the head, never to "some rev N". |
| Purged | `payload:"purged"`, `data:null`. UI: "Payload removed by retention on <date>"; Compare/Restore disabled; identity and digest still shown. |
| Tombstone | `payload:"tombstone"` (op delete). Not restorable (no resurrection: `entity_head_no_resurrection`). |
| Unavailable | a revision that exists only on the server (never pulled) is `BBF_E_NOT_FOUND` locally; the UI says "not on this device". No server fetch in this interface (later: server `GET /entities/{kind}/{id}/revisions/{rev}` if owner wants, not proposed). |
| Compare | client-side diff of two `data` documents (JSON pointer level, using `changed_fields` as a hint). Unknown members shown as raw JSON. Both sides must be `present`. Approved revisions are labelled from `bbf_approval_check_ref`/binding. |
| Restore | **new revision** of the same entity: `data = payload(old)` written by the normal writer with `base = current head {rev, sha256}` (`bbf_entity_update`). Stale base → `BBF_E_CONFLICT`, draft kept, never retried (W01 D7). History shows `origin local`, and the UI records "restored from r<k> <sha8>" in the activity line (derived from equal sha256: restored data hashes to the old digest — a cheap, exact proof). |
| Restore of `content_item` | `/stage` and `/legacy_status` are **excluded**: restore keeps the current stage (stage moves only through the gate, CONTENT_DOMAIN §3). If C is `approved`, the restore demotes to `review` (§3.3 there). |
| Restore of immutable fields | impossible by construction (`content_id`, `doc_kind` etc. never differ between revisions of one entity). |
| Approved revision preservation | Restore never modifies or removes an old revision or an approval row. An approval bound to rK stays bound to rK; it is valid again only if a *new* approval binds the new head. "Restore the approved version" yields a new head whose sha256 equals the approved one, but the approval stays bound to rK (identity is `(rev, sha256)`): re-approval is required. OD-RU-01 asks whether equal-digest re-binding should be allowed (recommended: **no** in V1). |

## 4. Undo of an Agent-applied change (local twin of CP-K6)

Two places can apply an Agent proposal; undo follows the place that applied it, and both use the same rule:
**undo = a new revision restoring previous data, bound to the current head, approved like any change.**

| Applied by | Undo path | Why |
|---|---|---|
| Server (`proposals.decide`, linked workspace) | `POST /agent/proposals/{id}/revert` → new **pending** revert proposal (digest-bound to current heads) → OV-04 → decision. Desktop only displays and decides. | already exists (CP-K6); keeps one authority for server-applied effects |
| Desktop local action (M1 executor, future content ops) | `bbf_entity_revision_get_json(previous ref recorded in the local-action ledger)` → OV-04 diff → `bbf_entity_update(base = current head)` | REQ-W01-04 is the missing read; W01 AGENT_BINDING §3 |

Reconciliation rules (so there is not a second revision system):

1. The source of "previous data" is the **revision row** (local) or `undo_ops` (server). Both are exact copies of a
   stored revision; neither is a separate history.
2. Base is always the *current* head; if the head moved since the Agent change, undo is shown as a diff of
   *current → restored* and may be stale-refused. Server `revert_ops` restores whole `data` of each updated entity:
   **finding F-RU-01** — if a user edited other fields after the Agent change, server revert silently reverts those
   too (it is a full-document restore against the current head). Recommendation OD-RU-02: server revert should
   refuse (`not_revertible: target_changed_since_apply`) when head ≠ the applied result ref, or produce a field-level
   inverse limited to the proposal's changed fields; the desktop local undo applies the same rule.
3. `content_item` `/stage` is excluded from undo exactly as from restore (F-RU-02: today `revert_ops` would restore a
   previous `stage`, bypassing the gate). Delta S-02: `revert_ops` drops `/stage` or the server evaluator refuses it.
4. Creates are undone by delete (tombstone) — server rule kept; deletes are not undoable (no resurrection).
5. External effects (publish, send) never claim undo (BB-AGT-009).

## 5. Stale-base refusal summary

| Operation | Base | On mismatch |
|---|---|---|
| Restore / local undo | current head `{rev, sha256}` as displayed | `BBF_E_CONFLICT`; UI "This item changed since you opened it" + Reload; no retry |
| Stage set / approve | displayed head | verdict `stale_revision` |
| Server revert decision | revert proposal digest (bound to heads at revert creation) | 409 `revision_conflict`, proposal `stale` |
| Compare | two exact refs | no base needed (read-only) |
