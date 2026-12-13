# PRV-R05 — Brand edit navigation and calendar-aware date input (HANDOFF)

Task: PRV-R05 (Issue #136: PRV-009, PRV-010; owner retest comment 7671349202; owner scope decision 7674142840; PM allocation 7674195261).
Branch: `remediation/prv-r05-brand-dates` · Frozen base: `phase03/integration` `90a37f5862730ea2a3fff028adbe0015b795c1c4` ·
Draft PR #139 -> `phase03/integration`. No independent promotion, no merge, no main change.

## Checkpoints (remote SHAs; see PR #139 for the final candidate and CI)
- `9a6f834c` checkpoint 0: plan only [skip ci].
- `97b7e86f` checkpoint 1: shared date input, Brand date fields, Save/Discard/Stay [skip ci], UNVERIFIED on CI.
- `e1a680d6` checkpoint 2: targeted acceptance test, W05 gate extended. CI run 49127741265 FAILED (gcc -Wformat-truncation).
- `2a245103` fix truncation. CI run 49128518504: Windows PASS, Linux ASan FAILED (stack-use-after-return: CUI keeps the
  date field placeholder pointer until end_frame).
- **`ab65bc34607cf239ab201114cecd0cbe95d90644` final executable source** (placeholder/label ring outlives the frame).
  Later commits are docs-only.

## Final targeted CI on `ab65bc34` (all on the exact executable SHA)
- phase03-w05-brand run [49130121586](https://github.com/hassan-anari/Blueberry/actions/runs/49130121586): SUCCESS
  - Linux x64 gcc ASan+UBSan (fatal), 7/7 suites: test_ui_brand 214, test_ui_brand_bounds 346, test_ui_brand_r05 300,
    test_ui_date_input 73, test_ui_i18n 7065, test_ui_present 170, test_ui_router 406 (all 0 failed).
  - Windows x64 release and debug-asserts, 11/11 suites each: the 7 above + test_ui_brand_window 29 (real Win32 window,
    12/12 screenshots, UIA 2/2), test_ui_content 154, test_storage_sync 151, test_storage_d1 63; shipped-shell smoke self-test
    73/73 screenshots, UIA 31/31; headless R05 PNGs 8, W05 PNGs 20.
  - Deliverable (separate): `blueberry-w05-win64-ab65bc34607c` artifact 16683511460 (digest
    sha256:edeeefc6eb4214b979b44880d062ebb8466968fdb46cc24a1d58529a4c578a9b), blueberry.exe sha256
    3586a07b476e86a8951e2459facb9ffe3f40ac9e1e0f10866f5eeee199d3e53c. Engineering build, unsigned, not a release.
  - Evidence (separate): release 16682693842 (sha256:cfe0eacb71ab424d7f386d39de11bd7033b5e75325ad820ab1879449ce174ae4),
    debug-asserts 16682962384 (sha256:7fff22fedb0b842b4b8dc89956500b01bd9d8b653d06760d8440ab6a3fc968d5), linux-sanitizers
    16683465284 (sha256:944e3f799430ecb4c5560adad08f90a7c5446498f98b3522d4091997b551c6e6).
- Pull-request workflows on `ab65bc34`: contracts-v1 49130125719, server-ci 49130125745, qa-phase03-backend-validation
  49130125722, phase03-e2e 49130125787, phase03-win-e2e 49130125704: SUCCESS; phase03-build 49130125662: see PR #139.

## Delivered
### A. PRV-009 Brand section navigation (`src/ui/bb_shell_brand.c`)
- The silent tab revert is replaced. Read-mode tab navigation always works. Leaving the section being edited (another
  section tab, Overview, or an AUTH-04 step via rail / Back / Skip):
  - unchanged draft -> the edit is released and the navigation happens (no lingering edit lock);
  - changed draft -> modal decision **Save and continue / Discard changes / Stay** (Esc, close and click-outside = Stay).
- Save from the decision uses the unchanged exact-base save path; success releases the edit then navigates. Validation
  refusal, revision conflict or authority refusal keep the draft and the edit on its section, with the existing message and
  "Discard and reload" recovery. Revision and authority behaviour unchanged.
- While editing, the section states it ("You are editing this section…").
- Dirty detection: `bb_brand_section_dirty()` (`src/ui/bb_brand.c`) compares only the edited section's editor members
  (budget currency / period only with an amount, matching what a save writes; a refused date text counts as a change).
- Scope change (brand / workspace / context generation) releases the edit (as before; draft is per scope and never crosses).
  Drafts are session state (not persisted across restart), unchanged from the accepted design.
### B. PRV-010 calendar-aware date input
- New R05-owned portable module `src/ui/bb_date_input.{c,h}` (in `bb_ui_core`) on the existing converters
  (`bb_to_jalali`/`bb_from_jalali`, `bb_days_from_civil`, `bb_digits`); no second calendar algorithm, no edits to shared helper
  files (`bb_i18n.c`, `bb_present.c`, `bb_calendar.c`). R07 may consume `bb_date_input.h` / `bb_shell_date.h`; please do not co-edit.
- Rules: explicit calendar preference (`ui.calendar`, Settings); Latin, Persian and Arabic-Indic digits; separators `/`, `-`, `.`,
  U+066B, U+2215, U+2044, U+FF0F (one kind per value); bidi controls / surrounding spaces ignored; Jalali month lengths and leap
  Esfand from the shared converter with exact round-trip check; Gregorian leap rules. Compatibility: a year 1900..2999 is always
  the canonical Gregorian year (old ISO values typed in a Jalali UI keep working); Jalali input years 1279..1899, so the ranges
  never overlap (no guessing). A Jalali year typed with a Gregorian calendar is refused with a message pointing to Settings.
- Storage unchanged: canonical Gregorian date-only ISO `YYYY-MM-DD` (common.v1 Date); `bb_br_date_valid` = `bb_date_iso_valid`.
- Editor: `src/ui/bb_shell_date.{c,h}` shared field: text `YYYY/MM/DD` in the preferred calendar with UI digits, calendar hint,
  calendar-specific refusal text, and a picker (month grid in the same calendar, FA weeks start Saturday, Today / Clear).
  CUI's own date picker is Gregorian-only, so the Jalali grid is drawn with CUI popover/buttons (shared, not page-specific).
- Applied to Brand Goals `due` and Offers `valid_until` in BRAND-01 editing and AUTH-04 onboarding. Read views keep the
  accepted BB-UX02 localized long date (D-B1/D-B2); the slash form is the input/edit presentation.
- i18n: new `brand.leave_*`, `brand.editing_note`, `date.*` keys (EN/FA); `brand.f.goals.due`, `brand.f.offers.valid_until`,
  `brand.v.date` no longer show `YYYY-MM-DD`.

## Evidence (local, headless Linux zig-cc build, BB_WERROR=OFF only because of a host glibc `_Generic` header issue; no warnings in R05 files)
- `test_ui_date_input` PASS 73/73: owner value 1406-12-02 / 1406/12/02 / Persian / Arabic-Indic digits -> 2028-02-21; leap
  Esfand 1403/12/30 ok, 1404/12/30 refused, 1408/12/30 ok; Gregorian 29 Feb; 18 malformed + 6 impossible inputs refused;
  1,257,008 exact round trips (1900-03-21..2999-12-31, both calendars, EN+FA digits).
- `test_ui_brand_r05` PASS 300/300 (real storage, real pointer/keyboard/text input): R05-N1..N6 navigation/decision/conflict/
  scope/restart; R05-D1..D5 FA Jalali onboarding completed with Persian digits, invalid dates, round trip, picker, step guard.
- Regression: `test_ui_brand` 214/214 (one assertion updated: refusal text is now calendar-specific), `test_ui_brand_bounds`
  346/346, `test_ui_i18n` 7065/7065.
- CI: see "Final targeted CI" above.

## Not done / limits
- Physical owner retest on the installed Windows build: pending integration (R05 does not produce the integrated installer).
- Workspace switching UI itself is R01's; R05 verifies only that a scope change releases the Brand edit.
- Date fields elsewhere (Calendar / Plan / scheduling) are R07's; the shared module is offered, not wired there by R05.

## Disposition
- PRV-009: fixed (explicit Save / Discard / Stay; no silent dead tab; no orphaned edit) — headless + Windows CI; physical owner retest pending.
- PRV-010: fixed (Jalali/Gregorian per explicit preference, slash input, Persian/Latin digits, picker, canonical ISO storage) — headless + Windows CI; physical owner retest pending.

## Next action
Integrator: forward-merge PR #139 into the corrective-wave integration candidate; expect additive conflicts only in
`assets/i18n/{en,fa}.json`, `src/ui/CMakeLists.txt`, `tests/ui/CMakeLists.txt`, `src/ui/bb_shell_priv.h` (brand test seams).
