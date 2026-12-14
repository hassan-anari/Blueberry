# PH04-L01 — Native Agent UI: handoff

| | |
|---|---|
| Task | PH04-L01 Phase 04 native Agent chat UI (L-AGENT-UI) |
| Branch / PR | `phase04/agent-ui`, Draft PR → `phase03/native-ui` |
| UI foundation base | `bf29a61b26b8382c7ac45ebc34ddfe8ac78dc98f` (PR #33, PH03-B02). **Accepted**: independent final QA PR #47 `d01dc3c5ddc2a4efdd726dd6f9f743d4b34f1a8d` — GO (2026-12-09). This is component acceptance of the shell only; **no combined product acceptance** of shell + Agent UI + backend is claimed. |
| Accepted main baseline | `001b5419ecad1b202c7d56b09a9263e18f31ed44` |
| Agent backend (contract consumer side) | PR #42 `10b923187588d2fb2f83e3db24bdaf9d96291f58`, executable `009847685aaf7fbdeceaa71fce916d7d0062a7cc`, independent final acceptance PR #45 `c2405697fab6efe2227c4bbdbd1299693cdc115b` (FINAL-DELTA-VERDICT GO) |
| Contract | `contracts/v1` 1.0.0 (+P-1/P-2) **unchanged**; CP-K1…CP-K8 **not applied** |
| Status | **READY-FOR-INDEPENDENT-REVIEW** (draft; not merged). Exact executable revision `a44523e1496083486d9b83f535ac3967c6cad148`; Windows evidence in TEST_EVIDENCE.md |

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
| OV-01 dock | SCREEN_SPECIFICATIONS OV-01 | same conversation/branch/draft as AGENT-01 (shared model); Ctrl+J; Expand → AGENT-01; trailing edge (mirrors in RTL); overlays content below 1280 px (the specification; at `a44523e` the dock did NOT overlay and was clipped at 1280×720 / 1366×768 — QA-L-05, fixed by PH04-L02) |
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
| plan | this inventory + Draft PR #48 | `1e140ed` |
| L3/L5 core | portable model, JCS/digest, run stream procedure, downloads, consent | `7efaafc`, `b3a3817` |
| L1/L2/L4 | AGENT-01, OV-01 body, typed blocks, OV-04/06/09, route AVAILABLE | `980ba81` |
| L8 prep | preview exe, selftest override, workflow, native test | `f2501be`, `253cbde` |
| L1–L8 | tests green on Linux headless (test_agent_core 196/196, test_ui_agent 66/66, 35 screenshots) | this commit |

| evidence review | Win32 preview evidence repaired (L-O1…L-O9), Windows CI green on the exact revision | `eea3ec6` … `a44523e` |

## Final state (2026-12-09)
* Executable revision `a44523e`; runs phase04-agent-ui **48367018686**, phase03-build **48367027366** (release,
  debug-asserts, stubs), contracts-v1 48367018644 / 48367040499 — all success.
* Review artifact id 16314684933; blueberry.exe sha256 `9e11df07ebaa487612a838ac8accf3a61f4451a6422c514d3e2858268d5179d3`;
  blueberry-agent-preview.exe sha256 `109a0fcfe379d6c0f6a047b94e809dc112fe731262b89d302eab3c322d60801b`.
* Diff vs `bf29a61` touches only `src/ui/**`, `tests/ui/**`, `docs/development/phase04/**` and the
  `phase04-agent-ui` workflow: no contract, backend, route-table addition beyond AGENT-01 AVAILABLE, or shared API change.
* Non-blocking observations: OBSERVATIONS.md (open: L-O6 Send affordance during Retry-After, L-O7 running step in an
  `unknown` run, L-O8 preview cosmetics).

## Remaining integration obligations (not part of PH04-L01)
* IR-L-01/02/03 (A-CORE): bind the authorised `bbf_api` client + UI wakeup in `bbf_ui_context`; until then the product
  AGENT-01 says "not connected" and nothing reaches the network.
* IR-L-04/05/08 (API owner): branch listing, run↔job link, artifact file metadata.
* IR-L-06 (B-UI): move Agent strings into `assets/i18n` after owner FA review.
* IR-L-07: CP-K1…CP-K8 remain unapplied; their UI stays absent.
* Combined product acceptance (shell + Agent UI + backend) is **not** claimed; it needs an independent combined review
  after IR-L-01 lands. Hardware checks listed under NOT RUN in TEST_EVIDENCE.md.

## Next action
Independent review of PR #48 at `a44523e` (+ docs). Do not merge.
