# PH03-W02-I01 — Exact caller requirements for the Agent integration workstream

Scope: what an Agent Undo / Agent restore caller (desktop local action or server proposal path) must do to use the
primitives of this slice correctly. **No Agent code is implemented or changed here** (out of scope: Agent Undo, M1/M1b,
`phase04/agent-*` branches). Binding inputs: #78 REVISION_AND_UNDO §4, INTERFACE_REVIEW §3.4–§3.6; #79 OD-RU-01/02/03
("both local and server Agent Undo refuse when the target has moved since applied result, including undo of creates");
W01 AGENT_BINDING §3–§4 (`a5a3e35`).

## 1. What the caller must record at apply time (ledger)

For every entity revision an Agent-initiated change writes, record in the local-action ledger (desktop) or the proposal
record (server), at the moment the write commits:

| Field | Source | Why |
|---|---|---|
| `kind`, `id`, workspace id, brand id | the write call | scope is re-checked at undo; never undo across scope |
| `applied = {rev, sha256}` | `out` of the write (`bbf_entity_update/create` → `bbf_rev_ref`; server `acked_rev/acked_sha256`) | the ONLY valid undo base; a rev without digest is ambiguous before acknowledgement |
| `previous = {rev, sha256}` or `null` for a create | the base the write used (`base_rev/base_sha256`) | passed as `expect_prev`; undo is refused (`previous_mismatch`) if the applied revision's parent is not exactly this |
| op kind (`create`/`update`/`delete`) | the write | deletes are never undoable; do not offer Undo |
| external effect flag | the tool | publish/send etc. never claim Undo (BB-AGT-009) |

Never record or replay the previous *payload* as the undo source: the source is always read from the stored revision
by identity (desktop: `entity_revision`; server: `entity_revisions`), so a purged or mismatched payload is refused
instead of silently reconstructed.

## 2. Desktop local Undo (local action applied by the desktop)

1. Read for display (optional, for the OV-04 diff): `bbf_entity_revision_get_json(previous)` and the current head
   (`bbf_entity_get_json`). Show *current → restored* (stage-controlled fields excluded). If `state` is not
   `available` show it truthfully (purged: "payload removed by retention"; tombstone; mismatched: "stored payload
   failed verification"; unavailable/`BBF_E_NOT_FOUND`: "not on this device") and do not offer Undo.
2. Pre-check (optional, UI only): `bbf_entity_head_check(applied)`; `BBF_E_CONFLICT` → "This item changed since the
   Agent applied the change" and no Undo button. The pre-check is advisory; the decision is step 3.
3. Execute after explicit user confirmation (OV-04 or one-tap continuation as M1 allows):
   `bbf_entity_undo(s, sc, kind, id, &applied, &previous_or_NULL, actor, &out, out_op_id, &err)` — ONE transaction,
   compare-and-apply.
4. Outcomes the caller must surface verbatim (no retry, no fallback to restore, no merge):

| Status / reason | Meaning | Caller behaviour |
|---|---|---|
| `BBF_OK` | new revision `out` (rev = applied.rev + 1), provenance `action undo` recorded, outbox op `out_op_id` queued when linked | record `out` as the undo result; Undo of the Undo is a new applied change with its own ledger entry |
| `BBF_E_CONFLICT` `target_changed_since_apply` | head ≠ applied (any later edit, sync pull, other device) | refuse; never undo "anyway"; offer manual Compare/Restore (user-driven, exact base) |
| `BBF_E_CONFLICT` `previous_mismatch` | ledger and stored parent disagree | refuse; report ledger inconsistency |
| `BBF_E_STATE` `not_undoable` | the applied change was a delete | do not offer Undo |
| `BBF_E_STATE` `nothing_to_undo` | only stage-controlled fields (`/stage`, `/legacy_status`) differ | stage moves only through the stage gate (D-01, next slice); tell the user |
| `BBF_E_STATE` `purged` / `tombstone` / `previous_unknown`, `BBF_E_VERIFY` mismatched, `BBF_E_NOT_FOUND` unavailable | previous payload not usable | refuse truthfully |
| `BBF_E_FORBIDDEN` / `BBF_E_NOT_FOUND` / `BBF_E_ARG` | scope | refuse; never switch scope automatically |
| `BBF_E_UNSUPPORTED` | workspace / brand / approval kinds | not undoable by this primitive |

5. The undo of a **create** is a tombstone (no resurrection afterwards) and is subject to the same rule: refused once
   anything edited the entity after the create.
6. `actor`: a stable caller identity string, e.g. `agent:<run_id>` or `account:<uuid>`; storage records it, it does not
   authenticate it (local authority P-01 is the next slice).

## 3. Server proposal Undo (proposal applied by `proposals.decide`, `origin/phase04/agent-backend`)

The baseline (`phase03/integration` @ `c2572623`) has no proposals module, so nothing is changed server-side for the
Agent here. The Agent integration workstream must make `revert_ops` (CP-K6) satisfy, per reverted entity:

1. **S-02 / OD-RU-02 A**: build the revert only when the entity head equals the applied result ref recorded by
   `decide` (`acked_rev`, `acked_sha256`); otherwise mark the op `not_revertible: target_changed_since_apply`. The
   revert proposal stays digest-bound to the heads at revert creation; the decision re-checks (409
   `revision_conflict` → proposal `stale`). Undo of a **create** follows the same rule (tombstone only while the head
   is still the created revision).
2. Exclude stage-controlled fields: never restore `/stage` / `/legacy_status` (F-RU-02); restore other members from
   the stored previous revision (`entity_revisions` by rev+sha), not from a payload copy in `undo_ops`, or verify the
   copy's digest against the stored revision before use.
3. Write through `domain.apply_op` and record provenance — reuse `blueberry_server.revision.undo_entity` (this slice)
   inside the decision transaction, or call its `_write` contract with the same refs, so the server row in
   `revision_provenance` (`action undo`, `source` = previous ref, `base` = applied ref, actor account/device) exists.
4. Authorisation: the deciding account needs `write` (and `delete` for undo of a create) in the entity's tenant/brand
   (`authz.check` order: not_found before forbidden). Viewer/reviewer cannot undo.

## 4. Restore (manual twin) used by the Agent

An Agent "restore version N" proposal is a **manual restore requested by the Agent**: it must carry the exact source
ref `{rev, sha256}` and the exact base the user saw, call `bbf_entity_restore` (desktop) / `restore_entity` (server)
after explicit user confirmation, and surface `stale_base` as a refusal. An Agent or link reference without sha256
resolves to the head only (never "some revision N"). Approvals are never rebound by a restore, even when the restored
digest equals an approved one (OD-RU-01): re-approval is required.

## 5. Navigation (unchanged here)

OD-AG-01 remains: exact-revision navigation must not report success on a different head; until a reviewed reason
code exists, refuse truthfully. Not implemented in this slice.
