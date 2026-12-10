# PH04-AB-M1 — HANDOFF

Status: **READY-FOR-INDEPENDENT-M1-REVIEW** (engineering class E1; not E2, not merged). R1–R7 are implemented with
evidence; G-WIN-E2E for the M1 scope is exercised on Windows against the real backend over TLS. Independent Agent UI
acceptance and the INT02 combined-head alignment remain mandatory before acceptance (below).

## Identity

| Item | Value |
|---|---|
| Branch / PR | `phase04/agent-bridge-m1`, Draft PR #67 → `phase03/integration-candidate` (no replacement branch or PR) |
| Continuation start | `ec5147ad7cd80bf7c064bd11d52f4c5857e16f51` (owner-verified) |
| Executable SHA (all final CI) | `4c78929fd10433dd25cfae8f3fc672ef6302a4bb` |
| Final head | records commit on top of `4c78929` (docs only); SHA in the PR description |
| Decisions | DECISIONS_M1.md (OD-AB-01..16 + Amendments A/B/C) — binding, not reopened |
| Evidence | M1_EVIDENCE.md (runs, artifacts + SHA-256, findings, classes) |

## Done in this continuation
| Item | Where | Evidence |
|---|---|---|
| R5.1 context (surface, runtime CapabilitySnapshot with engine gate closed, originating device) | `bb_agent_set_context_fn`, `bb_brc_context_json` | test_bridge_ctl; E2E (server offers `ui.navigate` only from it) |
| R5.2 lifecycle: digest, binding, ledger, ack, confirmation policy, router execution, outcome, reported only on acceptance, read-back before resend, conflict, recovery | `src/ui/agent/bb_bridge_ctl.{h,c}`, `bb_agent_raw` | test_bridge_ctl (78), phase03-e2e step 15, win-agent-e2e step 16 |
| R5.3 cards (awaiting / refused / unavailable / expired / executing / succeeded / failed / cancelled / effect unknown / waiting), confirm + cancel, EN/FA, help-index guidance incl. signed-out / offline | `bb_shell_agent.c` `local_action_card`, embedded `assets/help/core.v1.json` | controller states; visuals open (F-M1-07) |
| R5.4 lifetime, F-M1-03 resolved | `bb_shell_agent_tick` (every frame, every route) | E2E navigation away + report; shutdown regression kept (phase04-agent-ui idle probe) |
| R6 proposal round trip (supported portion) | phase03-e2e step 16 | real backend |
| R7 operational E2E (success, refused, duplicate, cancel, restart, delivery_uncertain + expiry) | phase03-e2e step 15 | real backend, MockProvider |
| G-WIN-E2E (M1 scope) | `.github/workflows/phase04-win-agent-e2e.yml` (INT02 R5 arrangement, test-only copy) | 48433863373 |
| F-M1-05 product transport event headers | `bb_agent.c` | fixed + regression |

## Open (exact)
1. **Independent Agent UI acceptance** incl. the local-action card visuals / UIA walk (F-M1-07).
2. **INT02 combined head**: after this PR is combined with `phase03/integration-candidate` (which carries INT02), rerun
   phase03-e2e, phase03-win-e2e, phase04-win-agent-e2e, phase04-agent-ui and phase03-build on the combined SHA;
   reconcile F-M1-01 with the shared-core correction if present.
3. **R6 UI gates**: no AVAILABLE content screen to open the changed item (PLAN-04 NOT_IMPLEMENTED, kept truthful);
   no approved Undo control in OV-04 (undo proved through the model + the approved CP-K6 route).
4. F-M1-02 parity check by independent QA; F-M1-06 (TLS refusal reported as `offline`) for the Phase 03 owner.
5. E2 classes (release candidate, admitted provider, physical Windows).

Not in scope and not started: M1b bounded orchestration, engine adapters, engine activation.

## Method notes
- Pushes through the GitHub Git Data API (`ghpush.py`, fast-forward only, tree verified per commit). No force-push,
  no merge, no other branch or PR, no deployment, no signing, no live provider calls.
- Local builds: zig cc (clang 22) on Linux aarch64, Debug + asserts + fault injection, real storage + native headless.
