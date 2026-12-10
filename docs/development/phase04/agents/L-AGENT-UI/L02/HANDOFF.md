# PH04-L02 — Agent UI remediation: handoff

| | |
|---|---|
| Task | PH04-L02 Agent UI remediation of the eight independent QA findings (PR #70) + F-M1-07 local-action presentation |
| Branch / PR | `phase04/agent-ui-remediation` → Draft PR into `phase04/agent-bridge-m1` (PR number in the PR list; never merged by the agent) |
| Baseline (frozen input) | `1affa09466d23af56c16e9f78b85c805f3c37fe0` = head of `phase04/agent-bridge-m1` (operational Agent M1 candidate, PR #67) |
| Binding findings | independent QA PR #70 at `1aa4b1b66fceb2b3a925ad8c88fabfc1db86f1a5`, `qa/phase04/agent-ui/REVIEW.md` |
| Preserved | PR #48 (`phase04/agent-ui`, historical) and PR #70 (`phase04/qa-agent-ui`) are not touched; QA-owned paths are not modified |
| Status | **CHECKPOINT (not final acceptance)** — all eight findings fixed + F-M1-07 coverage; final CI on the last SHA pending. See "Current state". |

## Frozen inputs read
AGENTS.md; `qa/phase04/agent-ui/REVIEW.md` + `HANDOFF.md` (PR #70 @ `1aa4b1b`); M1 docs under
`docs/development/phase04/agent-bridge/` (HANDOFF, M1_IMPLEMENTATION, M1_EVIDENCE, ACCEPTANCE_MATRIX, DECISIONS_M1);
L-AGENT-UI docs (OBSERVATIONS L-O1…L-O9, TEST_EVIDENCE, IMPLEMENTATION); `docs/backend-v1/AGENT_CHAT_UX.md`,
`CHAT_VISUAL_SPEC.md`; `docs/design/specifications/SCREEN_SPECIFICATIONS.md` (OV-01: trailing edge, mirrored in RTL,
"Overlays content below 1280 px instead of pushing it"; minimum window 1280 × 720), `COMPONENT_SPECIFICATIONS.md`
(Agent dock 320–480 px), `OWNER_DECISIONS.md` #10 (open *overlay* Agent Dock), frozen prototype
`docs/design/prototype/src/screens/09-shared-overlays.mjs` (OV-01 overlay: below the 74 px top bar, 12 px insets,
radius 12, floating shadow, trailing edge).

## Step 1 — each finding verified on the new baseline BEFORE any code change
The QA's own probes (`qa_agent_ui.c`, `qa_dock_control.c` from PR #70, used read-only from a copy outside the tree via
`-DCMAKE_PROJECT_INCLUDE`) were rebuilt against `1affa09` (Linux aarch64 headless, zig cc / clang 22, Debug + asserts +
fault injection; **engineering evidence, not Windows evidence**). Result: `QA-SUMMARY pass=117 fail=0 finding=8 info=32`
(identical totals to the QA's Windows run 48431675459 on `a44523e`). Logs: `evidence/baseline-1affa09/`.

| Id | Reproduced on `1affa09` | Probe line |
|---|---|---|
| QA-L-01 | yes | B-03b "no control switches between versions" |
| QA-L-02 | yes | B-07 "limitation … only a hover tooltip" |
| QA-L-03 | yes | V-01 "re-pins … no Jump to latest" (`run row visible after scrolling up: 0; after more stream: 1`) |
| QA-L-04 / L-O6 | yes | L-02 "Send is exposed enabled (visually and to UIA) during Retry-After" |
| QA-L-05 | yes | RS-10/RS-11/RS-12; `qa_dock_control`: 1280×720 and 1366×768 Close at x 1352…1382 OUTSIDE, 1440×900 inside |
| QA-L-06 | yes | AP-13i / DL-03i "focus after Escape … '(none)'" |
| L-O7 | yes | U-05 "a tool step still reads 'running' after the run ended unknown" |
| L-O8 | yes (source) | `agent_preview_main.c`: ST_UNKNOWN / ST_FAILED / ST_BLOCKS / ST_STOPPED / ST_RATE send into the conversation left selected by the previous state, and both locale variants of a state run `prepare` again on the same fixture server |

## Plan (dispositions are recorded in DISPOSITIONS.md as the work lands)
1. QA-L-01/02: prev/next version controls on the existing version label (model's device-local known branches,
   existing `bb_agent_switch_branch` = PATCH active_branch_id; no new API); the IR-L-04 limitation as visible text in
   the accessibility tree.
2. QA-L-03: follow only near the bottom, keep the reading position, "Jump to latest" control (AGENT-01 and dock).
3. QA-L-04: Send disabled visually, functionally and in UIA during Retry-After; draft kept; restored at expiry
   (needs a composer send-availability option: vendored CUI patch, recorded in PROVENANCE).
4. QA-L-05: below the push breakpoint the open dock uses the frozen overlay geometry instead of pushing the content;
   Close, composer and Send inside the window at 1280×720 / 1366×768 / 1440×900 / 1600×1000, EN/FA, light/dark.
5. QA-L-06: focus back to the opener of OV-04 / OV-09; predictable fallback when the opener is gone.
6. L-O7: a step left `started` in a terminal run is not drawn with the running spinner; shown "outcome unknown".
7. L-O8: preview states isolated (own fixture server + own conversation per state and variant).
8. F-M1-07: local-action card visuals + UIA for every state through the real controller and ledger.
9. Validation: targeted Windows CI (phase04-agent-ui) + regression workflows on the exact final SHA.

## Current state (updated continuously)
- HEAD: see the PR head (this commit). Earlier checkpoints: `9e305fd` (1), `4566100` (2), `df784e4`, `3657937`, `ad96e98`, `a3da03f`.
- COMPLETED: QA-L-01/02, QA-L-03, QA-L-04/L-O6 (BB-CUI-007), QA-L-05 (overlay < 1440 px), QA-L-06, L-O7, L-O8 (preview
  isolation + fixture id base), F-M1-07 (test_ui_local_action + preview states), L02-N1 (found while fixing QA-L-01: a
  re-bind / new conversation inherited the previous conversation's device-local versions; `bb_agent.c` now clears them on
  `set_transport` and conversation create; regression in test_ui_agent_l02). Dispositions: `DISPOSITIONS.md`.
- Local (Linux aarch64 headless, zig cc, Debug): test_agent_core 198/0, test_bridge_ctl 78/0, test_bridge 484/0,
  test_ui_agent 70/0, test_ui_agent_l02 181/0, test_ui_local_action 70/0, test_ui_shell/idle/a11y/overlay PASS;
  QA probes (PR #70, unchanged) `pass=124 fail=0 finding=1` (the one is U-05's data count, see DISPOSITIONS L-O7).
- CI (Windows unless noted):
  - phase04-agent-ui 48524057073 @ `3657937`: build + ctest -L ui PASS (incl. new suites), QA probes after-fix
    `qa_dock_control` 1280/1366/1440 inside; preview selftest FAILED (#18 OV-07-rate-limited "no transcript" after the
    L-O8 isolation) -> fixed in `a3da03f`.
  - phase04-agent-ui 48527903047 @ `a3da03f`: ctest PASS; preview selftest FAILED (#24/#25 versions: device-local
    versions carried across fixture servers = product defect L02-N1) -> fixed in the next checkpoint; re-run pending.
  - phase04-win-agent-e2e 48525405290 @ `ad96e98`: PASS (real backend, Windows).
  - phase03-e2e (Linux, real backend): `ad96e98` 48525508561 FAILED twice at step 16 (`bb_online_sync_now` BUSY race =
    QA-M1-F01, owned by M1-R01, fixed on the base branch in `ef9c006`; not in this delta); `a3da03f` 48528774694 PASS
    20/0; baseline `1affa09` 48528148344 + 48528780491 PASS.
  - phase03-build 48528265084 @ `a3da03f`: stubs PASS; release FAILED: `test_bridge_ctl` SEGFAULT (pre-existing M1 ledger
    lifetime defect under M1-R01 on the base branch, `defc817` witness; this delta does not touch bb_bridge*); debug
    pending.
- Base branch moved: `phase04/agent-bridge-m1` is now `defc817` (M1-R01, another owner). Not merged in (baseline is
  `1affa09` by instruction); `git merge-tree` of this branch with `defc817`: no conflict, no overlapping files.
- REMAINING: re-dispatch phase04-agent-ui on the final SHA (preview selftest green), phase03-build on the final SHA,
  download the final artifact, record SHA-256 + after captures list, flip Status to READY.
- NEXT: dispatch phase04-agent-ui + phase03-build at this checkpoint's SHA.

## Checkpoints
| # | Remote SHA | Content |
|---|---|---|
| 0 | (this commit; SHA in the PR) | plan + baseline verification evidence [skip ci] |

## Next action
Implement items 1–7 in `src/ui` (L-AGENT-UI paths + the minimal B-UI dock frame correction), tests in `tests/ui/agent`.
