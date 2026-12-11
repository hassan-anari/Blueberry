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

## Historical CI cited for `4c78929` (reclassified by PH04-AB-M1-R01, QA-M1-F03)

CE = commit-exact (the run built `4c78929` itself); MT = PR merge tree `1904c59` (= `4c78929` into INT02 `ae1ebf1`).
The three `(PR)` rows below are **MT**, not evidence for the exact commit. QA's commit-exact Windows E2E at `4c78929`:
1 PASS, 2 R6 FAIL (`test_e2e_backend.c:846/848`), 1 crash (QA run 48511707711 and earlier); MT 3/3 PASS.
Superseded as final evidence by the R01 section at the end of this file.

| Workflow | Run | Result | What it proves | Class |
|---|---|---|---|---|
| server-ci (PR, **MT**) | 48433863537 | success | server suites incl. `test_m1_local_actions`, `test_m1_bridge_golden` (unchanged server) | E1 (server) |
| contracts-v1 (PR **MT** + push **CE**) | 48433863396, 48433855401 | success | contracts v1 + guarded Agent 1.1.0 candidate delta | E1 |
| phase03-e2e (dispatch, CE) | 48433854870 | success, `steps=20 failures=0`, 172 checks | Linux desktop composition ↔ real backend; M1 steps 15 (R7) and 16 (R6) | E1, **Linux** |
| phase04-win-agent-e2e (PR, **MT**) | 48433863373 | success, `steps=21 failures=0`, 175 checks | **Windows** desktop composition (WinHTTP, schannel, CRL hard-fail, runner-only trust) ↔ real backend over TLS; M1 steps 16-17; untrusted-certificate negative control | E1, Windows real backend |
| phase04-agent-ui (dispatch, CE) | 48435698262 | success (`test_bridge` 484/0, `test_bridge_ctl` 78/0 on Windows; idle probe PASS) | Windows x64 Agent UI suites incl. `test_bridge`, `test_bridge_ctl`, native shell, idle probe at exit (shutdown regression) | E1 (fixture/headless) |
| phase03-build (dispatch, CE) | 48435703839 | success (release, debug-asserts, stubs) | Windows release / debug-asserts / stubs matrix | E1 |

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


---

# PH04-AB-M1-R01 — remediation evidence (2026-12-10)

Record: M1_R01_REMEDIATION.md. Every row below is **CE** unless marked MT. Workflow `phase04-m1-r01` asserts
`git rev-parse HEAD == github.sha` in every job (push events only).

## Final executable SHA

| Item | Value |
|---|---|
| Final executable (code) SHA | `c1f68774803ba1fc7590a04b60dfe266bfde7ef4` |
| Records commit | docs only, on top of `c1f6877` (its SHA is in the PR description; `docs/**` is outside the workflow's paths) |
| Contracts | no change to `contracts/v1`, `include/bbf`, `contract/`; delta guard OK (16 files) |
| QA reference | PR #72 `53b6037cf183e8effd1bdf15bf88a5b28f529a99`, mounted read-only (probes and modules unchanged) |

## Final CI — run 48529053815 (phase04-m1-r01, push, exact `c1f6877`): **success, 12/12 jobs**

| Job | Result | Key lines |
|---|---|---|
| Linux lifetime (ASan+UBSan / MALLOC_PERTURB_) | PASS | test_bridge 558/0 (`number_domain=checked vectors=66 admitted=45 refused=21`, `ledger_numeric_fields=checked`), test_bridge_ctl 101/0, test_bridge_lifetime 20/0, test_agent_core 198/0, qa_m1_bridge pass=45 fail=0 finding=0; ASan loops: test_bridge_ctl, test_bridge_lifetime, qa_ctl_teardown_asis, qa_ctl_teardown_defer 20/20 clean each, test_bridge 10/10; MALLOC_PERTURB_=165 loops 20/20 each; test_bridge with tcache off + perturb 10/10; LSan test_bridge_lifetime rc=0 |
| Windows lifetime (full page heap) | PASS | same suites (test_bridge 557/0 — the glibc child witness is POSIX-only); page heap loops: test_bridge_ctl, test_bridge_lifetime, both QA probes 20/20 rc 0 each, test_bridge 10/10 |
| Server | PASS | R3/R5 + M1 suites 34 passed; full suite 308 passed, 2 skipped; route coverage; golden up to date; contract delta OK; QA module: 8 PASS, QS-04 XFAIL (F09, documented), **QS-06 XPASS(strict)** = the F06 fix; parity DP-01 20015 docs, DP-02/04/05/06 PASS, DP-03 FINDING (general canonicalisers beyond ±2^53 — by design, those values are refused on Agent paths) |
| Linux real-backend E2E | PASS | `e2e_backend=checked steps=20 failures=0`, 172 passed; R6-DIAG both syncs idle → OK. Non-gating Foundation witness under ASan: rc 0, steps=20, no report (see FOUNDATION_REPORT) |
| Windows TLS E2E run 1..5 (independent windows-2025 runners) | **5/5 PASS** | each `steps=21 failures=0`, 175 passed, rc 0, no crash, R6 failures 0. Run 1 revert: stream round running → BUSY → waited idle 0.03 s → OK; all other explicit syncs idle → OK |
| Windows release / debug-asserts / stubs | PASS | CTest 129/129, 129/129, 65/65 (stubs: 8 QA-harness tests skipped as in phase03-build stubs) ; smoke NOT A RELEASE / network none |

Artifacts of run 48529053815 (SHA-256 = GitHub artifact ZIP digest; the product ZIP and its exe also hashed inside):

| Artifact id | Name | Bytes | SHA-256 |
|---|---|---|---|
| 16399530734 | **blueberry-ph04-m1r01-win64-c1f68774803b** (runnable product, unsigned engineering build) | 2611685 | `21815a63736db1142526f3cb04d3095a7c0389be63a8f97f3d66a8bdec91ed29` |
| — | inner `blueberry-ph04-m1r01-win64-c1f68774803b.zip` | | `0357f89657b2f5303cc064dabc5dd6ea5a4840f27dabd609012041ff52f10837` |
| — | inner `blueberry.exe` | | `e8df1b02e6d1456503d110824fca10c51f46a7ec49b9df146c77f2c04a6dc083` |
| 16397422897 | m1r01-evidence-linux-lifetime | 5394 | `ede3d6c917c2a815c4618779ed188177b21fff0c65ba530864be6a3b8ce1a5f2` |
| 16395094999 | m1r01-evidence-windows-lifetime | 4922 | `8da3cdc4f5903b7230ac2bd487684111cb7068b4b46895941633cf1c1e8552d3` |
| 16398367714 | m1r01-evidence-server | 24434 | `e2af4c02e3a51e3809c1f02d2ed2c55cddb5a98e975b63e424476c5d7b5ef18d` |
| 16397893017 | m1r01-evidence-linux-e2e | 17855 | `ea3b677eed5384e69d9184c93ac504900b828d57d4c47c959d8f583d24cd262c` |
| 16398630689 | m1r01-evidence-windows-e2e-run1 | 16386 | `eb088e6fc1c92ae03e8afe1ec602cc557aeaf5c5e1484b5e99062989a5b6a7eb` |
| 16399331052 | m1r01-evidence-windows-e2e-run2 | 16272 | `6cdb74db8ec377eeccfb652ab6e4d005ac2a4664e06e1a17206bdfc07920407b` |
| 16399260994 | m1r01-evidence-windows-e2e-run3 | 16231 | `316b89a96c464d172762d41c555c839e62dcd74336e6a52c5efc84f060be1577` |
| 16399066099 | m1r01-evidence-windows-e2e-run4 | 16255 | `51b1c7b8d6feafda88e70125c71d4eb900db6336faf22f49bad96c4e71f1291a` |
| 16399086142 | m1r01-evidence-windows-e2e-run5 | 16225 | `82b1d1ccd05df4bd4a6e44516ff0be18390c462dc308ab10d639e40e04d3a0ef` |
| 16399430994 | m1r01-evidence-windows-build-release | 23767875 | `5805c1bf4888e930badede88d522adb96281505cb6db5e62bc757dc096485fe6` |
| 16399355619 | m1r01-evidence-windows-build-debug-asserts | 23767254 | `5be38092144d8504b6d310bc24cda2ac8507ed147a469f1031f31b5bc057a53a` |
| 16395883913 | m1r01-evidence-windows-build-stubs | 32813 | `697f5ce6ac1e904e323501290fef16b9489b00cc5e14b79ecf043007ba609be9` |

Also on `c1f6877` (PR events, **MT** — merge tree into `phase03/integration-candidate`, not the final evidence):
server-ci 48529065576 success, contracts-v1 48529065586 success, phase04-win-agent-e2e 48529065582 success;
contracts-v1 push 48529053832 success (CE).

## All earlier R01 outcomes (retained)

| Run | Source | Event | Outcome |
|---|---|---|---|
| 48523881301 | `028ddf5` CE | push, phase04-m1-r01 | **failure**: Linux lifetime (ASan `heap-use-after-free` in `bb_br_ledger_get`; all four ASan loops 20/20 nonzero; MALLOC_PERTURB_ loops clean), Windows lifetime (page heap `0xC0000005` 20/20 on test_bridge_ctl, test_bridge_lifetime, both QA probes); **success**: server, Linux E2E, Windows release/debug/stubs, Windows TLS E2E **5/5 PASS** (BUSY in run 2 approve and run 3 revert, both handled; see M1_R01_REMEDIATION §R2) |
| 48523893383 / 48523893372 / 48523893442 | `028ddf5` **MT** | pull_request | phase04-win-agent-e2e, server-ci, contracts-v1: success |
| 48523881284 | `028ddf5` CE | push, contracts-v1 | success |
| 48527938254 | `defc817` CE (pre-fix + regression) | push, `[lifetime-only]` witness | **failure, expected**: Linux test_bridge 558 checks 1 failed (the new regression); Windows page heap all five executables `0xC0000005` (test_bridge 10/10), gdb frame `bj_int bbf_json.c:307 ← bb_br_ledger_get bb_bridge.c:344 ← send_due bb_bridge_ctl.c:339` (and `← bb_br_ledger_receive bb_bridge.c:415` in test_bridge); other jobs skipped by design |
| 48527948413 | `defc817` **MT** | pull_request phase04-win-agent-e2e | cancelled (superseded by the `c1f6877` push, the workflow's own concurrency group) |
| 48527948412 / 48527948416 / 48527938332 | `defc817` MT / MT / CE | server-ci / contracts-v1 PR / contracts-v1 push | success |

Windows real-backend E2E tally on M1-R01 sources (CE): 10 runs, 10 PASS, 0 R6 failures, 0 crashes (5 on `028ddf5`,
5 on the final `c1f6877`). Explicit syncs after approval/revert: 20; 3 met a stream-started round (BUSY) and were
resolved by waiting for that round, never by retrying blindly.

Local (engineering, not CI): Linux aarch64 zig cc Debug + asserts + fault injection, at `c1f6877`: test_bridge 558/0,
test_bridge_ctl 101/0, test_bridge_lifetime 20/0, test_agent_core 198/0 with MALLOC_PERTURB_ 0 and 165 (tcache off);
QA probes rc 0; qa_m1_bridge pass=45 fail=0; regression fails on the pre-fix `bb_bridge.c` and passes on the fix.
