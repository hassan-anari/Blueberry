# PRV-R07 — Live Overview and Plan/Calendar continuity (Issue #136 PRV-016 / PRV-018)

- Branch: `remediation/prv-r07-product-integration` · Draft PR #141 → `phase03/integration`
- Frozen base: `phase03/integration` `90a37f5862730ea2a3fff028adbe0015b795c1c4` (INT06)
- Scope authority: owner scope decision (#136 comment 7674142840), PM allocation R07 (#136 comment 7674195261)
- Not in scope and not implemented: Batch Filming, online publishing / scheduling, remote analytics, new plan
  generation, Agent features, cosmetic redesign. No contract, ABI, schema or storage change.

## PRV-018 investigation — why an applied plan did not appear in Calendar

Source and storage facts (reproduced on real storage by `tests/ui/test_ui_overview.c` R03/R04):

1. `bb_plan_apply` (src/ui/bb_plan.c) writes ONE `bbf_content_create_staged_batch` transaction: each selected row
   becomes a `content_item` **r1 `draft` → r2 `planned`** (OD-CD-02 B), and the `plan` record gets
   `items[] = {content_id, slot_date}` with Gregorian `YYYY-MM-DD` slot dates (evidence: `EVIDENCE R07-R03 ... slot_date`).
   The blocked day receives no slot (preview `skipped=1`); the approval of the saved plan revision stays stored and
   becomes stale on the applied revision (unchanged behaviour).
2. The application writes **no `calendar_entry`** (checked: `calendar_entry` count 0 after Apply).
3. PLAN-02 Calendar (src/ui/bb_shell_calendar.c) read only `calendar_entry` records, so the applied items had a
   date only inside the plan record and the Calendar had nothing to draw. The Board groups `draft` and `planned` in
   the **Ideas** column, which is why the owner saw "drafts".
   → Confirmed integration gap (projection missing), not lost data and not a wrong persisted stage.

Fix (no new writes): `bb_ovw_plan_slots` (src/ui/bb_overview.c) projects the applied slots of every live plan record
read-only onto the content rows; the Calendar draws them as **Planned** items on exactly their slot date (whole days,
no time-zone conversion → no drift) with the exact content link (PLAN-04 by UUID). Rules: one `(content, day)` pair is
decided once across plan records (no duplicate), archived content and deleted / foreign content are hidden and counted,
a day already covered by a stored publication `calendar_entry` of that content is not drawn twice. Nothing is written
by viewing; a slot is a local plan date, never a scheduled publication. Moving a slot remains a plan change (PLAN-03).
The side panel adds a "Planned (plan)" filter with the count; the selected-day card states that it is a local plan date.

## PRV-016 — Overview on real local data

`bb_view_home` (src/ui/bb_shell_views.c) now reads the open brand through the accepted read models only:
content list (+ outbox outcomes, per-item approval read), calendar_entry list, plan list + plan approval, one document
list (local publication drafts, manual performance records). Sections:

- Continue working: 3 newest live items not archived/published, stage badge, Open → exact content id.
- This week: calendar entries and applied plan slots per day (both calendars, locale week start).
- Production pipeline: counts in the Board's own column grouping (`bb_stage_column`); a known local 0 is shown as 0;
  a failed read shows "—" with the reason. Marked-published / archived counts stated separately.
- Performance: count of manual performance records; "Analytics not connected — values are not shown, never zero".
- This month's plan: horizon, applied slots, slots this month, hidden slots with reason, approval state, local-date note.
- Publishing: local publication drafts stated as **not published**; board items in `published` stated as a local
  stage not confirmed online; online publishing stated as not connected.
- Needs your attention: sync refusals / conflicts / blocked ops and review content without an effective approval.
- Removed obsolete claims: "Plan builder is not in this version", "Publishing is not in this version" (keys deleted),
  Calendar cadence text no longer claims the Plan builder is missing.

Refresh: no polling. The model is re-read when the page is (re-)entered (the Board/Calendar frame-gap rule) and dropped
on any context generation / workspace / brand change. There is no storage-level content mutation notification in the
base; every in-app mutation path is on another page, so re-entry covers it (R06 checks 40 idle frames → 0 reads, one
Board mutation → exactly one re-read).

## Files (owned by R07)

`src/ui/bb_overview.{h,c}` (new), `src/ui/bb_shell_views.c`, `src/ui/bb_shell_calendar.{c,h}` (projection only),
`src/ui/bb_shell_priv.h` (test hooks), `src/ui/CMakeLists.txt` (+1 source), `assets/i18n/{en,fa}.json` (home.* and
cal2.* keys), `tests/ui/test_ui_overview.c` (new), `tests/ui/CMakeLists.txt` (+1 test), `tests/ui/test_ui_ux03.c`
(HOME-01 region key rename), `.github/workflows/prv-r07-overview.yml` (new targeted CI). No R06 content-operation file
and no R05 date-input code is touched; slot dates are read with the existing `bb_cal_date_parse` (canonical Gregorian),
so R05's calendar-aware input stays the single input path.

## Evidence

Local (Linux, zig cc, Debug, `-Werror`): ctest 15/15 PASS — test_ui_overview (162 checks), test_ui_calendar,
test_ui_plan_w06, test_ui_plan_w04, test_ui_content, test_ui_publish, test_ui_analytics, test_ui_ux03, test_ui_shell,
test_ui_i18n, test_ui_product_nav, test_ui_live_services, test_ui_a11y, test_ui_idle, test_ui_contract.
test_ui_overview covers R01–R12: empty brand; Board create/move/approve; plan save→approve→one Apply; Calendar slots on
exact dates, none on the blocked day, open by UUID, nothing written; Overview counts; refresh rule; duplicates and
publication-entry coverage; archive (Board) and delete; local publication draft never published; brand and workspace
isolation; store close/reopen restart; EN/FA × dark/light screenshots (`R07_*.png`).

Observed and recorded (existing accepted behaviour, not changed): saving a local publication draft of approved content
returns it to review (PH07 publishing policy).

Windows CI: `prv-r07-overview.yml` on push of this branch (release + debug-asserts), separate deliverable and evidence
artifacts. Run ids / artifact hashes are recorded in the PR description.

## Pending / next action

- Windows CI result on the final head; then PRV-R07-READY-FOR-INTEGRATION in the PR.
- Owner physical retest on the integrated build: apply a plan → Calendar shows Planned slots; Overview live sections.
- Integration note for the final integrator: R06 (content delete / title edit) needs no interface change here — the
  Overview and the slot projection read the content list and drop deleted rows; R02's package mutation notifications
  are unrelated to these pages.
