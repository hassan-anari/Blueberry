# PH04-AB-QA03 — Final combined Agent product acceptance (M1 bridge + native Agent UI)

**FINAL-COMBINED-AGENT-PRODUCT-VERDICT: CONDITIONAL — NOT YET ACCEPTED FOR INTEGRATION.**
The operational bridge, controller, ledger, lifetime and server outcome reporting are **ACCEPTED** (engineering) on
`e28d3307f6b7a9254b90aaacabbc882fd0e08f4f`, including actual Windows connected behaviour over TLS. Combined product
acceptance is blocked by two finite UI corrections: **C-01** (misleading "Sending..." after a refused new-chat send,
QA03-F01) and **C-02** (RTL bidi line layout of Agent messages, QA03-F02). After both, a targeted QA delta (no broad
re-audit) closes the verdict. This is engineering acceptance only: MockProvider only, unsigned builds, no live
provider, not production readiness.

Owner: E-QA (independent). Branch `phase04/qa-agent-combined` (Draft PR, do not merge). No implementation edits.

## 1. Exact inputs and provenance (item 1) — PASS

| Input | Verified |
|---|---|
| PR #67 head `4710517f…` (records, docs-only `[skip ci]`) on `phase04/agent-bridge-m1`; parent executable `e28d3307…` | API + local clone; `git diff --stat e28d330 4710517` = docs/evidence only (INTEGRATION.md, HANDOFF, 9 PNG, logs) |
| Run 48586268189 (phase04-m1-r01, push) | head_sha `e28d3307…`, attempt 1, success, 12/12 jobs on `e28d3307f6b7` |
| Run 48586301407 (phase04-agent-ui, workflow_dispatch) | head_sha `e28d3307…`, success, 1/1 job |
| Artifact 16424077926 `blueberry-ph04-m1r01-win64-e28d3307f6b7` | downloaded; sha256 of ZIP `55983cd4…d6bd74b` = GitHub digest; run 48586268189, head `e28d330`, not expired |
| Artifact 16426620660 `blueberry-ph04-agent-ui-review-win64-e28d3307f6b7` | downloaded; sha256 `7bdc0845…dd449` = GitHub digest; run 48586301407 |
| Author Windows TLS run 1 evidence 16424668846 | sha256 `c8db2550…b2e9` = digest |
| Integration: QA #72 `b2279be`, QA #70 `caa985e` (branches preserved, unmodified); PR #76 records `161fa36` incorporated by merge `c2909ad`; Foundation `c2572623` by `6c735ec` | ancestry checked in the clone |

## 2. Independent evidence produced by this QA

| Run / place | What | Result |
|---|---|---|
| QA run **48600853312** (`3b6ac44`), job Windows 149346484495 (windows-2025, runner 1000006780) | exact `e28d330` checked out unmodified; backend over TLS (throw-away CA + CRL); author `test_e2e_agent_ui` once more (bounded repetition 6) + `qa_combined_connected` + `qa_sending_probe` | author 110/0 steps=11 shots=24; QA probe 83 ok / 1 fail (probe-definition artefact, corrected in CP1); sending probe reproduces F01 |
| same run, Linux job 149346484854 | author suites + mutation controls + sending probe | see §3 |
| QA run **48602660197** (`7f4955c`), Windows job 149353091799 (runner 1000006794), Linux job 149353090898 | CP1 re-run incl. bidi order probe Q1b | author 110/0 (repetition 7); QA probe 85 ok / 1 fail = probe-definition artefact (Q8 compared against the Q1 conversation id taken before the inserted Q1b; the same check passed in run 48600853312 and locally); Q1 bytes exact (`filename=1 url=1 code=1`); Q1b reproduces F02 on Windows; Linux suites and mutation controls identical |
| Local, Linux aarch64 Debian 13 (gcc), real backend PostgreSQL 17 / Redis / SeaweedFS (arm64 build, local only) | same probes; development iterations | consistent with CI |

Artifacts: run 48600853312 — `qa03-evidence-windows-connected` 16430754492 (`sha256:ff7562eb…`), `qa03-evidence-linux-probes`
16430778141 (`sha256:261f20ce…`); run 48602660197 — Windows 16433378223 (`sha256:4ce1bf2d…`), Linux 16433246288 (`sha256:6fd2a72f…`).
Curated screenshots in `evidence/screens/` are byte-identical copies from 16433378223 (`evidence/SHA256SUMS-screens.txt`). Screenshot hashes: `SHA256SUMS-png.txt` inside each Windows artifact.

## 3. Targeted acceptance items

| # | Item | Verdict | Independent evidence (this QA) | Reused evidence |
|---|---|---|---|---|
| 1 | Provenance | PASS | §1 | — |
| 2 | Foundation lifetime correction `1876d22` preserved | PASS | `bb_online__link_body` byte-identical in `1876d22`, `e28d330` and baseline `1b9270d`; caller unchanged; `test_online_link_lifetime` 15/0 (CI Linux, local) | author Windows page heap + ASan jobs |
| 3 | D01 fail-closed on unreadable ledger rows | PASS | mutation control reproduced: pre-fix `bb_bridge.c` → `test_bridge` 671 checks / **24 failed**; fixed 671/0 (CI Linux + local); tree restored | author mutation log |
| 4 | D02 Retry follows new run identity | PASS | mutation (disable the `RQ_RETRY` `id` read) → `test_agent_core` **1 failed** (`:382 strcmp(run, failed_run) != 0`); connected Q4 Windows TLS: run `a409e317…` → `9857a834…`, `attempt_of` = failed run, new attempt shown failed (never success) | author C3 ×5 |
| 5 | Actual streaming, mid-stream presentation | PASS | Q2: mid-stream captured with run RUNNING (79 bytes) in all four looks; runtime language/theme switching DURING the stream kept the text (79 → 560 bytes) and the stream completed | author C2 ×5 |
| 6 | Conversation/version isolation, Retry, Stop | PASS | Q3 versions 2/2, other conversation shows no selector; Q4 Retry; Q5 Stop → cancelled | author C3/C4/C5 ×5 |
| 7 | Confirmation, refusal, local-action transitions | PASS | Q6 awaiting (no navigation) → Open → real router → succeeded reported; Q7 PLAN-04 → unavailable `route_not_available`, server `refused` | author C6-C8 ×5; `test_ui_local_action` 70/0 |
| 8 | Restart reconciliation, effect_unknown without redispatch | PASS | Q12: DISPATCHING + full shell/composition restart → card effect_unknown "May have run", no Open, router never navigated, server `effect_unknown`, ledger attempt 1 | author C9 ×5; `test_bridge` crash points |
| 9 | Account/device isolation, durable ledger binding, teardown | PASS | Q12 same workspace ledger after restart; Q6 report bound to another device → 409 `revision_conflict` (device_mismatch) | `test_bridge_ctl` 101/0 (account_mismatch), `test_bridge_lifetime` 20/0, author teardown/page-heap loops, QA #72 |
| 10 | Server outcome reporting, conflicting results | PASS | Q6: contradicting terminal outcome with a new key → 409 `revision_conflict`, winner `succeeded` kept; identical repeat → 200 (idempotent) | server suite in run 48586268189 |
| 11 | Actual Windows connected UI over TLS | PASS (behaviour); visual: see C-02 | QA run on windows-2025: author E2E rep 6 PASS + QA probe Q0-Q12 | five author runs (48586268189 jobs run 1-5) |
| 12 | Combined bridge/controller/lifetime/UI regression | PASS | exact candidate CI Linux: `test_agent_core` 201/0, `test_bridge` 671/0, `test_bridge_ctl` 101/0, `test_bridge_lifetime` 20/0, `test_ui_agent` 70/0, `test_ui_agent_l02` 181/0, `test_ui_local_action` 70/0, `test_online_link_lifetime` 15/0 | author Windows CTest 148/148 (release, debug-asserts), Agent UI 32/32 |

## 4. Remaining UI defect: persistent "Sending..." — reproduced, NOT waived (QA03-F01 → C-01)

Not presentation-only: a definitive refusal is shown as in progress indefinitely (also after Sync and after the next
successful send, re-attributed to the new conversation), and the user's text is not restored. It does not block further
interaction and causes no duplicate message submission; an uncertain create can lead to a second conversation create
without reconciliation. Finite remediation C-01 in FINDINGS.md.

## 5. UI acceptance requirements (four looks) — see VISUAL_MATRIX.md

PASS: layout mirroring of chrome, rail, composer, context panel and directional icons (Back arrow, chevrons) in FA;
Persian shaping and typography; numbers/URLs/filenames/code bytes intact; composer multiline, caret, selection;
conversation list, bubbles, version selector, streaming; confirmation/approval controls, refusal, retry, cancellation,
effect_unknown cards; theme contrast and spacing at 1600×1000 and 1280×720; renderer scale 100/125/150 %; runtime
language/theme switching without losing the draft, the stream or the conversation; Tab focus order 44 named stops in
EN and FA (no unnamed stop).
DEFECT: bidi visual order in RTL messages (C-02). LOW: input coalescing (O1), RTL list gap (O2).
NOT VERIFIED here: connected menus/dialogs/tooltips (O4); physical Narrator, keyboard, IME and per-monitor DPI.

Automated vs physical: the captures are the real product shell rendered by its headless CUI path (the same frame
function the Win32 window draws) on the Windows runner; the real Win32-window captures and UIA walks are the author's
product selftest (43/43, UIA 15/15). The hosted runner display is Microsoft Hyper-V Video 1024×768 at the default DPI;
OS DPI cannot be changed without a sign-out, so 125/150 % were exercised as renderer scale, not as Windows per-monitor
DPI. Narrator, physical keyboard/IME and per-monitor DPI remain owner physical checks.

## 6. F09 disposition — PRESERVED (accepted clarification recorded, no contract amendment)

Verified in `bb_bridge.c` (`bb_br_confirm`, `bb_br_execute`): a gate refusal with reason `expired` before dispatch
writes `TIMED_OUT` with error `expired` (RECEIVED/PENDING only); `effect_unknown` is a separate state (Q12);
`LocalActionOutcome.state` enum = succeeded, failed, cancelled, timed_out, refused, effect_unknown (no new wire status).
Accepted clarification of EXECUTION_PROTOCOL §12.1, recorded here as a QA record and not as a public contract
amendment: *"M1: an action the desktop refuses because it expired before dispatch is reported as `timed_out` with error
`expired`; `terminal:expired_unexecuted` stays a reserved server state that `LocalActionOutcome` does not admit;
`effect_unknown` remains distinct."* contracts/v1 unchanged; inserting the annotation into §12.1 remains an owner action.

## 7. Integration compatibility

Trial merge `4710517` ← baseline `1b9270d` (Director-inclusive `phase03/integration`): **5 conflicted files**
(`src/ui/CMakeLists.txt`, `src/ui/bb_router.c`, `src/ui/bb_shell.c` ×4 hunks, `src/ui/bb_shell_priv.h`,
`tests/ui/test_ui_router.c`); `bb_online__link_body` and the Foundation side identical. Semantic items (IC-01):
1. Two different public `bb_selftest_shot` types (Agent `bb_shell.h`: `… collapsed, uia; tag`; W01 `bb_shell_priv.h`:
   `… collapsed, jobs, uia; label`) and two override APIs; `bb_shell_priv.h` includes `bb_shell.h` → a hard compile
   error until one unified type/API serves both preview and W01 window tests.
2. PLAN-04 becomes `BBF_ROUTE_AVAILABLE` (W01 Content Detail). Agent fixtures use PLAN-04 as the canonical unavailable
   route (`test_bridge`, `test_bridge_ctl`, preview, e2e C8, QA Q7): re-target them to a still-unimplemented route
   (PLAN-02) and decide whether `ui.navigate` may open PLAN-04 (it needs a content id) in the guide/catalogue.
3. Router availability count 12 / 13 → 14.
Content Domain I02 (`phase03/content-domain-r01-r02` `a1e959b`, exec `186fba3`): extra conflicts in
`src/app/bbf_app_online.c` (adjacent includes) and `server/tests/test_f1_bootstrap.py`, and an **Alembic fork**:
`0007_revision_provenance` and `ag01_agent_conversations` both have `down_revision = "0006"` → two heads; whichever
integrates second adds a merge revision (or re-parents) and updates the expected head (IC-02).
Director Studio (`phase05/director-studio` `45eaf88`): plan/handoff only, no code overlap (IC-03).

## 8. Explicitly tracked (not part of this acceptance)

PLAN-04 integration (IC-01.2); Agent Undo (full Undo UI); provider enablement / live providers (MockProvider only in
every run here); M1b; engine adapters; physical Narrator, keyboard, IME and per-monitor DPI; owner insertion of the F09
§12.1 annotation; production signing, release and deployment.

## 9. Genuine blockers

1. **C-01** (QA03-F01) — implementation owner L-AGENT-UI / PH04-AB-INT01.
2. **C-02** (QA03-F02) — B-UI (CUI Markdown inline layout) with L-AGENT-UI (bubble direction).
No blocker in the bridge, controller, ledger, lifetime or server reporting.

## 10. Integration closure plan

| PR | Disposition |
|---|---|
| #67 (`phase04/agent-bridge-m1`) | Apply C-01 (and the L-AGENT-UI part of C-02) as commits on this branch; C-02 CUI part via a reviewed CUI pin update; re-run `phase04-m1-r01` and `phase04-agent-ui` on the new exact head; QA03 targeted delta (qa_sending_probe expectations inverted, Q0, Q1/Q1b captures in four looks). Then a separate integration PR onto `phase03/integration` resolving IC-01 (unified selftest API, PLAN-04 re-targeting, router count) with the combined regression green; IC-02 merge revision when I02 or the Agent lands second. Merge only on explicit owner approval. |
| #70 (`phase04/qa-agent-ui`) | QA record; keep as Draft, never merge into a product branch; close unmerged after #67 integrates. Its CONDITIONAL GO condition (integration on c1f6877 with green combined regression) is met at `e28d330`. |
| #72 (`phase04/qa-agent-bridge-m1`) | QA record; keep, never merge; close unmerged after #67 integrates. D01 verified closed here. |
| #76 (`phase04/agent-ui-remediation`) | Already closed; incorporated by `c2909ad`; keep the branch for provenance. |
| QA03 (`phase04/qa-agent-combined`) | This record; Draft, do not merge. |

Stop: verdict delivered.
