# PH04-K01 — Agent backend: handoff

| | |
|---|---|
| Task | PH04-K01 Phase 04 Agent backend implementation |
| Branch | `phase04/agent-backend` (Draft PR → `phase03/backend`) |
| Development baseline | `5b9668c46cdb13935c9c813c7f00756b69c5d97f` (Phase 03 backend candidate, PR #32) |
| Contract baseline | `contracts/v1` at baseline, unchanged (accepted 1.0.0 + P-1/P-2) |
| Feasibility reuse | PR #3 at `520adf1ca572467162771cf1572ddae4f2112378` (reviewed, not merged) |
| Authorisation | PR #40 (PH03-E02) verdict 2: Phase 04 development GO; integration blocked until R1–R5 close |
| Status | IN PROGRESS |

## Frozen inputs read
AGENTS.md; docs/freeze; docs/backend-v1 (ARCHITECTURE, IMPLEMENTATION_ROADMAP, DECISION_REGISTER, AGENT_SESSIONS_AND_MEMORY,
AGENT_OUTPUT_CONTRACT, AGENT_CHAT_UX, PROVIDER_OPERATIONS, OPENROUTER_EVALUATION, ACCEPTANCE_AND_HANDOFF);
contracts/v1 SPEC, agent/events/common schemas, OpenAPI agent operations, state-machines, limits, roles, errors;
Phase 03 F-BACKEND handoff, P-1/P-2; qa/phase03/backend/REVIEW.md (PR #40).

## Plan (milestones)
| Milestone | Scope | State |
|---|---|---|
| K1 | conversations, branches, messages, blocks (migration `a001`) | pending |
| K2 | durable runs/attempts/steps/events, orchestrator, cancel/retry, run SSE | pending |
| K3 | MockProvider, OpenRouter adapter (no live calls), routing, zero-spend admission, quota/usage, kill switch | pending |
| K4 | context assembly, brand memory, typed tools, digest-bound proposals | pending |
| K5 | artifacts + exporters, attachment consent, capability boundaries | pending |
| K6 | acceptance, security regressions, route coverage, BB-AGT traceability, final handoff | pending |

## Checkpoints
(appended per milestone)

## Next action
K1 implementation.
