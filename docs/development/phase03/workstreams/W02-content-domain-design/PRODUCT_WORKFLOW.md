# PH03-W02-D — Product workflow (one canonical content identity)

Status: **design proposal, not adopted.** Input: PR #73 head `3a6f727549b68f83761636c81ce604496cc95084`
(executable `506236a`). Nothing here changes code, contracts, layouts or the design system.

Binding sources used (exact paths at `3a6f727` unless another ref is named):

| Source | Used for |
|---|---|
| `docs/freeze/ARCHITECTURE_FREEZE.md` (F03, "Module and execution contracts") | one content UUID, revisioned local schema, outbox, approvals/provenance |
| `docs/design/SCREEN_INVENTORY.md`, `docs/design/specifications/SCREEN_SPECIFICATIONS.md` | approved screen IDs, routes, primary workflows, states |
| `docs/freeze/FEATURE_INVENTORY.md` | BB-WORK/PLAN/ACC/AGT requirement IDs and phases |
| `contracts/v1/schemas/domain.v1.json` | `ContentItemData`, `BriefData`, `PlanData`, `CalendarEntryData`, `DocumentData`, `AssetData`, `ApprovalData`, `PublicationRef` |
| `contracts/v1/policy/state-machines.v1.json` (sha256 `a1fa5d3e…a8c2db`, = P03-D-27) | `content_stage`, `plan_status`, `proposal`, `publication` |
| `contracts/v1/policy/roles.v1.json`, `merge.v1.json` | permissions, never-merged `/stage` |
| `include/bbf/bbf_storage_sync.h` (native 1.4.0) | entity create/update/get/list/history, approvals by RevisionRef |
| W01 `IMPLEMENTATION_MATRIX.md`, `AGENT_BINDING.md`, `agent_anchors.json` | what PLAN-01/PLAN-04 really do today |
| `origin/phase04/agent-bridge-m1` @ `1affa09` (`docs/development/phase04/agent-bridge/*`, `contracts/v1/SPEC.md` §6) | M1 `ui.navigate`, local actions, CP-K6 revert |
| `origin/phase04/agent-backend` @ `10b9231` `server/blueberry_server/agent/proposals.py` | server proposal apply + `revert_ops` |

## 1. The identity rule

There is exactly **one** `content_item` UUID per piece of content. Every other record that belongs to it is a separate
revisioned entity that points to it by an **immutable** `content_id` (`merge.v1.json#immutable_fields`: `brief`,
`calendar_entry`, `document`, `asset`):

```
content_item (id = C)                       ← stage, title, format, pillar_id, series_id, board, tags
 ├─ brief            (content_id = C, 0..1 live)          BB-PLAN-003
 ├─ document[*]      (content_id = C, doc_kind = script | shot_list | caption | transcript | subtitle_doc |
 │                    director_scene | render_spec | note)   modules write here, never a private project
 ├─ asset[*]         (content_id = C)                      external masters, imports, exports (fingerprinted)
 ├─ calendar_entry[*](content_id = C, kind = filming | editing | approval | publication | custom)
 ├─ approval[*]      (target = RevisionRef of C)            local provenance (OD-4)
 └─ PublicationRef   (content = RevisionRef of C)           Phase 07 identity bridge; analytics attach here
plan (items[].content_id = C …)             ← references only, never copies (PlanData description)
```

"Open in Director / Subtitle Studio / Composer" therefore means *open module route with `:id = C`*; a module never
creates its own project row (PLAN-04 spec: "never a duplicated project"). Routes already encode this:
`director/:id/script`, `subtitles/:id`, `publish/:id`, `analytics/content/:id` (SCREEN_INVENTORY).

## 2. Journey, step by step

Legend for **Perm**: action from `roles.v1.json` evaluated by the effective-permission mechanism in
PERMISSIONS_AND_OFFLINE.md (local owner = all local actions). **Rev**: entity revisions written (W) or read (R).
**Today** = state at `3a6f727`.

| # | Step | Screen / route | User action → product state | Identity | Rev (W/R) | Perm | Agent | Offline | Engine / provider | Next action |
|---|---|---|---|---|---|---|---|---|---|---|
| 1 | Discovery / manual reference | DISC-01 `discovery`, DISC-02 `discovery/saved`, DISC-03 `discovery/ref/:id` | Save a reference (manual link import always available; provider search only where permitted, G01/G10) | reference is **not** a content item; it becomes one only at step 2 | (later) reference store — not in domain.v1; manual path writes `brief.references[]` directly | read / write | `discovery.search`, `discovery.add_reference` (server tools, S-READ/S-PROPOSE) | manual link import works offline; search needs network + provider gate | Discovery provider (F12, gated) | "Create brief from reference" → step 2 |
| 2 | Brief | PLAN-04 `work/content/:id` (brief panel); DISC-03 "brief handoff" | Create content item (stage `draft`) + its brief in **one local transaction** (`bbf_tx_begin` → `bbf_entity_create(content_item)` → `bbf_entity_create(brief{content_id})` → commit) | C created here, never again | W content_item r1, brief r1 | write | Agent may *propose* the brief (`content.propose_changes`, OV-04) | fully local | none | add to plan (3) or schedule (4) or open board (5) |
| 3 | Content plan | PLAN-03 `work/plan` | Set horizon/goals → manual, template or Agent proposals → review diff → accept subset atomically | plan P references C; new proposals create new C's only on accept | W plan rN (+ content_item/brief/calendar_entry on accept); R prior plan rev | write (accept), approve (plan approval) | Agent generates a proposal (server, linked only); manual/template local | manual & template local; Agent unavailable → stated (spec state) | AI provider (gated) for Agent path only | calendar (4) |
| 4 | Calendar | PLAN-02 `work/calendar` | Place production (filming/editing/approval) and publication dates; drag warns on `depends_on` | calendar_entry.content_id = C (immutable) | W calendar_entry rN | write | Agent may propose date moves (proposal) | local; publication *status* needs server | none (zone rules: OS) | board (5) / batch filming (PLAN-05) |
| 5 | Content board | PLAN-01 `work/board` | See items by stage; move to the next **valid** stage through the gate (CONTENT_DOMAIN §3) | card = C | W content_item (stage) via gate; R list | write (+ approve for →approved) | Agent: navigate/explain blocked reason; transitions only as proposals | local; stage is never-merged → concurrent change = conflict (OV-04) | none | open detail (6) |
| 6 | Content detail | PLAN-04 `work/content/:id` | Edit brief (new revision), view history, compare/restore (REQ-W01-04), stage, tasks, files | C | W brief/content_item; R history + exact revisions | write / read | `ui.navigate` to exact C + rev (M1); proposals | local | none | open module for current stage (7–10) |
| 7 | Director / script / scene | DIR-01 `director/:id/script`, DIR-03 `director/:id/scene/:scene`, DIR-04 shots, DIR-05 teleprompter | Write/approve script, build scenes and shot list | `document(doc_kind=script|director_scene|shot_list, content_id=C)` | W document revisions | write | `director.propose_scene` etc. (Phase 05), proposals only | CPU path local; GPU separately gated | Director engine (F09) — **not activated** (P03-D-31) | stage scripting → pre_production (gate: script present) |
| 8 | Filming | PLAN-05 `work/batches`, DIR-05 | Group shots across contents into sessions; mark takes; attach footage (OV-06) | session groups many C's; each take → asset(content_id=C) | W asset (fingerprint), document(shot_list) take notes | write | read-only guidance | fully local | Media probe (F04) for attach | stage filming → editing |
| 9 | Media / Subtitle | MEDIA-01/02, SUB-01 `subtitles`, SUB-02 `subtitles/:id` | Register external master, transcribe, edit subtitles | asset + document(transcript, subtitle_doc) with content_id=C | W documents/assets | write | ASR/semantic proposals (Phase 06) | ASR local (model on demand, OV-10) | tinyasr / ShenavaSanj (F05/F07) — gated | export review (10) |
| 10 | Approved export | SUB-04 `subtitles/:id/export`, OV-04 | Export with revision fingerprint; approve exact content revision | export asset (content_id=C) + `bbf_content_ref_add(C, rev, "export", …)`; approval → RevisionRef of C | W asset, content_ref, approval; content_item review → approved | approve | Agent cannot approve (OV-04 human only) | local approval provenance (OD-4) | Render/compositor (F06) — gated | Publishing (11) |
| 11 | Publishing | SOC-03 `publish/:id`, SOC-02 `publish`, OV-11 | Compose, readiness check, schedule/publish (server, Phase 07) or manual export | `PublicationRef{content: RevisionRef(C, approved rev)}` | approved → scheduled → published are **server events** only | publish | `instagram.publish` = sensitive, external, proposal + approval | manual export offline; publish needs server + provider | Instagram (F12, gated) | Analytics (12) |
| 12 | Analytics | ANL-01 `analytics`, ANL-02 `analytics/content/:id` | Read metric snapshots for exact remote id / revision | PublicationRef.id + remote_media_id → C | R only | read | evidence-grounded review (BB-AGT-010/012) | cached snapshots only | Instagram insights (gated) | adaptive plan (13) |
| 13 | Adaptive plan | ANL-03 `analytics/review` → PLAN-03 | Accept/reject adaptive proposals; prior plan revision preserved | new plan revision (`derived_from` = RevisionRef of previous plan) | W plan rN+1 | write / approve | `plan.propose_adaptive` (S-PROPOSE) | proposals need server | AI provider (gated) | back to 3 / 5 |

**Today (3a6f727):** steps 5–6 exist in reduced form (W01). Everything else is NOT_IMPLEMENTED in the router and is
shown unavailable; no step pretends to work.

## 3. Scenario 1 — manual creation of one content item (fully local, unlinked or linked)

1. PLAN-01 header **New content** → `bbf_entity_create("content_item", {"title":T,"stage":"draft"})` (exists, W01 B10).
   Result `C`, r1, sha256 S1. Linked workspace: an outbox op is created in the same transaction.
2. Router opens `work/content/C` (exact UUID; W01 D1).
3. Edit brief → `bbf_entity_create("brief", {"content_id":C,…})` (W01 D6). Brief r1.
4. *Proposed (REQ-W01-01):* "Move to Planned" → `bbf_content_stage_check(C, {r1,S1}, "planned")` → allowed →
   `bbf_content_stage_set` → content_item r2 (stage `planned`), outbox op when linked.
5. *Proposed (PLAN-02 slice):* add all-day filming entry → `bbf_entity_create("calendar_entry",
   {"content_id":C,"kind":"filming","all_day":true,"start_date":"2026-12-20","depends_on":[]})`.
6. Offline throughout. On reconnect the outbox pushes r1/r2/brief/calendar ops; a remote stage change in between is a
   conflict on `/stage` (never merged) and goes to OV-04.

Identity: C is created once in step 1 and every later record carries it.

## 4. Scenario 2 — Agent-assisted 30-day plan (linked workspace, online)

Preconditions: workspace linked (`WorkspaceLink.state = linked`), signed in, Agent capability enabled, effective
permission includes `agent_use` (+ `approve` to decide). Unlinked/offline: PLAN-03 shows "Agent unavailable →
template / manual planning" (approved spec state) and nothing else.

1. PLAN-03: horizon `{start_date, end_date, time_zone}` + cadence + pillars (brand_profile.pillars).
2. User sends the request from PLAN-03 / OV-01; the server run calls `content.propose_changes` (ALLOWED_KINDS include
   `content_item`, `plan`, `brief`, `calendar_entry`, `document`). Result: one **pending** proposal with digest
   D = SHA-256(JCS{scope, tool, ops, expires_at}); ops = create N content_items (stage `planned`), N briefs, N
   calendar entries, and **update** of the current plan P at `{base_rev, base_sha256}` (or create when none).
3. PLAN-03 renders the proposal diff (new / changed / conflict / unchanged) from the ops against local heads; exact
   base refs are shown. Existing approved/scheduled items appear as *unchanged* unless an op targets them; ops that
   target them are flagged (CONTENT_DOMAIN §3.4 refusal `approved_content_protected`).
4. User selects a subset → `ProposalDecision{digest: D, op_indexes:[…]}`. Server applies in one transaction
   (`proposals.decide`); any moved base → whole decision `stale` (409), nothing applied.
5. Applied revisions arrive by pull (`bbf_sync_apply_changes`). PLAN-01/02 show the new items; each new C is the
   only identity for that idea from now on. The proposal's `undo_ops` make CP-K6 revert possible (REVISION_AND_UNDO §5).

The 30 items are created server-side by the proposal and synced down; the desktop never invents ids for them.

## 5. Scenario 3 — revision and re-planning of an existing item

Item C is at `review`, brief r3, content_item r7, an older approval A bound to r5 (stale since r6).

1. PLAN-04 history (exists) lists r1…r7. *Proposed (REQ-W01-04):* **Compare** r5 ↔ r7 reads both payloads with
   `bbf_entity_revision_get_json(kind, C, rev, sha256)`; purged payloads are shown as "payload purged" (never
   reconstructed).
2. **Restore brief r2** → new brief r4 = payload(r2) written with `bbf_entity_update(brief, base = r3 head)`; stale
   base refused (`BBF_E_CONFLICT`), never retried.
3. Re-plan: move the publication date in PLAN-02 → calendar_entry update; dependents (`depends_on`) are warned.
   PLAN-03 "Compare with prior revision" shows plan rN vs rN+1 using the same revision read.
4. Because C is `review`, approval A remains stale (`bbf_approval_check_ref` → `BBF_E_CONFLICT`); a new approval must
   bind the exact new head (OV-04). If C had been `approved`, the edit gate (CONTENT_DOMAIN §3.3) moves it back to
   `review` in the same revision (`approval_revoked_or_edited`), never leaving `stage=approved` on an unapproved head.

No step creates a second content item; restore and re-plan are new revisions of the same entities.
