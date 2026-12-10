# PH04-AB-M1 — Evidence record

Branch `phase04/agent-bridge-m1`, Draft PR #67. Evidence classes as ACCEPTANCE_MATRIX.md: **E0** design/fixture ·
**E1** engineering acceptance (actual code, CI, real server, deterministic MockProvider) · **E2** real product
acceptance (release candidate, admitted provider, physical Windows, owner profile). Nothing here is E2.

## Executable identity

| Item | Value |
|---|---|
| Executable (code) SHA — every run below | `4c78929fd10433dd25cfae8f3fc672ef6302a4bb` |
| Records commit | the commit that adds this file (docs only; its SHA is in the PR description — a commit cannot contain its own SHA) |
| Previous verified checkpoint | `ec5147ad7cd80bf7c064bd11d52f4c5857e16f51` (owner-verified CI: server-ci 48421952456, contracts-v1 48421957961, phase03-e2e 48421963321, phase04-agent-ui 48421969637, phase03-build 48421975823) |
| Contracts | no change to `contracts/v1`, `include/bbf` or the 1.1.0 candidate under `contract/` since `0954cfe`; the pin `contract/CONTRACT_DELTA_AGENT_1_1_0.sha256` is unchanged |
| Server | no change to `server/` in this continuation |

## Final CI on `4c78929`

| Workflow | Run | Result | What it proves | Class |
|---|---|---|---|---|
| server-ci (PR) | 48433863537 | success | server suites incl. `test_m1_local_actions`, `test_m1_bridge_golden` (unchanged server) | E1 (server) |
| contracts-v1 (PR + push) | 48433863396, 48433855401 | success | contracts v1 + guarded Agent 1.1.0 candidate delta | E1 |
| phase03-e2e (dispatch) | 48433854870 | success, `steps=20 failures=0`, 172 checks | Linux desktop composition ↔ real backend; M1 steps 15 (R7) and 16 (R6) | E1, **Linux** |
| phase04-win-agent-e2e (PR) | 48433863373 | success, `steps=21 failures=0`, 175 checks | **Windows** desktop composition (WinHTTP, schannel, CRL hard-fail, runner-only trust) ↔ real backend over TLS; M1 steps 16-17; untrusted-certificate negative control | E1, Windows real backend |
| phase04-agent-ui (dispatch) | 48435698262 | success (`test_bridge` 484/0, `test_bridge_ctl` 78/0 on Windows; idle probe PASS) | Windows x64 Agent UI suites incl. `test_bridge`, `test_bridge_ctl`, native shell, idle probe at exit (shutdown regression) | E1 (fixture/headless) |
| phase03-build (dispatch) | 48435703839 | success (release, debug-asserts, stubs) | Windows release / debug-asserts / stubs matrix | E1 |

Artifacts (SHA-256 of the artifact ZIP as GitHub records it):

| Run | Artifact id | Name | Bytes | SHA-256 (ZIP) |
|---|---|---|---|---|
| 48435703839 | 16350960218 | blueberry-ph03-win64-4c78929fd104 | 30768947 | `b3b72c927afaccbac9bb85614a86b475480aff9eee255f5937f5e0e262130dc2` |
| 48435703839 | 16350865265 | blueberry-ph03-evidence-debug-asserts-1 | 28157747 | `478d2819f51738dc80ceb8685b550155053047f84af45dc37b0dd7c1c9ec38bc` |
| 48435703839 | 16350330704 | blueberry-ph03-evidence-stubs-1 | 35119 | `2ed00b1b40e93edea3befa5b4ef4f6908b657af145a9e91d1adcd8362684b523` |
| 48435698262 | 16349618110 | blueberry-ph04-agent-ui-review-win64-4c78929fd104 (unsigned engineering build, not a release) | 57350199 | `c812e3a5819b75354725e8d357b50f7427b9b1f51b4c1d8e12007cb237e24b33` |
| 48433863373 | 16349541544 | phase04-win-agent-e2e-evidence | 16999 | `f87a33094e791ed855c2a90e2ae87c2481c4302a1686c5e02dfb05a5c34f31b0` |
| 48433854870 | 16349087601 | phase03-e2e-evidence | 6784 | `a95cf689d0feeca84ae085aad5714456cefdf10d12f9cd57000da4e23f1f35e2` |

Earlier runs on intermediate heads (kept for traceability, not the final evidence): phase03-e2e 48431571072 on
`2250c15` **failed** (found F-M1-05); phase03-build 48431582245 and phase04-agent-ui 48431576888 on `2250c15` success;
phase04-win-agent-e2e 48433456969 on `616ae17` superseded by the push of `4c78929`.

## Local runs (engineering, not CI)

Linux aarch64, zig cc (clang 22), Debug + asserts + fault injection, real storage: `test_bridge` 484/0,
`test_bridge_ctl` 78/0, `test_agent_core` 198/0, `test_ui_agent` pass, `test_ui_overlay` pass alone (341 s; it timed out
at 300 s only under parallel load on this slow host — CI on Windows is the reference).

## What the E2E steps show (phase03-e2e 48433854870 / phase04-win-agent-e2e 48433863373)

Step "M1 local action end to end" (R7), the real model and controller over the composition's authorised client:
1. MockProvider tool decision `ui.navigate HOME-01` → server `local_action` (offered because the desktop's context
   advertised `ui.navigate` ready with its device) → digest recomputed, binding checked, ledger RECEIVED → ack →
   server `acknowledged`; nothing navigated before Confirm.
2. Confirm → real `bb_router` to HOME-01 (the surface left AGENT-01) → ledger SUCCEEDED → outcome → server
   `succeeded`, summary `{"route_id":"HOME-01","navigated":true}`, attributed to the bound device.
3. PLAN-04 → `refused(route_not_available)` locally and on the server; no navigation.
4. Duplicate delivery → a second controller over the same ledger renders it, sends nothing, runs nothing.
5. Cancel before dispatch → `cancelled` both sides.
6. Restart with a DISPATCHING row → `effect_unknown` both sides; never re-run.
7. Not taken before the TTL → server `delivery_uncertain` → desktop records it, expired → `timed_out` accepted late.

Step "M1 proposal round trip" (R6): proposal → review with local digest equal to the server's → wrong digest 409 →
exact-digest approval → server revision → sync pulls it → navigation to the item refused truthfully (PLAN-04 not
implemented) → CP-K6 revert proposal approved with its own digest → sync → item restored.

Windows negative control: a server with an untrusted self-signed certificate (`:8444`) → the composition's sign-in
ends in ERROR (reported as `offline`: the TLS refusal is not distinguished from unreachable in `last_error`), never
signed in. The trusted server on `:8443` then runs the whole suite.

## Findings

| Id | Severity | State |
|---|---|---|
| F-M1-01 | medium | fixed `a1516c3` (`bbf_json` empty container depth); regression in `test_bridge`; reconcile with the identical shared-core correction on the combined head (A-CORE) |
| F-M1-02 | low | server-generated golden vectors are the accepted reference; cross-language parity for independent QA |
| F-M1-03 | info → **resolved** | the pump + model + controller run in `bb_shell_agent_tick` from `frame()` every frame on every route; frames come from input and the composition's wake; proved by the E2E navigation away from AGENT-01 with the outcome still reported |
| F-M1-04 | info | package-suite parallel-load observations (RR-15, N-12 validation) recorded, not waived; no failure in the final CI |
| F-M1-05 | high → **fixed** `4c78929` | `bb_agent_tick` polled with unset event headers; the product transport copies only `size` bytes, so the real composition's events were lost (AGENT-01 would never load against a real backend). Regression: scripted transport refuses unset headers; E2E runs the real model |
| F-M1-06 | info | Windows TLS refusal surfaces as `offline` in `bb_online_last_error` (no distinct `tls_untrusted` code). Truthful (nothing signed in) but less specific than possible; Phase 03 owner decision |
| F-M1-07 | info | Local-action card visual evidence (screenshots / UIA walk of each state) is not yet in `test_ui_agent`; states are proved through the controller and the E2E. Independent Agent UI acceptance should include it |

## Gates that stay open
- Independent Agent UI acceptance (PR #48 line), including the card's visuals and accessibility.
- INT02 combined-head alignment: `phase03/integration-candidate` now carries INT02 (#55); this PR merges cleanly onto
  it (the Windows popen hunk is byte-identical to INT02's). The combined head must be re-run (both
  `phase03-win-e2e` and `phase04-win-agent-e2e`) after merge.
- R6 UI gates: no AVAILABLE content screen (PLAN-04 etc. NOT_IMPLEMENTED); OV-04 has no approved Undo control.
- E2 (release candidate, admitted provider, physical Windows, owner profile).
