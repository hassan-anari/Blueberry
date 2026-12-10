# PH03-W03-QA03: FINAL-CALENDAR-DESIGN-DELTA-VERDICT

Independent QA, PR #87 (PLAN-02 Calendar, W03-A R02 design delta). QA only: no implementation change, no merge, no activation.
Date: 2026-12-11 (Asia/Tehran).

## Verdict

| Area | Verdict |
|---|---|
| Design delta D-01..D-11 (QA02 findings) | **ACCEPTED**: all 11 corrected; 4 minor non-blocking follow-ups (R-1..R-4) |
| Month to Week/List fallback preserves the saved preference | **ACCEPTED** |
| CAL-06 non-regression (unchanged probes) | **ACCEPTED**: no regression |
| Integration on promoted baseline `d16969a` | **COMPATIBLE** |
| CI | **PASS**: the attempt 1 failure is the known W01 flake #90, not Calendar |
| **Promotion recommendation** | **PROMOTE** PLAN-02 Calendar (W03-A) at executable `1f16c426` into `phase03/integration`, as a Draft to integrate. This is not production activation. G-OWNER, physical DPI, drag-to-move, UX-P06 and BB-UX02 stay open separately. |

CAL-01..CAL-09 not reopened. No pixel-perfect matching required.

## Identities

| Item | Value |
|---|---|
| Executable | `1f16c426e31a1792bb3be10ec4048b1c4331e1b2` (parent `70c27b98` = W03-A + baseline `3e549f73`) |
| Records | `be94c74755d73d1f6f931b658cb2dec61803b238` (docs/evidence only, `[skip ci]`) |
| R02 product delta (vs `70c27b98`) | `src/ui/bb_shell_calendar.{c,h}`, `assets/i18n/{en,fa}.json`, `src/ui/bb_shell.c` `tab_rail` sub-nav end slot (+9/-1). No `include/`, storage, settings-key or contract change. `bb_ui_state*` / `bb_shell_settings.c` untouched |
| Exact-head run | 48651005373 (push, `phase03-w03a-calendar`, head `1f16c426`): release + debug-asserts success |
| Combined run | 48651017190 (pull_request, `phase03-build`, merge ref `9e6755c` = 1f16c426 + 3e549f73). Attempt 2: release, debug-asserts and stubs all succeeded. Attempt 1: release failed (see §6) |
| Promoted baseline | `phase03/integration` = `d16969a004430fc753ccf3b46e1718fb75f12ea0` (verified by `git ls-remote`) |

Artifact digests were downloaded and recomputed locally. All match the API:

| Artifact | id | sha256 |
|---|---|---|
| blueberry-w03a-evidence-release-1 | 16458268501 | 73acf440…ea5d09 |
| blueberry-w03a-win64-1f16c426e31a | 16459835942 | 4ac400fe…36f7e2c3b |
| blueberry-ph03-win64-9e6755c78a4a | 16458489780 | 17137050…9e7418 |
| blueberry-ph03-evidence-release-2 (attempt 2) | 16458924597 | 8bb21517…e77 |
| blueberry-ph03-evidence-release-1 (attempt 1) | 16459063256 | caa32df0…bc0 |

The 16 Win32 window captures in the exact-head evidence (`ui-window-w03a/`) match `r02/compare/WIN32_CAPTURES.sha256` exactly (16/16 OK). The 16 `cmp_*.jpg` files match `r02/SHA256SUMS`. The right half of every comparison is therefore the real exact-head capture (backend win32, 100 % DPI, real storage, no fixture).

## 1. D-01..D-11 against QA02

Evidence: the 16 comparisons, the raw captures (measured here), CAL-T15, and the QA03 side-by-side images.

| ID | QA02 finding | R02 actual (verified) | Result |
|---|---|---|---|
| D-01 | 35 rounded tiles, 6 px gaps | One ruled panel. 1 px hairlines in `border` #34332F (raw scan at x=600: lines at y 124/160/324/488/651/815/977). No gaps, no per-cell radius. Out-of-period cells use `background`. Selected day has an inset accent outline. Week view is the same | Fixed |
| D-02 | Weekday text floating above tiles | First grid row, 36 px (y 124 to 160), surface fill, muted 12.5 px. Mirrored in FA (Saturday first, right to left) | Fixed |
| D-03 | Second toolbar row; grid top y 200 | View / system / ‹ Today › controls sit end-aligned in the sub-nav row, in reference order. Today is at y 78 to 108. Grid top is y 124 (reference 128). The second row is gone | Fixed |
| D-04 | Grid ended at y 890; side 330, gap 16 | Grid runs y 124 to 978 (reference 128 to 980). Side 320, gap 14 at 1600×1000. Side is 290 below a 1240 px body (allowed responsive step) | Fixed |
| D-05 | 30 px ghost buttons, semibold, separate stripe | 22 px elevated chips, 12 px regular, kind icon, 3 px kind stripe at the start edge, ellipsis at full width. Focus and the accessible name are kept | Fixed (stripe drawn square, not following the radius; negligible) |
| D-06 | 90×83 cells at 1280×720, no switch | Below 120×96 Month cells the page shows Week (or List below 84 px columns), with a one-line reason. Month comes back by itself when the window grows (§2) | Fixed (R-1, R-3) |
| D-07 | Dot before checkbox; order and labels wrong | Checkbox, dot, label, count. Order: Publication, Filming, Editing deadlines, Approvals, Occasions (disabled, with the data-pack reason). FA labels match the prototype | Fixed |
| D-08 | Long heading, entries drawn as chips | "Thu 10 Dec · 19 Azar" (FA "پنجشنبه ۱۹ آذر · ۱۰ دسامبر"). Two-line cards (kind icon, "Kind · Title", then all-day · dependency · sync). No time or location is invented | Fixed |
| D-09 | 36×26 primary button | Compact accent pill on the day number | Fixed |
| D-10 | "9 Azar", "۲۷ نوامبر" | EN "9 Aza"; FA shows the day number only, with the month on the 1st ("۱ دسامبر") | Fixed |
| D-11 | FA "جلالی" | FA "شمسی" in both the Calendar and Settings (shared key). EN stays "Jalali" | Fixed |

**Main-page completeness.** Every reference region is present: header, sub-nav with controls, grid, selected-day panel, Show, Cadence check, zone note. The fixture-only content is truthfully gated and **not counted as completed**: publication chips (count 0), occasions, blocked days, cadence values and "Ask Agent to rebalance" (shown disabled with its reason), zone subtitle and timed-publication note, chip thumbnails, and time/location lines on all-day entries. Owner-tracked separately: G-OWNER, physical 125/150 % DPI, drag-to-move (PLAN-02-2), UX-P06.

**Shell (BB-UX02, not W03-A-owned).** S-01..S-05 (back arrow, search field, avatar, sub-nav icons and "Plan" label, brand mark) are unchanged and out of this verdict. The new sub-nav end slot in `tab_rail` is the shell hook D-03 needed. It is gated to PLAN-02, so every other page renders exactly as before. BB-UX02 should adopt or generalise it rather than duplicate it.

### Residual observations (non-blocking; recommended follow-ups for the Calendar owner)
- **R-1 Week-fallback readability.** At 1280×800 with the sidebar expanded and at 1280×720, the fallback Week has 95 px columns. Chip titles cut to about 5 characters ("Film: B…", "Edit d…", "Appro…"), while about two-thirds of each column below the chips is empty. Full titles stay reachable in the selected-day panel and the accessible names. **Correction:** in Week view let chip titles wrap to 2 to 3 lines (the height exists), or show List when Week columns are under about 110 px.
- **R-2 View control during fallback.** The segmented control stays on "Month" and its accessible value is "Month" while Week is drawn. The reason line is visible and in the accessibility tree, so this is truthful but indirect. **Suggestion:** add an "(auto: Week)" state or a tooltip on the control.
- **R-3 Threshold hysteresis.** The reason line and any action message line take height from the grid. Near the threshold the shown view therefore depends on the path: measured band 40 px (1280 collapsed: Week to Month at h 836 growing, Month to Week at h 796 shrinking, 6-row Jalali month). It is stable, with 0 frame-to-frame flips at every tested size.
- **R-4 Hairline rendering.** Row heights are fractional (162.6 px), so some horizontal hairlines are drawn as 2 px blends (#252522 / #2A2926) instead of 1 px border colour. Snap row heights to whole pixels. Cosmetic.

## 2. Month to Week/List fallback and the saved preference: ACCEPTED

The QA03 probe `qa03_fallback.c` (new, QA-only) uses the same harness as QA01/QA02: real SQLite store, real settings file, pointer clicks on the drawn view and calendar-system controls. Result: 56 PASS, 1 FAIL. The FAIL is a harness expectation, not a product defect (see the note below).
- **F1.** Month was chosen by a click. At 1280×720, 1280×800, 1100×700 and 960×640, Week is shown (reason 1, reason line present), the choice stays Month, and every byte of the settings directory is unchanged (hash equal before and after), in EN and FA.
- **F2.** The saved system renders in the fallback: EN keeps Jalali, FA keeps Gregorian (the non-default system in each language). `ui.calendar` and `calendar_explicit` are unchanged.
- **F3.** Next/Previous during the fallback move ±7 days and leave the choice alone.
- **F4.** 0 flips over 12 frames at every size. Hysteresis band 40 px (R-3).
- **F5.** Month returns by itself at 1600×1000. An explicit Week choice is kept at 1280×720 and 1600×1000.
- **F6.** A restart directly into 1280×720 restores Jalali (explicit), shows the fallback with Month kept as the choice, and writes nothing to settings.
- **F7.** Stored dates are unchanged.
- **Note on the FAIL.** "EN Jalali, 1280×800 collapsed → Month" failed only because the probe's earlier "entry created" status line was still on screen. With the reason line too, that pushed the 6-row Azar month to under 96 px cells, so Week is correct by the rule. A fresh window at that size, and the same window after shrinking to 1280×720, both show Month (F8: cell 121×102). CAL-T15's Gregorian 5-row month gives 121×123.

## 3. CAL-06 non-regression (unchanged probes, rebuilt at `1f16c426`)
- `qa_cal06_probe.c`: identical to PR #102 QA01 except its output path. **30 PASS, 0 FAIL, `probe fails=0`.**
- `qa02_cal06_supp.c`: byte-identical to PR #102 QA02. **`supp fails=0`.** S1 order (EN Gregorian|Jalali, FA mirrored on both controls), S2 4/4, S3 4/4, S4 dates unchanged.
- Repo `test_ui_calendar`: **268 passed, 0 failed** (CAL-T01..T15). `test_ui_calendar_pref`: **208 passed, 0 failed.**
- Local build: Linux aarch64, zig cc 0.17.1. Environment flags only: `-mcpu=baseline`, `-fno-sanitize=all`, `-Wno-c11-extensions` (glibc `_Generic`). No product change.

## 4. Integration with the promoted baseline `d16969a`
- `git merge-tree d16969a 1f16c426`: **clean**, tree `f653bb4a`.
- That tree differs from the CI-tested merge ref `9e6755c` only in the 12 paths `d16969a` adds over `3e549f73`. These are media-ASR recovery data and scripts, `DUR_RECOVERY_I01.md`, and `phase06-media-asr-adoption.yml`. None is built or tested by `phase03-build`, so run 48651017190 represents the trial merge.
- Siblings against the trial merge (latest PR heads):
  - #106 BB-UX01 `ecf568e`: clean.
  - #86 `523050e` and #93 `08eb3b8`: the same adjacent include/dispatch conflicts in `bb_shell.c` as QA02 (keep both).
  - #101 `cfecefc`: `bb_shell.c` header and action dispatch (keep both), plus the `test_ui_router.c` count (14 default; keep the media branch).
  - #67 `037f3a6`: its conflicts exist against the baseline alone.
  - R02's `tab_rail` hunk conflicts with none of them.

## 5. CI
- Exact head 48651005373: release and debug-asserts PASS, including `test_ui_calendar_window` (16 captures) and `test_ui_calendar_pref(_window)`.
- Combined 48651017190 attempt 2: release 152/152 (junit 152 testcases, 0 skipped), debug-asserts and stubs PASS.

## 6. Attempt 1 failure: known W01 flake #90, not a Calendar regression
- Attempt 1 release: `test_ui_content_bounds` 1276 passed, 2 failed, at `test_ui_content_bounds.c:320 stored && !strcmp(stored, fa500)` and `:326 tree_has(sh, fa500)`.
- This is the same signature as #90 (open, "B05 fa500 title read-back, newest_item ordering tie": `:319` / `:325` on the older baseline, now shifted by 1 line).
- `test_ui_content_bounds.c` and the W01 content sources are identical between `d16969a` and `1f16c426`, and R02 does not touch the board or quick-add path.
- It passed in attempt 2, in the same attempt's debug-asserts, and in both exact-head W03-A configs.

## Evidence (this record)
- `logs/`: `qa_cal06_probe.log`, `qa02_cal06_supp.log`, `qa03_fallback.log`, `test_ui_calendar.log`, `test_ui_calendar_pref.log`.
- `tests/`: `qa03_fallback.c` (QA-only).
- The side-by-side PNGs (`sbs/qa03_01..05`) were delivered in the QA conversation. The MCP channel carries text only.
