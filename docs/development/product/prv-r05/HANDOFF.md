# PRV-R05 — Brand edit navigation and calendar-aware date input (HANDOFF)

Task: PRV-R05 (Issue #136: PRV-009, PRV-010; owner retest comment 7671349202; owner scope decision 7674142840; PM allocation 7674195261).
Branch: `remediation/prv-r05-brand-dates` · Frozen base: `phase03/integration` `90a37f5862730ea2a3fff028adbe0015b795c1c4` · Draft PR -> `phase03/integration`.
No independent promotion, no merge, no main change.

## Status
- Checkpoint 0 (this file): plan only, no source change yet. UNVERIFIED [skip ci].

## Scope (finite)
A. PRV-009 Brand section navigation
- Keep dirty-draft protection; replace the silent tab revert (`bb_shell_brand.c` bb_view_brand `cui_tabs` + restore) with an explicit
  Save / Discard / Stay decision when the active section draft is dirty; a clean (unchanged) edit is released and navigation proceeds.
- Successful save / cancel / discard always releases `editing`; validation failure and revision conflict keep the draft and editing.
- Onboarding step navigation (rail / Back / Skip / Continue) uses the same decision instead of silently dropping a dirty draft.
- Scope change (workspace / brand / context generation) releases the edit: no orphaned edit lock in another scope.
B. PRV-010 Calendar-aware date input
- New portable module `src/ui/bb_date_input.{c,h}` (owned by R05; R07 may consume, not co-edit) built on the existing shared
  converters (`bb_to_jalali`/`bb_from_jalali`, `bb_days_from_civil`, `bb_digits`) — no change to shared helper files.
- Input in the explicit calendar preference (`ui.calendar`), `/` separator (also `-`, `.` and Persian/Arabic digits and the
  Arabic-Indic date separator accepted), Jalali leap-year rules from the validated converter (round-trip checked), invalid dates refused.
- Compatibility: canonical Gregorian `YYYY-MM-DD` (year 1900..2999) is always accepted in either calendar (Jalali input years are
  1200..1599, so the ranges cannot overlap: no guessing).
- Display/edit text: `YYYY/MM/DD` in the preferred calendar, UI digits per preference. Storage unchanged: Gregorian date-only ISO.
- Applied to Brand Goals `due`, Offers `valid_until`, in BRAND-01 editing and AUTH-04 onboarding; picker (Jalali month grid / Gregorian).
C. Evidence: portable unit tests for the converter/parser; brand model + shell tests (existing harness) for persistence, roundtrip,
   EN/FA, leap Esfand, invalid dates, drafts, Save/Discard/Stay; targeted CI on the exact final SHA.

## Out of scope
Brand Memory, Resources, team/approvals, rename, Calendar/Plan page changes (R07), startup/workspace flow (R01), new features.
