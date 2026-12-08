# B-UI tests: automated checks and manual acceptance (Phase 02)

Automated results prove only what they run. A headless (software-rendered) pass is not a Windows GUI, IME, Narrator or
DPI result. Manual tests below are NOT RUN until someone records the run, the machine and the result.

## A. Automated checks

| ID | Check | Where | Runs on |
|---|---|---|---|
| A-01 | Token generation from `DESIGN_TOKENS.json` (revision, roles, contrast set) | `test_ui_tokens` | all configs, Linux + Windows CI |
| A-02 | Theme resolver: System→Dark fallback, independent palettes, contrast validation and correction, preview/apply/cancel/reset | `test_ui_theme` | all configs |
| A-03 | Route registry: 46 + 11 routes, params, back/forward, overlays outside history, restore only AVAILABLE routes | `test_ui_router` | all configs |
| A-04 | FA/EN catalog parity, digits, bidi isolation, Jalali/Gregorian, week starts | `test_ui_i18n` | all configs |
| A-05 | `bbf_ui.h` contract (struct headers, NULL handling, route info) | `test_ui_contract` | all configs |
| A-06 | Settings persistence (B side): `ui.*` read/validate/write, route written only on change, unknown values not rewritten, recovery notice only for `fell_back == 2`, NOT_IMPLEMENTED/absent store never "saved" | `test_ui_settings` (in-memory store via test seam) | all configs |
| A-07 | F-22 path classification: Win32 placeholder attributes, cloud tag parsing, real `bbf_path_is_local` for empty/relative/UNC/local paths | `test_ui_paths` | all configs (UNC/local cases on Windows only) |
| A-08 | Native shell headless: focus traversal, Enter activation, shortcuts, theme/locale switches keep route, RTL pixel checks, 40+ snapshots incl. F-22 guidance | `test_ui_shell` | `release`, `debug-asserts`, Linux native |
| A-09 | OV-03 on a real `bbf_jobs` pool: done/running/queued counts, progress and stage, EN/FA live summary, Clear done | `test_ui_jobs` | `release`, `debug-asserts`, Linux native |
| A-10 | Native window on Windows: `BB_UI_SELFTEST=1` exits 0, 16 states captured from the Win32 render with manifest | CI smoke step | `release`, `debug-asserts` |
| A-11 | Build gates: strict CUI patch apply (SHA-256, `--check`), CUI pin equals lock, Hugeicons 4.4.0 lock (font/map/license SHA-256, every `CUI_ICON_*` and shell icon name has a glyph), DLL allow-list, licenses in ZIP | CMake configure + CI | `release`, `debug-asserts` |
| A-12 | Stub configuration: no native UI (`ui_native=0`), GUI exit 3 | CI `stubs` | `stubs` |
| A-13 | Accessibility tree (BB-CUI-003): every focusable control on HOME-01/SET-01/LIB-01 in EN and FA has a name; selected nav item; named icon buttons; RTL text flagged in FA; switch toggled and nav item selected through accessibility actions; OV-03 live region reports a change once | `test_ui_a11y` (dumps `a11y_*.txt`) | `release`, `debug-asserts`, Linux native |
| A-15 | Multi-line RTL editing and IME composition: Persian/English typing, ZWNJ, reading-order arrows, per-line Home/End, Up, composition shown but not written, commit, reconversion selecting exactly the requested range | `test_ui_textedit` (+ composition snapshots) | `release`, `debug-asserts`, Linux native |
| A-16 | Secure system DLL loading (BB-CUI-SEC-01): name/path validation (directories, drives, `..`, look-alike `System32evil`, sub-directories, other names refused); on Windows every run-time DLL (UIAutomationCore, shcore, opengl32, combase, CoreMessaging) resolves to System32 while a planted `UIAutomationCore.dll` sits on the search path; a DLL outside System32 is refused although `LoadLibraryW` finds it; a resident impostor of the same name is refused; no fallback load | `test_ui_sysdll` (+ test-only `bb_sysdll_probe.dll`) | `release`, `debug-asserts` (Windows loader part); Linux native (pure part) |
| A-14 | Real UIA client on Windows: `IUIAutomation::ElementFromHandle` + `FindAll(descendants)` on the self-test window for HOME-01 EN/FA, SET-01 EN/FA, LIB-01, DIR-03, OV-03; every focusable element of the app (FrameworkId CUI) named, Invoke available; TSV per state with framework column | `BB_UI_SELFTEST=1` (`uia walks N/N`) | `release`, `debug-asserts` |
| A-17 | OV-03 popover interaction (owner report 2026-12-08): one overlay state; same trigger toggles (Jobs, bell, Overview button); Jobs/Notifications switch the tab; outside press and Escape dismiss and nothing reopens it; Escape returns focus to the opener; sidebar click, Alt+Left and programmatic route change close it; placement under the trigger inside the window in EN and FA and after live locale switches; job rows still shown | `test_ui_overlay` (real pointer/keyboard input on the headless shell) | `release`, `debug-asserts`, Linux native |
| A-18 | Semantic icon direction: resolver table (EN collapse left / expand right, FA collapse right / expand left; back/forward, previous/next, breadcrumb, disclosure, go mirror; playback/timeline fixed) and the rendered direction of sidebar collapse/expand, Back and "Open calendar" read back from pixels in EN/FA, both sidebar states, after navigation and across two live locale round trips | `test_ui_icondir` | `release`, `debug-asserts`, Linux native |
| A-19 | Idle rendering: after settling, no frame asks for another (cui_needs_redraw) on Overview, with the pointer resting on a nav row (hover tint painted and removed), OV-03 open, collapsed sidebar, SET-01, EN and FA; only slow wakeups (> 1 s); a running job asks for a 0.5 s wakeup and stops when it ends | `test_ui_idle` | `release`, `debug-asserts`, Linux native |
| A-20 | Idle frames of the production Win32 loop (hidden window): frames in 3 s idle (bound 3), after one WM_MOUSEMOVE onto a nav row (bound 30), OV-03 open (bound 45), per renderer; frame counts, not utilisation | `test_ui_idle_win32_software`, `test_ui_idle_win32_opengl` (`BB_UI_IDLE_PROBE=1`) | `release`, `debug-asserts` (Windows) |
| A-21 | Hugeicons icon font: embedded font SHA-256 = lock; all 182 semantic glyphs and 16 mirrored variants draw ink; each mirrored glyph is the horizontal mirror; CUI code points draw the same pixels as their semantic glyph; playback/chart icons never mirror; contact sheet | `test_ui_icons` | `release`, `debug-asserts`, Linux native |

Commands (local): `cmake -S . -B b -G Ninja -DBB_FETCH_DEPS=ON -DCMAKE_BUILD_TYPE=Debug -DBB_ASSERTS=ON && cmake --build b && ctest --test-dir b -L ui`.

## B. Manual acceptance tests (owner / E on Windows 10 22H2 or Windows 11 x64)

| ID | Test | Pass criterion | Status |
|---|---|---|---|
| M-RUN-01 | Unzip the G2 artifact, run `blueberry.exe` (unsigned: SmartScreen "More info → Run anyway") | Window opens in System theme, Overview shown, no network access, closes cleanly | NOT RUN |
| M-VIS-01 | Compare HOME-01, SET-01, OV-03 with `docs/design/layouts` in Dark/Light × EN/FA at 1600×1000 and 1280×800 | Layout, colours, type and icons match the frozen design; differences listed | NOT RUN |
| M-DPI-01 | 100/125/150/200 % and per-monitor move between two DPIs | Crisp text and icons, no clipped controls, minimum 1280×720 logical respected | NOT RUN |
| M-THM-01 | Change Windows light/dark while running in System mode | App follows within ~2 s; explicit Dark/Light unaffected | NOT RUN |
| M-HC-01 | Windows high contrast | Text readable, focus visible (behaviour recorded; HC palette mapping is a known gap) | NOT RUN |
| M-KBD-01 | Keyboard only: Tab/Shift+Tab, Enter, Esc, Ctrl K, Ctrl J, Alt ←/→ | Every AVAILABLE control reachable with visible focus | NOT RUN |
| M-SET-01 | Change language, calendar, digits, reduce motion, palette; restart | Without C's store: SET-01 says changes are not kept, and they are not. With C's store: values restored | NOT RUN |
| M-JOB-01 | Open the job center from the top bar and from Overview | Popover anchored under the button, empty state honest | NOT RUN |
| M-JOB-02 | Jobs and bell buttons: click each twice, switch between them, click outside, press Esc, navigate with the sidebar and Alt+←, in EN and FA | Same trigger toggles, the other switches the tab, outside/Esc/navigation close it, it never reopens by itself, focus returns to the button after Esc | NOT RUN (owner reported the failure on 27f99c6) |
| M-ICON-01 | Compare HOME-01, SET-01, LIB-01, OV-03 icons with the Hugeicons Stroke Rounded set at 100 % and 200 % | Only Hugeicons Stroke Rounded glyphs, no missing/empty icons, no mixed styles, Inter/Vazirmatn unchanged | NOT RUN |
| M-RTL-01 | EN and FA: sidebar collapse/expand arrows, Back arrow, "Open calendar" arrow, switch language while running | EN collapse ←, expand →; FA collapse →, expand ←; Back points against reading direction | NOT RUN |
| M-CLOUD-01 | OneDrive Files On-Demand: online-only file in LIB-01 local file check | "This file is online-only" guidance, file NOT downloaded (cloud icon unchanged in Explorer); after "Always keep on this device", Try again → usable | NOT RUN |
| M-CLOUD-02 | UNC path and mapped network drive in the local file check | "This location can't be used" guidance; no SMB traffic | NOT RUN |
| M-NAR-01 | Narrator over every AVAILABLE route (scan mode, Tab, Caps+arrows) | Names, roles, reading order (RTL in FA), live announcement of job changes, Invoke/Toggle work | NOT RUN (BB-CUI-003 implemented) |
| M-AIN-01 | Accessibility Insights FastPass on HOME-01, SET-01, OV-03 | No automated rule failures, or each listed with disposition | NOT RUN |
| M-IME-01 | Persian keyboard (standard, incl. Shift+Space ZWNJ) typing and editing in the LIB-01 text area, RTL caret, copy/paste | Correct shaping, caret and selection | NOT RUN |
| M-IME-02 | Microsoft Japanese / Chinese IME (TSF): inline composition, candidate window at caret on 100 % and 200 % monitors (move window between them), reconversion (Win+/ or the IME's reconvert key) | Composition inline, candidates at caret, reconversion works | NOT RUN |
| M-PERF-01 | Idle CPU, GPU and memory on Overview for 5 minutes (Task Manager or Process Explorer), pointer outside and resting on a sidebar row, OV-03 open, minimized | Idle CPU and GPU ~0 % (no busy loop), memory recorded | Owner observation on 27f99c6 (not a controlled run): CPU 1.4–1.9 %, RAM 50.9–53.8 MB, GPU 5.8–13.1 %, network 0. New artifact: NOT RUN |
| M-CLIP-01 | Copy/paste Persian and English text | Round-trips without corruption | NOT RUN |
| M-SEC-01 | Planted DLL: copy any DLL renamed `UIAutomationCore.dll` (and `shcore.dll`) next to `blueberry.exe`, run it, open Narrator or Accessibility Insights; check with Process Explorer which module path is loaded | Only `C:\Windows\System32\UIAutomationCore.dll` (and System32 `shcore.dll`) are loaded; the planted copies never are; the app still runs | NOT RUN |
