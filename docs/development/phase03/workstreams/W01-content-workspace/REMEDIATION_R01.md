# PH03-W01-R01 — Content Workspace final remediation (PR #73)

Frozen implementation head before this pass: `3a6f727549b68f83761636c81ce604496cc95084` (executable `506236a`).
Binding QA: PR #77 head `be5e3e9bd1faf29f9bbeacfd9688cc124f597ff0` (FINDINGS.md, REVIEW.md, ACCEPTANCE_MATRIX.md,
`qa/phase03/content-workspace/tests/qa_w01_content.c`). Scope: the supported PLAN-01 / PLAN-04 slice only. No public
header, ABI, storage, migration, server, contract, Agent controller / tool registry / bridge file is changed; no Issue #79
architecture, Calendar, Plan Builder, team roles or engine work.

## Findings → corrections

| Finding | Correction (files) | Verified by |
|---|---|---|
| F-01 long Persian brief truncation / unsavable brief | Brief buffers are `BB_SHORT_BUF` = 2000 × 4 + 8 bytes (`bb_content.h`); `bb_brief_build` rewrites ONLY members whose draft differs from the head value the edit started from (untouched members stay byte for byte in `data_json`, unknown members too); every written member is validated by `bb_text_check` (strict UTF-8: no overlong forms, no surrogates, ≤ U+10FFFF; ≤ 2000 code points; a field that filled its buffer counts as over the limit, so a cut paste is never accepted). A refusal names the field, keeps the draft and writes nothing. A stored member the page cannot hold (not a string, invalid, > 2000 code points, written elsewhere) is shown as stored and editing is refused (`unfit`). | QA Q03a–d PASS; bounds B01, B02, B03, B04 |
| F-02 Persian title truncation | Title buffers `BB_TITLE_BUF` = 500 × 4 + 8 (row, quick add, New content); validation in code points (1..500, strict UTF-8) before storage; the board card's accessible name, the hero heading and the hero text carry the full title (long unbroken runs get display-only line breaks; the stored title is never changed). The page header breadcrumb is one line and ends with "…" after 60 code points; the full title is the hero heading on the same page. | QA Q09, Q09b, Q09c PASS; bounds B05 |
| F-03 duplicate first brief | Immediately before `bbf_entity_create("brief")` the page re-reads the brief list; if a live brief for the item now exists the save is refused (`BBF_E_CONFLICT`, "a brief for this item was created elsewhere…"), the draft is kept and "Discard and load current" loads the other writer's brief. **Boundary:** this closes the window for writers that commit before the re-read (another window, another store handle, an applied sync); it is a re-read on the UI thread, NOT atomic cross-device uniqueness. Storage has no uniqueness on `brief.content_id`; a duplicate that arrives by sync still shows the existing "more than one live brief" warning and lock. That invariant is tracked under Issue #79 (no shared contract change here). | QA Q04 PASS (refused, live_briefs = 1); bounds B06 (refusal + draft kept + no duplicate; control: single writer creates exactly one) |
| F-04 256-item board cap | Rows are allocated from the list size (`bb_cnt_rows_all`); no cap. Each column draws 100 cards newest first and a "Show more (N)" control states exactly how many are not drawn; counts, the header total, search and filters use every row. `BB_CNT_MAX` is kept as 0 ("no cap") for probe compatibility; `BB_CNT_PAGE` = 100. | QA Q06 PASS (300 rows, "300 items", newest reachable); bounds B07 (1000 items: truthful count, newest first, filter finds the oldest, all pages reach it) |
| F-05 history drops the head | `bb_hist_rows` keeps the NEWEST 64 entries (head always included); `bb_hist_rows_total` reports the total; the page states "N older revisions not shown". | QA Q07 PASS (70 revisions: head present, newest kept = 70); bounds B08 (150 revisions: b150 current, "86 older revisions not shown") |
| F-06 refusals invisible / stale "waiting to sync" | Sync outcomes come from the admitted outbox read `bbf_outbox_list_json` (bbf_storage.h): per entity, the newest refused (`failed`, not a resolution's bookkeeping), conflict or blocked op of a revision the server never acknowledged (rev > synced_rev). Item, brief and card show "Refused" with the stored reason ("Refused by the server: you do not have permission to change this." for `forbidden`; unknown codes are shown as stored); the board shows "Changes refused by the server: N". A later acknowledged revision clears it. The save confirmation is now only "Saved as brief revision bN" and disappears when that revision is no longer the head or the page is re-entered; pending/synced state is always the live badge from storage. | QA Q08a, Q08b PASS; bounds B09 (pending → acknowledged, no stale text → retry stays pending → refused with reason on item and board) |
| F-07 raw status names | `status_text` shows a localised plain-language message per status (`cnt.err.*`, EN/FA); the status name and storage message are written to the log (`bbf_log`, domain "ui"). | bounds B10 (no `BBF_E_` in any accessible text after refusals) |
| F-08 revision labels | Brief revisions are `bN` everywhere (header, editing-from line, save confirmation, history); content revisions are `rN`. | bounds B11; `test_ui_content` T07 |

Also found and fixed during this pass: (a) the accessible annotations of the brief/identity texts used "the previous component", which on PLAN-04 renamed the Video Editor button's node; they now name their own ids. (b) re-entering a detail page during an edit keeps the draft and its base unless the item can no longer be edited (deleted, several live briefs, unfit text); then the edit ends with a stated reason ("your unsaved text was not written").

## Design D-1 … D-7

| Item | Resolution |
|---|---|
| D-1 detail title | Page header is the breadcrumb "Content board / <title>" (one line, "…" after 60 code points); the hero card keeps the full title. No `CNT-0142` chip: there is no admitted human id. |
| D-2 tab bar on detail | The planning tab bar is not drawn on PLAN-04 (still on PLAN-01). |
| D-3 engineering identity | Cards show no id / rN; the detail shows "Revision rN · updated <UTC>" instead of the UUID / digest line; history rows show no digest. The exact identity stays available as the accessible value (card: UUID; hero: "uuid · rN · sha"; brief: "bN · sha"; each history row: "bN · sha"). |
| D-4 stage filter dropdown | Recorded, unchanged (stage chips / pillar filters have no admitted data or approved spec change). |
| D-5 header actions / subtitle | "Stage settings" (disabled with reason) and "New content" move to the page header; the header subtitle is "<N> items · <sync state>". |
| D-6 permanent banner | Removed; the reason is on an info control in the toolbar (tooltip + accessible value) and on "Change stage". |
| D-7 horizontal scroll affordance | The board scroll area fades its edges where more columns are off screen. |

## Evidence classes

- Headless real-storage snapshots (software-rendered CUI, on the Windows runner in CI): `evidence/ui/W01_*.png` (author suite) and `evidence/ui/W01B_*.png` (boundary suite).
- **Populated real Win32 window** (new, `test_ui_content_window`, Windows only): the shipped shell's BB_UI_SELFTEST loop on a hidden native window with a workspace open on the real C storage (8 EN/FA titles across stages, a brief with history, a ~1800-code-point Persian brief, a 90-revision history, a storage-level acknowledged history and one storage-level `forbidden` refusal, one local edit pending). 10 captures (PLAN-01 EN-dark / FA-light 1600×1000 and FA-dark 1280×720; PLAN-04 detail EN-dark / EN-light / FA-dark 1600×1000 and FA-light 1280×720; refused item; long FA brief; 90-revision history) + 2 UIA walks, in `evidence/ui-window-w01/` with `manifest.tsv`. This is engineering evidence of the native build, not the owner GUI acceptance (G-OWNER).
- Storage-level sync results are driven by the tests (`push_begin` + `push_result`), never a server (G-LIVE stays open).
- QA probe `qa_w01_content.c` from `be5e3e9` was compiled UNCHANGED against this source and run locally (Linux, zig cc 0.17.1): 19/19 PASS, 0 DEFECT, 397/0 checks. The Windows QA rerun is QA's (their workflow is identity-gated to their own head).

## CI and artifacts (final executable source `7a0fa41aae40cfef470b69b70ecfcd2dbea76017`)

| Run | Result | Detail |
|---|---|---|
| phase03-build (A-CORE, authoritative) 48542322766 | success | release 149137345114: CTest 130/130, skipped 0, self-test 35/35 screenshots, UIA 13/13 · debug-asserts 149137344676: 130/130, skipped 0, 35/35, 13/13 · stubs 149137345229: 61/61 (8 skipped by configuration, as gated by the workflow) |
| phase03-w01-content (W01) 48542316864 | success | release 149137314347 and debug-asserts 149137314792: test_ui_content 154/0, test_ui_content_bounds 1277/0, test_ui_content_window 123/0 (10/10 window captures, UIA 2/2), router 347/0, i18n 2971/0 |
| contracts-v1 48542316683 (push), 48542325419 (PR) · server-ci 48542325497 (PR) | success | applicable contract/server checks; no contract or server file changed |

| Artifact | id | SHA-256 (artifact zip digest) |
|---|---|---|
| **runnable** `blueberry-w01-win64-7a0fa41aae40` (exe + BUILD_CONFIG + licences + SHA256SUMS only) | 16404696724 | `a48ff086040cd498df308a97568f89bc181d5aa8630c590ba3b89dd8677216bf`; blueberry.exe `ab16a9731837582e89ec0d3585e21eb462569b438cbd197dea50f695d2b50aa4` |
| evidence `blueberry-w01-evidence-release-1` | 16404481761 | `6d88f55e8607393aec370a94e0befa65af827e33a3a36ea0a5f94f8fd04ce61b` |
| evidence `blueberry-w01-evidence-debug-asserts-1` | 16403836574 | `d715c802ad7af1d26c9730fe38f4b7c2f1f932e83b55134e01b113caf08ddcd4` |
| A-CORE `blueberry-ph03-win64-7a0fa41aae40` (historical mixed ZIP + evidence layout, unchanged workflow) | 16403784592 | `14a0dd9ae7fc59f0c10f6913f441a9e1db4078b84d212bc9fa0177ccae92dd4a` |
| A-CORE `blueberry-ph03-evidence-debug-asserts-1` | 16405516088 | `ce79e036fc2655da12445e65cd45f8b7f47384db8c45bb68b031ee13ddab1e2f` |
| A-CORE `blueberry-ph03-evidence-stubs-1` | 16405130534 | `ea3318c12d1f4e6f492821a024090cc895b7ab255a45669b1a34f51dccc3df71` |

Per-file screenshot hashes: `EVIDENCE_SHA256_R01.txt` (10 real-window, 34 headless). Superseded runs kept for the record:
48535977131 / 48536005998 (cancelled) on 56cb46a — GCC `-Werror=format-truncation` in `refusal_text`; 48537046313 on
ab6e3e3 — bounds B08 negative check matched a random UUID value (phase03-build 48537145844 on ab6e3e3 was green);
48539478407 / 48539484293 on 99451a8 — green, but its real-window captures showed the detail page wider than the window
(fixed in 7a0fa41, see below).

## Found by the populated real-window evidence

`bb_shell_content.c` divided `sh->width` / `sh->height` by `sh->scale`. `sh->width` is already logical in both the
headless and the Win32 shell, and the Win32 shell leaves `sh->scale` 0, so on the real window the detail page computed an
infinite width: its columns ran off screen (the original 506236a had the same division in its "narrow" test). Fixed in
7a0fa41 (logical width/height), confirmed by the window captures of run 48542316864.

## Gates kept open

- **G-LIVE** Windows ↔ backend sync E2E for content_item / brief (create, update, stale, refused): NOT RUN.
- **G-OWNER** physical owner GUI acceptance on Windows with a populated workspace: NOT RUN (the CI window captures above are engineering evidence only).
- REQ-W01-01 … 05 owner decisions; Issue #79 (brief uniqueness across devices / sync); P03-D-29 C-STORAGE acknowledgement; FA strings outside the approved prototype pending owner review (new `cnt.*` strings included).
- Pre-existing, not W01: the sidebar workspace card says "Local only, not synced" from the account service even when the store is linked in tests; the header "Help" button is not keyboard-focusable.
