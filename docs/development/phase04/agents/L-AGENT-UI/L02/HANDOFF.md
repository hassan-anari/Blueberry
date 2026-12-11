# PH04-L02 — Agent UI remediation: handoff

| | |
|---|---|
| Task | PH04-L02 Agent UI remediation of the eight independent QA findings (PR #70) + F-M1-07 local-action presentation |
| Branch / PR | `phase04/agent-ui-remediation` → Draft PR into `phase04/agent-bridge-m1` (PR number in the PR list; never merged by the agent) |
| Baseline (frozen input) | `1affa09466d23af56c16e9f78b85c805f3c37fe0` = head of `phase04/agent-bridge-m1` (operational Agent M1 candidate, PR #67) |
| Binding findings | independent QA PR #70 at `1aa4b1b66fceb2b3a925ad8c88fabfc1db86f1a5`, `qa/phase04/agent-ui/REVIEW.md` |
| Preserved | PR #48 (`phase04/agent-ui`, historical) and PR #70 (`phase04/qa-agent-ui`) are not touched; QA-owned paths are not modified |
| Status | **READY-FOR-TARGETED-AGENT-UI-DELTA-REVIEW** — final executable SHA `d7591436ff95b2a276573be5cadb0ade8649c028`; later commits are docs-only (this file). |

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

## Final state
- Final executable SHA: `d7591436ff95b2a276573be5cadb0ade8649c028` (checkpoint 3). Commits after it change only
  `docs/development/phase04/agents/L-AGENT-UI/L02/` (no source, test, CMake or workflow change).
- Findings (exact dispositions in `DISPOSITIONS.md`): QA-L-01, QA-L-02, QA-L-03, QA-L-04, L-O6, QA-L-05, QA-L-06,
  L-O7, L-O8 = FIXED; F-M1-07 = COVERED (all six card states through the real controller/ledger/binding, no simulated
  success); L02-N1 (new, found during QA-L-01) = FIXED (device-local versions cleared on re-bind and conversation create).
- Final CI @ `d7591436`, all **success**:
  - phase04-agent-ui 48533799966, job 149107733243: build (warnings as errors), ctest -L ui (incl. test_ui_agent_l02,
    test_ui_local_action), PR #70 QA probes before (baseline, 8 findings) and after (`QA-SUMMARY pass=124 fail=0
    finding=1 info=32`), product selftest 43/43 screenshots + 15 UIA walks, agent preview selftest 59/59 states
    (labelled fixture, synthetic data), imports system DLLs only.
    Artifact `blueberry-ph04-agent-ui-review-win64-d7591436ff95` id 16400548766, 89843194 bytes,
    SHA-256 `98e2cd806051f401270b94c20f85e360a578dad5813bc90d1477dbd33ff2ef28`; inner owner-review ZIP SHA-256
    `43c7358ebc31f8349d37a4326589b8e81bb7df7830eaea8f9bd8035a2507c622` (unsigned engineering build, NOT A RELEASE).
  - phase03-build 48533805189: release 149107752876, debug-asserts 149107753268, stubs 149107753366 (the
    `test_bridge_ctl` SEGFAULT seen once on 48528265084 @ `a3da03f` did not recur; it is the pre-existing M1 ledger
    lifetime defect under M1-R01 on the base branch, witness `defc817`; this delta does not touch bb_bridge*).
    Artifact `blueberry-ph03-win64-d7591436ff95` id 16400998173, SHA-256
    `8f630d66b95bb8c147de182ac5aa4ac1ac55d312be33bb20f9108767c100f9d1`.
  - phase04-win-agent-e2e 48533806885 (job 149107748403, real backend over TLS), server-ci 48533806893,
    contracts-v1 48533806897 / 48533794390.
  - phase03-e2e 48536059542, job 149115637277 (Linux, real backend): success.
- Capture classes: `ui-selftest-product/` = product build (AGENT-01 not connected); `ui-selftest-agent-preview/` =
  preview build with labelled synthetic fixture; `qa-probe/` = PR #70 independent probes; headless test screenshots
  (`ui/`) = test fixtures. Before captures: `evidence/before-4c78929/` and `evidence/baseline-1affa09/`; after: the
  artifact above (dock matrix HOME-01_OV-01-dock at 1280x720/1366x768/1440x900/1600x1000 x EN/FA x light/dark;
  AGENT-01_local-action-* for waiting/awaiting/cancelled/expired/refused/unavailable). effect_unknown has no preview
  capture (it needs an interrupted dispatch); it is asserted and captured by test_ui_local_action.
- NOT RUN: Narrator, physical IME, per-monitor DPI / non-100 % scale, manual pointer/hover. UIA is checked by
  automated tree walks only.
- Known, outside this delta: QA-M1-F01 explicit-sync BUSY race (phase03-e2e 48525508561 @ `ad96e98` failed at step
  16, passed on rerun and on `a3da03f` 48528774694); M1 ledger lifetime (above). Both owned by M1-R01 on the base.
- Base branch moved to `defc817` (M1-R01); not merged in (baseline `1affa09` by instruction); no overlapping files.
- PR #48 and PR #70 untouched. No merge, force-push or deployment.

## Checkpoints
| # | Remote SHA | Content |
|---|---|---|
| 0 | (this commit; SHA in the PR) | plan + baseline verification evidence [skip ci] |

## Next action
Implement items 1–7 in `src/ui` (L-AGENT-UI paths + the minimal B-UI dock frame correction), tests in `tests/ui/agent`.
