# PH03-W01-INT01 — CONTENT-WORKSPACE-INTEGRATED (2026-12-10)

- Promoted baseline: `phase03/integration` = `21c995f507a5d31a1eed7c4160638daf6d445de3` (fast-forward from `c2572623458c30697067e02d8f22e0acbda2e91a`, no force; owner-approved scoped promotion). Tree `db12200a65b8c0581a7ab873b0a91d4b129e2da6`. Parents: c257262 (Foundation 1.5.0), a5a3e35 (PR #73 head; executable 7a0fa41). PR #73 merged with merge commit 21c995f.
- Validation (head-exact 21c995f, attempt 1, success): phase03-build 48558811903 (release/debug-asserts 143/143, 0 skipped; stubs 64/64, 8 config skips; test_ui_content 154/0, bounds 1277/0, window 123/0; self-test 35/35; UIA 13/13; contract 1.5.0, source 21c995f); phase03-e2e 48558818434; phase03-win-e2e 48558824278; server-ci 48558831038; contracts-v1 48558837839 / 48558758768.
- Runnable Windows engineering artifact (separate): 16413197114 (exe sha256 536a55f01182bbc234607568ff9fe0993b25e7eb498b370dc7360f264f316c4a, embeds 21c995f). Evidence: release 16411587708, debug-asserts 16412417115, stubs 16412325673.
- phase03-w01-content: not run on the candidate. Owner accepted equivalent executed evidence (the three W01 suites inside phase03-build on the exact candidate); this is not a coverage waiver.
- CI maintenance note: `phase03-w01-content.yml` has no `workflow_dispatch` and its push trigger is limited to `phase03/content-workspace`, so it cannot run on an integration candidate or on `phase03/integration`. Future CI maintenance should add a dispatch/`ref` input or integration-branch triggers.
- QA PR #77 closed as completed, unmerged; branch and evidence retained. Independent QA evidence above (QA01/QA02) unchanged.
- Carry-forward obligations recorded on Issue #79 (open, not resolved): G-LIVE, G-OWNER (incl. physical >100% DPI), atomic cross-device brief uniqueness, REQ-W01-01..05, D-4, P03-D-29, N-1, N-2, N-3, owner review of Persian `cnt.*` strings.
- Not done (out of scope): merge to main, deployment, engine activation, PR #81 / Content Domain R-01/R-02 branch untouched.

# Content Workspace QA — HANDOFF

**Current status: FINAL-CONTENT-WORKSPACE-DELTA-VERDICT (PH03-W-QA02, 2026-12-10).** Details: DELTA_REVIEW.md.
The PH03-W-QA01 record below is preserved unchanged.

## PH03-W-QA02 (delta acceptance of R01)

| Item | Value |
|---|---|
| Executable candidate / docs head | `7a0fa41aae40cfef470b69b70ecfcd2dbea76017` / `a5a3e353a0545dac19a5acc237510ac18674a39f` (docs-only delta) |
| Foundation 1.5.0 | `c2572623458c30697067e02d8f22e0acbda2e91a` (`phase03/integration` = `phase03/integration-candidate`, PR #73's base) |
| QA checkpoint | `acedc3e7b58cf4431973161d7a6b662f3a7ba223` (delta probe + workflow parameters) |
| QA Windows run | **48555482167** success: candidate release 132/132, candidate debug-asserts 132/132, trial-merge release 145/145; original probe 19/0, delta probe 11/0, self-test 35/35, UIA 13/13, window 10/10 in all three |
| QA artifacts | evidence candidate-release 16409473804, candidate-debug 16410843411, trial-merge 16410898705; runnable QA repro 16409763626 (exe `9820002c…3dd9`, NOT a release) |
| Author evidence verified | runs 48542322766, 48542316864, 48542316683, 48542325419, 48542325497; artifacts 16404696724 (exe `ab16a973…2aa4`), 16404481761, 16403836574 |

| Dimension | Verdict |
|---|---|
| Component behaviour (supported slice) | **ACCEPTED** (F-01…F-08 CLOSED) |
| Design | **ACCEPTED** (D-4 recorded deferral; N-1…N-3 Low) |
| Authorization | V1 ACCEPTED; shared/team NOT READY (REQ-W01-05) |
| Integration into Foundation 1.5.0 | **COMPATIBLE — READY TO INTEGRATE** (no conflicts, no ABI change, merged regression green) |
| Issue #79 cross-device brief uniqueness | OPEN (UI re-read is not atomic) |
| G-LIVE / G-OWNER | NOT RUN |
| Product completeness | NOT COMPLETE |

### Finite integration handoff
1. Integrator merges PR #73 (head a5a3e35) into `phase03/integration-candidate` through the normal PR path (no QA action; no conflicts expected; trial tree 15d171e0).
2. On the real merge head run phase03-build, phase03-w01-content, contracts-v1, server-ci, phase03-e2e and phase03-win-e2e. Expect phase03-build 143/143 (Foundation 140 + test_ui_content, _bounds, _window), self-test 35/35, UIA 13/13, `--version` contract=1.5.0; W01 workflow 154/0, 1277/0, 123/0 (10/10, 2/2).
3. Optionally re-run this QA workflow with `exec_sha` = merge head and `foundation_sha` = its first parent: probes must stay 19/0 and 11/0.
4. Then promote. Still open after integration (not integration blockers): G-LIVE, G-OWNER (incl. >100 % DPI), Issue #79, REQ-W01-05, FA string owner review, N-1…N-3.

QA stops here.

---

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
