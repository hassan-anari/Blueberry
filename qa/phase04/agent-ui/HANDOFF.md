## PH04-L-QA02 (current): final targeted Agent UI delta review. IN PROGRESS, 2026-12-10

**Frozen inputs**

| Item | Value |
|---|---|
| PR | #76 `phase04/agent-ui-remediation` |
| Exact executable | `d7591436ff95b2a276573be5cadb0ade8649c028` |
| Records head | `161fa36` (docs only: L02 DISPOSITIONS.md + HANDOFF.md) |
| Base | `1affa09` |
| Accepted M1 | `c1f6877` (PR #72 at `b2279be`) |

**CI**

| Run | Workflow | Event |
|---|---|---|
| 48533799966 | phase04-agent-ui | dispatch, commit-exact |
| 48533805189 | phase03-build | dispatch, commit-exact |
| 48536059542 | phase03-e2e | dispatch, commit-exact |
| 48533794390 | contracts | push, commit-exact |
| 48533806885 | Windows E2E | pull_request, merge tree: check its "HEAD is now at" |
| 48533806893 | server | pull_request, merge tree |
| 48533806897 | contracts | pull_request, merge tree |

All seven succeeded.

**Continuation, if interrupted**
1. Read the logs of the seven runs (QA probes 124/0/1, U-05, selftest 43/43, UIA 15, preview 59/59).
2. Do a trial merge of `d759143` with `c1f6877` (overlap: `bb_agent.c/.h`, `bb_shell_agent.c`, `tests/ui/agent/CMakeLists.txt`, `phase04-agent-ui.yml`).
3. Write DELTA_REVIEW.md with FINAL-AGENT-UI-DELTA-VERDICT.

No QA CI run is planned; the evidence is the author's commit-exact runs plus my local review.

# PH04-L-QA01 — Independent component acceptance of the native Agent UI (PH04-L01) — QA handoff

| Field | Value |
|---|---|
| Review target | PR #48 `phase04/agent-ui` (Draft) |
| Reviewed final HEAD | `1ff36a1519c6145d1b30f73644dc24b9623d432c` (docs-only over the tested executable) |
| Exact tested executable source | `a44523e1496083486d9b83f535ac3967c6cad148` |
| QA branch / Draft PR | `phase04/qa-agent-ui` (created at `1ff36a1`) → `phase04/agent-ui` (do not merge) |
| QA-owned paths | `qa/phase04/agent-ui/**` + one workflow `.github/workflows/qa-phase04-agent-ui.yml` |
| Out of scope | PR #67 (not the baseline), product transport binding (IR-L-01/02), live providers (G10), Discovery (G01), operational acceptance |

## Rules
No reviewed source edits, no contract change, no provider call, no deployment, no merge, no force-push.
Reviewed executables are downloaded from artifact 16314684933 and hash-verified, never rebuilt for visual acceptance.
Physical IME, Narrator, per-monitor DPI and manual pointer checks are NOT RUN unless genuinely exercised.

## Progress
- [x] CP-01: branch `phase04/qa-agent-ui` created at `1ff36a1` (= PR #48 head); Draft QA PR opened.
- [x] CP-02: QA probes + QA workflow pushed (before Windows runs). Local pre-check (Linux aarch64 headless, zig cc,
      NOT Windows evidence) at a44523e: author suites reproduce (test_agent_core 198/0, test_ui_agent 70/0, 35 shots);
      qa_agent_ui 116 PASS / 0 FAIL / 5 FINDING (pre-Windows, harness may still change).

## Files (QA-owned)
| File | Purpose |
|---|---|
| `qa_agent_ui.c` | focused checks: headless CUI shell + author's labelled fixture, real CUI input, a11y tree |
| `qa_hook.cmake`, `qa_targets.cmake` | add `qa_agent_ui` to a QA build via `-DCMAKE_PROJECT_INCLUDE` (no reviewed file changed) |
| `verify_identity.py` | artifact provenance, digests, product/preview separation, author counts, screenshot/UIA integrity |
| `qa_dock_control.c` | OV-01 dock fit at 1280/1366/1440 (also the bf29a61 negative control) |
| `qa_uia_probe.ps1` | out-of-process UIA + SendKeys probe of the reviewed exes in a real window |
| `.github/workflows/qa-phase04-agent-ui.yml` | the one QA workflow: identity / windows-reviewed / windows-qa-build |

## Reproduce
* CI: push to `phase04/qa-agent-ui` (paths above) or dispatch `qa-phase04-agent-ui`.
* Local probes: `cmake -S <a44523e checkout> -B build -G Ninja -DBB_FETCH_DEPS=ON -DCMAKE_PROJECT_INCLUDE=$PWD/qa/phase04/agent-ui/qa_hook.cmake && cmake --build build --target qa_agent_ui && ./build/qa_agent_ui`
- [x] Windows QA run 48425696813 (QA SHA 1a82781): windows-reviewed success, windows-qa-build success (author suites
      27/27 incl. 198/0 and 70/0; qa_agent_ui 116/0/5), identity 1 FAIL = QA regex for the author's ctest summary line
      (fixed in CP-03; the author line reads "100% tests passed out of 27").
- [x] Visual review of the 32 preview + 35 product captures; dock clipping at 1280/1366 found; negative control on
      bf29a61 (Linux headless, qa_dock_control) shows it pre-exists in the accepted shell.
- [x] CP-03: probes extended (dock fit, product UIA in FA), identity regex fixed (`507653a`; run 48428486318 failed on a
      QA-file -Werror only); fix `c3487e6`.
- [x] **Final Windows run 48431675459 on QA `c3487e6`: all three jobs success.** identity 34/0; reviewed exes re-run
      (product 35/35 byte-identical, preview 24/32 identical + 8 spinner/path-only, idle PASS, UIA probe all PASS);
      author suites 27/27 (198/0, 70/0, 35 shots); qa_agent_ui 117 PASS / 0 FAIL / 8 FINDING.
- [x] REVIEW.md with findings, acceptance matrix and FINAL-AGENT-UI-QA-VERDICT.


## Status: STOPPED at FINAL-AGENT-UI-QA-VERDICT (2026-12-10)
* UI component (PH04-L01 at `a44523e` / head `1ff36a1`): **GO WITH CONDITIONS** — fix or owner-waive QA-L-01 and
  QA-L-03 (Medium) before merge; QA-L-02/04/06, L-O7, L-O8 tracked; QA-L-05 pre-existing shell (B-UI).
* Product integration: **NOT ACCEPTED — BLOCKED** on IR-L-01/02/03 (separate gate).
* Final QA evidence: run 48431675459 (QA `c3487e6`), artifacts qa-ph04-agent-ui-identity / -windows-reviewed /
  -windows-qa-build (30 days). The last QA commit (this file + REVIEW.md) is docs-only `[skip ci]`.
* Next action: none for E-QA. If PR #48 changes beyond docs after `a44523e`, update `REVIEWED_SOURCE`/hashes in the QA
  workflow and `verify_identity.py`, then re-run the workflow on the new exact SHA.
