# PH03-W01 — Acceptance matrix

Evidence classes: **REAL-STORAGE** = the shipped C SQLite store through `bbf_ui_context` (no fixture, no adapter);
**HEADLESS** = CUI software renderer (never a Windows GUI PASS); **WIN-CI** = Windows x64 CI (`phase03-build.yml`);
**WIN-SELFTEST** = the real Win32 window self-test screenshots; **TEST-DRIVEN** = a step the test performs itself
through the public storage API (labelled; not product behaviour).

No fixture data is used anywhere in W01: `bb_content_svc()->fixture` is NULL in every case (asserted in W01-T01).

| Requirement (task §5) | Test | Class | Result (local Linux headless) | Notes |
|---|---|---|---|---|
| Multiple workspaces / brands | W01-T04, W01-T06 | REAL-STORAGE, HEADLESS | PASS | A1 never shows A2's or workspace B's items; scope change (generation) re-reads; other-brand id → "belongs to another brand" (BBF_E_FORBIDDEN); other-workspace id → not found |
| Empty content list | W01-T02 | REAL-STORAGE | PASS | |
| Populated content list | W01-T03 | REAL-STORAGE | PASS | items created by the page (typed Quick add + Enter, New content) and by `bb_content_quick_add`; stages/formats of seeded items set via public `bbf_entity_update` (TEST-DRIVEN setup) |
| Exact-ID opening | W01-T03, W01-T05 | REAL-STORAGE | PASS | router path = `work/content/<uuid>` from storage; identity line = id · r<rev> · sha256 prefix compared with `bbf_entity_get_json`; Back returns to PLAN-01 |
| Malformed / unknown id | W01-T06 | REAL-STORAGE | PASS | `c42` → "Not a content identity"; unknown UUID → not found |
| Brief edit (create, update) | W01-T07 | REAL-STORAGE | PASS | b1 created by the page; b2 TEST-DRIVEN (adds `references`); b3 by the page; `references` preserved verbatim |
| Revision history | W01-T07 | REAL-STORAGE | PASS | b1..b3 rows from `bbf_entity_history_json` |
| Stale update refusal | W01-T08 | REAL-STORAGE | PASS | a second store handle updates the brief (TEST-DRIVEN concurrent edit); the page's save → BBF_E_CONFLICT, draft kept, head unchanged (rev 4, "Changed elsewhere"), "Discard my changes, load current" reloads |
| Close / reopen persistence | W01-T09 | REAL-STORAGE | PASS | store closed (page states "No workspace is open"), reopened on a new handle: same brief, b4, 7 items |
| Offline edit + pending sync | W01-T10 | REAL-STORAGE | PASS | workspace linked (`bbf_sync_link`, no network); the edit is one revision + one outbox op; "Sync pending" badge and board "Operations waiting to sync" |
| Subsequent sync | W01-T10 | REAL-STORAGE + TEST-DRIVEN ACK | PASS (storage level) | the test drives `bbf_sync_push_begin` + `bbf_sync_push_result(accepted, exact rev/sha)` for all 18 ops; page then shows "Synced up to revision". **No server / no live backend E2E** in this slice (the transport + sync engine are A/F scope; NOT RUN here) |
| Truthful unavailable actions | W01-T11 | HEADLESS a11y | PASS | Director, Subtitles, Publish, Share for review (P03-D-26), Change stage, Video Editor V2, Compare/restore, Register external edit, Export bundle, Stage settings, Pillar·Assignee·Due all `CUI_A11Y_DISABLED` with reason text |
| Filters | W01-T12 | REAL-STORAGE | PASS | stage, format, text, archived, no-match state |
| EN/FA × dark/light | W01-T13 | HEADLESS snapshots | PASS | `W01_PLAN-0{1,4}_{en,fa}-{dark,light}_1600x1000.png` |
| Responsive / minimum size | W01-T13 | HEADLESS snapshots | PASS | 1280×720: board scrolls horizontally (columns keep 210–226 px), detail stacks (activity column below 1300 px) |
| Keyboard focus | W01-T13 | HEADLESS a11y | PASS | Tab reaches the filter field and the card controls ("Open <title>", value = content UUID) |
| Accessibility names | W01-T05/T11/T13 | HEADLESS a11y | PASS | every control named; card value carries the exact id |
| Previously accepted Foundation behaviour | full CTest | — | see below | |

## Local full CTest (Linux, zig cc 0.17.1 clang, Debug, BB_FETCH_DEPS=ON) — engineering signal only

125/127 passed. `test_ui_overlay` timed out only under `ctest -j3` load (300 s limit); alone: PASS 113/0 in 346 s.
`test_file` (core) fails at `test_file.c:140` (read-only append on this sandbox filesystem); W01 does not touch
`src/core` or `src/platform`, and the same test is part of the Windows CI gate below.

## Windows CI

See HANDOFF.md (exact run, job and artifact identities).

## R01 additions (executable 7a0fa41; WIN-CI = run 48542316864 and 48542322766)

| Requirement (R01) | Test | Class | Result |
|---|---|---|---|
| Persian / ZWNJ / 4-byte UTF-8 validation; invalid sequences refused | bounds B01 | unit | PASS (local + WIN-CI) |
| Brief 2000 code points (Persian+ZWNJ, 4-byte) byte-exact; 2001 refused, draft kept; invalid UTF-8 refused | bounds B02; QA Q03b–d | REAL-STORAGE | PASS |
| Untouched members byte-exact, only the edited member changes (`changed_fields` = ["/goal"]) | bounds B03; QA Q03a | REAL-STORAGE | PASS |
| Stored member the page cannot hold: shown, editing refused | bounds B04 | REAL-STORAGE | PASS |
| Title 500 code points created/shown in full; 501 / invalid refused | bounds B05; QA Q09, Q09b, Q09c | REAL-STORAGE | PASS |
| Concurrent first brief refused, draft kept, no duplicate (UI re-read boundary; not atomic cross-device) | bounds B06; QA Q04 | REAL-STORAGE (second handle) | PASS |
| Large board (300 / 1000 items): truthful count, newest first, paging, filter finds all | bounds B07; QA Q06 | REAL-STORAGE | PASS |
| Long history (70 / 150): head present, omitted counted | bounds B08; QA Q07 | REAL-STORAGE | PASS |
| Sync transitions pending → acknowledged → retry → refused (reason) | bounds B09; QA Q08a/b | REAL-STORAGE + TEST-DRIVEN results (no server) | PASS |
| No raw status names in user text; diagnostics logged | bounds B10 | HEADLESS a11y | PASS |
| Revision labels bN / rN | bounds B11; T07 | HEADLESS | PASS |
| Populated PLAN-01 / PLAN-04 on the real Win32 window, EN/FA, dark/light, 1600×1000 and 1280×720, UIA | test_ui_content_window | WIN-CI real window (engineering, not G-OWNER) | PASS 10/10, UIA 2/2 |
| Live backend sync (G-LIVE), physical owner GUI (G-OWNER) | — | — | NOT RUN |
