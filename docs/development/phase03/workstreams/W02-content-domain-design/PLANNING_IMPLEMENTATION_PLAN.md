# PH03-W02-D — PLAN-02 Calendar and PLAN-03 Plan Builder: prerequisites and finite vertical slices

Status: **plan only; nothing implemented.** Layouts: `docs/design/layouts/PLAN-02-Calendar.png`,
`PLAN-03-Plan-Builder-Review.png` (owner-approved, unchanged). Router: both routes are `BBF_ROUTE_NOT_IMPLEMENTED`
at `3a6f727` (`tests/ui/test_ui_router.c` asserts PLAN-02 still NOT_IMPLEMENTED).

## 1. What current contracts already allow (no delta)

| Capability | Interface (native 1.4.0) | PLAN |
|---|---|---|
| Create/update/list `calendar_entry` (all kinds, `depends_on`) | `bbf_entity_create/update/list_json("calendar_entry")` — `calendar_entry` is in `M0005_KINDS` | 02 |
| All-day production dates (Gregorian `start_date`/`end_date`) | same; no zone needed | 02 |
| Jalali ⇄ Gregorian display | `bb_to_jalali` / `bb_from_jalali` (`src/ui/bb_i18n.c` l.113–137, UI-internal) | 02 |
| Create/update/list `plan` with `items[].content_id`, `horizon`, `cadence`, `derived_from` | `bbf_entity_*("plan")` | 03 |
| Atomic multi-entity instantiation (N content_items + briefs + calendar entries + plan revision) | `bbf_tx_begin/commit/rollback` (`bbf_storage.h` l.47–49) around entity calls | 03 |
| Compare plan rN vs rN+1 | history (exists) + **R-01** (revision read) | 03 |
| Pillar mix | `brand_profile.pillars[{id,name,weight}]` + `content_item.pillar_id` | 03 |
| Agent proposal list / decision / revert | server API (Agent contract 1.1.0, linked only) via existing transport (M1 IR-L) | 03 |
| Exact-identity open of an item | `bb_content_request(id, rev)` | 02/03 |

## 2. Prerequisites that are missing

| ID | Missing | Needed by | Proposal |
|---|---|---|---|
| PRE-01 | **IANA zone resolution on Windows** for `ScheduledTime{utc, local, time_zone}` (no tz code in `src/`; `bbf_contract.h` l.39 says the zone name is stored beside the UTC instant) | timed publication entries, DST conflict note | core helper `bbf_time_resolve(local, iana, out_utc, out_flags)` using Windows ICU (`icu.dll`, Windows 10 1903+) or CLDR windowsZones mapping + `TzSpecificLocalTimeToSystemTimeEx`; flags = nonexistent/ambiguous (DST). Owner decision OD-PL-01 (dependency choice) |
| PRE-02 | Stage gate | drag on board/calendar that changes stage | REQ-W01-01 (CONTENT_DOMAIN D-01..D-03) |
| PRE-03 | Revision payload read | "Compare with prior revision" | REQ-W01-04 (R-01) |
| PRE-04 | Plan approval | BB-PLAN-012 "plan version and approval" | OD-PL-02: (a) extend OD-4 approval binding to kind `plan` (`bbf_approval_grant_ref` currently content_item only) **or** (b) V1 treats "accept selected items" as the commit and `plan.status` `approved` only via server proposal decision. Recommended (a), small, same binding rules |
| PRE-05 | Effective permission | disable/enforce accept/approve | REQ-W01-05 (P-01/P-02) |
| PRE-06 | Occasions data (BB-PLAN-008, P1) | occasions layer | sourced data pack (F11 data package) — later; layer shown "not installed" |
| PRE-07 | Publication status (queued/processing/sent/failed/unknown) | PLAN-02 publication chips | Phase 07 `PublicationRef`; until then only the *intended* date (calendar_entry kind publication) is shown, never a status |
| PRE-08 | Blocked dates / crew availability | "Blocked day", "Conflict with … crew" | OD-PL-03. Recommended: extensible-enum value `blocked` for `CalendarEntryData.kind` (`content_id: null`, all-day); older readers already fall back to "custom (display only; data kept verbatim)" per `compat.v1.json`. Encoding blocked days as `custom` entries with a title convention is rejected (not machine-checkable). Crew availability is later (needs BRAND-02 data) |

## 3. PLAN-02 Calendar — finite vertical slice (W03-A, proposed)

Scope (all local, offline-first, no new public interface if PRE-01 is deferred):

1. Month / Week / List over `content_item` + `calendar_entry` of the open brand scope (same records, BB-PLAN-006).
2. All-day production entries (filming/editing/approval) create/move/delete with base rev+sha; stale → refusal.
3. Jalali-primary / Gregorian-secondary toggle (setting), using the existing UI converter; round-trip tests incl. leap years (BB-PLAN-007).
4. `depends_on` warnings on move (entry B depends on A and B would be before A) — warning, explicit override (BB-PLAN-009).
5. Open card → PLAN-04 exact id.
6. Timed publication entries: **UNAVAILABLE** until PRE-01 (stated reason), never stored with a guessed UTC.
7. Publication status, occasions, block dates, cadence deviation: UNAVAILABLE with reasons (PRE-06/07/08), except
   cadence deviation which is computable from `plan.cadence` + entries (include if PLAN-03 slice lands first).

Tests: real storage (pattern of `tests/ui/test_ui_content.c`), FA/EN × Dark/Light shots, min-size 120×96 → week/list,
scope switch drops history, offline pending badge.

## 4. PLAN-03 Plan Builder / Review — finite vertical slice (W03-B, proposed)

1. Horizon (week / 30 days / custom) + cadence + publishing days → **manual/template** generation of draft rows in the
   page (not persisted until accept).
2. Diff view: proposed rows vs current plan revision → new / changed / conflict / unchanged (approved & scheduled
   items marked protected).
3. Accept subset atomically: one transaction creates the selected content_items (stage `planned`, needs OD-CD-02),
   briefs, all-day calendar entries, and a new plan revision (`items` appended, `derived_from` = previous plan ref).
   Any stale base → rollback, nothing written.
4. Prior plan revision preserved (it is a revision); "Compare with prior revision" via R-01.
5. Agent generation: linked + online only → server proposal; PLAN-03 renders the proposal's ops in the same diff and
   sends `ProposalDecision{digest, op_indexes}`; results arrive by pull. Unlinked/offline → spec state "Agent
   unavailable → template / manual planning". Generation in progress with cancel = server run cancel (exists).
6. Plan approval (PRE-04) and plan templates (BB-PLAN-013, P1) after the slice.

Can start on current contracts: 1, 2, 3 (except `planned` initial stage → create as `draft` until OD-CD-02), 5.
Needs deltas: 4 (R-01), plan approval (PRE-04), protected-item enforcement (D-01..D-03).

## 5. Minimal implementation sequence (after owner decisions)

| Step | Owner | Content | Depends |
|---|---|---|---|
| S1 | C-STORAGE | R-01 `bbf_entity_revision_get_json` (+ history `payload` member) | OD-RU-* |
| S2 | C-STORAGE + F-BACKEND | evaluator + fixture vectors; D-01 `stage_check`, `stage_set`, `bbf_content_approve`; D-02 writer refusal; S-01 server apply_op check; S-02 revert excludes `/stage` | OD-CD-01..04 |
| S3 | A-CORE + C-STORAGE | P-01 authority; P-02 `permissions_json` (composition root) | OD-PO-* |
| S4 | B-UI | PLAN-01 transitions (B14/B16), PLAN-04 compare/restore (D9), read-only states (D18) | S1–S3 |
| S5 | B-UI | PLAN-02 slice §3 | S2 for drags that change stage; otherwise none |
| S6 | B-UI | PLAN-03 slice §4 | S1, OD-CD-02, OD-PL-02 |
| S7 | A-CORE | PRE-01 zone resolution | OD-PL-01 |
| S8 | D-04/D-05 (checklist document kind, extensions sections) | contract owner | OD-CD-05/06 |

All native deltas join **one** coordinated native minor after combined 1.5.0 acceptance (#71), not a standalone bump
(same discipline as P03-D-24).

## 6. Dependencies for PLAN-05 and engine workflows

| Consumer | Needs from this design |
|---|---|
| PLAN-05 Batch filming | checklist documents (D-04) for take/setup checklists; `document{shot_list}` per content (Director, Phase 05); calendar `filming` entries; assets for footage (`bbf_asset_*`, OV-06); stage gate `pre_production→filming`, `filming→editing`. Equipment/crew: `brand_profile.equipment` (exists) |
| Director (Phase 05, #60) | `document{director_scene|script|shot_list}` under C; exact-revision handoff = RevisionRef of those documents; `script_present` fact |
| Media/ASR/Subtitle (Phase 06) | `asset` + `document{transcript|subtitle_doc}` under C; export → `bbf_content_ref_add(C, rev, "export", …)`; approval via `bbf_content_approve` |
| Publishing (Phase 07) | `PublicationRef.content` = the approved RevisionRef; server-only stage events; server-visible approval (local approvals are not synced today — OD-PL-04) |
| Analytics / adaptive (Phase 08) | `PublicationRef.id` + `remote_media_id`; adaptive plan = new plan revision via proposal |

No engine is activated by any step here (P03-D-31).
