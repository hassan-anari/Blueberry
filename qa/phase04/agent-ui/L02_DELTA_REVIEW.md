# PH04-L-QA02 Agent UI delta review (PR #76)

Status: **FINAL**, 2026-12-10.

## 1. Identities reviewed

| Item | Value |
|---|---|
| Executable reviewed | `d7591436ff95b2a276573be5cadb0ade8649c028` (L02 checkpoint 3, L02-N1) |
| Records head | `161fa369f0886fdb3442cb3cf1f6346919d123d4`. The diff `d759143..161fa36` touches only `docs/…/L02/DISPOSITIONS.md` and `HANDOFF.md`. |
| Base | `1affa09` (pre-M1-fix bridge) |
| M1 accepted | `c1f68774803ba1fc7590a04b60dfe266bfde7ef4` (QA PR #72 `b2279be`) |
| QA probes | Byte-identical to PR #70 `1aa4b1b`: `qa_agent_ui.c` c1cad330…, `qa_dock_control.c` 016534bf…, `qa_hook.cmake` 7c574781…, `qa_targets.cmake` 4688fae9… |

### CI (all `success`, attempt 1)

| Run | Workflow | Event | Checkout ("HEAD is now at") | Identity |
|---|---|---|---|---|
| 48533799966 | phase04-agent-ui (job 149107733243) | workflow_dispatch | `d759143` | commit-exact |
| 48533805189 | phase03-build (release, debug-asserts, stubs) | workflow_dispatch | `d759143` | commit-exact |
| 48536059542 | phase03-e2e (Linux) | workflow_dispatch | `d759143` | commit-exact |
| 48533794390 | contracts-v1 | push | `d759143` | commit-exact |
| 48533806885 | phase04-win-agent-e2e (Windows + M1 bridge over TLS) | pull_request | `a000a8a` = merge of `d759143` into the PR base | **merge tree only** |
| 48533806893 | server-ci | pull_request | merge tree | merge tree |
| 48533806897 | contracts-v1 | pull_request | merge tree | merge tree |

### Artifacts

| Artifact | ID | SHA-256 (zip digest) |
|---|---|---|
| UI review artifact `blueberry-ph04-agent-ui-review-win64-d7591436ff95` | 16400548766 | `98e2cd806051f401270b94c20f85e360a578dad5813bc90d1477dbd33ff2ef28` (re-hashed locally: match) |
| Product `blueberry-ph03-win64-d7591436ff95` | 16400998173 | `8f630d66b95bb8c147de182ac5aa4ac1ac55d312be33bb20f9108767c100f9d1` |
| Debug-asserts evidence | 16398554947 | `1eed2ef5…a714ef` |
| Windows E2E evidence | 16399824053 | `a72ad964…b52b` (merge tree) |

Commit-exact results from run 48533799966:
- ctest: 31/31 passed. `test_agent_core` 198/0, `test_bridge` 484/0, `test_bridge_ctl` 78/0, `test_ui_agent` 70/0, `test_ui_agent_l02` 181/0, `test_ui_local_action` 70/0.
- Screenshots: `test_ui_agent` 35, `test_ui_agent_l02` 38, `test_ui_local_action` 17.
- Product selftest: 43/43 screenshots, 15/15 UIA walks. Preview selftest: 59/59 states, 17/17 UIA walks.
- QA probes: 124 PASS, 0 FAIL, 1 FINDING (U-05), 32 INFO. QA-DOCK: 1280, 1366 and 1440 all inside the window; missing-close 0.

## 2. Original findings: delta verdict

| Finding | Before (PR #70) | Now | Evidence |
|---|---|---|---|
| QA-L-01 versions not switchable | Medium, open | **FIXED** (verified on evidence; no independent QA probe) | UIA `uia_AGENT-01_versions_en-dark.tsv`: "Previous version" button disabled at 1/2, "Next version" button enabled, "Version 1 / 2". `test_ui_agent_l02` switching asserts 181/0. Captures `AGENT-01_versions_{en-dark,fa-light}`. |
| QA-L-02 device-local limitation only in a tooltip | Low | **FIXED** | "versions known on this device" is a visible text element in the UIA tree. |
| QA-L-03 stream re-pins, no jump-to-latest | Medium, open | **FIXED** | QA probe V-01 now passes (no re-pin while the reader is scrolled up). UIA shows a "Jump to latest" button. |
| QA-L-04 / L-O6 Send enabled during Retry-After | Low | **FIXED** | QA L-02 passes (Send not exposed as enabled, visually or in UIA); L-03 and L-04 pass (nothing sent, draft kept). |
| QA-L-05 dock off-window below 1440 | Medium (pre-existing) | **FIXED** | QA RS-10 to RS-13 pass; QA-DOCK 1280 and 1366 now inside the window (they were outside). |
| QA-L-06 focus not returned | Low | **FIXED** | QA AP-13i returns focus to "Review change" and DL-03i to "Conversation actions" (both were "(none)"). |
| L-O7 running step in an unknown run | Low | **FIXED (rendered)** | U-05i: visible "running" label 0; the step data stays `started`. See §5. |
| L-O8 preview duplication | Cosmetic | **FIXED** (harness) | Each preview state starts on a fresh fixture. |

## 3. F-M1-07 local-action cards

The test is `test_ui_local_action` (70/0, 17 captures). It drives the real `bb_brc` controller, the real workspace ledger (`bb_br_store_workspace`), the real catalogue binding and the real shell router. The labelled fixture only acks requests and receives outcomes.

| State | Result |
|---|---|
| waiting | PASS. No workspace is open, nothing is recorded or sent. |
| awaiting confirmation | PASS. The confirmation is recorded and acknowledged; Open / Don't open are offered and nothing has run (1600 and 1280). |
| cancelled | PASS. Reported as `cancelled`, no navigation, Open removed. |
| unavailable | PASS. PLAN-04 is refused with `route_not_available` and Open is never offered. |
| expired | PASS. Open is never offered. |
| refused (other account) | PASS. Never recorded and never acknowledged (the ack count is unchanged). |
| effect_unknown | **PASS (real).** The ledger row is set to DISPATCHING through the bridge API, the shell is destroyed and recreated, and recovery shows "May have run. It is not repeated automatically." The router stays on AGENT-01 (never re-run) and no Open control appears. The screenshot was inspected: the card shows the reason, the digest and "Result recorded by the server", with no preview-only state. |
| succeeded | PASS. Open drives the real router to HOME-01 and the outcome is reported. |

Other checks:
- **EN/FA:** both looks are captured for each state.
- **UIA:** preview walks of six local-action states with no unnamed focusables (`unnamed_focusables()==0`).
- **Duplicate execution:** protection for the same action id comes from the M1 ledger. It is accepted in PR #72 and re-run here on the merged tree (`test_bridge_ctl` 101/0, `test_bridge_lifetime` 20/0).
- **Observation (Info, QA-L2-I01):** under the effect-unknown card, the message-level Regenerate icon is still present. It creates a new chat turn, and any new action needs a new action id and a new confirmation, so this is not re-execution.
- **Keyboard:** physical keyboard use is covered only by the UIA invoke/focus pattern; it is deferred to the physical gate.

## 4. L02-N1

`bb_agent.c` sets `nbranches = 0` on re-bind and on conversation create. It is covered by the regression in `test_ui_agent_l02` and the preview "versions" state. **PASS**, on code review plus the author test. No independent QA probe was run.

## 5. U-05 disposition

The probe counts model data (`tool_status == "started"`), not what is rendered. The rendered check (U-05i: visible "running" label 0) passes, and the DISPOSITIONS state the step is shown as "outcome unknown" with no spinner. Keeping the provider's raw state is truthful.

Disposition: **non-blocking, probe-definition artefact.** QA follow-up QA-L2-P01 will key U-05 on the rendered label.

## 6. Integration handoff (PR #67 `c1f6877` + PR #76 `d759143`)

**Trial merge.** Merging `d759143` with `c1f6877` (`git merge --no-commit`) completes with **no conflicts**. Five files overlap and auto-merge: `src/ui/agent/bb_agent.c`, `src/ui/agent/bb_agent.h`, `src/ui/bb_shell_agent.c`, `tests/ui/agent/CMakeLists.txt` and `.github/workflows/phase04-agent-ui.yml`.

**M1 corrections preserved in the merged tree:**
- The bridge sources (`src/ui/agent/bb_bridge*`) and `src/core` are byte-identical to `c1f6877`. PR #76 does not touch them, so the ledger memory safety, catalogue binding and recovery fixes come through unchanged.
- Shell teardown keeps the accepted order: `bb_agent_free` then `bb_brc_free` (`bb_shell_agent.c:199-200`). Attach stays at line 159.

**Merged tree, local Linux runs (zig cc, debug, malloc poisoning):**

| Test | Result |
|---|---|
| `test_bridge` | 558/0 PASS |
| `test_bridge_ctl` | 101/0 PASS |
| `test_bridge_lifetime` | 20/0 PASS |
| `test_ui_local_action`, `test_ui_agent_l02`, `test_ui_agent` | **NOT RUN to completion.** See below. |

The three UI suites did not complete in this sandbox:
- Debug builds ran single-threaded at 100% CPU and passed the 100 s limit with no output.
- Release builds died with SIGILL at start-up under the sandbox toolchain.

This is not attributed to the merge. Those suites are qualified on Windows only, and on Windows they pass commit-exact at `d759143`.

**Handoff rule.** `d759143` on its own is based on `1affa09`, so it carries the **pre-fix** M1 bridge, including the ledger use-after-free that QA-M1 found at `028ddf5`. PR #76 must **not** ship or be accepted as a product build on its own. Integrate onto `c1f6877` (or on top of PR #67), taking the bridge from M1 unchanged.

Then run the combined exact-head regression on the merge commit:
- The Windows Agent UI workflow (31 ctest, both selftests, QA probes).
- The Windows real-backend E2E. It currently has merge-tree evidence only (`a000a8a`).
- The M1 lifetime / ASan / page-heap jobs.

Neither branch was modified. The trial worktree is local only.

## 7. Genuine remaining blockers (Agent UI component)

**None.**

Non-blocking follow-ups:

| ID | Severity | Item |
|---|---|---|
| QA-L2-P01 | QA-owned | Re-key probe U-05 to the rendered label. |
| QA-L2-I01 | Info | Regenerate under an effect-unknown card. |
| (open) | — | QA-L-01 switching and L02-N1 were verified by evidence and author tests, with no independent QA probe. |

## 8. Component acceptance vs deferred product gates

**Accepted at component level (commit-exact `d759143`):**
- All six QA-L findings, plus L-O6, L-O7 and L-O8.
- F-M1-07 operational cards.
- L02-N1.
- Layout, EN/FA, RTL, light/dark and narrow-window evidence.

**Deferred, not accepted here:**
- Combined Native 1.5.0 integration and the combined M1 + Agent UI exact-head regression. This is the condition of this verdict.
- PLAN-04 navigation and the Undo UI.
- Physical Narrator, IME, per-monitor DPI, manual pointer and keyboard checks.
- E2 product acceptance.
- M1b, the engine adapters and live providers.

## 9. Verdict

**FINAL-AGENT-UI-DELTA-VERDICT: CONDITIONAL GO.**

The Agent UI component at `d7591436` (records `161fa36`) is accepted, with no genuine blockers.

Condition: ship only as an integration on M1 `c1f6877`, with the combined exact-head regression green. `d759143` alone carries the pre-fix bridge.

This supersedes the PR #70 GO WITH CONDITIONS (QA-L-01, QA-L-03), because both are now fixed.
