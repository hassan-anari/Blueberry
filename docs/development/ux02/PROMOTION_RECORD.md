# BB-UX02 — READY-FOR-SHARED-UX-FOUNDATION-PROMOTION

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
