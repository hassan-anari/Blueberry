# PH04-AB01 — V1 tool and capability matrix (D2)

Status: **DESIGN PROPOSAL.** `EXISTING` rows cite the Agent backend registry (`server/blueberry_server/agent/tools.py`
@ PR #42 `10b92318`, executable `00984768`, accepted by QA #45). Every `NEW` name is **conceptual**: it is not an
approved API declaration, block kind or native symbol. Schemas are sketches in a compact notation; normative JSON
Schemas are produced at contract time (draft 2020-12, `additionalProperties:false`, bounded strings/arrays, as in
`agent.v1.json`). Phase = the delivery phase in which the row becomes executable (owner direction §4).

Admitted scope excludes broad V2 video editing (BB-FUT-009, timeline/clip editing, auto jump-cut, B-roll,
transitions) and any unrestricted command, filesystem, SQL, network, MCP or UI-automation tool.

## 1. Legend

| Column | Values |
|---|---|
| Location | **Server** (existing fenced tool transaction) · **Local** (desktop Bridge; dispatched as a local action, EXECUTION_PROTOCOL) |
| Effect | Read · Navigate · Draft · Mutation via proposal · Local compute · Local export · External |
| Modes | answer_only: Read + help + Navigate-on-click only · plan: + Draft + proposal · auto ("permitted execution"): + Local compute/export within consent policy (PERMISSIONS §3) |
| Availability discovery | Server ops: `/agent/capabilities` + server config · Local ops: Local Capability Catalogue snapshot (bbf_caps + package version + policy) |
| Retry | Server: existing run retry (refused for `unknown`) · Local: new attempt only from failed/timed_out/cancelled/not_committed |

## 2. Common semantics (apply to every row unless the row says otherwise)

- **Authorisation**: server rows re-check the run owner's membership/role action inside the fenced transaction
  (`tools.dispatch`); local rows are gated by the Local Action Gate (account, device, scope, digest, expiry, catalogue
  state, revision currency).
- **Scope**: tenant/workspace/brand/account/device never appear in a request; any attempt is `scope_override_attempt`.
- **Errors**: stable `reason_code` strings; every error result names the manual twin route; model receives errors as
  untrusted data and must report them truthfully.
- **Artifacts**: server drafts are `Artifact` revisions (inputs list exact `RevisionRef`s); local outputs are new
  entity revisions/assets in the workspace store, referenced by `RevisionRef`; disposable previews are local-only refs
  that expire with the session and are never uploaded.
- **Cancellation**: server ops are short fenced transactions (run cancel stops further calls); local jobs use
  `bbf_jobs_cancel_id` → `bbf_progress.cancel`.
- **Acceptance**: every row is also covered by AG-BRIDGE-06 (catalogue ↔ UI agreement) and by a refusal test for
  each non-ready state.

## 3. Summary

| # | Operation | Domain | Status | Phase | Location | Effect | Manual twin |
|---|---|---|---|---|---|---|---|
| 1 | `help.search` | Product help and onboarding | NEW | 04 | Local | Read | Help panel search in OV-01 / AGENT-01 (local help mode) |
| 2 | `help.get_article` | Product help and onboarding | NEW | 04 | Local | Read | Open help article |
| 3 | `help.explain_screen` | Product help and onboarding | NEW | 04 | Local | Read | 'What is this screen?' help entry |
| 4 | `help.explain_unavailable` | Product help and onboarding | NEW | 04 | Local | Read | OV-07 Capability Unavailable / Reconnect; OV-05 Missing Pack |
| 5 | `help.next_step` | Product help and onboarding | NEW | 04 | Local | Read | HOME-01 empty-workspace checklist; AUTH-04 onboarding |
| 6 | `onboarding.get_checklist` | Product help and onboarding | NEW | 04 | Local | Read | HOME-01 onboarding checklist / AUTH-04 |
| 7 | `ui.start_walkthrough` | Product help and onboarding | NEW | 04 | Local | Navigate | Help article steps (same data) |
| 8 | `ui.navigate` | Navigation and context inspection | NEW | 04 | Local | Navigate | Sidebar / links on the target route |
| 9 | `context.get_surface` | Navigation and context inspection | NEW | 04 | Local | Read | — |
| 10 | `capability.list` | Navigation and context inspection | NEW | 04 | Local | Read | SET-02 Packages; OV-05 |
| 11 | `job.list` | Navigation and context inspection | NEW | 04 | Local | Read | OV-03 Job Center |
| 12 | `job.cancel` | Navigation and context inspection | NEW | 04 | Local | Control | OV-03 Cancel; card Cancel |
| 13 | `content.get` | Navigation and context inspection | NEW | 04 | Server | Read | PLAN-04 work/content/:id |
| 14 | `brand.get_profile` | Brand and approved memory | EXISTING (#42) | 04 | Server | Read | BRAND-01 |
| 15 | `memory.search` | Brand and approved memory | EXISTING (#42) | 04 | Server | Read | BRAND-03 |
| 16 | `memory.propose_fact` | Brand and approved memory | EXISTING (#42) | 04 | Server | Draft | BRAND-03 add fact |
| 17 | `brand.propose_profile_changes` | Brand and approved memory | NEW | 04 | Server | Mutation via proposal | BRAND-01 edit + OV-04 |
| 18 | `content.search` | Content, script, plan and calendar | EXISTING (#42) | 04 | Server | Read | PLAN-01 / OV-02 search |
| 19 | `artifact.create` | Content, script, plan and calendar | EXISTING (#42) | 04 | Server | Draft | PLAN-04 / DIR-01 manual authoring |
| 20 | `content.propose_changes` | Content, script, plan and calendar | EXISTING (#42) | 04 | Server | Mutation via proposal | PLAN-03 review diff; PLAN-04 edit |
| 21 | `proposal.revert` | Content, script, plan and calendar | EXISTING (#42) | 04 | Server | Mutation via proposal | OV-04 Undo (CP-K6 would add a direct route) |
| 22 | `calendar.find_conflicts` | Content, script, plan and calendar | NEW | 04 | Server | Read | PLAN-02 / PLAN-03 conflict markers |
| 23 | `discovery.search` | Content, script, plan and calendar | EXISTING (#42) | 04 | Server | Read | DISC-01 manual references |
| 24 | `discovery.add_reference` | Content, script, plan and calendar | EXISTING (#42) | 04 | Server | Read | DISC-02 save reference |
| 25 | `director.propose_scene` | Director scene and shot proposals | NEW | 05 | Server | Draft | DIR-01 → DIR-03 manual scene creation |
| 26 | `director.validate_scene` | Director scene and shot proposals | NEW | 05 | Local | Read | DIR-03 validation panel |
| 27 | `director.render_preview` | Director scene and shot proposals | NEW | 05 | Local | Local compute | DIR-03 Preview / DIR-04 Set still |
| 28 | `director.save_scene_draft` | Director scene and shot proposals | NEW | 05 | Local | Draft | DIR-03 Save |
| 29 | `director.propose_scene_changes` | Director scene and shot proposals | NEW | 05 | Server | Mutation via proposal | DIR-03 edit + OV-04 scene revision approval |
| 30 | `director.export_shot_list` | Director scene and shot proposals | NEW | 05 | Local | Local export | DIR-04 Export |
| 31 | `media.list_assets` | Media and ASR | NEW | 06 | Local | Read | MEDIA-01 |
| 32 | `media.probe` | Media and ASR | NEW | 06 | Local | Read | MEDIA-02 details |
| 33 | `asr.list_models` | Media and ASR | NEW | 06 | Local | Read | OV-10 model selection |
| 34 | `asr.transcribe` | Media and ASR | NEW | 06 | Local | Local compute | OV-10 Transcription Setup → SUB-02 |
| 35 | `subtitle.suggest_emphasis` | Semantic recommendations through Subtitle | NEW | 06 | Local | Draft | SUB-02 emphasis tools |
| 36 | `subtitle.draft_from_media` | Subtitle editing, templates, preview and export | NEW | 06 | Local | Local compute | OV-06 import → OV-10 → SUB-02 |
| 37 | `subtitle.compose` | Subtitle editing, templates, preview and export | NEW | 06 | Local | Draft | SUB-02 recompose |
| 38 | `subtitle.propose_edits` | Subtitle editing, templates, preview and export | NEW | 06 | Local | Mutation via proposal | SUB-02 editing |
| 39 | `template.list` | Subtitle editing, templates, preview and export | NEW | 06 | Local | Read | SUB-03 / template drawer |
| 40 | `template.apply` | Subtitle editing, templates, preview and export | NEW | 06 | Local | Draft | SUB-02 template drawer Apply |
| 41 | `subtitle.render_preview` | Subtitle editing, templates, preview and export | NEW | 06 | Local | Local compute | SUB-02 preview |
| 42 | `subtitle.export` | Subtitle editing, templates, preview and export | NEW | 06 | Local | Local export | SUB-04 export |
| 43 | `render.export` | Subtitle editing, templates, preview and export | NEW | 06 | Local | Local export | SUB-04 export |
| 44 | `publish.check_readiness` | Admitted publishing and inbox operations | NEW | 07 | Server | Read | OV-11 readiness |
| 45 | `publish.prepare_draft` | Admitted publishing and inbox operations | NEW | 07 | Server | Draft | SOC-03 composer |
| 46 | `publish.request_schedule` | Admitted publishing and inbox operations | NEW | 07 | Server | Mutation via proposal | SOC-03 Schedule |
| 47 | `inbox.summarize` | Admitted publishing and inbox operations | NEW | 07 | Server | Draft | INBOX-01 |
| 48 | `inbox.draft_reply` | Admitted publishing and inbox operations | NEW | 07 | Server | Draft | INBOX-01 reply |
| 49 | `analytics.get_metrics` | Analytics and adaptive planning | NEW | 08 | Server | Read | ANL-01/02 |
| 50 | `analytics.summarize` | Analytics and adaptive planning | NEW | 08 | Server | Draft | ANL-03 review |
| 51 | `plan.propose_adaptive` | Analytics and adaptive planning | NEW | 08 | Server | Mutation via proposal | ANL-03 → PLAN-03 |
| 52 | `package.explain_requirement` | Packages and modules (guidance only) | NEW | 04 | Local | Read | SET-02 / OV-05 |
| 53 | `package.open_install` | Packages and modules (guidance only) | NEW | 04 | Local | Navigate | SET-02 Install |
| 54 | `instagram.publish` | Registered but not model-callable (refused) | EXISTING (#42), refused | 07 | Server | External effect | SOC-03 / INBOX-01 / AUTO-02 |
| 55 | `instagram.delete` | Registered but not model-callable (refused) | EXISTING (#42), refused | 07 | Server | External effect | SOC-03 / INBOX-01 / AUTO-02 |
| 56 | `instagram.send_message` | Registered but not model-callable (refused) | EXISTING (#42), refused | 07 | Server | External effect | SOC-03 / INBOX-01 / AUTO-02 |
| 57 | `automation.activate` | Registered but not model-callable (refused) | EXISTING (#42), refused | 07 | Server | External effect | SOC-03 / INBOX-01 / AUTO-02 |

## 4. Capability cards

### Product help and onboarding

#### `help.search` — NEW, Phase 04

| Field | Specification |
|---|---|
| Purpose | Search the versioned local help index (EN/FA) for articles, tasks and glossary entries. |
| Request | `{query: str 1..200, locale?: 'en'&#124;'fa', limit?: 1..10}` |
| Result | `{items:[{help_id, title, kind: article&#124;task&#124;glossary&#124;troubleshoot, route_ids[], score}]}` |
| Execution location | Local (desktop Guidance Engine); also mirrored read-only to the server as a model tool that returns help ids only, resolved on the desktop |
| Required module / version | Core help index (app version) + installed module help records |
| Effect | Read |
| Authorisation / approval | none beyond signed-in UI; works signed-out and offline |
| Availability discovery | Always ready |
| Job / cancel / retry | Synchronous, <50 ms target; no job; no retry needed |
| Errors / artifacts | no_match → suggest top-level guide; never generated text |
| Manual UI equivalent | Help panel search in OV-01 / AGENT-01 (local help mode) |
| Acceptance criteria | Same query returns same ranked ids offline and online; FA normalisation (ی/ي, ک/ك, ZWNJ) equivalent; no record references a non-existent route/anchor (catalogue CI check) |

#### `help.get_article` — NEW, Phase 04

| Field | Specification |
|---|---|
| Purpose | Return one help record rendered from data (steps, prerequisites, related routes). |
| Request | `{help_id, locale?}` |
| Result | `{help_id, version, title, body_blocks[], prerequisites[{kind, id, satisfied}], routes[{route_id, params_schema, label_key}], anchors[]}` |
| Execution location | Local |
| Required module / version | Core help index / module help records |
| Effect | Read |
| Authorisation / approval | none |
| Availability discovery | Ready when record exists in installed index |
| Job / cancel / retry | Synchronous |
| Errors / artifacts | unknown_help_id |
| Manual UI equivalent | Open help article |
| Acceptance criteria | Prerequisite satisfaction computed from live state, not text; FA renders RTL with correct bidi for Latin tokens |

#### `help.explain_screen` — NEW, Phase 04

| Field | Specification |
|---|---|
| Purpose | Explain the current screen: purpose, primary workflow, available actions and their current states. |
| Request | `{} (surface taken from host: route id, params, selection kinds)` |
| Result | `{route_id, help_id, purpose, actions:[{anchor, label_key, state, reason_code?}], next_steps[help_id]}` |
| Execution location | Local |
| Required module / version | Core + module help for that route |
| Effect | Read |
| Authorisation / approval | none |
| Availability discovery | Ready for every route in NAVIGATION_ROUTING (46 screens, 11 overlays); NOT_IMPLEMENTED routes explained as such |
| Job / cancel / retry | Synchronous |
| Errors / artifacts | route_without_help → generic route record + CI failure in catalogue check |
| Manual UI equivalent | 'What is this screen?' help entry |
| Acceptance criteria | For every AVAILABLE route a record exists in EN and FA; listed actions equal the route's registered anchors; disabled actions carry reason codes |

#### `help.explain_unavailable` — NEW, Phase 04

| Field | Specification |
|---|---|
| Purpose | Explain why a capability, action or route is unavailable and the correct remedy. |
| Request | `{target: {op}&#124;{route_id}&#124;{anchor}}` |
| Result | `{state, reason_code, explanation_help_id, remedy:{kind: install&#124;update&#124;sign_in&#124;reconnect&#124;consent&#124;wait&#124;not_in_version&#124;policy, route_id?, overlay?}}` |
| Execution location | Local (deterministic explainer over bbf_caps + router + auth/sync + policy) |
| Required module / version | Core |
| Effect | Read |
| Authorisation / approval | none |
| Availability discovery | Always |
| Job / cancel / retry | Synchronous |
| Errors / artifacts | unknown_target |
| Manual UI equivalent | OV-07 Capability Unavailable / Reconnect; OV-05 Missing Pack |
| Acceptance criteria | Each bbf_cap_state and each route state maps to exactly one reason code and help record; never suggests a download for NOT_IMPLEMENTED; GPU shown as not admitted |

#### `help.next_step` — NEW, Phase 04

| Field | Specification |
|---|---|
| Purpose | Suggest the correct next step from setup state and current context. |
| Request | `{goal?: help_task_id}` |
| Result | `{steps:[{help_id, state: done&#124;todo&#124;blocked, route_id?, reason_code?}]}` |
| Execution location | Local |
| Required module / version | Core onboarding graph + module task records |
| Effect | Read |
| Authorisation / approval | none |
| Availability discovery | Always |
| Job / cancel / retry | Synchronous |
| Errors / artifacts | unknown_goal |
| Manual UI equivalent | HOME-01 empty-workspace checklist; AUTH-04 onboarding |
| Acceptance criteria | Checklist state derives from real facts (workspace exists, brand profile rev>0, package installed) not from conversation |

#### `onboarding.get_checklist` — NEW, Phase 04

| Field | Specification |
|---|---|
| Purpose | Return the first-run setup checklist for the open workspace. |
| Request | `{}` |
| Result | `{items:[{task_id, title_key, state, route_id, help_id}]}` |
| Execution location | Local |
| Required module / version | Core |
| Effect | Read |
| Authorisation / approval | none |
| Availability discovery | Always |
| Job / cancel / retry | Synchronous |
| Errors / artifacts | — |
| Manual UI equivalent | HOME-01 onboarding checklist / AUTH-04 |
| Acceptance criteria | Matches HOME-01 checklist exactly (single data source) |

#### `ui.start_walkthrough` — NEW, Phase 04

| Field | Specification |
|---|---|
| Purpose | Offer and run a user-controlled guided walkthrough (highlight anchors step by step). |
| Request | `{walkthrough_id}` |
| Result | `{started: bool, steps: n}` |
| Execution location | Local (UI) |
| Required module / version | Core + module walkthrough records |
| Effect | Navigate (user-visible, no data change) |
| Authorisation / approval | User starts it explicitly (button on the card); Esc/Exit at any step |
| Availability discovery | Ready when every step's route is AVAILABLE and anchors registered; otherwise explain_unavailable |
| Job / cancel / retry | UI state machine; no job |
| Errors / artifacts | anchor_missing → walkthrough stops at that step and says so |
| Manual UI equivalent | Help article steps (same data) |
| Acceptance criteria | No synthetic input; user performs every action; keyboard Next/Back/Exit; screen reader announces step; RTL mirrored |

### Navigation and context inspection

#### `ui.navigate` — NEW, Phase 04

| Field | Specification |
|---|---|
| Purpose | Open an authorised product surface with intent (route + params + optional focus anchor or prefilled non-committing state). |
| Request | `{route_id, params?: {id?: RevisionRef&#124;uuid, rev?, scene?, panel?}, focus_anchor?, intent?: {kind: open&#124;review&#124;prefill, prefill_ref?}}` |
| Result | `{navigated: bool, route_id, reason_code?}` |
| Execution location | Local (router) |
| Required module / version | Core router |
| Effect | Navigate (user-visible, no data change) |
| Authorisation / approval | Route must be AVAILABLE and the user authorised for the target entity's brand; Agent-originated navigation requires a user click on the card (no surprise navigation) unless the user's own message asked to open it |
| Availability discovery | Router state (AVAILABLE vs NOT_IMPLEMENTED) + entity existence in open scope |
| Job / cancel / retry | Synchronous |
| Errors / artifacts | route_not_available &#124; not_found &#124; scope_mismatch &#124; unsaved_changes (asks user) |
| Manual UI equivalent | Sidebar / links on the target route |
| Acceptance criteria | Router rejects unknown/NOT_IMPLEMENTED ids; params validated by bb_router_match; unsaved edits trigger the normal guard; history/back works |

#### `context.get_surface` — NEW, Phase 04

| Field | Specification |
|---|---|
| Purpose | Describe what the user is looking at (route, selection, open revision refs) for scoped grounding. |
| Request | `{}` |
| Result | `{route_id, module, selection:[RevisionRef], open:[RevisionRef], locale, direction}` |
| Execution location | Local; summary attached to SendMessage.context.surface |
| Required module / version | Core |
| Effect | Read |
| Authorisation / approval | Only refs in the open scope; no content bodies |
| Availability discovery | Always |
| Job / cancel / retry | Synchronous |
| Errors / artifacts | — |
| Manual UI equivalent | — |
| Acceptance criteria | Never includes paths or other-brand ids; switching workspace changes it immediately |

#### `capability.list` — NEW, Phase 04

| Field | Specification |
|---|---|
| Purpose | List admitted operations and their live state for the current context. |
| Request | `{domain?}` |
| Result | `{catalogue_version, ops:[{op, op_version, state, reason_code?, requires[]}]}` |
| Execution location | Local; snapshot attached to SendMessage |
| Required module / version | Core catalogue |
| Effect | Read |
| Authorisation / approval | none |
| Availability discovery | Always |
| Job / cancel / retry | Synchronous |
| Errors / artifacts | — |
| Manual UI equivalent | SET-02 Packages; OV-05 |
| Acceptance criteria | Equals bbf_caps + policy at that instant; inactive ops never reported ready (AG-BRIDGE-06) |

#### `job.list` — NEW, Phase 04

| Field | Specification |
|---|---|
| Purpose | Report Agent-initiated and other local jobs with state and progress. |
| Request | `{owner?: 'agent'&#124;module_id}` |
| Result | `{jobs:[{job_id, title_key, state, fraction, stage, result_code?}]}` |
| Execution location | Local (bbf_jobs_list) |
| Required module / version | Core |
| Effect | Read |
| Authorisation / approval | none |
| Availability discovery | Always |
| Job / cancel / retry | Synchronous |
| Errors / artifacts | — |
| Manual UI equivalent | OV-03 Job Center |
| Acceptance criteria | Same rows as OV-03 |

#### `job.cancel` — NEW, Phase 04

| Field | Specification |
|---|---|
| Purpose | Cancel an Agent-initiated local job when the user asks in the conversation. |
| Request | `{action_id}` |
| Result | `{requested: bool, state}` |
| Execution location | Local (bbf_jobs_cancel_id) |
| Required module / version | Core |
| Effect | Control (cancel own Agent job; no data change) |
| Authorisation / approval | Only jobs of the same action/scope; the model cannot cancel unrelated jobs |
| Availability discovery | Job queued/running |
| Job / cancel / retry | Idempotent request |
| Errors / artifacts | not_found &#124; already_done |
| Manual UI equivalent | OV-03 Cancel; card Cancel |
| Acceptance criteria | Queued job never runs; running job ends cancelled with no committed revision |

#### `content.get` — NEW, Phase 04

| Field | Specification |
|---|---|
| Purpose | Read one content item/plan/brief/document/calendar entry at its current revision. |
| Request | `{kind, id}` |
| Result | `{ref: RevisionRef, data (bounded), stage}` |
| Execution location | Server (entity_heads) |
| Required module / version | — |
| Effect | Read |
| Authorisation / approval | Run owner 'read' action; same brand |
| Availability discovery | Always when online |
| Job / cancel / retry | Fenced tx; no job |
| Errors / artifacts | target_not_found (other brand == absent) |
| Manual UI equivalent | PLAN-04 work/content/:id |
| Acceptance criteria | Other-brand id indistinguishable from absent |

### Brand and approved memory

#### `brand.get_profile` — EXISTING (#42), Phase 04

| Field | Specification |
|---|---|
| Purpose | Read the active brand profile. |
| Request | `{}` |
| Result | `{status, profile, rev}` |
| Execution location | Server |
| Required module / version | — |
| Effect | Read |
| Authorisation / approval | 'read' |
| Availability discovery | Online |
| Job / cancel / retry | Fenced tx |
| Errors / artifacts | forbidden |
| Manual UI equivalent | BRAND-01 |
| Acceptance criteria | Existing QA #45 |

#### `memory.search` — EXISTING (#42), Phase 04

| Field | Specification |
|---|---|
| Purpose | Retrieve approved brand facts. |
| Request | `{query, limit}` |
| Result | `{facts:[{id, category, text}]}` |
| Execution location | Server |
| Required module / version | — |
| Effect | Read |
| Authorisation / approval | 'read' |
| Availability discovery | Online |
| Job / cancel / retry | Fenced tx |
| Errors / artifacts | — |
| Manual UI equivalent | BRAND-03 |
| Acceptance criteria | Deleted/disabled/other-brand facts never returned (QA #45) |

#### `memory.propose_fact` — EXISTING (#42), Phase 04

| Field | Specification |
|---|---|
| Purpose | Propose a fact inferred from the conversation (stays proposed). |
| Request | `{category, text}` |
| Result | `{status:'proposed', fact_id}` |
| Execution location | Server |
| Required module / version | — |
| Effect | Draft (new internal object, no change to approved content) |
| Authorisation / approval | 'agent_use'; modes auto/plan |
| Availability discovery | Online |
| Job / cancel / retry | Fenced tx |
| Errors / artifacts | invalid_input |
| Manual UI equivalent | BRAND-03 add fact |
| Acceptance criteria | Not retrievable until a user approves (BRAND-03) |

#### `brand.propose_profile_changes` — NEW, Phase 04

| Field | Specification |
|---|---|
| Purpose | Propose edits to the brand profile through the existing proposal path. |
| Request | `{summary, changes: brand_profile data (domain.v1 schema)}` |
| Result | `{status:'pending_approval', proposal_id}` |
| Execution location | Server (proposals.create, kind brand_profile) |
| Required module / version | — |
| Effect | Mutation via proposal (applied only by user decision, revision/digest bound) |
| Authorisation / approval | 'write'; approval by a role holding 'approve' (BRAND-04 who approves) |
| Availability discovery | Online |
| Job / cancel / retry | Fenced tx |
| Errors / artifacts | invalid_entity_data &#124; target_not_found |
| Manual UI equivalent | BRAND-01 edit + OV-04 |
| Acceptance criteria | Stale profile revision → proposal 'stale', nothing changes |

### Content, script, plan and calendar

#### `content.search` — EXISTING (#42), Phase 04

| Field | Specification |
|---|---|
| Purpose | Search this brand's content titles. |
| Request | `{query, limit}` |
| Result | `{items:[RevisionRef+title+stage]}` |
| Execution location | Server |
| Required module / version | — |
| Effect | Read |
| Authorisation / approval | 'read' |
| Availability discovery | Online |
| Job / cancel / retry | Fenced tx |
| Errors / artifacts | — |
| Manual UI equivalent | PLAN-01 / OV-02 search |
| Acceptance criteria | QA #45 |

#### `artifact.create` — EXISTING (#42), Phase 04

| Field | Specification |
|---|---|
| Purpose | Create a typed artifact (content_plan, script, shot_list, calendar_proposal, generated_file) with optional MD/JSON/CSV export. |
| Request | `{kind, title, data, export_format?}` |
| Result | `{artifact_id, revision}` |
| Execution location | Server |
| Required module / version | — |
| Effect | Draft (new internal object, no change to approved content) |
| Authorisation / approval | 'agent_use'; auto/plan |
| Availability discovery | Online |
| Job / cancel / retry | Fenced tx; ≤256 KiB |
| Errors / artifacts | artifact_too_large &#124; invalid_input |
| Manual UI equivalent | PLAN-04 / DIR-01 manual authoring |
| Acceptance criteria | Artifact inputs list exact RevisionRefs used; downloadable via download intent with size+SHA-256 |

#### `content.propose_changes` — EXISTING (#42), Phase 04

| Field | Specification |
|---|---|
| Purpose | Propose create/update of content items, plans, briefs, calendar entries, documents. |
| Request | `{summary, ops[1..20]}` |
| Result | `{status:'pending_approval', proposal_id}` |
| Execution location | Server |
| Required module / version | — |
| Effect | Mutation via proposal (applied only by user decision, revision/digest bound) |
| Authorisation / approval | 'write'; approval 'approve'; OV-04 diff |
| Availability discovery | Online |
| Job / cancel / retry | Fenced tx; approval consumes digest once |
| Errors / artifacts | invalid_entity_data &#124; target_not_found &#124; stale on decision |
| Manual UI equivalent | PLAN-03 review diff; PLAN-04 edit |
| Acceptance criteria | Approve applies atomically iff all targets at base_rev/sha; subset approval via op_indexes |

#### `proposal.revert` — EXISTING (#42), Phase 04

| Field | Specification |
|---|---|
| Purpose | Propose undo of an applied internal proposal. |
| Request | `{proposal_id}` |
| Result | `{status:'pending_approval', proposal_id}` |
| Execution location | Server |
| Required module / version | — |
| Effect | Mutation via proposal (applied only by user decision, revision/digest bound) |
| Authorisation / approval | 'write' |
| Availability discovery | Online |
| Job / cancel / retry | Fenced tx |
| Errors / artifacts | not_revertible |
| Manual UI equivalent | OV-04 Undo (CP-K6 would add a direct route) |
| Acceptance criteria | Never offered for external effects |

#### `calendar.find_conflicts` — NEW, Phase 04

| Field | Specification |
|---|---|
| Purpose | Check proposed dates against blocked dates, crew availability and existing entries. |
| Request | `{entries:[{date, kind, duration_min?}] ≤50}` |
| Result | `{conflicts:[{index, reason_code, with: RevisionRef?}]}` |
| Execution location | Server |
| Required module / version | — |
| Effect | Read |
| Authorisation / approval | 'read' |
| Availability discovery | Online |
| Job / cancel / retry | Fenced tx |
| Errors / artifacts | invalid_input |
| Manual UI equivalent | PLAN-02 / PLAN-03 conflict markers |
| Acceptance criteria | Same conflicts as PLAN-03 diff view for identical input |

#### `discovery.search` — EXISTING (#42), Phase 04

| Field | Specification |
|---|---|
| Purpose | Platform discovery (returns 'unavailable' + manual alternative while G01 is open). |
| Request | `{query}` |
| Result | `{status:'unavailable', reason, alternative}` |
| Execution location | Server |
| Required module / version | — |
| Effect | Read |
| Authorisation / approval | 'read' |
| Availability discovery | Unavailable (G01) |
| Job / cancel / retry | — |
| Errors / artifacts | — |
| Manual UI equivalent | DISC-01 manual references |
| Acceptance criteria | Never fabricates results |

#### `discovery.add_reference` — EXISTING (#42), Phase 04

| Field | Specification |
|---|---|
| Purpose | Record a user-supplied URL as a citation (not fetched). |
| Request | `{url, title}` |
| Result | `{status}` |
| Execution location | Server |
| Required module / version | — |
| Effect | Read |
| Authorisation / approval | 'read'; URL must appear in the user's message |
| Availability discovery | Online |
| Job / cancel / retry | — |
| Errors / artifacts | url_not_supplied_by_user |
| Manual UI equivalent | DISC-02 save reference |
| Acceptance criteria | QA #45 |

### Director scene and shot proposals

#### `director.propose_scene` — NEW, Phase 05

| Field | Specification |
|---|---|
| Purpose | Draft an editable scene document (cameras, actors, layout, lights within the scene schema) and shot list from an approved script, brand equipment and selected location. |
| Request | `{script: RevisionRef, location?: RevisionRef, equipment?: [RevisionRef], duration_s?: 5..600}` |
| Result | `{artifact_id (kind shot_list + scene draft), scene_schema_version, assumptions[], uncertainty[]}` |
| Execution location | Server (generation) → draft artifact; no scene entity mutation |
| Required module / version | Scene schema of director@1 (bb.director ≥0.5.2 schema version) — schema only, no engine |
| Effect | Draft (new internal object, no change to approved content) |
| Authorisation / approval | 'agent_use'; location photos only if consent recorded for that location (DIR-02) |
| Availability discovery | Online + scene schema published (IR-01..IR-11) |
| Job / cancel / retry | Fenced tx |
| Errors / artifacts | script_not_approved &#124; schema_unsupported_feature |
| Manual UI equivalent | DIR-01 → DIR-03 manual scene creation |
| Acceptance criteria | Output validates against the scene schema; every parameter is one the schema supports; provenance lists script rev |

#### `director.validate_scene` — NEW, Phase 05

| Field | Specification |
|---|---|
| Purpose | Validate a scene draft with the real Director engine. |
| Request | `{scene: RevisionRef&#124;artifact ref}` |
| Result | `{valid: bool, issues:[{path, code, severity}]}` |
| Execution location | Local |
| Required module / version | director@1 — bb.director 0.5.2 CPU (candidate #49) via CR-002 |
| Effect | Read |
| Authorisation / approval | none beyond scope |
| Availability discovery | catalogue: director@1 READY |
| Job / cancel / retry | Job (short), cancellable; retry allowed (pure) |
| Errors / artifacts | engine_not_ready &#124; asset_pack_missing |
| Manual UI equivalent | DIR-03 validation panel |
| Acceptance criteria | Same result as DIR-03 manual validate for the same revision |

#### `director.render_preview` — NEW, Phase 05

| Field | Specification |
|---|---|
| Purpose | Render a CPU still/preview of a scene or shot. |
| Request | `{scene: RevisionRef, shot_id?, size: preset}` |
| Result | `{preview: local opaque ref (disposable), width, height}` |
| Execution location | Local |
| Required module / version | director@1 CPU + bb.materials.core / bb.assets.* 1.0.1 packs; GPU not admitted |
| Effect | Local compute (job; new draft revision/asset) |
| Authorisation / approval | Disposable preview: no confirmation |
| Availability discovery | director@1 READY + required packs verified |
| Job / cancel / retry | Job; cancel; retry allowed |
| Errors / artifacts | pack_missing → OV-05 &#124; gpu_not_admitted |
| Manual UI equivalent | DIR-03 Preview / DIR-04 Set still |
| Acceptance criteria | Byte-identical to manual preview for same rev/packs; preview not uploaded |

#### `director.save_scene_draft` — NEW, Phase 05

| Field | Specification |
|---|---|
| Purpose | Save a validated scene draft as a new draft scene revision in the content project. |
| Request | `{draft: artifact ref, content: RevisionRef}` |
| Result | `{scene: RevisionRef}` |
| Execution location | Local (storage) — syncs normally |
| Required module / version | director@1 schema |
| Effect | Draft (new internal object, no change to approved content) |
| Authorisation / approval | Creates a new scene only; never modifies an accepted scene |
| Availability discovery | content project open in scope |
| Job / cancel / retry | Short job |
| Errors / artifacts | validation_failed &#124; stale_content |
| Manual UI equivalent | DIR-03 Save |
| Acceptance criteria | New revision opens in DIR-03 at that rev |

#### `director.propose_scene_changes` — NEW, Phase 05

| Field | Specification |
|---|---|
| Purpose | Propose changes to an existing (possibly approved) scene revision. |
| Request | `{scene: RevisionRef, ops[]}` |
| Result | `{proposal_id}` |
| Execution location | Server proposal (scene entity) or local draft + OV-04 (OD-AB-07) |
| Required module / version | director@1 schema |
| Effect | Mutation via proposal (applied only by user decision, revision/digest bound) |
| Authorisation / approval | Approval tied to scene rev/digest |
| Availability discovery | Online for server proposals |
| Job / cancel / retry | — |
| Errors / artifacts | stale |
| Manual UI equivalent | DIR-03 edit + OV-04 scene revision approval |
| Acceptance criteria | No scene mutation before approval (AG-BRIDGE-02) |

#### `director.export_shot_list` — NEW, Phase 05

| Field | Specification |
|---|---|
| Purpose | Export the shot list of a scene revision. |
| Request | `{scene: RevisionRef, format}` |
| Result | `{output: asset ref}` |
| Execution location | Local |
| Required module / version | director@1 |
| Effect | Local export (new user-chosen file) |
| Authorisation / approval | Explicit user request; save dialog |
| Availability discovery | director@1 READY |
| Job / cancel / retry | Job |
| Errors / artifacts | — |
| Manual UI equivalent | DIR-04 Export |
| Acceptance criteria | Output identity records scene rev |

### Media and ASR

#### `media.list_assets` — NEW, Phase 06

| Field | Specification |
|---|---|
| Purpose | List media assets in the open workspace for selection. |
| Request | `{kind?: video&#124;audio, limit}` |
| Result | `{assets:[{ref: RevisionRef, title, duration_ms?, status: ok&#124;missing}]}` |
| Execution location | Local (storage assets) |
| Required module / version | Core storage |
| Effect | Read |
| Authorisation / approval | Scope only; no paths |
| Availability discovery | Always (local) |
| Job / cancel / retry | Synchronous |
| Errors / artifacts | — |
| Manual UI equivalent | MEDIA-01 |
| Acceptance criteria | No path or folder names exposed |

#### `media.probe` — NEW, Phase 06

| Field | Specification |
|---|---|
| Purpose | Probe a local asset (duration, streams, audio presence). |
| Request | `{asset: RevisionRef}` |
| Result | `{duration_ms, has_audio, video:{w,h,fps}?, audio:{rate, channels}?}` |
| Execution location | Local |
| Required module / version | media@1 — module.media 1.0.2 + runtime.ffmpeg-min 8.1.4-bb.3 (#39) |
| Effect | Read |
| Authorisation / approval | Scope |
| Availability discovery | media@1 READY |
| Job / cancel / retry | Short job; cancel |
| Errors / artifacts | asset_missing → OV-06 relink &#124; unsupported_format |
| Manual UI equivalent | MEDIA-02 details |
| Acceptance criteria | Same as MEDIA-02 |

#### `asr.list_models` — NEW, Phase 06

| Field | Specification |
|---|---|
| Purpose | List installed ASR models and which are verified. |
| Request | `{}` |
| Result | `{models:[{model_id, version, languages, state}]}` |
| Execution location | Local |
| Required module / version | asr@1 — module.asr 1.0.1 (#46) |
| Effect | Read |
| Authorisation / approval | — |
| Availability discovery | asr@1 INSTALLED+ |
| Job / cancel / retry | Synchronous |
| Errors / artifacts | — |
| Manual UI equivalent | OV-10 model selection |
| Acceptance criteria | Matches OV-10 |

#### `asr.transcribe` — NEW, Phase 06

| Field | Specification |
|---|---|
| Purpose | Transcribe a requested asset/range locally into a canonical transcript revision. |
| Request | `{asset: RevisionRef, range?: {start_ms, end_ms}, language: 'fa'&#124;'en', model_id?}` |
| Result | `{transcript: RevisionRef, words, duration_ms}` |
| Execution location | Local (Media → PCM adapter #53 → ASR) |
| Required module / version | media@1 1.0.2 + asr@1 1.0.1 + model package |
| Effect | Local compute (job; new draft revision/asset) |
| Authorisation / approval | Mode auto; user request names the asset; no egress |
| Availability discovery | media@1 + asr@1 READY and a verified model |
| Job / cancel / retry | Job with stages decode/transcribe; cancel ≤250 ms between pulls; retry = new attempt |
| Errors / artifacts | model_missing → OV-05/OV-10 &#124; asset_missing &#124; cancelled &#124; timed_out |
| Manual UI equivalent | OV-10 Transcription Setup → SUB-02 |
| Acceptance criteria | Canonical transcript identity per #53/#56; original media untouched; nothing uploaded |

### Semantic recommendations through Subtitle

#### `subtitle.suggest_emphasis` — NEW, Phase 06

| Field | Specification |
|---|---|
| Purpose | Suggest per-word emphasis and cue/style choices using the semantic engine (Rules default) behind the subtitle module. |
| Request | `{subtitle: RevisionRef, scope?: cue range, intensity?: low&#124;normal&#124;high}` |
| Result | `{suggestion_set: local draft ref, emphasised_words, skipped_locked}` |
| Execution location | Local |
| Required module / version | subtitle@1 (#51) + semantic engine (#52, Rules default; optional model runtime gated) |
| Effect | Draft (new internal object, no change to approved content) |
| Authorisation / approval | Draft suggestions; applying to an accepted revision needs OV-04 |
| Availability discovery | subtitle@1 READY; optional model state reported separately |
| Job / cancel / retry | Job; cancel; retry |
| Errors / artifacts | no_transcript &#124; model_runtime_not_admitted (falls back to Rules, stated) |
| Manual UI equivalent | SUB-02 emphasis tools |
| Acceptance criteria | Never changes spoken words or timings; manual word locks respected (BB-SUB-013) |

### Subtitle editing, templates, preview and export

#### `subtitle.draft_from_media` — NEW, Phase 06

| Field | Specification |
|---|---|
| Purpose | Workflow op: probe → transcribe → semantic suggestions → compose with brand/template style → first preview, as one new subtitle project draft. |
| Request | `{asset: RevisionRef, range?, language, template?: template ref, style?: 'brand_default'}` |
| Result | `{subtitle: RevisionRef, transcript: RevisionRef, preview: local ref, cues, words}` |
| Execution location | Local (bounded chain of jobs) |
| Required module / version | media@1 1.0.2, asr@1 1.0.1, subtitle@1, semantic (Rules), template pack(s) |
| Effect | Local compute (job; new draft revision/asset) |
| Authorisation / approval | Mode auto; creates a new project (draft) — no confirmation beyond the request; consent never needed (no egress) |
| Availability discovery | All listed READY |
| Job / cancel / retry | One ledger action; staged progress; cancel at any stage removes uncommitted outputs; committed intermediate (transcript) kept and reported |
| Errors / artifacts | first failing stage code + manual continuation route |
| Manual UI equivalent | OV-06 import → OV-10 → SUB-02 |
| Acceptance criteria | AG-BRIDGE-03 chain on actual product; outputs open in SUB-02 at exact rev |

#### `subtitle.compose` — NEW, Phase 06

| Field | Specification |
|---|---|
| Purpose | (Re)compose cues from a transcript with a template/style. |
| Request | `{transcript: RevisionRef, template?: ref, base?: RevisionRef}` |
| Result | `{subtitle: RevisionRef}` |
| Execution location | Local |
| Required module / version | subtitle@1 |
| Effect | Draft (new internal object, no change to approved content) |
| Authorisation / approval | New revision of a draft project; for accepted projects → proposal |
| Availability discovery | subtitle@1 READY |
| Job / cancel / retry | Job |
| Errors / artifacts | template_missing |
| Manual UI equivalent | SUB-02 recompose |
| Acceptance criteria | Same compositor as manual |

#### `subtitle.propose_edits` — NEW, Phase 06

| Field | Specification |
|---|---|
| Purpose | Propose text/timing/style edits to a subtitle revision (corrections, line breaks, emphasis). |
| Request | `{subtitle: RevisionRef, ops[] (typed: set_text_correction, split, merge, set_style, set_emphasis)}` |
| Result | `{draft: RevisionRef, diff_ref}` |
| Execution location | Local draft + OV-04 |
| Required module / version | subtitle@1 |
| Effect | Mutation via proposal (applied only by user decision, revision/digest bound) |
| Authorisation / approval | Accepted revision: approval bound to rev/sha + diff digest; locked words untouchable |
| Availability discovery | subtitle@1 READY |
| Job / cancel / retry | Short job |
| Errors / artifacts | stale &#124; word_locked |
| Manual UI equivalent | SUB-02 editing |
| Acceptance criteria | Diff shows every change; approve commits new rev; reject leaves accepted rev unchanged |

#### `template.list` — NEW, Phase 06

| Field | Specification |
|---|---|
| Purpose | List installed, verified subtitle templates and brand presets. |
| Request | `{}` |
| Result | `{templates:[{template_id, version, state}]}` |
| Execution location | Local |
| Required module / version | Template packages (verified) |
| Effect | Read |
| Authorisation / approval | — |
| Availability discovery | Always |
| Job / cancel / retry | Synchronous |
| Errors / artifacts | — |
| Manual UI equivalent | SUB-03 / template drawer |
| Acceptance criteria | Only verified packs listed; uninstalled shown as installable via OV-05 (no auto-install) |

#### `template.apply` — NEW, Phase 06

| Field | Specification |
|---|---|
| Purpose | Apply a template to a subtitle project as a new draft revision. |
| Request | `{subtitle: RevisionRef, template_id, version}` |
| Result | `{subtitle: RevisionRef}` |
| Execution location | Local |
| Required module / version | subtitle@1 + template pack |
| Effect | Draft (new internal object, no change to approved content) |
| Authorisation / approval | Draft; accepted → proposal |
| Availability discovery | Template verified |
| Job / cancel / retry | Job |
| Errors / artifacts | template_missing |
| Manual UI equivalent | SUB-02 template drawer Apply |
| Acceptance criteria | Template identity recorded in revision |

#### `subtitle.render_preview` — NEW, Phase 06

| Field | Specification |
|---|---|
| Purpose | Render a disposable preview (frames/clip) with the shared compositor. |
| Request | `{subtitle: RevisionRef, at_ms &#124; range}` |
| Result | `{preview: local ref}` |
| Execution location | Local |
| Required module / version | subtitle@1 (shared compositor) |
| Effect | Local compute (job; new draft revision/asset) |
| Authorisation / approval | Disposable: no confirmation |
| Availability discovery | subtitle@1 READY |
| Job / cancel / retry | Job; cancel |
| Errors / artifacts | asset_missing |
| Manual UI equivalent | SUB-02 preview |
| Acceptance criteria | Pixel-identical to SUB-02 preview |

#### `subtitle.export` — NEW, Phase 06

| Field | Specification |
|---|---|
| Purpose | Export subtitles as SRT/ASS/VTT. |
| Request | `{subtitle: RevisionRef, format: srt&#124;ass&#124;vtt, display_name?}` |
| Result | `{output: asset ref, sha256, size}` |
| Execution location | Local |
| Required module / version | subtitle@1 (export_srt/ass/vtt) |
| Effect | Local export (new user-chosen file) |
| Authorisation / approval | Explicit user request + native save dialog; no overwrite |
| Availability discovery | subtitle@1 READY |
| Job / cancel / retry | Job |
| Errors / artifacts | cancelled_by_user |
| Manual UI equivalent | SUB-04 export |
| Acceptance criteria | Exact rev recorded; file hash shown |

#### `render.export` — NEW, Phase 06

| Field | Specification |
|---|---|
| Purpose | Final burned-in video export with chosen settings. |
| Request | `{subtitle: RevisionRef, media: RevisionRef, preset}` |
| Result | `{output: asset ref, sha256, duration_ms}` |
| Execution location | Local |
| Required module / version | render@1 (subtitle compositor + media) |
| Effect | Local export (new user-chosen file) |
| Authorisation / approval | Explicit user request + confirmation of settings and destination |
| Availability discovery | render@1 READY |
| Job / cancel / retry | Long job; progress; cancel cleans temp; retry = new attempt |
| Errors / artifacts | disk_full &#124; cancelled &#124; timed_out |
| Manual UI equivalent | SUB-04 export |
| Acceptance criteria | Original media preserved; output identity = media+transcript+template revs |

### Admitted publishing and inbox operations

#### `publish.check_readiness` — NEW, Phase 07

| Field | Specification |
|---|---|
| Purpose | Report publication readiness and eligibility for a content item. |
| Request | `{content: RevisionRef}` |
| Result | `{ready: bool, blockers:[reason_code], account_state}` |
| Execution location | Server |
| Required module / version | Phase 07 provider integration |
| Effect | Read |
| Authorisation / approval | 'read' |
| Availability discovery | Phase 07 admitted |
| Job / cancel / retry | — |
| Errors / artifacts | provider_ineligible |
| Manual UI equivalent | OV-11 readiness |
| Acceptance criteria | Same blockers as OV-11 |

#### `publish.prepare_draft` — NEW, Phase 07

| Field | Specification |
|---|---|
| Purpose | Prepare a publication draft (caption, media link, schedule time) — no send. |
| Request | `{content: RevisionRef, export: RevisionRef, caption, scheduled_at?}` |
| Result | `{draft: RevisionRef}` |
| Execution location | Server |
| Required module / version | Phase 07 |
| Effect | Draft (new internal object, no change to approved content) |
| Authorisation / approval | 'write' |
| Availability discovery | Phase 07 admitted |
| Job / cancel / retry | Fenced tx |
| Errors / artifacts | — |
| Manual UI equivalent | SOC-03 composer |
| Acceptance criteria | Nothing sent; draft visible in SOC-02 |

#### `publish.request_schedule` — NEW, Phase 07

| Field | Specification |
|---|---|
| Purpose | Create a pending proposal to schedule/publish a prepared draft. |
| Request | `{draft: RevisionRef}` |
| Result | `{proposal_id}` |
| Execution location | Server |
| Required module / version | Phase 07 |
| Effect | Mutation via proposal (applied only by user decision, revision/digest bound) |
| Authorisation / approval | Explicit approval (OV-04) by 'publish' role; the send itself is executed by the publishing service, never by the model; no undo claimed |
| Availability discovery | Phase 07 admitted |
| Job / cancel / retry | Publishing service job with unknown-outcome reconciliation (CP-K7) |
| Errors / artifacts | unknown → OV-11 |
| Manual UI equivalent | SOC-03 Schedule |
| Acceptance criteria | instagram.publish remains not model-callable |

#### `inbox.summarize` — NEW, Phase 07

| Field | Specification |
|---|---|
| Purpose | Summarise inbox threads for the user. |
| Request | `{filter}` |
| Result | `{artifact_id}` |
| Execution location | Server |
| Required module / version | Phase 07 |
| Effect | Draft (new internal object, no change to approved content) |
| Authorisation / approval | 'read' |
| Availability discovery | Phase 07 admitted |
| Job / cancel / retry | — |
| Errors / artifacts | — |
| Manual UI equivalent | INBOX-01 |
| Acceptance criteria | No sends |

#### `inbox.draft_reply` — NEW, Phase 07

| Field | Specification |
|---|---|
| Purpose | Draft a reply for the user to review and send manually or via approval. |
| Request | `{thread_id, intent}` |
| Result | `{draft}` |
| Execution location | Server |
| Required module / version | Phase 07 |
| Effect | Draft (new internal object, no change to approved content) |
| Authorisation / approval | 'write'; sending = existing instagram.send_message (not model-callable) after approval |
| Availability discovery | Phase 07 admitted |
| Job / cancel / retry | — |
| Errors / artifacts | — |
| Manual UI equivalent | INBOX-01 reply |
| Acceptance criteria | Never sent without explicit approval |

### Analytics and adaptive planning

#### `analytics.get_metrics` — NEW, Phase 08

| Field | Specification |
|---|---|
| Purpose | Read available metrics for content/time range; missing vs zero explicit. |
| Request | `{content?: RevisionRef, range}` |
| Result | `{metrics[], missing[], as_of}` |
| Execution location | Server |
| Required module / version | Phase 08 |
| Effect | Read |
| Authorisation / approval | 'read' |
| Availability discovery | Phase 08 admitted |
| Job / cancel / retry | — |
| Errors / artifacts | no_data |
| Manual UI equivalent | ANL-01/02 |
| Acceptance criteria | Missing data never shown as zero |

#### `analytics.summarize` — NEW, Phase 08

| Field | Specification |
|---|---|
| Purpose | Create an analytics_summary artifact grounded in returned metrics. |
| Request | `{range}` |
| Result | `{artifact_id}` |
| Execution location | Server |
| Required module / version | Phase 08 |
| Effect | Draft (new internal object, no change to approved content) |
| Authorisation / approval | 'agent_use' |
| Availability discovery | Phase 08 |
| Job / cancel / retry | — |
| Errors / artifacts | — |
| Manual UI equivalent | ANL-03 review |
| Acceptance criteria | Every figure traceable to metric rows |

#### `plan.propose_adaptive` — NEW, Phase 08

| Field | Specification |
|---|---|
| Purpose | Propose plan/calendar changes from evidence. |
| Request | `{evidence: artifact ref, period}` |
| Result | `{proposal_id}` |
| Execution location | Server (content.propose_changes path) |
| Required module / version | Phase 08 |
| Effect | Mutation via proposal (applied only by user decision, revision/digest bound) |
| Authorisation / approval | Approval OV-04 |
| Availability discovery | Phase 08 |
| Job / cancel / retry | — |
| Errors / artifacts | stale |
| Manual UI equivalent | ANL-03 → PLAN-03 |
| Acceptance criteria | Proposal, never unilateral edits |

### Packages and modules (guidance only)

#### `package.explain_requirement` — NEW, Phase 04

| Field | Specification |
|---|---|
| Purpose | Explain which package/version an operation needs, its size and what it enables. |
| Request | `{op}` |
| Result | `{packages:[{package_id, version, install_bytes, state}]}` |
| Execution location | Local |
| Required module / version | Core catalogue + package registry |
| Effect | Read |
| Authorisation / approval | — |
| Availability discovery | Always |
| Job / cancel / retry | — |
| Errors / artifacts | — |
| Manual UI equivalent | SET-02 / OV-05 |
| Acceptance criteria | install_bytes = bbf_cap_info.install_bytes |

#### `package.open_install` — NEW, Phase 04

| Field | Specification |
|---|---|
| Purpose | Open the normal OV-05 install flow for a required package (user completes it). |
| Request | `{package_id}` |
| Result | `{opened: bool}` |
| Execution location | Local (UI) |
| Required module / version | Core |
| Effect | Navigate (user-visible, no data change) |
| Authorisation / approval | Never installs; user must confirm in OV-05; download size shown |
| Availability discovery | Package NOT_INSTALLED/INCOMPATIBLE and catalogue reachable |
| Job / cancel / retry | Install is the package manager's own job, user-initiated |
| Errors / artifacts | offline → explain |
| Manual UI equivalent | SET-02 Install |
| Acceptance criteria | No download/install/update/activation without the user's OV-05 confirmation |

### Registered but not model-callable (refused)

#### `instagram.publish` — EXISTING (#42), refused, Phase 07

| Field | Specification |
|---|---|
| Purpose | External effect; registered to be refused explicitly. |
| Request | `—` |
| Result | `{status:'rejected', reason:'not_model_callable'}` |
| Execution location | Server |
| Required module / version | — |
| Effect | External effect |
| Authorisation / approval | Only via user-initiated UI with approval policy |
| Availability discovery | Never offered to the model |
| Job / cancel / retry | — |
| Errors / artifacts | not_model_callable |
| Manual UI equivalent | SOC-03 / INBOX-01 / AUTO-02 |
| Acceptance criteria | Model call → rejected record, no effect (QA #45) |

#### `instagram.delete` — EXISTING (#42), refused, Phase 07

| Field | Specification |
|---|---|
| Purpose | External effect; registered to be refused explicitly. |
| Request | `—` |
| Result | `{status:'rejected', reason:'not_model_callable'}` |
| Execution location | Server |
| Required module / version | — |
| Effect | External effect |
| Authorisation / approval | Only via user-initiated UI with approval policy |
| Availability discovery | Never offered to the model |
| Job / cancel / retry | — |
| Errors / artifacts | not_model_callable |
| Manual UI equivalent | SOC-03 / INBOX-01 / AUTO-02 |
| Acceptance criteria | Model call → rejected record, no effect (QA #45) |

#### `instagram.send_message` — EXISTING (#42), refused, Phase 07

| Field | Specification |
|---|---|
| Purpose | External effect; registered to be refused explicitly. |
| Request | `—` |
| Result | `{status:'rejected', reason:'not_model_callable'}` |
| Execution location | Server |
| Required module / version | — |
| Effect | External effect |
| Authorisation / approval | Only via user-initiated UI with approval policy |
| Availability discovery | Never offered to the model |
| Job / cancel / retry | — |
| Errors / artifacts | not_model_callable |
| Manual UI equivalent | SOC-03 / INBOX-01 / AUTO-02 |
| Acceptance criteria | Model call → rejected record, no effect (QA #45) |

#### `automation.activate` — EXISTING (#42), refused, Phase 07

| Field | Specification |
|---|---|
| Purpose | External effect; registered to be refused explicitly. |
| Request | `—` |
| Result | `{status:'rejected', reason:'not_model_callable'}` |
| Execution location | Server |
| Required module / version | — |
| Effect | External effect |
| Authorisation / approval | Only via user-initiated UI with approval policy |
| Availability discovery | Never offered to the model |
| Job / cancel / retry | — |
| Errors / artifacts | not_model_callable |
| Manual UI equivalent | SOC-03 / INBOX-01 / AUTO-02 |
| Acceptance criteria | Model call → rejected record, no effect (QA #45) |

## 5. Coverage check against the owner capability table (PR #59 §4)

| Owner row | Covered by |
|---|---|
| Product help / onboarding | help.*, onboarding.get_checklist, ui.start_walkthrough, ui.navigate |
| Brand / memory | brand.get_profile, memory.search, memory.propose_fact, brand.propose_profile_changes |
| Planning / content / board / calendar | content.search/get, artifact.create, content.propose_changes, proposal.revert, calendar.find_conflicts |
| Discovery | discovery.search (unavailable, G01), discovery.add_reference |
| Director | director.propose_scene, validate_scene, render_preview (CPU), save_scene_draft, propose_scene_changes, export_shot_list, ui.navigate DIR-03 |
| Media / ASR | media.list_assets, media.probe, asr.list_models, asr.transcribe |
| Semantic / Subtitle | subtitle.suggest_emphasis, draft_from_media, compose, propose_edits, template.list/apply, render_preview, subtitle.export |
| Render / Export | render.export |
| Publishing / inbox | publish.check_readiness, prepare_draft, request_schedule; inbox.summarize, draft_reply; sends not model-callable |
| Insights | analytics.get_metrics, analytics.summarize, plan.propose_adaptive |

## 6. Explicitly excluded

Generic `shell`, `fs.*`, `sql`, `http.fetch`, `mcp.*`, `ui.click`, `ui.type`, screen capture/OCR, timeline/clip edit,
jump-cut, B-roll, transitions, automatic package install/update/activate, raw-media upload, autonomous publish/send/
delete/automation activation, GPU Director rendering (F4/TB-012 NO-GO).
