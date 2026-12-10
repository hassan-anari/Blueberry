# PH03-W-QA02 — Content Workspace delta acceptance (R01 remediation of PR #73)

**Status: FINAL-CONTENT-WORKSPACE-DELTA-VERDICT**

Scope: the R01 delta only (F-01…F-08, D-1…D-7, the populated Win32 window evidence and the scale/width correction) and
compatibility with the promoted Foundation 1.5.0. Not a second comprehensive audit. The PH03-W-QA01 record (FINDINGS.md,
REVIEW.md, ACCEPTANCE_MATRIX.md, PROVENANCE.md, QA run 48521553639 and its artifacts) is preserved unchanged.

## 1. Identities

| Item | Value |
|---|---|
| Implementation PR | #73 `phase03/content-workspace` → `phase03/integration-candidate` (Draft, open, not modified by QA) |
| Executable candidate | `7a0fa41aae40cfef470b69b70ecfcd2dbea76017` |
| Documentation head | `a5a3e353a0545dac19a5acc237510ac18674a39f` (descendant of 7a0fa41; docs only, see §2) |
| Previous QA head | `be5e3e9bd1faf29f9bbeacfd9688cc124f597ff0` (PH03-W-QA01 final) |
| Foundation 1.5.0 | `phase03/integration` = `phase03/integration-candidate` = `c2572623458c30697067e02d8f22e0acbda2e91a` (contract 1.5.0) |
| QA checkpoint (probes + workflow) | `acedc3e7b58cf4431973161d7a6b662f3a7ba223` |
| Original probe | `qa/phase03/content-workspace/tests/qa_w01_content.c` sha256 `b8ec1b7d07f7d4fcc7df004ad2b7c1fa584acc4f0192813f5f5fbbf93fde1d78` — byte-identical to be5e3e9 (run UNCHANGED) |
| Delta probe (new) | `qa/phase03/content-workspace/tests/qa_w01_delta.c` (X01…X11) |
| QA Windows run | **48555482167** (success) — candidate release 149183440712, candidate debug-asserts 149183440756, trial-merge release 149183440336 |
| Runner-local trial-merge tree | `15d171e06c1c3e70500da9ac45c2e73de3fc2164` (c257262 + 7a0fa41, `merge --no-commit`, never pushed) |

## 2. Provenance (author evidence, verified independently)

- `a5a3e35` over `7a0fa41`: 5 files, all under `docs/development/phase03/workstreams/W01-content-workspace/`
  (ACCEPTANCE_MATRIX, EVIDENCE_SHA256_R01, HANDOFF, REMEDIATION_R01, TRACEABILITY). **Docs-only: PASS.**
- `506236a..7a0fa41` touches only `src/ui/bb_content.{c,h}`, `bb_shell.c`, `bb_shell_content.c`, `bb_shell_priv.h`,
  `assets/i18n/{en,fa}.json`, `tests/ui/*` (+ the W01 workflow). **No `include/`, storage, migration, contract, server or
  ABI file.**
- Five CI runs, all `head_sha` 7a0fa41, attempt 1, success: phase03-build 48542322766 (workflow_dispatch), phase03-w01-content
  48542316864 (push), contracts-v1 48542316683 (push) / 48542325419 (PR), server-ci 48542325497 (PR).
- Artifacts (downloaded; zip sha256 equals the API digest for each):

| Artifact | id | sha256 | Checked |
|---|---|---|---|
| runnable `blueberry-w01-win64-7a0fa41aae40` | 16404696724 | `a48ff086…216bf` | exe + BUILD_CONFIG + licences + SHA256SUMS only; `blueberry.exe` `ab16a9731837582e89ec0d3585e21eb462569b438cbd197dea50f695d2b50aa4` = SHA256SUMS = evidence `runnable_exe.sha256`; embeds 7a0fa41 once; smoke `source=7a0fa41…` |
| release evidence `blueberry-w01-evidence-release-1` | 16404481761 | `6d88f55e…ce61b` | no exe; SHA256SUMS 0 mismatches; test_ui_content 154/0, bounds 1277/0, window 123/0 (10/10 captures, UIA 2/2), router 347/0, i18n 2971/0 |
| debug evidence `blueberry-w01-evidence-debug-asserts-1` | 16403836574 | `d715c802…ddcd4` | no exe; SHA256SUMS 0 mismatches |
| A-CORE `blueberry-ph03-win64-7a0fa41aae40` | 16403784592 | `14a0dd9a…2dd4a` | historical mixed layout of the unchanged phase03-build workflow (observation P-3 of QA01 still applies to that workflow only; the W01 runnable/evidence split is correct) |

**Provenance verdict: PASS.**

## 3. Independent Windows reproduction (QA run 48555482167)

The QA workflow checks out the EXACT source on the runner and copies only `qa/phase03/content-workspace/` in; the probes are
registered by the same one-line runner-local overlay as QA01 (`overlay.txt`).

| Check | Author | QA candidate release | QA candidate debug-asserts | QA trial merge (release) |
|---|---|---|---|---|
| CTest (all) | 130/130 | 132/132 (130 + 2 QA), skipped 0 | 132/132, skipped 0 | 145/145 (Foundation 140 + W01 3 + QA 2), skipped 0 |
| original probe qa_w01_content | (author local 19/19) | **19 PASS / 0 DEFECT** (397/0) | 19 / 0 | 19 / 0 |
| delta probe qa_w01_delta | — | **11 PASS / 0 DEFECT** (427/0) | 11 / 0 | 11 / 0 |
| shell self-test | 35/35, UIA 13/13 | 35/35, UIA 13/13 | 35/35, 13/13 | 35/35, 13/13 |
| populated window (test_ui_content_window) | 10/10, UIA 2/2 | 10/10, 2/2 (manifest identical) | 10/10, 2/2 | 10/10, 2/2 |
| `--version` | source=7a0fa41, contract 1.4.0 | same | same | source=15d171e (tree), **contract=1.5.0** |

QA artifacts (separate; the exe never shares a ZIP with evidence):

| Label | Name | id | sha256 |
|---|---|---|---|
| QA evidence, candidate release | qa-w01-evidence-candidate-release-1 | 16409473804 | `4d0a05a3c69652d56dd565ee4249a1a8f0abca1f3cd8b2c3aa8ba08f04d2871c` |
| QA evidence, candidate debug-asserts | qa-w01-evidence-candidate-debug-asserts-1 | 16410843411 | `951aa95d3071e45d8e3d27f86b92629fd2c650d7e3a6b016ed2c588899e9ec70` |
| QA evidence, trial merge release | qa-w01-evidence-trial-merge-release-1 | 16410898705 | `219452f576fc3a0d86b58b0eddb501e9b05de61b49c1db6d56b5bcce1d79db70` |
| Runnable QA reproduction build of 7a0fa41 (NOT a release) | qa-w01-repro-win64-7a0fa41aae40 | 16409763626 | `5235f05fc0fda3833401ba8bcdf65866de3377038a021c2d9912de62a0379819`; exe `9820002cf0c26fbd2ad08a959bbea81f59780a4053119cbe2874da705de03dd9` |

The QA exe hash differs from the author's (different build path/toolchain timestamps); both embed 7a0fa41. No trial-merge
executable is published (the merge is not a deliverable).

## 4. Finding dispositions (original QA01 IDs)

| ID | Sev | Disposition | Evidence |
|---|---|---|---|
| F-01 FA brief truncation / unsavable | High | **CLOSED** | Q03b (1000 FA, untouched hook 1000 cp after editing Audience), Q03c (1900), Q03d (1500 two-byte) PASS; X01 2000 × U+1F600 (8000 bytes) byte-exact; X02 2001 cp refused before storage (rev unchanged, draft kept, field named "is too long"); X03 overlong / surrogate / > U+10FFFF / truncated sequence refused, nothing written; X05 untouched astral hook and unknown `references` member preserved |
| F-02 FA title truncation | High | **CLOSED** | Q09 (400), Q09b (300 quick add, identical), Q09c (300 two-byte) PASS; X04 500 × U+1F600 stored identical, 501 and empty refused, nothing created |
| F-03 duplicate first brief | Med/High | **CLOSED for the component (same device / any writer that commits before the re-read)** | Q04 refused `BBF_E_CONFLICT`, live briefs 1; X06 message shown, draft kept, "Discard and load current" shows the other writer's brief. **Not atomic: the UI re-read does NOT provide cross-device uniqueness; a duplicate arriving by sync is still possible and still shows the multiple-brief lock (Q05). Cross-device atomic uniqueness remains an Issue #79 obligation.** |
| F-04 256-item cap | Med | **CLOSED** | Q06 300 rows, "300 items", newest reachable; X07 250 in one column: "250 items", "Show more (150)", newest first, oldest not drawn but found by search, model rows 250 |
| F-05 history drops head | Med | **CLOSED** | Q07 70 revs: head present, newest 64 kept; X08 150 revs: b150 Current, "86 older revisions not shown" |
| F-06 untruthful sync presentation | Med | **CLOSED (storage-level)** | Q08a refusal shown on detail, Q08b board states refusal; X09 refused → later revision acknowledged clears the refusal, no stale save text, no pending badge. Window capture `W01-PLAN-04_refused` shows "Refused by the server: you do not have permission to change this." Live server behaviour is G-LIVE. |
| F-07 raw `BBF_E_*` text | Low | **CLOSED** | X02/X03/X06/X10: no `BBF_E_` in any accessible name/value; FA stale refusal shows the FA `cnt.stale_refused` text |
| F-08 b/r label mismatch | Low | **CLOSED** | X11 "Saved as brief revision b2" (EN), X10 FA confirmation "… b2"; X08 history b150 |

Original passing probes (Q01a–d, Q02, Q03a, Q05, Q10) still PASS. **0 open defects from QA01.**

## 5. Populated Win32 window evidence and width correction

- 10 captures + 2 UIA walks on the hidden native Win32 window with real storage (manifest: backend win32, scale 1.00,
  1600×1000 and 1280×720, EN/FA, dark/light). Reviewed visually: board populated with EN/FA titles across stages, refused card
  and "Changes refused by the server: 2", header "11 items · Operations waiting to sync: 30"; detail fits the window in all
  four detail captures; long FA brief and 90-revision history render.
- Correction 7a0fa41 (3 lines, `bb_shell_content.c`): `sh->width/height` are logical in both shells (headless
  `bb_shell_resize`; Win32 `cui_viewport_size`), and the Win32 shell leaves `sh->scale` 0, so the former `/ sh->scale` gave an
  infinite width on the real window. Removing the division is correct; QA confirmed the code paths. The earlier green run
  48539478407 (99451a8) with off-screen columns is kept by the author as the record.
- **Residual:** real-window evidence exists only at scale 1.00; >100 % DPI on a physical display is part of G-OWNER.

## 6. Design D-1 … D-7

| Item | Disposition |
|---|---|
| D-1 detail title | RESOLVED — breadcrumb "Content board / <title>", full title in the hero |
| D-2 tab bar on detail | RESOLVED — not drawn on PLAN-04 |
| D-3 engineering ids | RESOLVED — cards show no id/rN; "Revision rN · updated <UTC>"; exact identity kept as accessible value |
| D-4 stage filter dropdown | ACCEPTED AS RECORDED DEFERRAL (no admitted data/spec) |
| D-5 header actions/subtitle | RESOLVED — Stage settings (disabled, reason) + New content in header; "<N> items · <sync state>" |
| D-6 permanent banner | RESOLVED — info control in the toolbar |
| D-7 scroll affordance | RESOLVED — edge fade visible on the right edge at 1600×1000 |

New Low notes (non-blocking, not reopening design): N-1 timestamps are shown as UTC, not local time; N-2 in FA the LTR date
lines of history rows are not consistently aligned; N-3 "Add brief" is offered on an item whose create the server refused
(consistent with V1 owner-only; belongs to REQ-W01-05).

## 7. Integration compatibility with Foundation 1.5.0

- Merge base of c257262 and 7a0fa41/a5a3e35: `ae1ebf1` (frozen base). Foundation adds 42 commits / 123 files; W01 adds its
  slice. **Files changed by both sides: none.** `git merge-tree` is clean for the docs head (tree `db12200a…`) and the
  executable (tree `15d171e0…`).
- **ABI:** W01 changes no public header. Foundation's `bbf_ui.h` change is a comment (OD-10 adoption text); the storage/sync
  API used by W01 (`bbf_entity_*`, `bbf_outbox_list_json`, `bbf_sync_*`) is unchanged; contract version string becomes 1.5.0
  on the merged build. **No ABI incompatibility.**
- **Behaviour:** bounded targeted regression on the merged tree: full CTest 145/145 skipped 0 (every Foundation test of
  run 48544832236 present and passing; the only additions are the 3 W01 and 2 QA tests), self-test 35/35 = Foundation 31 + W01 4,
  UIA 13/13 = 11 + 2, window 10/10, probes 19/19 and 11/11. Also locally (Linux, zig cc): test_ui_router 347/0,
  test_ui_live_services 99/0, test_ui_workspace 137/0, test_ui_i18n 2971/0, test_storage_outbox 130/0, test_storage_sync 150/0.
  **No behaviour incompatibility found.** Not run on the merge: phase03-e2e / win-e2e / server (they do not depend on W01 files;
  the integrator runs them on the real merge head).

## 8. Verdict — FINAL-CONTENT-WORKSPACE-DELTA-VERDICT

| Dimension | Verdict |
|---|---|
| Supported component behaviour (PLAN-01 / PLAN-04 slice) | **ACCEPTED** — F-01…F-08 closed; 0 open QA defects |
| Design and accessibility | **ACCEPTED** — D-1…D-3, D-5…D-7 resolved, D-4 recorded deferral; N-1…N-3 Low notes |
| Authorization | unchanged: **V1 ACCEPTED**; shared/team workspaces **NOT READY** (REQ-W01-05) |
| Integration into Foundation 1.5.0 | **COMPATIBLE — READY TO INTEGRATE** (clean merge, no ABI change, merged regression green) |
| Cross-device brief uniqueness | **OPEN — Issue #79** (UI re-read is not atomic and is not claimed to solve it) |
| Live integration (G-LIVE) | **NOT RUN / NOT ACCEPTED** |
| Physical owner GUI (G-OWNER) | **NOT RUN / NOT ACCEPTED** |
| Product completeness | **NOT COMPLETE** (supported slice by design) |

**Genuine blockers to integration: none.** Blockers to product acceptance (not to integration): G-LIVE, G-OWNER, Issue #79
(before multi-device brief sync is relied on), REQ-W01-05 (before team roles), owner review of new FA `cnt.*` strings.
