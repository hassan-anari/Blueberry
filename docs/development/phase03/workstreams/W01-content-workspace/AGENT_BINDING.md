# PH03-W01 — Product route binding for a future Agent (preparation only)

Nothing in this workstream touches the Agent controller, the server tool registry, the capability bridge protocol or the
Agent 1.1 contract. No capability is advertised. This file records what exists in the product today and the exact
binding a later, separately approved task needs.

## What exists (this branch)

| Item | Where | Behaviour |
|---|---|---|
| Canonical routes | `work/board` (PLAN-01), `work/content/:id` (PLAN-04), existing router (`bb_router.c`) | `:id` must be a canonical lowercase UUID; anything else renders "Not a content identity" |
| Exact-identity open | `bb_content_request(sh, id, rev)` (internal, `bb_shell_priv.h`) | navigates to `work/content/<id>`; when `rev > 0` and the head is another revision the page states "Requested revision … current is …" and shows the head (the old payload is never substituted) |
| Scope resolution | storage, through `bbf_ui_context.workspace` + `.scope` | other brand → `BBF_E_FORBIDDEN` ("belongs to another brand"); unknown / other workspace → `BBF_E_NOT_FOUND`; no workspace → "No workspace is open" |
| Anchors | `agent_anchors.json` | stable anchor ids ↔ accessible names (i18n keys) of every control on both pages, with `available:false` + reason key for every unavailable action |
| Workspace switch | `bb_router_drop_scoped` (existing) | history entries with entity parameters are dropped on a workspace/brand switch, so no Agent "back" can reach another scope's content |

## Exact later binding (not implemented; needs owner admission)

1. **Agent navigation (`navigate` proposal → product).** A product-side handler, owned by B-UI, that accepts
   `{screen:"PLAN-04", cnt:<uuid>, rev:<int>|null, sha256:<hex>|null}` from the Agent controller's existing
   route-proposal channel and calls `bb_content_request(id, rev)`. The handler must: validate the UUID; refuse a
   workspace/brand other than the active scope (the proposal carries `workspace_id`/`brand_id`; mismatch = refused with
   `wrong_scope`, no switch); report `not_found`, `forbidden`, `stale_revision` (head ≠ rev/sha) back to the Agent as
   the outcome — never "opened" when the page shows a refusal.
2. **OV-04 approval binding.** Approval UI is deferred (P03-D-26). When admitted, PLAN-04 "Share for review" opens OV-04
   with the exact head ref the page displayed (`bbf_rev_ref{rev, sha256}` from the envelope) and calls
   `bbf_approval_grant_ref`; `bbf_approval_check_ref` decides the badge. A head that moved since display is refused by
   storage (`BBF_E_CONFLICT`) and must be shown as such.
3. **Undo of an Agent-applied brief edit.** Requires REQ-W01-04 (`bbf_entity_revision_get_json`) to read the previous
   revision's payload, then a normal revision-aware `bbf_entity_update(brief, base = current head)` writing that payload
   as a NEW revision (undo never rewrites history). Without REQ-W01-04 undo is not offered.
4. **Agent edits of the brief.** Must go through the same path as the page (`bb_brief_save` → `bbf_entity_update` with
   base_rev + base_sha256 of the head the proposal was computed against). A stale base is refused; no automatic retry.

## Not advertised

Stage transitions, stage settings, compare/restore, Director/Subtitle/Publish, approval, files, export and V2 editing
are `available:false` in `agent_anchors.json` and disabled in the UI with their reasons.
