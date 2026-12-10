# PH03-W03-QA02 — FINAL-CALENDAR-FUNCTIONAL-AND-DESIGN-VERDICT

QA-only record (continues QA PR #102). No implementation change, no merge.

| # | Verdict | Result |
|---|---|---|
| 1 | Functional CAL-06 delta (B1 + F2) | **ACCEPTED** |
| 2 | Calendar design fidelity (PLAN-02) | **NOT ACCEPTED**: material, unjustified deviations (section 4) |
| 3 | Integration compatibility | **COMPATIBLE**: clean on the promoted baseline; known one-line resolutions with sibling PRs (section 5) |

**Overall: Calendar is NOT ready for promotion.** Function is accepted; the design does not match the approved PLAN-02 references.
CAL-01..05 and CAL-07..09 were not reopened.

## 1. Inputs and identities

| Item | Identity |
|---|---|
| PR #87 executable | `4c7b225e0f0b0d902b19dae959815dee667aaa37` |
| PR #87 records head | `4524313943323aa2398c516e5eb2af719cbf4889` (docs only, `[skip ci]`) |
| Exact-head run 48636545515 (push, `phase03-w03a-calendar`) | success; `source_sha=4c7b225e…` |
| Combined run 48636558121 (pull_request, `phase03-build`) | success; merge ref `5cb10edb78ae` = "Merge 4c7b225e into ac7f57bf" (parents `ac7f57bf`, `4c7b225e`); 147/147 ctest |
| Artifact `blueberry-w03a-evidence-release-1` (16452536506) | `sha256:fbcf0ab8a3017940c38f9fbaec2080b04d8a0ed1de6650c263e538ab00afa53c` (downloaded; local ZIP matches) |
| Artifact `blueberry-w03a-win64-4c7b225e0f0b` (16452566507) | `sha256:a27983030e5629d6c180a925b3cb611b64dd0409eeed1b2c70f912847a1f8e4e` (matches) |
| Artifact `blueberry-ph03-evidence-release-1` (16452840573) | `sha256:a3d3037b8582e2d66f5ecce41e89a4941b37ce70f2de009dfbe6973fb84b208b` (matches) |
| Artifact `blueberry-ph03-win64-5cb10edb78ae` (16451863039) | `sha256:4f1356994ba90f63324736fbe035c6d792e8e3b1a727e5eb65623f49f1b5d32c` (matches) |
| Promoted baseline `phase03/integration` | `ac7f57bfc85978a27d2343b7bb54ac5f97ef0c0c` (unchanged since QA01) |
| Design references | `docs/design/layouts/PLAN-02-Calendar.png` (EN Dark) + `variants/{en-light,fa-dark,fa-light}/PLAN-02-Calendar.png`; prototype `docs/design/prototype/src/screens/03-planning.mjs` (PLAN-02) + `src/base.css` (Calendar block); `specifications/SCREEN_SPECIFICATIONS.md` §PLAN-02; `COMPONENT_SPECIFICATIONS.md` (Calendar cell, Segmented tabs); `DESIGN_TOKENS.json` 0.3.1; `layouts/components/LIB-01-*` |

Exact-head versus combined window captures: the 8 `ui-window-w03a` PNGs differ only in the workspace/brand id text
(bbox 85×29 px in the sidebar switcher); the Calendar surface is pixel-identical between `4c7b225` and `5cb10ed`.

## 2. Functional CAL-06 delta: ACCEPTED

Change reviewed (`caa262d..4c7b225`, 8 files): `bb_ui_state.{c,h}` adds `calendar_explicit`, `bb_ui_state_set_calendar`,
`bb_ui_state_calseg_index`, `bb_calseg_label_key`. `set_locale` follows the language default only when no explicit
choice exists and never writes `ui.calendar`. Both controls (`bb_shell_settings.c`, `bb_shell_calendar.c`) use one
semantic order (Gregorian, Jalali) and the same setter. Two regression tests were added (`test_ui_calendar_pref`,
`test_ui_calendar_pref_window`).

### 2.1 Original QA probe (unchanged `qa_cal06_probe.c` from QA01; only its output path changed)
Linux aarch64 headless native shell built from `4c7b225`, real SQLite store, real settings file, pointer clicks.
**`probe fails=0`, 30/30 PASS** (QA01 had 4 FAIL).

| Check | Result |
|---|---|
| Click Gregorian/Jalali × EN/FA × Light/Dark × Month/Week/List (24) | 24 PASS: primary label `10 December 2026` / `19 Azar 1405` / `۱۰ دسامبر ۲۰۲۶` / `۱۹ آذر ۱۴۰۵`, segment value = clicked label, selection kept, 3 entries |
| Independence (B1): EN→Jalali→FA→EN; EN→Gregorian→FA; FA→Gregorian→EN; FA→Jalali→EN | **4/4 PASS** (QA01: 4/4 FAIL) |
| Restart over the real settings file (EN chose Jalali; FA chose Gregorian) | 2/2 PASS, rendered label + 3 entries |
| Reference dates (10 Dec 2026 = 19 Azar 1405; 21 Mar 2026 = 1 Farvardin 1405; 20 Mar 2026 = 29 Esfand 1404) | PASS EN and FA, only the chosen system's primary label drawn |
| Navigation (Gregorian from 2026-03-20: 04-01, 03-01, 02-01, Today 12-10; Jalali: 03-21, 02-20, 01-21, 12-10) | identical to QA01 |
| Absolute dates under moves (Jalali-mode +1 across 30 Azar/1 Dey, Gregorian-mode −1) | stored 2026-12-22..24 then 2026-12-21..23; Gregorian storage never shifted |

### 2.2 QA02 supplemental probe (`tests/qa02_cal06_supp.c`, QA-only): what QA01 did not drive
**`supp fails=0`**

| Check | Result |
|---|---|
| F2 drawn order, learned by clicking each half (no order assumed) | EN: Calendar L=Gregorian R=Jalali; Settings L=Gregorian R=Jalali. FA: both L=Jalali R=Gregorian (mirrored). **PASS**. Matches the approved references (EN `Gregorian | Jalali`; FA mirrored) |
| Choice made on **Settings**, then 3 language switches, then the Calendar page renders it; `ui.calendar` in the file | 4/4 PASS (EN/FA start × Gregorian/Jalali) |
| Restart after the switches (settings file reopened, state re-initialised): locale restored, choice explicit, label rendered | 4/4 PASS |
| Stored `start_date..end_date` of every entry before and after all of the above | identical; PASS |

Repo regression `test_ui_calendar_pref` local: **208 passed, 0 failed**. CI: `test_ui_calendar_pref` and
`test_ui_calendar_pref_window` passed in both runs (`cal06_summary.txt`: R02 order Settings = Calendar in LTR and RTL).

Local toolchain note: the QA build used zig cc (clang 22.1.8, aarch64). It needed `-mcpu=baseline`, because native
detection emitted SVE that this kernel does not enable (SIGILL), and `-Wno-c11-extensions`, because of glibc 2.41
`_Generic` macros under `-std=c99 -Wpedantic`. These are environment adjustments; product sources are unchanged.

## 3. Visual method
Compared the 8 Win32 window captures (`ui-window-w03a`, EN/FA × Dark/Light × 1600×1000/1280×720, real storage)
from the exact-head artifact against the 4 approved PLAN-02 PNGs, the prototype source (CSS values), the screen spec
and the component spec. Geometry was measured on pixels. Side-by-side evidence (`evidence/sbs/`; the PNG files are listed with SHA-256 in `evidence/SHA256SUMS`. This publication went through the GitHub MCP channel, which carries text only, so the PNGs were delivered in the QA conversation and are committed when a binary-capable push is available):
`01_full_{en-dark,en-light,fa-dark,fa-light}`, `02_toolbar_en-dark`, `03_grid_en-dark`, `04_chips_en-dark` (2×),
`05_side_en-dark`, `06_min_{en-dark,fa-dark}`, `07_rtl_toolbar_fa-dark`, `08_rtl_grid_fa-dark`.

What matches: colour tokens are exact (dark background `#141413`, surface `#1B1B19`, border `#34332F`; light equivalents),
Inter/Vazirmatn, kind colours (film info, edit success, approval warning), out-of-month muted cells, Saturday-first RTL
grid with mirrored columns and side column, segment order for both toggles, view-tab order, title size, and the
Schedule content primary button.

## 4. Design fidelity: NOT ACCEPTED

### 4.1 Material, unjustified deviations (Calendar-owned, `bb_shell_calendar.c`): corrections required

| ID | Area | Reference (approved) | Actual @4c7b225 | Exact correction required |
|---|---|---|---|---|
| **D-01** | Month grid structure | One ruled grid inside a single panel: 7 equal columns, shared 1 px `border` hairlines (inline-end + bottom), **no gaps, no per-cell radius**; panel radius 12 with clip; cells `surface`, out-of-month `background` (`base.css .cal/.cell`) | 35 separate rounded tiles (`radius 10`, 1 px border on all sides, **6 px gaps** showing page background) (`day_cell` L511, `month_grid` gap 6) | `month_grid`/`day_cell`/`weekday_header`: wrap in one bordered panel (radius 12, clip); cell radius 0, gap 0, borders only inline-end + bottom 1 px `BORDER`; keep `SURFACE`/`BACKGROUND` fills. Selected day = inset 1–1.5 px accent outline inside the cell (component spec "selected day outline"). Same change for Week view |
| **D-02** | Weekday header | First grid row, 36 px, `surface` fill, 12.5 px `textSecondary`, pad 8/10, hairlines | Free text above the tiles, no row, no fill | Render the weekday row as the first row of the D-01 grid with those values |
| **D-03** | Toolbar placement and vertical budget | Sub-nav row (y 74–113) carries `[Board Calendar Plan builder Batch filming]` at start and `[Month Week List] [Gregorian Jalali] [‹ Today ›]` at end; grid starts at **y 128** | Second toolbar row (y 126–156, start-aligned), nav at far end; grid starts at **y 200** | Move view and system switches and Prev/Today/Next into the sub-nav row, end-aligned, in reference order, 8 px gaps (needs the shell's sub-nav row to accept end-aligned page controls; coordinate the one hook with W01/shell). Remove the second row |
| **D-04** | Grid fill / proportions | Grid y 128→980 (852 px; rows 1fr ≈ 163 px); right column 320 px, gap 14 | Grid y 200→890 (690 px = 81 %), **110 px empty band** at the bottom; rows 133 px + 6 gap; side 330 px, gap 16 | Rows fill the available height to 20 px above the window bottom (`avail_h` from the real content area, not `height − 270`); side column 320 px, gap 14 |
| **D-05** | Event chips | 12 px text, chip ≈ 22–24 px tall, pad 3/6, radius 6, `elevated`, **3 px stripe as the chip's own inline-start border**, ellipsis at full chip width | ≈ 30 px tall ghost button (`CUI_SIZE_SM`), ≈ 13.5 px semibold text, stripe drawn as a **separate 3 px box** beside the chip; text ellipsizes early ("Edit due:…" with ≈ 40 px unused) | `chip()`: single row container with 3 px inline-start border in the kind colour, 12 px regular text, height 22 (compact) / 24, pad 3/6, ellipsis to the full width; keep the accessible name and button behaviour |
| **D-06** | Minimum-size behaviour (spec) | Spec PLAN-02: "Month cells keep 120 × 96 px; below that the view switches to week or list automatically" | 1280×720: cells ≈ 90×83 px, chips truncated to 3 letters ("Fil…", "Ap…"), "+2 more"; view does not switch | Implement the spec: when a month cell would be < 120×96, switch to Week (or List) automatically and show the reason; add a 1280×800 collapsed-sidebar capture (the design-system minimum-size frame) to the evidence |
| **D-07** | "Show" filter panel | Order: checkbox → colour dot → label → count. Rows Publication, Filming, Editing deadlines, Approvals, Occasions | Colour dot **before** the checkbox; order Filming, Editing, Approval, Publication, Other; labels "Editing", "Approval" | Reorder to checkbox → dot → label → count; row order Publication, Filming, Editing deadlines, Approvals, (Other, if kept, last), Occasions; use the reference labels (EN/FA) |
| **D-08** | Selected-day panel | Short heading "Mon 7 Dec · 16 Azar"; each entry is a two-line card (kind icon + "Film · Title", secondary line; 3 px kind stripe, `elevated`) | Long heading "Thu 10 December 2026 · 19 Azar" + Today badge; entry shown as a grid chip | Short heading format (weekday short, day, month short · secondary day + month); entries as two-line cards. The secondary line carries the date range / dependency text (time/location are unavailable for all-day entries; see 4.2) |
| **D-09** | Today marker | Compact accent pill on the day number (radius 6, pad 0 6, 13 px semibold) | Primary button ≈ 36×26 px | Use the compact pill |
| **D-10** | Secondary date text | EN "9 Aza" (3-letter, 11 px muted); FA Gregorian day number only ("27", "1 Dec" on the 1st) | EN "9 Azar"; FA "۲۷ نوامبر" | Follow the prototype's short secondary form (owner may waive; low severity) |
| **D-11** | FA label for Jalali | "شمسی" (PLAN-02 FA variants; the only approved FA rendering) | "جلالی" (`set.jalali`, shared with Settings) | Change `set.jalali` fa to "شمسی" (both controls stay consistent) or record an owner decision |

### 4.2 Intentional, justified unavailability (not deviations)
Publication chips and publication count 0 (PRE-07 / PRE-01 timed publication). Occasions and the dashed occasion chip
(PRE-06 pack). Blocked hatched days (PRE-08 / OD-PL-03). Cadence check values and the active "Ask Agent to rebalance"
button (PLAN-03 not implemented). Zone in the subtitle ("· Asia/Tehran (UTC+03:30)") and the zone note text
(OD-PL-01 zone resolution). Time/location lines for entries (all-day production entries carry none). Chip thumbnails
(no content-media thumbnail source in W03-A; component spec says events *can* carry thumbnails). Inbox badge and
workspace photo (no data in the test workspace). Each is presented honestly as unavailable. That is acceptable.

### 4.3 Accepted by design decision (not deviations)
Iconography is Hugeicons Stroke Rounded (PH02-DEC-021 supersedes the prototype's Lucide set). The Editing chip glyph
is `Scissor01` from that set; at chip size it reads like a boxed "×". Recorded for the owner, not a defect. The selected-day
outline is allowed by the component spec. FA Prev/Next chevrons are mirrored (point outward). The reference draws
unmirrored chevrons that point inward, which is a prototype artefact; CAL-02 accepted the mirroring. Owner to confirm.

### 4.4 Shared-shell deviations seen on the Calendar (not W03-A-owned; recorded for the shell owner, likely the same drift the owner reported elsewhere)
S-01 back arrow before the page title (title shifted x 278→323); S-02 global search field (280 px, placeholder, Ctrl K)
replaced by an icon; S-03 avatar "HA" + chevron replaced by a generic user icon; S-04 module sub-nav without icons
(component spec: "accent icon" on active tab), label "Plan" instead of "Plan builder" (FA "طرح" vs "برنامه‌ساز");
S-05 sidebar brand mark (sparkle glyph vs Blueberry mark). These must be fixed in the shell (W01/native-UI), not in W03-A,
but D-03 depends on the sub-nav row.

## 5. Integration compatibility: COMPATIBLE
| Trial (local, from `ac7f57bf`) | Result |
|---|---|
| PR #87 `4524313` onto baseline | clean (fast-forward content; equals CI merge ref `5cb10ed` + records) |
| + #103 content-domain-int01 `eb4db018bd` | clean |
| + #104 semantic-fp32-int01 `a7887d73ef` | clean |
| + #86 Director Studio `e9b43ed1cb` | 1 adjacent conflict `src/ui/bb_shell.c` (keep both): unchanged from QA01 |
| + #93 Subtitle Studio `71aae6db57` | 1 adjacent conflict `src/ui/bb_shell.c` (keep both): unchanged from QA01 |
| + #101 Media workflow `8cdd760f7a` (head moved since QA01 `4c16191`) | **new**: `bb_shell.c` adjacent dispatch line (keep both) + `tests/ui/test_ui_router.c` count: resolve to default **14**, `BB_ENG_MEDIA_WORKFLOW` **16** (13/15 + PLAN-02), keep both state assertions |
| + #67 Agent bridge `1e85a10215` | conflicts pre-exist without W03-A (based on integration-candidate); rebase must take router count 14 + PLAN-02 assertion |

The CAL-06 delta touches only `bb_ui_state.{c,h}` (+1 field, +3 functions), `bb_shell_settings.c`,
`bb_shell_calendar.c`, and tests. The `bb_ui_state` struct grows by one int (UI-internal, not ABI or wire). No sibling PR
modifies these lines.

## 6. Promotion path
1. W03-A owner: D-01..D-09 (D-10/D-11 or owner waiver) as one design checkpoint; Win32 captures at 1600×1000 and
   1280×800 collapsed, all 4 looks, Month/Week, regenerated beside the references.
2. Shell owner: S-01..S-05, plus the sub-nav end-slot that D-03 needs.
3. QA: visual-only recheck against `evidence/sbs` (functional CAL-06 stays accepted unless `bb_ui_state*`,
   `bb_shell_settings.c` or the toggles change).

**FINAL-CALENDAR-FUNCTIONAL-AND-DESIGN-VERDICT: Functional CAL-06 ACCEPTED · Design fidelity NOT ACCEPTED (D-01..D-09 required) · Integration COMPATIBLE · Calendar promotion: NO-GO until the design correction lands.**
