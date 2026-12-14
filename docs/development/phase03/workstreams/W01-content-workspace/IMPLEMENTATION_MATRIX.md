# PH03-W01 — Finite implementation matrix (PLAN-01 / PLAN-04)

Published before any code (checkpoint 1). Every row maps one requirement of the frozen specification
(`docs/design/specifications/SCREEN_SPECIFICATIONS.md` PLAN-01 / PLAN-04, `NAVIGATION_ROUTING.md`) to the admitted
interface that serves it, or to the exact missing interface. Status values: **IMPLEMENT** (this slice), **UNAVAILABLE**
(shown disabled with its reason; no behaviour), **DEFERRED** (out of this task's scope by the owner brief).

Admitted interfaces used (no new public API or ABI):

| Interface | Header | Used for |
|---|---|---|
| `bbf_ui_context.workspace` + `.scope` (REQ-9, 1.4.0) | `bbf_ui.h` | the OPEN workspace handle and its brand scope (read on the UI thread every frame; generation change = reload) |
| `bbf_entity_list_json(kind)` | `bbf_storage_sync.h` | scoped content list (`content_item`), briefs (`brief`) |
| `bbf_entity_get_json(kind,id)` | `bbf_storage_sync.h` | exact envelope: `id`, `rev`, `sha256`, `data`, `local.pending_ops`, `local.synced_rev` |
| `bbf_entity_create(kind,…)` | `bbf_storage_sync.h` | quick add (content_item, stage `draft`), first brief of an item (`brief`, `content_id`) |
| `bbf_entity_update(kind,id,base_rev,base_sha256,…)` | `bbf_storage_sync.h` | brief edit (revision-aware: stale base = `BBF_E_CONFLICT`, tombstone = `BBF_E_STATE`) |
| `bbf_entity_history_json(kind,id)` | `bbf_storage_sync.h` | revision history of the item and of its brief |
| `bbf_ui_account_ops.sync_json` (OD-8) | `bbf_ui.h` | workspace sync line (local only / pending / conflict); never a synthetic "synced" |

Storage enforces scope: a content id of another brand is `BBF_E_FORBIDDEN`, unknown is `BBF_E_NOT_FOUND`
(`bb_stg_entity.c`). The UI reports these as they are.

## PLAN-01 Content Board (`work/board`)

| # | Requirement (spec) | Interface | Status | Notes |
|---|---|---|---|---|
| B1 | List every content item of the active scope | `bbf_entity_list_json("content_item",0)` | IMPLEMENT | brand scope from the context; nothing cached across scope changes |
| B2 | Real identity + known metadata on cards | envelope `id`,`rev`,`data.title/stage/format/tags` | IMPLEMENT | short id + `r<rev>` shown; no thumbnails, durations, assignees (no admitted data) |
| B3 | Columns by stage | `data.stage` (ContentStage, 12 values) | IMPLEMENT | design columns group canonical stages (Ideas = draft+planned, Scripting = scripting+pre_production, Filming, Editing = editing+post_production, Approval = review+approved, Scheduled, Published); each card shows its exact stage; Archived column only with *Archived* toggle; an unknown (read-only legacy) stage gets its own column, never coerced |
| B4 | Empty column / empty board | list result | IMPLEMENT | |
| B5 | Loading state | — | IMPLEMENT (as none) | storage reads are synchronous local calls on the owner thread; no pending state is shown because none exists (UI-POLISH-03 rule) |
| B6 | No workspace / storage unavailable / error | `context.workspace == NULL`, status codes | IMPLEMENT | reason stated; Retry re-reads |
| B7 | Offline: editable, sync pending badge | `local.pending_ops`, `local.synced_rev`, `sync_json` | IMPLEMENT | per-card "Sync pending" when `pending_ops>0`; workspace line from `sync_json` when bound, else "Local only" |
| B8 | Open card → PLAN-04 with the same content ID | router `work/content/<uuid>` | IMPLEMENT | exact canonical UUID, never title lookup |
| B9 | Quick add idea | `bbf_entity_create("content_item",{title,stage:"draft"})` | IMPLEMENT | result id from storage; outbox op when linked |
| B10 | New content (header) | same as B9 | IMPLEMENT | creates, then opens PLAN-04 on the new real id |
| B11 | Filter by stage | `data.stage` | IMPLEMENT | stage chips; client-side over B1 |
| B12 | Filter by format / text | `data.format`, `data.title` | IMPLEMENT | format select + title filter |
| B13 | Filter by pillar / assignee / due | — | UNAVAILABLE | pillar names (brand_profile pillars), assignment (BB-ACC-006) and due dates (calendar_entry) have no admitted read model in this slice |
| B14 | Drag to next valid stage; refuse missing prerequisites with reason | — | UNAVAILABLE | the content_stage machine exists as contract data (`policy/state-machines.v1.json`) but prerequisite evaluation (approved script, checklist, approval) has no admitted native interface; transitions are therefore not offered (no fake transitions). Required: REQ-W01-01 |
| B15 | Stage settings (labels, optional steps) | — | UNAVAILABLE | custom stages need an unapproved configuration contract (REQ-W01-02) |
| B16 | Archive / show archived | read: `stage == archived` | PARTIAL | *Show archived* IMPLEMENT (read); *Archive* is a stage transition → UNAVAILABLE with B14 |
| B17 | Blocked card / dependent draft needs review | — | UNAVAILABLE | no dependency/series read model (REQ-W01-03) |
| B18 | Columns 210 px, horizontal scroll below 1360 px, sidebar collapse | layout | IMPLEMENT | |

## PLAN-04 Content Detail (`work/content/:id`)

| # | Requirement | Interface | Status | Notes |
|---|---|---|---|---|
| D1 | One page per canonical content UUID | `bbf_entity_get_json("content_item",id)` | IMPLEMENT | id validated (lowercase UUID); malformed = "not a content identity" |
| D2 | Missing / wrong scope / deleted | `BBF_E_NOT_FOUND` / `BBF_E_FORBIDDEN` / `deleted_at` | IMPLEMENT | each stated; nothing of another brand is read |
| D3 | Exact revision identity | envelope `rev` + `sha256` | IMPLEMENT | shown as `r<rev>` + digest prefix; the edit binds to both |
| D4 | Requested revision (agent / link carries a rev) | internal `bb_content_request(id, rev)` | IMPLEMENT | requested ≠ head → "Revision rN is not the current revision" (head shown, old payload not fabricated) |
| D5 | Brief view | `bbf_entity_list_json("brief")` filtered by `data.content_id` | IMPLEMENT | 0..1 live brief; more than one live brief → stated as a conflict, editing refused |
| D6 | Edit brief (creates revision) | `bbf_entity_create("brief")` / `bbf_entity_update("brief", base_rev, base_sha256)` | IMPLEMENT | unknown members (e.g. `references`) preserved verbatim; ShortText ≤ 2000 enforced before the call |
| D7 | Stale-revision refusal | `BBF_E_CONFLICT` | IMPLEMENT | refused, draft kept, "Reload" re-reads the head; never retried automatically |
| D8 | Revision history | `bbf_entity_history_json` (content_item + brief) | IMPLEMENT | rev, op, origin, changed fields, on-head |
| D9 | Compare / restore revision | — | UNAVAILABLE | history rows carry no payload; no admitted read of a past revision's data (REQ-W01-04) |
| D10 | Offline persistence, pending sync visibility | local store + `local.pending_ops` + `sync_json` | IMPLEMENT | |
| D11 | Workflow stage display | `data.stage` | IMPLEMENT | stage changes UNAVAILABLE (B14) |
| D12 | Open in Director / Subtitle Studio / Composer | routes DIR-01, SUB-02, SOC-03 are NOT_IMPLEMENTED | UNAVAILABLE | disabled, reason "module not available in this version" |
| D13 | Approval / Share for review | `bbf_approval_*_ref` exist | UNAVAILABLE | approval UI deferred to Phase 04 (P03-D-26) |
| D14 | Checklist & dependencies, series | — | UNAVAILABLE | REQ-W01-03 |
| D15 | Files: register external master, relink, missing file | `bbf_asset_*` | DEFERRED | asset import/relink UI is not in this brief's admitted list; shown unavailable |
| D16 | Export project bundle | — | UNAVAILABLE | no bundle export contract |
| D17 | Video Editor (V2) placeholder | route state DISABLED | IMPLEMENT | labelled V2, not available |
| D18 | Read-only for Contributor | — | UNAVAILABLE (documented) | local workspaces carry no role; roles exist only server-side (`roles.v1.json`) and are not in the UI context. Local edits are the device owner's. REQ-W01-05 |
| D19 | Activity column → tab below 1300 px | layout | IMPLEMENT | history column stacks below 1300 px |
| D20 | Publication / metrics links | — | UNAVAILABLE | Phase 07 |

## Navigation / Agent (task §4)

| # | Requirement | Status | Notes |
|---|---|---|---|
| N1 | Canonical router, `work/content/<uuid>` | IMPLEMENT | existing route inventory, no new route |
| N2 | Workspace/brand switch drops entity history | IMPLEMENT (existing `bb_router_drop_scoped`) | covered by test |
| N3 | Route binding + help/anchor records for a future Agent | IMPLEMENT (data only) | `AGENT_BINDING.md` + `agent_anchors.json`; no Agent controller / tool registry / bridge change |
| N4 | OV-04 / Undo binding | DOCUMENTED | exact later binding in `AGENT_BINDING.md` |

## Interface requirements raised (not implemented here)

- **REQ-W01-01** native stage-transition gate: `bbf_content_stage_check(store, scope, id, base_ref, to_stage, out_reasons_json)` evaluating `policy/state-machines.v1.json#content_stage` + prerequisites.
- **REQ-W01-02** workspace stage configuration (labels, optional steps) entity/contract.
- **REQ-W01-03** checklist / dependency / series read model for content items.
- **REQ-W01-04** `bbf_entity_revision_get_json(store, scope, kind, id, rev, sha256)` — payload of a past revision (compare / restore).
- **REQ-W01-05** effective role of the active account in the UI context (Contributor read-only).
