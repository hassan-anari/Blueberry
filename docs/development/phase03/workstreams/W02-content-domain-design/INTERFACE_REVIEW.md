# PH03-W02-D — Interface review, proposed deltas and Agent integration

Status: **review + exact candidate deltas; nothing adopted.** Every delta is additive unless marked BEHAVIOUR.

## 1. Findings against the current interfaces (`3a6f727`; Agent refs `1affa09` / `10b9231`)

| ID | Finding | Evidence | Severity | Resolved by |
|---|---|---|---|---|
| F-CD-01 | No consistent path to `approved`: granting by `bbf_approval_grant_ref` on head R then writing `stage=approved` makes R+1 and the approval is instantly stale | `bbf_storage_sync.h` OD-4 comment; `bb_stg_content.c` l.332–386 | High (blocks D13 / review→approved) | D-03 `bbf_content_approve` |
| F-CD-02 | Stage edges are enforced nowhere (native entity writer, Phase 02 writer, server `apply_op`) | `bb_stg_entity.c` l.120–145 (enum only); `bb_stg_content.c` l.110; `domain.py` `apply_op` | High (masquerading transitions possible via API, sync push, Agent proposal) | D-01, D-02, S-01 |
| F-CD-03 | `stage=approved` can sit on an unapproved head after any edit (edge `approved→review on approval_revoked_or_edited` is never executed) | state-machines `content_stage`; no writer implements it | High | CONTENT_DOMAIN §3.3 (in D-01/D-02) |
| F-CD-04 | Approvals are a local table only; no outbox op → not visible to the server / other devices | `bb_approval_grant_ref` inserts into `approval`, no `pending_operation` | Medium (Phase 07 needs server-visible approval) | OD-PL-04 |
| F-CD-05 | No list of approvals for a content item (UI cannot find the approval id to check for a badge) | `bbf_storage_ext.h` / `bbf_storage_sync.h` expose grant/check/revoke only | Medium | D-06 `bbf_approval_list_json` |
| F-RU-01 | Server `revert_ops` restores whole previous `data` against the current head → silently reverts later user edits | `proposals.py` l.194–207, `decide` l.153–162 | Medium | OD-RU-02 |
| F-RU-02 | Server revert / proposal apply can change `/stage` without the machine | same | High | S-01, S-02 |
| F-PO-01 | Storage has no notion of the acting authority; local role "read-only" would be UI-only | `bbf_storage_sync.h` (no actor); W01 D18 | Medium (required before team roles) | P-01 |
| F-AG-01 | M1 `ui.navigate` reason codes are `route_not_available | not_found | scope_mismatch | unsaved_changes`; W01 needs `stale_revision` (requested rev ≠ head) | TOOL_MATRIX `ui.navigate`; W01 AGENT_BINDING §1 | Low | OD-AG-01 (no M1 change now) |
| F-AG-02 | M1 gate refuses PLAN-04 as an unavailable route (correct at M1 time; W01 makes it AVAILABLE) | M1_IMPLEMENTATION R2 "unavailable route (PLAN-04)" | Info | integration step, no code here |

## 2. Candidate deltas (exact; for owner decision)

| Delta | Layer | Declaration / change | Compat |
|---|---|---|---|
| **R-01** | native storage (C) | `bbf_entity_revision_get_json(s, sc, kind, id, rev, sha256, err)` — REVISION_AND_UNDO §2 | additive symbol; stub returns `BBF_E_NOT_IMPLEMENTED` |
| R-02 | native storage | history rows gain member `"payload":"present"|"purged"|"tombstone"` | additive JSON member (readers ignore unknown) |
| **D-01** | native storage | `bbf_content_stage_check_json`, `bbf_content_stage_set` — CONTENT_DOMAIN §3 | additive |
| **D-02** | native storage | BEHAVIOUR: `bbf_entity_update/create(content_item)`, `bbf_content_update` refuse `/stage` changes (non-initial create) with `BBF_E_STATE`; edits of `approved` demote in-revision | breaking for callers that write stage directly. Product code: none at `3a6f727` (W01 never writes stage). Tests that do and must be adapted to the gate (or to initial-stage create): `tests/storage/test_storage_m0006.c` l.608, l.682 (draft→review update), `tests/storage/test_storage_sync.c` l.112–143, l.206 (create `planned`, merged resolution `review`), `tests/storage/qa_int02_storage_boundary_copy.c` l.58, `tests/e2e/test_e2e_backend.c` l.306, `tests/ui/test_ui_content.c` l.286 (create `planned`). Owned by C-STORAGE / E-QA / B-UI respectively; QA-owned guards need independent admission (P03-D-30) |
| **D-03** | native storage | `bbf_content_approve(...)` | additive; reuses `approval_binding` triggers |
| D-04 | contract (domain.v1 + schemas/native) | `DocumentKind += "checklist"`; `schemas/native/checklist.v1.json` (`blueberry.checklist.v1`) | extensible enum → old readers: opaque read-only document |
| D-05 | contract (doc only) | `brand_profile.extensions.workflow`, `.series` section shapes (CONTENT_DOMAIN §4.2) | `extensions` already "readers ignore unknown keys" |
| D-06 | native storage | `bbf_approval_list_json(s, sc, content_id, include_revoked, err)` → `[{"id","bound":{"rev","sha256"},"approver","granted_ms","revoked_ms"|null,"state":"current"|"stale"|"revoked"|"purged"}]` | additive |
| D-07 | contract policy | `state-machines.v1.json#content_stage.initial += "planned"` (plan instantiation) | changes digest a1fa5d3e… (P03-D-27) → new confirmed digest needed |
| D-08 | contract | `CalendarEntryData.kind += "blocked"` | extensible enum, fallback exists |
| **P-01** | native storage | `bbf_authority`, `bbf_store_set_authority/get_authority` — PERMISSIONS §3.1 | additive struct (size-gated); BEHAVIOUR for linked stores until set (fail closed, OD-PO-02) |
| **P-02** | native UI contract | `bbf_ui_account_ops.permissions_json` (size-gated after `status_json`) | additive member; follows OD-10 pattern |
| **S-01** | server | `domain.apply_op`: evaluate `content_stage` edge for client events; reject server-only events from clients/proposals | BEHAVIOUR (server rejects ops it accepted before); fixtures shared with C |
| S-02 | server | `revert_ops`: drop `/stage`; refuse when head ≠ applied result (OD-RU-02) | BEHAVIOUR |
| PRE-01 | core | `bbf_time_resolve` (IANA on Windows) | additive; dependency decision OD-PL-01 |

Versioning: all native items in one coordinated native minor after combined 1.5.0 (#71); `BBF_STORAGE_SYNC_ABI` stays 1
(new functions, size-gated struct). Contract items (D-04, D-07, D-08) in one contract minor with `x-since`; server
advertises via `/capabilities.schemas` (compat `emission` rule).

## 3. Agent integration (no M1 change, no M1b)

M1 facts used: `ui.navigate` request `{route_id, params?: {id?: RevisionRef|uuid, rev?, scene?, panel?}, focus_anchor?,
intent?}`, result `{navigated, route_id, reason_code?}`, local execution, user click required unless the user asked;
local-action ledger on `workspace_setting`; one-tap continuation; Answer/Plan/Execute modes; proposals digest-bound;
CP-K6 revert (`origin/phase04/agent-bridge-m1` TOOL_MATRIX §`ui.navigate`, EXECUTION_PROTOCOL §12, SPEC §6).

### 3.1 PLAN-04 navigation binding (later task, B-UI + bridge owner)

```
local_action ui.navigate {route_id:"PLAN-04", params:{id:{kind:"content_item",id:C,rev:N,sha256:S}}}
  → bridge gate (existing: account, device, workspace, brand, expiry, catalogue, route AVAILABLE)
  → bb_content_request(sh, C, N)            (existing, W01)
  → outcome:
      scope differs from open scope      → navigated:false, reason scope_mismatch (no switch)
      BBF_E_NOT_FOUND / tombstone        → navigated:false, reason not_found
      BBF_E_FORBIDDEN                    → navigated:false, reason scope_mismatch (no disclosure)
      head == (N,S)                      → navigated:true
      head != (N,S)                      → navigated:true, page shows "revision N is not current";
                                           reason_code "revision_not_head" (OD-AG-01: new code needs Agent
                                           contract minor; until then report navigated:true with no code and the
                                           context.get_surface open ref = head, which the server can compare)
      unsaved brief draft                → unsaved_changes (normal guard)
```

Never "navigated" while the page shows a refusal. `sha256` absent → open head (uuid form).

### 3.2 Contextual guidance

`agent_anchors.json` (W01) already maps every PLAN-01/04 control to an anchor id + i18n key + `available:false` +
reason key. Guidance (M1 EN/FA engine, `assets/help/core.v1.json`) reads stage-check verdicts
(`bbf_content_stage_check_json`) to explain *why* a card is blocked using the same reason codes (§2.2 of
CONTENT_DOMAIN), and `permissions_json` for read-only explanations. No new tool: guidance is local help content plus
`ui.navigate focus_anchor`.

### 3.3 OV-04 approval binding

OV-04 is a human surface (P03-D-26: approval UI in Phase 04). Two inputs, one modal:
- content approval: displayed head `{rev, sha256}` → `bbf_content_approve` (D-03); badge from `bbf_approval_list_json`
  + `check_ref`.
- proposal decision: proposal `digest` + selected `op_indexes` → server decision; per-op stage verdicts precomputed
  locally (`stage_check`) and shown; stale → refused, never re-applied.
The Agent never holds `approve`; an approval request from the Agent is only a `ui.navigate intent:review` to OV-04.

### 3.4 Undo

Server-applied → CP-K6 revert proposal (exists) → OV-04. Local-applied → R-01 read of the ledger's recorded previous ref
→ OV-04 diff → normal update with current base. Rules in REVISION_AND_UNDO §4.

### 3.5 Proposal application

Server applies (single transaction, exact digest). Desktop applies nothing from a server proposal; it receives revisions
by pull. Future *local* content ops (catalogue entries beyond `ui.navigate`) must call the same storage functions as
the manual UI (`bbf_entity_update`, `bbf_content_stage_set`), inside the M1 B3/B4 transaction, with base refs from the
request's input RevisionRefs — no Agent-only write path.

### 3.6 Manual twins

| Agent operation | Manual twin (same function) |
|---|---|
| propose brief change | PLAN-04 Edit brief → `bbf_entity_update(brief)` |
| propose stage move | PLAN-01 drag / PLAN-04 stage menu → `bbf_content_stage_set` |
| request approval | PLAN-04 Share for review → OV-04 → `bbf_content_approve` |
| propose plan | PLAN-03 manual/template generate → accept subset (one transaction) |
| propose date move | PLAN-02 drag → `bbf_entity_update(calendar_entry)` |
| undo | PLAN-04 Compare/Restore (R-01) |
| navigate | sidebar / card click → router |

Every Agent capability above has a manual twin that works offline and unlinked (except proposals, which require the
server by definition).
