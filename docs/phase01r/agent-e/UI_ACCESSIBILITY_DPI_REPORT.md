# UI Accessibility and DPI Report — Phase 01R-E

## 1. DPI
- CUI draws in logical points × scale. The headless suite renders the same logical layout at 100/125/150/200 % and three window sizes; `dpi.matrix` now requires the drawn area to grow monotonically and roughly with scale² (Windows run 47669960365: ink 57,106 / 88,321 / 117,232 / 187,754 px = ×2.05 at 150 %, ×3.29 at 200 % against the ideal 2.25 / 4.0 — fixed-width strokes and borders do not scale quadratically; identical on Linux). Same 29 checks PASS in the extracted clean core ZIP.
- **NOT RUN**: per-monitor DPI change while the window is open (WM_DPICHANGED), mixed-DPI multi-monitor drag, Windows text scaling (Accessibility → Text size).

## 2. Keyboard
Tab moves focus between controls and a focus ring is drawn (`shell.keyboard_focus`); Esc closes modal dialogs; text editing shortcuts work (PERSIAN_TEXT_EDITING_REPORT). Injected events, not a physical keyboard.

## 3. Native window, IME and accessibility boundary (bounded investigation)
The build job runs a **non-gating** probe (`Investigation - real Win32 window ...`): it starts `BlueberryLab.exe` normally (real CUI Win32 backend, not `--ui-test`), waits for a main window, reads it through **UI Automation**, records working set/threads/handles, closes it with WM_CLOSE and records the exit code (`native_window_investigation.json`). What it can show: whether the real window starts on a GPU-less CI desktop and what a screen reader would see. **Result (run 47669960365):** the real window started on the GPU-less runner (title "Blueberry Foundation Lab", WS 28.5 MB, 6 threads, 204 handles), UI Automation sees one `ControlType.Window` element with **0 descendants** (a screen reader can announce only the window title), and WM_CLOSE ended the process with exit code 0. This confirms the boundary: **no screen-reader support**. Real IME composition and physical keyboard input remain NOT RUN.

## 4. Accessibility status
| Area | Status |
|---|---|
| Screen reader (Narrator/NVDA) | **OPEN** — CUI has no accessibility tree; implementing a UIA provider is out of scope (owner instruction) |
| High contrast / forced colors | **NOT RUN** |
| Reduced motion | supported flag (`cui_set_reduced_motion`), used by the test |
| Keyboard-only operation | partial (focus traversal + dialogs proven; every custom widget — Kanban drag, timeline drag, calendar drag — is mouse-first) |
| IME composition | caret rectangle reported; inline composition not drawn — **OPEN** |
| Minimum target sizes / contrast ratios | not audited |

Recommendation (ADR-E07): keep CUI, add a minimal UIA provider layer for the shell, lists and text areas in Phase 02 before any accessibility claim.
