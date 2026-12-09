# PH04-AB01 — Agent Capability Bridge: end-to-end architecture (D1)

Status: **DESIGN PROPOSAL — for owner architecture review.** Nothing here is implemented, adopted into `contracts/v1`,
or released. Every operation, block kind, endpoint and native symbol named in this package is **conceptual** unless it
is cited as existing at an exact revision. Conceptual names are not approved API declarations.

## 0. Frozen inputs

| Input | Revision | Use in this design |
|---|---|---|
| Combined foundation (PR #55, `phase03/integration-candidate`) | `d9d12f0e58016af39d41163994aaa6e20c5571d1` (tested executable `7ab4fbf`) | Composition root `bbf_app`, `bbf_api` client + network grant, storage/sync 1.4.0 (`bbf_storage_sync.h`, `bbf_rev_ref`), Job Center (`bbf_jobs.h` 1.2.0), capability states (`bbf_caps.h`), package manager/trust gate, router (`bb_router.c`) |
| Independent combined QA (PR #61) | `650bc2e1` | Foundation **GO**; Phase 03 product completeness **NO-GO** (OD-10, F-INT-02, O-OD2); Phase 04 development readiness **GO** with engine activation disabled; CR-002 separate gate |
| Owner direction (PR #59) | `17dbb79e98da891ee94eb0c5459df675eca262dc`, `docs/freeze/AGENT_CAPABILITY_BRIDGE.md` | Normative product direction; AG-BRIDGE-01..06 |
| Tracking issue | #60 | Cross-phase V1 delivery gate |
| Agent backend (PR #42) + QA (PR #45) | head `10b92318`, executable `00984768`; QA head `c2405697` (FINAL-DELTA-VERDICT GO) | Tool registry (`server/blueberry_server/agent/tools.py`), orchestrator, provider gateway, proposals (digest/approval/revert), runs + SSE, artifacts, memory, Job Center hook `on_cancel` |
| Agent UI (PR #48) | head `1ff36a15`, executable `a44523e1` | `bb_agent` model/view, typed blocks, proposal cards, OV-01 dock / AGENT-01, IR-L-01..08 |
| Contract proposals | CP-K1..K8 (`K-AGENT-BACKEND/CONTRACT_PROPOSALS.md` @ `10b92318`) | Unapplied; tracked in IMPLEMENTATION_PLAN §5 |
| Native interop | `contracts/v1/native/bbf_interop_v1.h`, `schemas/native/operations.v1.json`; PH03-CR-002 (DRAFT) | Engine capability ids `media@1`, `asr@1`, `subtitle@1`, `render@1`, `director@1` and their op lists |
| Engine candidates | Media #39 (`module.media 1.0.2`), ASR #46 (`module.asr 1.0.1`), Media→ASR #53 + QA #56 (GO), Director #49 (`bb.director 0.5.2` CPU; GPU NO-GO), Subtitle #51 (exec `9e4c1d3`), Semantic #52 (exec `1829bfa`, Rules default) | Component candidates only; none activated, none connected to the Agent |

**Important baseline fact.** The Agent backend (#42) and Agent UI (#48) are **not contained** in `d9d12f0`: #42 branches
from `0bf324d` (Phase 03 backend), #48 from `bf29a61` (Phase 03 native UI). `d9d12f0` carries `contracts/v1/schemas/agent.v1.json`
and the agent OpenAPI operations, but no `server/blueberry_server/agent/` and no `src/ui/agent/`. Bringing both onto the
combined foundation is therefore the first step of milestone M1 (IMPLEMENTATION_PLAN §2) and is not a rewrite.

## 1. Design principles

1. **One Agent.** The existing backend orchestrator, provider gateway, tool registry, proposals, runs, artifacts and
   memory are extended, never replaced. The existing native Agent UI (`bb_agent`) is the only conversation surface.
2. **One transport.** Every desktop↔server exchange uses the signed-in `bbf_api` client and its network grant
   (IR-L-01/02). No second socket, push channel, broker, or polling service.
3. **One local runtime.** Local execution uses the existing composition root (`bbf_app`), host (`bbf_host` /
   `bbf_module` capability tables), package manager and trust gate, storage revisions (`bbf_rev_ref`) and Job Center
   (`bbf_jobs`). No Agent-owned module framework, database, job system or trust store.
4. **The cloud plan is untrusted data.** A model output can only *name* a typed operation from an allowlist. Scope,
   identity, device, paths and revisions are supplied by the host, never by the model.
5. **Truthful capability.** An operation is offered to the model only when the desktop has declared it executable in
   the current context; otherwise the Agent explains why and offers the manual path or the normal install flow.
6. **Every Agent action has a manual twin.** Each operation maps to an existing (or planned) UI action on a designed
   route. If the Agent is down, the product still works (BB-AGT-014).
7. **Deterministic help offline.** Product guidance works with no model, no network and no paid request.

## 2. Component view

```
┌────────────────────────────── Desktop (Windows, native C) ─────────────────────────────────────┐
│  bb_ui shell ── Router (46 screens, OV-01..11) ── Module views (PLAN/BRAND/DIR/MEDIA/SUB/...)    │
│      │                     ▲  semantic navigation (route id + params + anchor)                 │
│      ▼                     │                                                                    │
│  Agent UI (bb_agent, #48) ─┼──► Guidance Engine (local help index, explainers, walkthroughs)    │
│      │ typed blocks        │                                                                    │
│      ▼                     │                                                                    │
│  Agent Capability Bridge (desktop, composition-internal)                                       │
│   • Surface Context Provider    (route, selection, open revision refs — from host state)       │
│   • Local Capability Catalogue  (declared ops ⨯ bbf_caps state ⨯ package versions ⨯ consent)   │
│   • Local Action Gate           (verify binding, schema, scope, revision, consent, approval)    │
│   • Local Dispatcher            (typed op → module capability table via bbf_host on bbf_jobs) │
│   • Local Action Ledger         (durable idempotency + outcome, in existing workspace store)   │
│   • Outcome Reporter            (idempotent POST via bbf_api; queued while offline)            │
│      │                                       │                                                  │
│      ▼                                       ▼                                                  │
│  bbf_app composition ── bbf_host / bbf_module (media@1, asr@1, subtitle@1, render@1, director@1) │
│                      ── bbf_pkg (package manager, trust gate, CR-002 resolver dependency)       │
│                      ── bbf_store (entities, revisions, assets, autosave, sync outbox)          │
│                      ── bbf_jobs (Job Center OV-03)                                             │
│                      ── bbf_api (authorised client, network grant, SSE, reconcile)              │
└───────────────────────────────────────────┬────────────────────────────────────────────────────┘
                                            │ HTTPS (existing bbf_api, SPEC §8)
┌───────────────────────────────────────────▼────────────────────────────────────────────────────┐
│  Blueberry server (existing)                                                                    │
│   Agent routes (#42) ── Orchestrator ── Provider gateway (OpenRouter / mock, providers.v1.json)  │
│                     ── Tool Registry: server tools (existing 9 + additions)                     │
│                                       + local-proxy tool specs (execution_location = local)     │
│                     ── Proposals (digest, approve, stale, revert) ── Artifacts ── Memory         │
│                     ── Runs + events (SSE) ── Jobs (agent.run, on_cancel hook)                  │
│                     ── Local-action records (conceptual; see EXECUTION_PROTOCOL §3)             │
└────────────────────────────────────────────────────────────────────────────────────────────────┘
```

### 2.1 What is new and who owns it

| Element | Location | Owner (proposed) | Nature |
|---|---|---|---|
| Surface Context Provider | `src/app` composition (exposed to `bb_agent` through the IR-L-01 `bbf_ui_context` extension) | A-CORE with B-UI | Read-only adapter over host/router/storage state |
| Local Capability Catalogue | composition-internal | A-CORE | Joins module **declarations** (data) with live `bbf_caps` states |
| Local Action Gate + Dispatcher | composition-internal | A-CORE | Thin, allowlisted dispatcher; calls existing capability tables through `bbf_host` on `bbf_jobs` |
| Local Action Ledger | existing workspace store (`bb_stg`), one additive migration | C-STORAGE | Not a new database |
| Guidance Engine + help index | `src/ui` (engine) + data assets (`assets/help/…` and per-package records) | B-UI, each module owner contributes data | Deterministic, data-only |
| Server: local-proxy tool specs, local-action records, outcome endpoint | `server/blueberry_server/agent/` | K (Agent backend) | Additive to the existing registry and run model |
| Module capability declarations + help records | each engine/module package | module owners | Data files validated in CI |

No element introduces a transport, a second database, a job system, a plugin framework or an Agent-owned trust store.

## 3. End-to-end execution path

The canonical path (owner direction §3) refined into eleven steps. Server-only operations stop at step 5; local
operations continue through step 10.

| # | Step | Where | Existing mechanism reused | New (conceptual) |
|---|---|---|---|---|
| 1 | **User intent** typed in OV-01 dock or AGENT-01, optionally from a module "Ask Agent" entry | Desktop | `bb_agent` composer, `SendMessage` (`mode` auto/answer_only/plan) | — |
| 2 | **Scoped context** attached: content `RevisionRef`, planning period, **surface context** (route id, selection refs), **capability snapshot** (op id, version, state; no paths) | Desktop → server | `SendMessage.context.content`, `planning_period`; scope derived from the authorised client and server ids (IR-L-01) | `context.surface`, `context.capabilities` (additive, x-since; OWNER_DECISIONS OD-AB-03) |
| 3 | **Context assembly** on the server: brand profile, approved facts, history, summary, attachments — fitted by priority | Server | `agent/context.py` (RK-4 priority fitting), `wrap_untrusted` | Inject surface/capability snapshot as untrusted data; local ops filtered by snapshot |
| 4 | **Plan**: model produces text and typed tool calls; for multi-step work the Agent first emits a plan (tool_status sequence / markdown plan) | Server | Orchestrator, provider gateway, `model_schemas(agent_mode)` | Plan-step block (rendered by existing `tool_status`; OD-AB-05) |
| 5 | **Typed dispatch** of each call: unknown/non-callable/scope-injecting calls rejected; authorisation re-checked; input validated | Server | `tools.dispatch` (validate → authorise → approval gate → execute → validate output); fenced transaction | `execution_location` attribute on `ToolSpec` |
| 5a | *Server op*: executes in the fenced transaction; internal effects only (draft, proposal, artifact) | Server | Existing handlers | New server handlers (TOOL_MATRIX) |
| 5b | *Local op*: handler **does not execute**. It records a **local action request** bound to run, device, scope, op id/version, args, input revisions, expiry and a digest, and emits a `local_action` block. The run then completes (CP-K8 semantics: runs never resume) | Server | Fenced transaction, `add_block`, `runs.append` | `local_action` block kind + record (EXECUTION_PROTOCOL §3) |
| 6 | **Delivery** to the originating desktop through the run's existing SSE stream / run snapshot via `bbf_api` | Server → desktop | `/agent/runs/{id}/events`, block snapshots, Last-Event-ID replay | — |
| 7 | **Local gate**: verify account, device, open workspace/brand, digest, expiry, op declared + ready, schema, input revisions current, consent/approval satisfied; user confirmation when the effect class requires it | Desktop | `bbf_api_account`, `bbf_app_workspace_*`, `bbf_caps_find`, `bbf_rev_ref`, OV-04/OV-06/OV-05 | Local Action Gate |
| 8 | **Authorised local execution** as one Job Center job (or a bounded chain) calling the module capability table through `bbf_host`; outputs written temp + verify + rename and committed as new revisions | Desktop | `bbf_jobs` submit/progress/cancel, `bbf_progress`, module tables, `bbf_entity_create/update`, `bbf_autosave_*` | Local Dispatcher + Ledger |
| 9 | **Progress** shown on the action card and in OV-03 (same job); cancel from either surface | Desktop | `bbf_jobs_list`, `bbf_jobs_cancel_id`, `bbf_jobs_set_wakeup` | Card ↔ job id link (local) |
| 10 | **Result/artifact**: local outcome recorded in the ledger; a minimal outcome (status, opaque output refs, counts, error code — **no media, no paths**) reported idempotently to the server; a continuation turn may be started by the user or automatically per OD-AB-02 | Desktop → server | `bbf_api_submit` with Idempotency-Key, reconcile pattern | Outcome endpoint (EXECUTION_PROTOCOL §5) |
| 11 | **Surface**: conversation shows the result card; "Open in Studio" navigates to the exact revision (`SUB-02 subtitles/:id?rev=`, `DIR-03 director/:id/scene/:scene`), Job Center shows the job, the module view reflects the new revision | Desktop | Router, module views, OV-03 | Enables `artifact_ref` "Open in module" (today disabled, IR-L-08) |

### 3.1 Why "request → complete → local execute → report" (and not a paused run)

`RunState` contains `waiting_approval`, but CP-K8 records that V1 runs complete after emitting proposals and never
resume generation. The same rule is applied to local actions:

- A run never blocks on a desktop that may be closed, asleep or offline; there is no server-held open run waiting for a
  device (no implied remote execution while the desktop is unavailable).
- The model never observes a local result inside the same generation. Multi-step workflows that need a local result
  (e.g. "transcribe, then suggest emphasis") are expressed either as **one declared local workflow op** executed as a
  bounded chain on the desktop (preferred, e.g. `subtitle.draft_from_media`), or as a **continuation turn** that
  carries the outcome reference as context.
- Cancellation, expiry and uncertain outcomes are local-ledger facts reconciled with a server record, exactly like
  sync's exact-ACK/reconcile model, instead of a distributed run state machine.

The alternative (server-side suspended run awaiting a client tool result) is listed as OD-AB-01 option B with its
costs.

## 4. Server-executable vs local-required operations

| Class | Executes | Examples (conceptual names) | Requires desktop | Requires installed module |
|---|---|---|---|---|
| S-READ | Server, fenced transaction | `brand.get_profile`, `memory.search`, `content.search`, `content.get`, `calendar.find_conflicts`, `analytics.get_metrics` | No | No |
| S-DRAFT | Server | `artifact.create` (script, shot list, plan, calendar proposal), `memory.propose_fact`, `director.propose_scene` (scene document as artifact) | No | No |
| S-PROPOSE | Server; applied only by user decision | `content.propose_changes`, `proposal.revert`, `plan.propose_adaptive` | No | No |
| S-EXTERNAL | Server, Phase 07 provider gates | `publish.*`, `inbox.*` sends — **not model-callable**; Agent may only prepare a draft or a pending proposal | No | No |
| L-READ | Desktop, synchronous, no job | `help.*`, `ui.explain_screen`, `capability.list`, `job.list`, `media.list_assets`, `template.list` | Yes (or local-only, offline) | Depends on op |
| L-NAV | Desktop, user-visible | `ui.navigate`, `ui.start_walkthrough` | Yes | No |
| L-COMPUTE | Desktop, Job Center job | `media.probe`, `asr.transcribe`, `subtitle.draft_from_media`, `subtitle.render_preview`, `director.validate_scene`, `director.render_preview` | Yes, the bound device | Yes (`media@1`, `asr@1`, `subtitle@1`, `director@1`) |
| L-EXPORT | Desktop job writing a user-chosen output | `subtitle.export`, `render.export`, `director.export_shot_list` | Yes | Yes |
| L-PROPOSE | Desktop draft revision + OV-04 decision for approved content | `subtitle.propose_edits`, `director.propose_scene_changes` | Yes | Yes |

A local operation is **never** executed by the server, by another device, or by the server "on behalf of" a desktop.
Server-class operations remain available when the desktop is a different device than the one that created the
content, because they act only on synced entities.

## 5. Local-only and offline paths

The Agent UI has two engines behind one surface:

1. **Cloud Agent** (online, authorised, quota-governed): planning, generation, tool use.
2. **Local Guidance Engine** (always available): deterministic help search, screen explanation, unavailability
   explanation, next-step suggestion, onboarding checklist, navigation and walkthroughs from the versioned help index
   and live local state (PRODUCT_GUIDANCE).

When the cloud Agent is unreachable (offline, server down, quota, revoked grant, signed out), the composer remains
usable in **local help mode**: the user is told plainly that generation is unavailable, why, and what still works.
No model call, no queued silent send. A message the user explicitly chooses to send later is the existing outbox/retry
behaviour of `bb_agent` (BB-AGT-014: retry without duplicate charge or action), not an automatic resend.

## 6. Context isolation

- **Scope** (tenant/workspace/brand/account) comes from the authorised client and the open workspace (IR-L-01); the
  model cannot set it (`SCOPE_KEYS` rejection already exists server-side; the Local Gate repeats the check).
- **Device/session binding**: each local action names the device id and session that sent the input message; any other
  device renders it read-only ("prepared for another device").
- **Workspace switch**: switching workspace/brand on the desktop invalidates pending local actions of the previous
  scope (refused with `scope_changed`) and cancels in-flight Agent-initiated jobs of that scope after confirmation
  (UX_FLOWS F6).
- **Revision binding**: inputs are `RevisionRef {kind,id,rev,sha256}`; dispatch and commit both recheck current heads.
- **Untrusted inputs**: tool results, help text, transcripts, file names and reference URLs are wrapped as untrusted
  data on the server (existing `wrap_untrusted`) and never interpreted as instructions on the desktop.

## 7. Failure model (summary; normative detail in EXECUTION_PROTOCOL)

| Condition | Behaviour |
|---|---|
| Disconnected before send | Local help mode; message not sent; user may retry explicitly |
| Disconnected after local action delivered | Local execution may proceed (it is local); outcome report queued and retried idempotently on reconnect |
| Desktop offline when a local action is produced (e.g. conversation continued on another device) | Action stays `pending_delivery` until expiry → `expired`; never executed elsewhere |
| Cancellation | Card or OV-03 cancel → `bbf_jobs_cancel_id`; ledger `cancelled` with cleanup of partial outputs; server informed |
| Timeout | Delivery TTL, per-op execution bound; on bound → cooperative cancel → `timed_out` |
| Interrupted session/app crash | On restart, ledger rows in `running` become `interrupted`; reconcile by expected output fingerprint; never auto-retry |
| Uncertain outcome | `unknown` reported; retry refused until reconciliation decides (`committed` / `not_committed`), mirroring sync and CP-K7 |

## 8. Non-goals

Broad timeline/clip editing, auto jump-cut, B-roll, transitions and agent-driven video editing (BB-FUT-009) stay V2.
No unrestricted commands, shell, SQL, filesystem, DLL paths, generic HTTP, MCP, UI automation, screen scraping or
synthetic keyboard input. No autonomous external publication, messaging, automation activation, package installation
or raw-media egress.

## 8a. Owner amendments (2026-12-10)

- **Modes** are presented as **Answer**, **Plan**, **Execute** (contract values `answer_only`, `plan`, `auto`).
- **Amendment A — bounded execution.** M1 keeps the independent cloud-run/local-action model with one-tap
  continuation. The architecture reserves a future **bounded execution session** (milestone M1b, after M1): one
  explicitly approved plan; defined scope and permitted capabilities; maximum action count, duration and model
  budget; durable progress and cancellation; model-driven continuation *within* the approved plan; separate approval
  for any new authority, sensitive egress or external effect. A **declared local workflow** already executes multiple
  deterministic steps under one action without repeated confirmations. Design: `DECISIONS_M1.md` §A.
- **Amendment B — delivery and effect correctness.** A missing acknowledgement is never proof of non-delivery or
  non-execution; uncertain effects are reconciled durably before any retry; approval and execution bind the complete
  action identity. Normative states and recovery boundaries: EXECUTION_PROTOCOL §12.
- **Amendment C — defaults.** TTLs, concurrency and action limits are configurable initial defaults; Agent contract
  1.1.0 is the approved direction (contract candidate in `contract/`).

## 9. Document map

| Document | Covers |
|---|---|
| TOOL_MATRIX.md | D2 — every V1 capability with schema, location, module/version, effect, approvals, discovery, jobs, errors, manual twin, acceptance |
| EXECUTION_PROTOCOL.md | D1 detail — local action lifecycle, binding, ledger, delivery/ack/reconcile, offline/cancel/timeout/interruption |
| PRODUCT_GUIDANCE.md | D3 — help index, explainers, navigation, walkthroughs, EN/FA/RTL, contribution model, anti-invention controls |
| PERMISSIONS_AND_APPROVALS.md | D5 + D4 trust — effect classes, modes, consent, approvals, CR-002 dependency interface |
| UX_FLOWS.md | D6 — states and the six interaction flows |
| ACCEPTANCE_MATRIX.md | D6 — AG-BRIDGE-01..06 decomposition with evidence classes |
| IMPLEMENTATION_PLAN.md | D7 — M1 first milestone, module milestones, dependency tracker |
| OWNER_DECISIONS.md | Decisions (approved) |
| DECISIONS_M1.md | Owner amendments A/B/C and their design consequences |
| HANDOFF.md | Checkpoints, status, next action |
