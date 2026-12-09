# PH04-AB01 — Agent Capability Bridge design: HANDOFF

Status: **READY-FOR-OWNER-ARCHITECTURE-REVIEW** (design only).

## Identity

| Item | Value |
|---|---|
| Task | PH04-AB01 — V1 operational Agent Capability Bridge and integrated product-guidance architecture |
| Branch | `phase04/agent-bridge-design` |
| Draft PR | #63 → `phase03/integration-candidate` (Draft; not for merge) |
| Exact foundation | `d9d12f0e58016af39d41163994aaa6e20c5571d1` (= `phase03/integration-candidate` at branch creation) |
| Owner direction | `docs/freeze/AGENT_CAPABILITY_BRIDGE.md` @ `17dbb79e98da891ee94eb0c5459df675eca262dc` (PR #59, branch `docs/agent-capability-bridge`) |
| Tracking issue | #60 |
| Last verified remote checkpoint before this file's commit | `4455b74d77af866555053ca9b8ec88ab725f41d0` (the final SHA is recorded in the PR description, not inside its own commit) |

## Frozen inputs read

PR #42 head `10b92318` / executable `00984768` (agent backend: `tools.py`, `orchestrator.py`, `proposals.py`,
`context.py`, `artifacts.py`, `routes.py`, `CONTRACT_PROPOSALS.md` CP-K1..K8, `INTEGRATION.md`); QA #45 head `c2405697`
(FINAL-DELTA-VERDICT GO); PR #48 head `1ff36a15` / executable `a44523e1` (`INTERFACE_REQUIREMENTS.md` IR-L-01..08);
PR #55 = `d9d12f0` (headers `bbf_app.h`, `bbf_api.h`, `bbf_jobs.h`, `bbf_caps.h`, `bbf_module.h`, `bbf_storage_sync.h`,
router, `contracts/v1` agent schema/OpenAPI, native interop header and operations schema, PH03-CR-002); QA #61 head
`650bc2e1` (foundation GO, Phase 03 completeness NO-GO, Phase 04 readiness GO); freeze documents and feature inventory
IDs; NAVIGATION_ROUTING.json and SCREEN_SPECIFICATIONS (46 screens, OV-01..OV-11); engine candidates #39, #46, #49,
#51, #52, #53, #56 (PR descriptions).

## Deliverables (all under `docs/development/phase04/agent-bridge/`)

| File | Content | State |
|---|---|---|
| ARCHITECTURE.md | D1 component view, 11-step path, server vs local, offline, isolation, failure summary | Complete |
| EXECUTION_PROTOCOL.md | D1/D4 local action request, lifecycle, ledger, outcome, ack, continuation, catalogue, asset ids, CR-002 dependency, cancel/timeout/interruption table, limits | Complete |
| TOOL_MATRIX.md | D2 57 capability cards (9 existing, 4 refused, 44 new conceptual) with all required fields; coverage + exclusions | Complete |
| PRODUCT_GUIDANCE.md | D3 help index model, anchors, explainers, reason codes, search, contribution model, anti-invention controls, EN/FA/RTL/a11y, offline | Complete |
| PERMISSIONS_AND_APPROVALS.md | D5 least privilege, isolation, modes, effect classes, consent, capability states, approval mechanics, revocation, CR-002 abstract interface, prohibitions | Complete |
| UX_FLOWS.md | D6 card states, navigation rules, flows F1–F6, evidence classes E0/E1/E2 | Complete |
| ACCEPTANCE_MATRIX.md | D6 AG-BRIDGE-01..06 decomposed into cases with milestone and evidence class | Complete |
| IMPLEMENTATION_PLAN.md | D7 M1 smallest proof, M2–M6 + release gate, contract deltas C1–C8, dependency tracker (CP-K, IR-L, CR-002, others) | Complete |
| OWNER_DECISIONS.md | OD-AB-01..16 with recommendations | Complete |
| HANDOFF.md | This file | Complete |

## Key findings to carry forward

1. The Agent backend (#42) and Agent UI (#48) are **not in** `d9d12f0`; M1.0 must integrate both onto the combined
   foundation without functional change (OD-AB-14).
2. Recommended local execution model: request → run completes → desktop gate/execute/ledger → idempotent outcome
   (OD-AB-01), consistent with CP-K8.
3. No engine op can be enabled before CR-002/N-12 acceptance; M1 proves the protocol with `ui.navigate` plus a
   test-only fixture module.
4. QA #61 F-INT-02 (no `api.origin` path in a stock build) limits product exposure of online Agent features; M1 E1
   uses the test configuration.

## Method and tooling notes

- Remote checkpoints were pushed through the GitHub API (`push_files`) because direct `git push` over HTTPS returned
  an authentication error in this environment (`Invalid username or token`); all commits are on the remote branch and
  were verified by the returned ref SHA.
- No code, contract, schema, workflow or CI file was changed; all commits are docs-only and marked `[skip ci]`. No CI
  is required for this design-only task; no build, test, provider call or deployment was run.

## Not done (by design)

Implementation, contract adoption (`contracts/v1` unchanged), native header changes, provider calls, deployment,
production activation, merge.

## Next action

Owner architecture review of this package and decisions OD-AB-01..16. On approval: open the coordinated contract
review (C1/C2 with CP-K, OD-AB-15), then schedule M1.0 integration of #42/#48 onto the combined foundation.
