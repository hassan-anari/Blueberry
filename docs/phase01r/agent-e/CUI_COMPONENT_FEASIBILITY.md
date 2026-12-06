# CUI Component Feasibility — Phase 01R-E

CUI (yappologistic/CUI @ 0b8113f, MIT) with Blueberry patches BB-CUI-001 (HarfBuzz/FriBidi shaping, caret by reading order) and BB-CUI-002 (from PR #4). One CUI copy is statically linked into the host. The Foundation Lab (`apps/`) is a functional test bench, not the final Blueberry layout.

## 1. Components exercised
| Component | Where | Evidence (headless `--ui-test`, software renderer) |
|---|---|---|
| Workspace shell, sidebar (collapsible), modal dialog, keyboard focus ring | all screens | `shell.dialog_escape`, `shell.keyboard_focus`; screenshots of every screen fa/en |
| RTL / LTR / auto-direction text areas | Gallery → Text | `text.*` (11 checks, see PERSIAN_TEXT_EDITING_REPORT) |
| Kanban on canonical content items (SQLite-backed, fractional rank) | Gallery → Kanban | `kanban.drag_cross_column`, `kanban.undo`, `kanban.reorder_within_column` |
| Jalali month grid (custom), Gregorian month + week (CUI) | Gallery → Calendar | `calendar.drag_reschedule` (+1 day, UTC instant changes, zone kept), `calendar.views` (each view draws distinct content; strict since pass 3) |
| Custom timeline (tracks, snapping, playhead, range, zoom, undo) | Gallery → Timeline | `timeline.*` (6 checks; `timeline.undo` was always-true before pass 3, now requires the exact restored position) |
| 10,000-row virtual list/table, Persian search filter, incremental thumbnail grid | Gallery → Data | `data.virtual_scroll` (frame time recorded), `data.search_filter`, `data.thumbnails_incremental` (max 4/frame) |
| Packages, Modules, Media, Transcription, Director, Recovery, Offline & sync screens | Lab | screenshots fa/en; real-engine behaviour is covered by e2e, not by the UI suite |
| DPI 100/125/150/200 % and window sizes 1024×700 … 1920×1080 | matrix | `dpi.matrix` (drawn area must scale ≈ scale²; was unconditional before pass 3) |

## 2. Assessment
- **Feasible** for the Phase 02 foundation: immediate-mode CUI handled every interaction above with application-owned state persisted in SQLite, and the custom widgets (Jalali calendar, timeline, Kanban) were built on CUI primitives without forking CUI beyond the two shaping patches.
- Costs found: custom widgets need their own hit-testing and undo; virtualised lists must be written per screen; text measurement must be per-scale.
- Not proven (see UI_ACCESSIBILITY_DPI_REPORT): screen-reader accessibility (none), inline IME composition drawing (none), physical keyboard layouts, real GPU/compositor presentation (the suite uses CUI's software renderer), per-monitor DPI change while running.

## 3. False-PASS audit (pass 3)
Four UI assertions could not fail: `text.word_selection` (accepted any inserted X; fixed in 83b5894, made exact in pass 3), `timeline.undo` (`|| undo_n >= 0`), `calendar.views` and `dpi.matrix` (`check(..., 1, ...)`). All four now assert observable results. `text.multiline_persian` was added (Enter creates a second stored line). UI suite: 29 checks. Results: GATE_REGISTER.md.
