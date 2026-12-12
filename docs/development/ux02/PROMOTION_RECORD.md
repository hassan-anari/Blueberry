# BB-UX02 — SHARED-UX-FOUNDATION-INTEGRATED

> Integrated by BB-UX02-INT01 (section *Integration — BB-UX02-INT01* at the end). The self-verification record below is kept as history.

## History: READY-FOR-SHARED-UX-FOUNDATION-PROMOTION

Recorded 2026-12-11T03:25+03:30. Branch `ux/ux02-shared-foundation`, Draft PR #109 into `phase03/integration`.
Self-verification by BB-UX02. Independent acceptance, merge and activation are separate and not performed here.
No contract, engine, route-table, saved-state or server change. No feature page reimplemented (PLAN-01 page logic stays in PR #108).

## Checkpoints

| SHA | Content |
|---|---|
| `e320f1f0` | Wave 1: `bb_present`, `bb_ui_kit`, shell hygiene, `test_ui_present` |
| `ba3f03fc` | Wave 2 cp1: HOME-01 regions, AUTH-01/02 identity panel, SET-05 Details / What's new / Update history |
| `56e0ae1f` | cp2: -Werror fix, LIB-01 kit specimens, named inspector collapse control |
| `ccc01206` | cp2a: LIB-01 buffer (gcc `-Wformat-truncation`) |
| `4b145a4e` | cp3: S-06 page context crumbs + nav/title, S-07 editor rail, inspector pane, board primitives, SET-05 footer, Windows shots, `test_ui_foundation` |
| `964811f9` | cp3a: self-test shot struct unchanged; capture scroll by label (Win32 `-Wmissing-field-initializers`) |
| `65e226e6` | cp3b: test rect initialisers (gcc `-O3 -Wmaybe-uninitialized`) |
| `bfe92ae3` | cp3c: capture scroll re-applied after layout — **CI head, all green** |

## CI at `bfe92ae3` — all green
phase03-build 48673965585, phase03-win-e2e 48673965560, phase03-e2e 48673965541, qa-phase03-backend-validation 48673965524,
contracts-v1 48673965574, server-ci 48673965559. Windows self-test: 43/43 screenshots, UIA walks 13/13, backend win32.

Artifacts (kept separate):
- Runnable: `blueberry-ph03-win64-b7950a9b8354` 16468208764.
- Evidence: `blueberry-ph03-evidence-release-1` 16469404612, `blueberry-ph03-evidence-debug-asserts-1` 16469996186,
  `blueberry-ph03-evidence-stubs-1` 16469047915, `phase03-win-e2e-evidence` 16467813458, `phase03-e2e-evidence` 16467408758.
- Repository crops: `docs/development/ux02/evidence/cp3/` (`*_win32.jpg` real windows, `*_headless.jpg` labelled headless).

## Targeted regressions (local, headless, `TZ=Asia/Tehran`)
UI label sweep 26/26 suites (overlay excluded locally, passes in CI): new `test_ui_foundation` 47/47 (EN + FA),
test_ui_shell 101, test_ui_present 170, test_ui_a11y 70, test_ui_header 373 (208 s alone; times out only under `-j3`
load in the sandbox), content, content_bounds, workspace, loading, motion, icons and the rest pass.

## Screen dispositions (changed screens, win32 captures)
| Screen | Disposition |
|---|---|
| HOME-01 | Unchanged from cp1 acceptance; regions intact (`HOME-01_en-dark_1600x1000_win32.jpg`). |
| AUTH-01 / AUTH-02 | Unchanged from cp1 acceptance (identity panel; UX-P01 not applied). |
| SET-02 | Title now matches nav label "Packages" (S-06). |
| SET-05 | Sub-nav footer: product name + version only; publisher placeholder and engineering-build note in Details (S-01). Residual closed. |
| LIB-01 | Kit specimens captured scrolled at 1600×1000 (column inspector) and 1280×720 (edge strip, side sheet), EN + FA. |
| DIR-03 | Shell rail below 1600 px at 1280×720 and 1366×768 (saved preference expanded). Page content is DIR-03 owner scope (#86). |
| PLAN-01 | Unchanged here by design; board primitives ready for PR #108. |

## S-01 … S-14 disposition (shared-foundation scope)
| Finding | Foundation state | Remaining, owner |
|---|---|---|
| S-01 diagnostic chrome | Done: status sentences, `bb_details_*`, shell hygiene, SET-05 footer | DM3 status-bar move — Director #86; Subtitle/Media inspectors — #93, #101 |
| S-02 raw ids | Done: `bb_humanize_key`, display-name rules, ids in Details | DM4 catalogue names — #86 |
| S-03 formatting | Done: `bb_present` date/time/number (170 checks) | none |
| S-04 bidi | Done for plain text (`bb_text_auto_dir`) | Markdown/chat — PR #67 |
| S-05 visuals | Primitives done: `bb_thumb_tile`, `bb_template_tile` | Adoption — Content #103, Media #101, Subtitle #93 |
| S-06 header/context | Done: context crumbs slot, nav label = title, Back disabled without history | Search field vs icon (UI-POLISH-05) and UX-P07 route treatment — owner decisions; crumb adoption #86, #93 |
| S-07 responsive | Done: breakpoints, editor rail, `bb_inspector_pane`, `bb_board_*`, form max width, calendar fit rule | PLAN-01 adoption #108; calendar month→week #87; inspector adoption #86/#93/#101 |
| S-08 capability language | Done: `bb_capability_notice`, `bb_region_unavailable` (HOME, SET-05) | Owner screens adopt |
| S-09 truncation | Board column primitive removes the PLAN-01 clip once adopted | #108 |
| S-10 editing model | Not foundation (UX-P03, DM5) | Owner decision |
| S-11 component coverage | Done: LIB-01 specimens with evidence | none |
| S-12 hierarchy | No change (positive) | none |
| S-13 keyboard/a11y | Named icon controls; a11y 70/70; UIA 13/13 | Owners keep `named == focusables` |
| S-14 localization | EN/FA keys for all new strings | FA copy review with owners |

## Verdict
**READY-FOR-SHARED-UX-FOUNDATION-PROMOTION** — the shared foundation is complete for its finite scope. Remaining items
are feature-owner adoption in their own branches and the owner decisions listed above.

## Integration — BB-UX02-INT01 (G-1)

Recorded Fri 2026-12-11 (UTC+03:30). Basis: FINAL-SHARED-UX-FOUNDATION-VERDICT (BB-UX02-QA01, PR #109) — foundation
ACCEPTED, conditional only on G-1. No foundation implementation reopened; no feature redesign, contract admission,
production activation or merge to `main`.

### Identities
| Item | SHA |
|---|---|
| Promoted baseline before (unchanged, re-checked with `git ls-remote` immediately before promotion) | `07efc78e0d7be1c0dbd6c9ae888a927cd960dd91` |
| PR #109 executable / records head | `bfe92ae3` / `78a8c23f5b37da8a78acb6ddaccb7a363b3d776f` |
| **Combined candidate = promoted `phase03/integration`** | **`48edf0f5ab469bc21d915116a863760da8808c48`** (parents `07efc78e`, `78a8c23f`; no history rewritten) |
| Candidate branches | `integration/ux02-shared-ux-int01`, `phase03/integration-candidate` (both at `48edf0f5`) |

Promotion: `phase03/integration` fast-forwarded `07efc78e → 48edf0f5` (`force: false`). This record is a docs-only
`[skip ci]` commit on top, as with the W02-INT01 promotion record (`3e549f73`).

### Conflict resolution (add-only, both sides kept)
- `src/ui/CMakeLists.txt`: `bb_ui` sources keep Calendar `bb_shell_calendar.c bb_calendar.c` and add `bb_ui_kit.c`.
- `src/ui/bb_shell.c`: keep `#include "bb_shell_calendar.h"` and add `#include "bb_ui_kit.h"`.
- `assets/i18n/{en,fa}.json`, `bb_shell_settings.c`, `tests/ui/CMakeLists.txt`: auto-merged. Diff vs `07efc78e` touches no Calendar file.

### Calendar preservation
Calendar sub-nav/header hooks in the top bar are unchanged; page crumbs only replace the subtitle when a page sets
`bb_shell_context` (Calendar does not); the editor rail applies only to DIR-03 / SUB-02. CI on the exact candidate:
`phase03-w03a-calendar` 48685959194 success — `test_ui_calendar` 268/0, `test_ui_calendar_pref` 208/0,
`test_ui_calendar_lifetime` 60/0 (CAL-L01…L06) under AddressSanitizer (artifact `blueberry-w03a-calendar-asan-1` 16473398794);
W03-A window captures 68 (CAL06 before/after, Jalali/Gregorian × month/week/list, restart) with UIA walks PASS.
Existing sanitizer classifications unchanged (no new suppression, no reclassification).

### Required gates — exact head `48edf0f5` (event push / workflow_dispatch on `phase03/integration-candidate`)
| Workflow | Run | Result |
|---|---|---|
| phase03-build | 48685959281 | success — Windows release / debug-asserts / stubs, 155/155 ctest (release) |
| phase03-win-e2e | 48685959380 | success — `test_e2e_backend` 111/0 (17 steps), `test_e2e_ui` 81/0 |
| phase03-e2e | 48685959279 | success |
| qa-phase03-backend-validation | 48685958535 | success (workflow_dispatch, ref `phase03/integration-candidate` = `48edf0f5`) |
| contracts-v1 | 48685959270 | success |
| server-ci | 48685959405 | success |
Additional on the same head: phase03-w03a-calendar 48685959194 success; phase03-cr002-linux 48685959355 (see final report).

Windows self-test (release evidence): **screenshots 43/43, UIA walks 13/13** (HOME-01 EN/FA, SET-01 EN/FA, LIB-01, DIR-03,
OV-03, SET-02, SET-05 FA, AUTH-03, AUTH-01, PLAN-01, PLAN-04 — all `named == focusable`, PASS), plus W01 10/10, W03-A 16/16
and CAL06 window runs; 235 populated PNG captures (none < 20 KB) incl. UX02 crumbs / rail / kit / sheet / SET-05 footer / SET-02 title.

Artifacts (kept separate):
- Runnable: `blueberry-ph03-win64-48edf0f5ab46` 16474967060 — zip sha256 `e3bb63df2a9840da27c86f7a311889976c85295c6b98ee029dae57ee84aef9c5`,
  `blueberry.exe` sha256 `5e56d51fee5dde6d17b49d613b6a0629ec769e40e3593a220d2732bb5a24f881`; `--version` reports source `48edf0f5ab469bc21d915116a863760da8808c48`.
- Evidence: `blueberry-ph03-evidence-release-1` 16475086875, `blueberry-ph03-evidence-debug-asserts-1` 16474898003,
  `blueberry-ph03-evidence-stubs-1` 16474570910, `phase03-win-e2e-evidence` 16474797103, `phase03-e2e-evidence` 16473444410,
  Calendar `blueberry-w03a-evidence-release-1` 16473159468, `blueberry-w03a-calendar-asan-1` 16473398794.

### Observations carried (non-blocking, not fixed in this promotion)
| Id | Observation | Owner / when |
|---|---|---|
| O-1 | `bb_looks_like_id` misses all-letter hex ids (e.g. `deadbeefcafe`; digits ≥ 2 rule). Test helper only. | UX, tighten later |
| O-2 | `bb_timeline_track` silently skips overlapping blocks ("caller splits tracks"). | Subtitle #93, Director #86 must split tracks |
| O-3 | Crumb navigation fires inside the top bar mid-frame; harmless now. | Recheck when #86 / #93 adopt crumbs |
| O-4 | Calendar keeps its own `CAL_MONTH_MIN_W/H` (values equal to `bb_layout_calendar_month_fits`); #87 handoff row partly obsolete. | Calendar may adopt later |
| O-5 | PR #109 base_sha `3e549f73` and handoff base `ac7f57bf` were stale vs `07efc78e`. | Closed by this integration (new base `48edf0f5`) |
| L-1 | **Capability-notice accessibility naming** (Director PH05-DS-QA03): `bb_capability_notice` ends with `bb_a11y(sh, 0, CUI_A11Y_TEXT, title, …)`; id 0 annotates the previously id'd component, so the notice title can rename the preceding control (renamed DIR-03 header Save). #86 works around it with an id'd anchor (`ds_notice`). Same pattern to check in `bb_region_unavailable`. | UX kit follow-up; consumers keep the anchor until fixed |
| L-2 | **Portrait thumbnail limitation**: `bb_thumb_tile` clamps 9:16 frames to 1.2:1 (`fh = fw * 1.2f`), so it cannot show a 9:16 shot truthfully (DM2); #86 uses its own uncropped 9:16 card. Requested: uncropped 9:16 option with fixed tile height. | UX kit follow-up; Director / Subtitle adopt |
| L-3 | S-07 rail overlap: this foundation's `sidebar_collapsed_now` (DIR-03) and #86's per-frame `editor_rail` — integration of #86 needs one mechanism (QA03-F2). | Director #86 at its own integration |

### Preserved
Feature adoption obligations in `SHARED_UI_HANDOFF.md` §2 remain open in owners' branches (#108, #86, #93, #101, #103, #110, #67;
Markdown/chat bidi stays #67). UX-P01…UX-P09 remain owner proposals, not applied.

**Verdict: SHARED-UX-FOUNDATION-INTEGRATED** at `phase03/integration` `48edf0f5ab469bc21d915116a863760da8808c48`.

## Obligation register update — BB-UX03 (finite shared corrections, Draft PR #126)

Recorded by BB-UX03 on branch `ux/ux03-shared-corrections` (baseline `phase03/integration` `33631e176d03702f22b77a5499a60167804af8bd`).
Dispositions below are **self-verified, pending BB-UX03 final delta acceptance and integration**; nothing is promoted by
this record. Evidence, SHAs and run links: `docs/development/ux03/REVIEW.md`; consumer steps: `docs/development/ux03/MIGRATION.md`.

| Id | Item | Disposition after BB-UX03 | Remaining, owner |
|---|---|---|---|
| L-1 | Capability-notice accessibility naming | **Fixed in the kit** (candidate): `bb_capability_notice` owns an id'd Text/Group element; never annotates the previous component. Negative control: baseline renames the preceding control (probe "Probe save/next", LIB-01 "Retry"). | Director #86 keeps `ds_notice` until the MIGRATION §2 removal conditions hold (owner choice; harmless if kept). |
| L-1b | `bb_region_unavailable` (inspected) | **Same defect confirmed and fixed**: its notice annotation landed on the region header's decorative icon canvas, or — with no header icon — renamed the control before the region (probe "Probe close"). Region frame is now a named Group containing the notice element. | none |
| L-2 | Portrait 9:16 thumbnail crop | **Option added** (candidate): `bb_thumb.frame = BB_THUMB_FRAME_FULL_9_16` (+ optional `frame_height` for row alignment, letterboxed); default clamp unchanged. | Director #86 / Subtitle #93 adopt in their own branches when they choose; not edited by BB-UX03. |
| L-4 (new) | Sidebar keyboard focus below the fold — Media I05-F1 (#117), Publishing PH07-PUB-QA01 keyboard note (#120) | **Fixed in the shell** (candidate): keyboard-focused sidebar rows are revealed inside `sidebar-nav` (expanded, collapsed rail, focused-editor rail); pointer and wheel behaviour unchanged. Negative control: baseline Packages y=711–751, Settings y=753–793 under a viewport ending at 615 (1280×720). | none; Media/Publishing records may close their shared-backlog notes after integration. |
| L-3 | S-07 rail overlap with #86 | Unchanged (not in BB-UX03 scope). | Director #86 at its own integration. |
| O-1…O-4 | as above | Unchanged (not in BB-UX03 scope). | as above |
