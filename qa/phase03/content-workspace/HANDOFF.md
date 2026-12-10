# PH03-W-QA01 — Content Workspace independent acceptance — HANDOFF

**Status: FINAL-INDEPENDENT-CONTENT-WORKSPACE-VERDICT**

| Item | Value |
|---|---|
| Reviewed PR | #73 `phase03/content-workspace` (Draft) — https://github.com/hassan-anari/Blueberry/pull/73 |
| Reviewed documentation head | `3a6f727549b68f83761636c81ce604496cc95084` (QA branch base; docs-only over 506236a) |
| Executable source under review | `506236ad3c688b99bdb15957bc9ee3dcf4fd320a` |
| Author CI run | 48509989941 (verified, PROVENANCE.md) |
| QA branch / PR | `phase03/qa-content-workspace` → `phase03/content-workspace`, Draft PR #77 — https://github.com/hassan-anari/Blueberry/pull/77 |
| QA workflow | `.github/workflows/qa-phase03-content-workspace.yml` (the one dedicated QA workflow) |
| QA Windows run (green) | **48521553639** on QA head `53692b6d422d432959c26a93a5dbf8890c4c04df` — https://github.com/hassan-anari/Blueberry/actions/runs/48521553639 — jobs release 149065298364, debug-asserts 149065297985 |
| QA failed runs (kept) | 48519366798, 48520097349 (overlay step: Windows path / no diffutils in MSYS2 base), 48520754482 (QA probe `%zu` under MinGW ms_printf checking). QA-workflow defects only; no reviewed code involved. |

## Verdicts

| Dimension | Verdict |
|---|---|
| Supported component behaviour | **CONDITIONAL — NOT ACCEPTED as is** (F-01, F-02, F-03 required; F-04, F-05, F-06 same pass) |
| Design and accessibility | **ACCEPTED WITH NOTES** (D-1…D-7 Low; focus ring and FA screen-reader order not verified) |
| Authorization | **V1 ACCEPTED**; shared/team workspaces **NOT READY** (REQ-W01-05 blocking precondition; F-06.1 now) |
| Live integration | **NOT RUN / NOT ACCEPTED** (storage-level ACK/refusal only; gates G-LIVE, G-OWNER open) |
| Product completeness | **NOT COMPLETE (by design)** — supported slice only |

Details: REVIEW.md §6; findings FINDINGS.md; matrix ACCEPTANCE_MATRIX.md; provenance PROVENANCE.md.

## Windows reproduction (QA run 48521553639, exact source 506236a, identity gate PASS)

| Check | Author (48509989941) | QA release | QA debug-asserts |
|---|---|---|---|
| Reviewed CTest suites | 128/128, skipped 0 | 128/128 (`not_passed=0`), skipped 0 | 128/128, skipped 0 |
| `test_ui_content` | 154/0 | 154/0 | 154/0 |
| Win32 self-test screenshots | 35/35 | 35/35 | 35/35 |
| UIA walks | 13/13 | 13/13 | 13/13 |
| `qa_w01_content` (QA probe) | — | 397 checks pass; **8 PASS / 11 DEFECT** | identical outcome |

The QA probe is registered through a runner-local scratch copy with exactly one appended include line in
`tests/ui/CMakeLists.txt`; `overlay.txt` proves the reviewed bytes (sha256 `b5b55411…`) are unchanged. The committed
reviewed tree is never edited (identity gate: no path outside `docs/`, `qa/` and the QA workflow differs from 506236a).
Local engineering signal (not a substitute): Linux zig cc 0.17.1 — `test_ui_content` 154/0, `qa_w01_content` same
8 PASS / 11 DEFECT.

## Artifacts — separate, labelled

| Label | Artifact | id | SHA-256 (Actions ZIP digest) | Contents |
|---|---|---|---|---|
| **QA evidence — release** | `qa-w01-evidence-release-1` | 16393910072 | `5fc47a491e7add776b1bbda7746f0979ec253bd46118f3c8a087c77cff662142` | logs, junit, qa_w01_summary, overlay proof, W01 + QA screenshots, self-test screenshots/UIA, SHA256SUMS — **no executable** |
| **QA evidence — debug-asserts** | `qa-w01-evidence-debug-asserts-1` | 16393032518 | `e7ff5cae2833f12613a3f3281318b000d4dd2650aca7d441a4f500187f64c01a` | same set — **no executable** |
| **Runnable QA reproduction build** (engineering, unsigned, NOT a release) | `qa-w01-repro-win64-506236ad3c68` | 16392219750 | `515984cb80ff2c410b588ea99d66e9f1ac2170db3408f2e39c61a969d27ac82d` | `blueberry.exe` sha256 `d798e94c1b5e30a70ba89cb75e5e8cc4fe148369ce522d953e0cce105613d2b4` (embeds source 506236a), BUILD_CONFIG, licenses/ — **no evidence** |

Links: https://github.com/hassan-anari/Blueberry/actions/runs/48521553639 (Artifacts section). Historical author
artifacts 16385876321 / 16387176046 / 16386140910 were verified, not rebuilt or repackaged.

## Required corrections (author, B-UI only; no contract, server, role-system or Agent change)

1. F-01 brief buffers sized for 2000 code points; rewrite only edited members; refuse edit if a loaded member did not fit.
2. F-02 title buffers sized for 500 code points (input + display).
3. F-03 re-read and refuse before creating a first brief when one now exists.
4. F-04 board not capped silently (or "showing N of M", newest kept).
5. F-05 history keeps the newest 64 incl. the head.
6. F-06 count/show `failed` (refused) ops with their reason; clear the stale "waiting to sync" save message on re-read.
Re-verification: re-run this workflow on the fixed head; Q03b/c/d, Q04, Q06, Q07, Q08a/b, Q09/b/c must turn PASS.

## Open gates (preserved)

- **G-LIVE** Windows ↔ backend sync E2E for content_item/brief (accept, stale, refused).
- **G-OWNER** physical owner GUI acceptance on Windows with a populated workspace (CI real window covers only the
  no-workspace state).
- **REQ-W01-05** before `team_roles` is enabled; REQ-W01-01…04 remain interface obligations.

## Not done (by rule)

No reviewed source edit, contract change, provider call, engine activation, deployment, merge or force-push. All QA
pushes were fast-forward commits on `phase03/qa-content-workspace`.
