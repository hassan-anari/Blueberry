# PH04-L01 — Native Agent UI: handoff

| | |
|---|---|
| Task | PH04-L01 Phase 04 native Agent chat UI (L-AGENT-UI) |
| Branch / PR | `phase04/agent-ui`, Draft PR → `phase03/native-ui` |
| UI foundation base | `bf29a61b26b8382c7ac45ebc34ddfe8ac78dc98f` (PR #33, PH03-B02). **Targeted final acceptance PENDING** — this work depends on it; no combined final acceptance is claimed until it resolves. |
| Accepted main baseline | `001b5419ecad1b202c7d56b09a9263e18f31ed44` |
| Agent backend (contract consumer side) | PR #42 `10b923187588d2fb2f83e3db24bdaf9d96291f58`, executable `009847685aaf7fbdeceaa71fce916d7d0062a7cc`, independent final acceptance PR #45 `c2405697fab6efe2227c4bbdbd1299693cdc115b` (FINAL-DELTA-VERDICT GO) |
| Contract | `contracts/v1` 1.0.0 (+P-1/P-2) **unchanged**; CP-K1…CP-K8 **not applied** |
| Status | IN PROGRESS — plan / scope inventory checkpoint |

## Frozen inputs read
AGENTS.md; docs/backend-v1 AGENT_CHAT_UX, CHAT_VISUAL_SPEC, AGENT_SESSIONS_AND_MEMORY, AGENT_OUTPUT_CONTRACT,
PROVIDER_OPERATIONS; docs/design SCREEN_INVENTORY, specifications/SCREEN_SPECIFICATIONS (AGENT-01, OV-01, OV-03, OV-04,
OV-06, OV-07, OV-09), navigation/NAVIGATION_ROUTING.json, layouts AGENT-01 and shared/OV-01 (frozen PNGs, not edited);
contracts/v1 SPEC §5 (HTTP, jobs, stream identities, recovery, resets, unknown events), §6 (Agent envelope), §7
(upload consent, download intents), §8 (desktop integration), schemas agent/events/common/domain, OpenAPI agent +
objects operations, fixtures (examples/valid/agent-*, event-message-delta, fixtures/sse/*); include/bbf/bbf_api.h
(PH03-CR-001 transport, SSE frame tracker); native shell (src/ui) and its tests; K-AGENT-BACKEND HANDOFF,
INTEGRATION, CONTRACT_PROPOSALS (from PR #45 head); qa/phase04/agent-backend/REVIEW.md (PR #45, incl. QA-K-O3,
QA-K-O5, QA-K-O11).

## Scope inventory (from the approved specifications)
Surfaces — no new canonical route, no frozen PNG edited:

| Surface | Source | Phase 04 L-AGENT-UI scope |
|---|---|---|
| AGENT-01 `agent` | SCREEN_SPECIFICATIONS AGENT-01, CHAT_VISUAL_SPEC | conversation rail (New chat, search, recent/archived, rename, archive, delete); transcript; header with title + brand/context chip; composer; run/stream states; typed blocks; rail collapses to icon rail below 1360 px |
| OV-01 dock | SCREEN_SPECIFICATIONS OV-01 | same conversation/branch/draft as AGENT-01 (shared model); Ctrl+J; Expand → AGENT-01; trailing edge (mirrors in RTL); overlays content below 1280 px |
| OV-03 Job Center | existing (B-UI) | run link only; Agent run outcome shown from the run snapshot, never from the job (QA-K-O11) |
| OV-04 approval | SCREEN_SPECIFICATIONS OV-04 | proposal sheet: ops, exact digest (locally recomputed), approve/reject; stale/expired/applied/rejected/failed states |
| OV-06 consent | SCREEN_SPECIFICATIONS OV-06 | attachment consent listing every local file that leaves the device (name, size, SHA-256, purpose); PDF/audio/video reference-only |
| OV-07 unavailable | SCREEN_SPECIFICATIONS OV-07 | capability_unavailable, blocked, quota_exceeded, rate_limited (Retry-After), unknown, offline/not connected |
| OV-09 destructive | SCREEN_SPECIFICATIONS OV-09 | delete conversation confirmation (explicit impact) |

Contract-supported actions (OpenAPI 1.0.0): list/create/get/patch(title, archived, active_branch_id)/delete
conversations; list messages per branch; send; edit (new branch); regenerate (new assistant sibling); get run; run
events (SSE, Last-Event-ID); cancel; retry (refused for `unknown`); get/decide proposal (digest); get artifact;
artifact download intent; agent capabilities; upload intent/complete (consent-bound).

**Not exposed** (unsupported or pending proposals): chat export (CP-K2), artifact versions/delete (CP-K4), revert/undo
(CP-K6), reconcile of `unknown` (CP-K7, operator only), Fast/Auto/Advanced route modes (CP-K1; only the contract's
`auto`/`answer_only`/`plan` modes, and only when `/agent/capabilities` lists more than one), provider/model pickers,
memory history (CP-K3). Discovery (G01) and live providers (G10) remain open: honest unavailable state only.

## Plan / milestones
| Milestone | Scope | Remote checkpoint |
|---|---|---|
| plan | this inventory + Draft PR | (this commit) |
| L1 | route AGENT-01, OV-01 sharing, rail/transcript/composer skeleton, FA/EN, themes, min size | pending |
| L2 | conversations, history, branches, retry/regenerate, composer, states, keyboard/a11y | pending |
| L3 | run state model, SSE procedure (snapshot → Last-Event-ID → byte offsets → gap/reset recovery) | pending |
| L4 | eight block kinds, safe Markdown subset renderer | pending |
| L5 | OV-04 digest-bound approvals, artifact download-intent with size/SHA-256 verification, OV-06 consent | pending |
| L6 | provider/capability states, Retry-After | pending |
| L7 | adapter boundary (labelled fixture adapter; product binding pending Phase 03 composition) | pending |
| L8 | Windows CI (release, debug-asserts, stubs), screenshots, UIA walks | pending |

## Next action
Implement the portable Agent model (state, stream, Markdown, digest, download verification) and the L1 surfaces.
