# PH04-AB01 — Delivery plan (D7)

Status: **DESIGN PROPOSAL — no implementation is authorised by this document.** Each milestone below starts only after
owner architecture review of this package and, where marked, explicit contract approval. No broad Agent rewrite, no
speculative framework: every milestone extends the accepted backend (#42), UI (#48) and combined foundation
(`d9d12f0`).

## 1. Principles

- Smallest vertical slice first, on the **real desktop with the actual backend** (E1), before any engine adapter.
- Each module milestone ships its capability declarations, help records, anchors, refusal tests and manual twins
  together (PRODUCT_GUIDANCE §6). No module is "Agent-ready" without them.
- Contract changes are additive `x-since` proposals reviewed once per milestone, not per op.
- Re-run `phase03-build` and `contracts-v1` on every head (QA #61 condition for Phase 04 work).

## 2. M1 — Operational bridge, smallest proof (Phase 04)

**Goal.** Prove, on the actual Windows product against the actual server (deterministic test provider), that the
Agent: (a) is bound to the real transport, (b) guides offline from the help index, (c) dispatches one safe local
operation end to end through the local action protocol, (d) completes one proposal/revision round trip, and (e) fails
truthfully.

| Step | Work | Owner | Depends on |
|---|---|---|---|
| M1.0 | Bring Agent backend #42 (executable `00984768`) and Agent UI #48 (executable `a44523e1`) onto the combined foundation as an integration branch (no functional change; resolve only integration conflicts) and re-run their suites + phase03-build + contracts-v1 | Integration owner | Owner decision OD-AB-14; QA #45 GO (have); #48 independent review |
| M1.1 | IR-L-01/02/03: authorised `bbf_api` + server workspace/brand ids in `bbf_ui_context`; UI wakeup; shared JSON reader | A-CORE | M1.0 |
| M1.2 | Local Guidance Engine + core help index (overview, onboarding graph, `screen` records for AVAILABLE routes, troubleshoot records for all reason codes), anchor registry for AVAILABLE routes, CI catalogue check | B-UI | M1.0 |
| M1.3 | Local Capability Catalogue over `bbf_caps` + policy; capability snapshot in `SendMessage` (contract delta C1) | A-CORE + K | C1 approval |
| M1.4 | Server: `execution_location` on `ToolSpec`; local-proxy specs for `ui.navigate`; `local_action` block + records + ack/outcome/get endpoints (C2) | K | C2 approval |
| M1.5 | Desktop: Local Action Gate, Dispatcher (core ops only), Ledger (storage migration C3), Outcome Reporter | A-CORE + C-STORAGE | C3 approval |
| M1.6 | Proposal round trip: `content.propose_changes` → OV-04 → apply → `ui.navigate` PLAN-04 exact rev → `proposal.revert` | K + B-UI | M1.1 |
| M1.7 | Job/cancel/crash/reconcile cases using a test-only fixture module under test trust (the PR #9 echo-module lineage cited in `bbf_module.h`; it is not present at `d9d12f0` and would be added under `tests/` only) — **not shipped, not a product capability** | A-CORE (tests) | M1.5 |
| M1.8 | Independent QA of M1 against ACCEPTANCE_MATRIX cases tagged M1 | QA | M1.1–M1.7 |

**Product-visible local op in M1:** `ui.navigate` requested by the cloud Agent and executed through the full protocol
(gate, ledger, ack, outcome, user click). It is safe, needs no engine and exercises binding, expiry, scope switch and
device binding. Job/cancel/crash semantics are proven with the test-only fixture module because no engine may be activated
before CR-002 (OD-AB-11 may choose a different first op).

**Exit criteria.** AG-BRIDGE-01 cases 01-01..08; AG-BRIDGE-04 cases 04-01..09, 04-11; AG-BRIDGE-05 cases 05-01..08,
05-11, 05-12 (server); AG-BRIDGE-06 cases 06-01..04 — all at E1 on Windows CI with exact SHAs.

**Known M1 constraint.** QA #61 F-INT-02: a stock build has no `api.origin` path. M1 E1 runs use the test
configuration that sets it (as Phase 03 E2E does); product exposure of server configuration remains tracked as a
Phase 03 completeness item and is not claimed by M1.

## 2a. M1b — Bounded execution sessions (V1, after M1; Owner Amendment A)

Implements `DECISIONS_M1.md` §A: approved-plan sessions with scope, permitted ops, action/duration/model budgets,
durable progress, cancellation and server-side continuation within the plan; separate approval for new authority,
egress or external effects. Prerequisite: M1 accepted. Not part of the initial M1 slice.

## 3. Module milestones (dependency-ordered)

| Milestone | Phase | Scope | Hard prerequisites | Exit |
|---|---|---|---|---|
| **M2 Director** | 05 | `director.propose_scene` (server, schema only) → `validate_scene`, `render_preview` (CPU), `save_scene_draft`, `propose_scene_changes`, `export_shot_list`; DIR-01..05 anchors + help; Open exact rev in DIR-03 | M1; Director #49 accepted (CPU); scene schema + IR-01..IR-11 decisions; **CR-002/N-12 accepted** for engine activation; asset-pack resolver in the coordinated CR-002 review; GPU stays disabled (F4, TB-012) | AG-BRIDGE-02 02-01..07 at E1 |
| **M3 Subtitle pipeline** | 06 | `media.list_assets/probe`, `asr.list_models/transcribe`, `subtitle.draft_from_media`, `suggest_emphasis`, `compose`, `propose_edits`, `template.list/apply`, `render_preview`, `subtitle.export`; consent `transcript_to_agent` | M1; CR-002 accepted; Media #39 + ASR #46 + adapter #53 (QA #56 GO) activated through the host; Subtitle #51 and Semantic #52 independently accepted; Subtitle IR-01..06; semantic optional runtime gate (Rules default independent of it); template package trust; FriBidi LGPL decision | AG-BRIDGE-03 03-01..06, 04-10, 05-09/10/12 at E1 |
| **M4 Render/Export** | 06 | `render.export` (burned-in) with confirmation and save dialog | M3; `render@1` provider accepted | 03-07 at E1 |
| **M5 Social** | 07 | `publish.check_readiness`, `prepare_draft`, `request_schedule`; `inbox.summarize`, `draft_reply`; sends remain not model-callable | M1; Phase 07 official provider gates, policy, approvals; CP-K7 reconcile for `unknown` | Phase 07 acceptance with truthful outcomes |
| **M6 Analytics** | 08 | `analytics.get_metrics`, `summarize`, `plan.propose_adaptive` | M1; Phase 08 authorised evidence sources | Phase 08 acceptance |
| **R Release gate** | 09 | All AG-BRIDGE-01..06 at E2 on the exact combined product; catalogue/help hashes recorded | All above + DEC-009 signing, provider/legal/hardware gates, owner-profile acceptance | Owner sign-off; issue #60 closed |

M2 and M3 can proceed in parallel after M1 if CR-002 is accepted; M4 follows M3; M5/M6 depend only on M1 and their
phase gates.

## 4. Conceptual contract and interface deltas (to be proposed, not adopted here)

| Id | Delta | Surface | Milestone |
|---|---|---|---|
| C1 | `SendMessage.context.surface`, `.capabilities`, `.device` (optional, x-since) | `contracts/v1/schemas/agent.v1.json` | M1 |
| C2 | `BlockKind` `local_action` + payload schema; `GET /agent/local-actions/{id}`, `POST …/ack`, `POST …/outcome`; `AgentCapabilities.local_actions` flag | agent.v1 + OpenAPI | M1 |
| C3 | Local action ledger table (workspace store migration) | `bb_stg` (C-STORAGE), internal | M1 |
| C4 | `bbf_ui_context` additive members (IR-L-01), wakeup (IR-L-02), JSON reader promotion (IR-L-03) | native composition/UI (internal headers) | M1 |
| C5 | Anchor registry + help asset schema `blueberry.help.v1`; capability declaration schema `blueberry.agent_capabilities.v1` | data schemas | M1 |
| C6 | `Run.job_id` / Job `run_id` (IR-L-05) | agent.v1 / jobs | M1 (optional) |
| C7 | Module op declarations for Director/Subtitle/Render | module packages | M2–M4 |
| C8 | CR-002 abstract trust interface binding (PERMISSIONS §9) — signatures decided by the CR-002 review, not here | native | M2/M3 |

## 5. Dependency tracker

| Id | Item | Status at `d9d12f0` / inputs | Blocks |
|---|---|---|---|
| CP-K1 | Route modes fast/auto/advanced | Unapplied | Nothing in M1 (mode selector uses existing modes) |
| CP-K2 | Conversation export | Unapplied | Not required |
| CP-K3 | Memory history | Unapplied | BRAND-03 "why this suggestion" help depth only |
| CP-K4 | Artifact versions / revision-guarded delete | Unapplied | Result card "versions"; not M1 |
| CP-K5 | `Run.provider_error` | Unapplied | Better provider explanations; not blocking |
| CP-K6 | Direct revert route | Unapplied | Undo via `proposal.revert` meanwhile |
| CP-K7 | Reconcile `unknown` runs | Unapplied | **M5** (external outcomes) |
| CP-K8 | Approval semantics clarification | Unapplied | **Basis of OD-AB-01** — approve together |
| IR-L-01 | Authorised client in `bbf_ui_context` | Open | **M1** |
| IR-L-02 | UI wakeup | Open | **M1** |
| IR-L-03 | Shared JSON reader | Open | M1 (private include workaround exists) |
| IR-L-04 | Branch listing | Open | Not required |
| IR-L-05 | Run ↔ job link | Open | Card ↔ OV-03 for server jobs (C6) |
| IR-L-06 | Shared EN/FA catalogs | Open (FA owner review) | **M1** help strings |
| IR-L-07 | CP-K set unapplied | Open | See CP rows |
| IR-L-08 | `artifact_ref` file metadata / Open in module | Open | **M1** "Open in Studio" for artifacts |
| CR-002 / N-12 | Native interop + pm-owner trust gate | DRAFT / not enabled | **M2, M3, M4** (all engine ops) |
| F-INT-02 / OD-10 / O-OD2 | Server config path, sync UI entry points | Phase 03 completeness NO-GO | Product exposure (not M1 E1) |
| Director IR-01..IR-11, F4/F8, TB-012 | Scene schema, resolver, GPU | Open | M2 (GPU excluded) |
| Subtitle IR-01..IR-06, FriBidi LGPL | Compositor interface, licence | Open | M3 |
| Semantic optional runtime/model gate | Rules default; ShenavaSanj optional | Open | M3 optional path only |
| G01 | Discovery source | Open | discovery.search stays unavailable |
| Phase 07 provider gates, DEC-009 signing | External | Open | M5, R |

## 6. Out of scope for every milestone

Replacement Agent backend or UI, second transport/database/job system/module framework, Agent-owned trust, V2 video
editing, autonomous external actions, automatic package installs, raw-media egress by default.
