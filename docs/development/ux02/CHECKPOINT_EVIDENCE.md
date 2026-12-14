# BB-UX02 — checkpoint evidence (wave 2, checkpoints 2–3)

Superseded for promotion by `PROMOTION_RECORD.md` (CI head `bfe92ae3`). The cp2 record below is kept as history.

Recorded 2026-12-11T01:55+03:30. Self-verification only; independent acceptance is separate.

## Checkpoints

| SHA | Content |
|---|---|
| `e320f1f0` | Wave 1 shared presentation foundation (`bb_present`, `bb_ui_kit`, shell hygiene, `test_ui_present`) |
| `ba3f03fc` | Wave 2 cp1: HOME-01 restored regions, AUTH-01/02 identity panel, SET-05 Details / What's new / Update history, handoff |
| `56e0ae1f` | Wave 2 cp2: -Werror fix in pending surface, LIB-01 kit specimens, named inspector collapse control, handoff notes for Director DM1–DM6 and Subtitle M1–M5 |
| `ccc01206` | cp2a: LIB-01 specimen buffer sized (gcc `-Wformat-truncation`); CI head |

## CI at `ccc01206` — all green
phase03-build 48658977780, phase03-e2e 48658977172, phase03-win-e2e 48658977111, qa-phase03-backend-validation 48658977090,
contracts-v1 48658977205, server-ci 48658977432.

Artifacts (evidence and runnable kept separate):
- Evidence: `blueberry-ph03-evidence-release-1` 16460464230, `blueberry-ph03-evidence-debug-asserts-1` 16463745016,
  `phase03-win-e2e-evidence` 16462397461, `phase03-e2e-evidence` 16462198034, `blueberry-ph03-evidence-stubs-1` 16460627728.
- Runnable: `blueberry-ph03-win64-0a371b153c8d` 16462735472.

## Local targeted regressions (Linux, headless software renderer, `TZ=Asia/Tehran`)
test_ui_shell 101/101, test_ui_present 170/170, test_ui_a11y 70/70 (LIB-01 now names the inspector collapse control).
`src/ui` compiles clean with `-Werror -O2`. test_ui_overlay exceeds its 300 s limit in this sandbox on the untouched
baseline `ac7f57bf` as well (aarch64 software rendering); it passes in CI.

## Approved-design comparisons (`evidence/compare/`, win32 = real window from `ui-selftest`)

| Screen | Capture | Disposition |
|---|---|---|
| HOME-01 empty | win32 en-dark | Restored: "This month's plan" and "Recently published" regions present as truthful unavailable regions; "No workspace open" with one action. Accept for foundation scope. |
| HOME-01 populated | headless fixture | Region set matches approved layout. Residual for owners: continue-working cards have no thumbnails (P4, Content #103 adopts `bb_thumb_tile`); calendar chips need entries (Calendar #87). |
| HOME-01 fa-light | win32 | Mirrored; dates local; digits UI-only. Accept. |
| AUTH-01 / AUTH-02 | win32 en-dark, en-light | Identity panel beside unchanged action column (UX-P01 not applied). Approved photo collage is design-fixture imagery; benefit list is the adaptation. Accept as adaptation. |
| AUTH-01 fa-light | win32 | Mirrored order correct. No fa-light approved variant exists to compare against. |
| SET-05 | win32 en-light | Diagnostics ids behind Details (collapsed); What's new / Update history regions present. Residual S-01: settings sub-nav footer still reads "Blueberry Publisher (placeholder) · Phase 02 engineering build — not a release" — owner of SET (shell) to move into Details in wave 2 remaining. |
| LIB-01 | win32 en-dark | Viewport unchanged above the fold; kit specimens render below (a11y tree confirms 4 tiles, notices, inspector, timeline). Scrolled capture not produced by CI — to add. |

## Not yet done (blocks READY-FOR-SHARED-UX-FOUNDATION-PROMOTION)
S-06 breadcrumbs/search, P4 thumbnails on owner cards (owner adoption), PLAN-01 clipped column and responsive rail,
calendar month fit, SET-05 footer chrome, LIB-01 scrolled capture, Director/Subtitle/Media inspector moves (owner branches).
