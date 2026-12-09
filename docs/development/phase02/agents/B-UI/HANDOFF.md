# B-UI handoff: native UI, design system, application shell (Phase 02)

| Item | Value |
|---|---|
| Role / branch | B-UI on `phase02/native-ui`, Draft PR [#14](https://github.com/hassan-anari/Blueberry/pull/14) → `phase02/integration` |
| Baseline | Normal merge of `phase02/integration@299f3f80179af4742df9ee24bbf86e79380c92bc` (PR #17 A2, contract v1.1.0, CR-001 r4) as `aac448276039ae86ee84c3d7d0683ec067f177cf` (parents `7f09a38`, `299f3f8`). Nothing rewritten. Since then PR #20 (E-QA F-21 delta) was merged into `phase02/integration` as `e9f1bb5f278a5eb381a53b72c61e6ad020ea0ec2` (its merged Windows CI `phase02-build` passed: runs 48062855723 push and 48062866797 dispatch, release/debug-asserts/stubs success); the current integration checkpoint is `57cd39ad354ce4b2e53408ead2b2e2ca36c7c40a` (docs, `[skip ci]`). PR #20 touches no B path; this branch has not merged that integration state again (no instruction to). |
| Contract consumed | v1.1.0 (`bbf_jobs_list`, `bbf_settings` fell_back 0/1/2, `bbf_path_is_local`). No `include/bbf/**` edits. |
| Last verified remote SHA | Final-pass executable source `c49a61529c36290b68add2a64ea542f75cf103f0` (see "Final pass — verified candidate"); later commits are docs-only. Latest `[PH02][B-UI][CHECKPOINT]` comment on PR #14. |
| Test plan | [TESTING.md](TESTING.md): automated checks and manual acceptance tests are listed separately. |

## Owned paths (OWNERSHIP.md)
`src/ui/**`, `assets/ui/**`, `assets/i18n/**`, `tests/ui/**`, `docs/development/phase02/agents/B-UI/**`. This branch
changes nothing outside them; the only non-B files on the branch arrive through the integration merge.

## What is real (status)

| Area | State | Where |
|---|---|---|
| Tokens generated from `DESIGN_TOKENS.json`, one semantic resolver, System default + Dark fallback, independent Dark/Light palettes, contrast validation, preview/apply/cancel/reset | DONE | `tools/bb_ui_gen.py`, `bb_theme.c` |
| Route registry: 46 archetypes + 11 overlays (+ LIB-01). AVAILABLE: HOME-01, SET-01, OV-02, OV-03, LIB-01. Every other route is an honest "not available" page; V2 editor disabled | DONE | `bb_router.c`, `bb_shell_views.c` |
| FA/EN catalogs (parity enforced at build), FA Saturday / EN Monday weeks, Jalali/Gregorian, Persian digits | DONE | `assets/i18n/*.json`, `bb_i18n.c` |
| Native CUI shell (sidebar, top bar, tab rails, OV-01 dock shell, OV-02 palette, OV-03 popover), RTL mirroring, shortcuts | DONE, **runs on Windows** (G2) | `bb_shell*.c` |
| Window minimum 1280 × 720 logical (`docs/design/specifications/VALIDATION.md`) | DONE | `bb_shell.c` |
| **One icon set: Hugeicons Stroke Rounded (free, `@hugeicons/core-free-icons` 4.4.0, MIT)**, owner decision 2026-12-08, superseding Lucide 0.468.0. One TrueType font `assets/ui/icons/Blueberry-Hugeicons-SR.ttf` (198 glyphs, 50 312 bytes) is CUI's icon role: CUI widgets reach it through every `CUI_ICON_*` code point, the shell through semantic ids (the former Lucide names) with Blueberry code points and mirrored variants for directional ids. Generated offline from the pinned package (`tools/bb_hugeicons_font.py`), committed with its pin, map, glyph manifest and license; verified at configure time (`tools/bb_iconfont_check.py`). No Lucide code or data is compiled or shipped any more; CUI's embedded fonts stay off (`CUI_DEFAULT_FONTS=OFF`) | DONE | `assets/ui/icons/`, `bb_icon_glyphs.h` |
| Third-party licenses in the ZIP: CUI (MIT), CUI's Unicode 17 data (Unicode V3), stb (public domain or MIT), Inter and Vazirmatn (OFL 1.1), Hugeicons (MIT, `LICENSE-Hugeicons-MIT.txt`, plus `Hugeicons-4.4.0-icon-map.tsv` and `HUGEICONS.lock.txt`), `CUI-THIRD_PARTY.md`, plus A's dependency texts. `LICENSE-Lucide-ISC.txt` is no longer staged (no Lucide asset ships) | DONE | `src/ui/CMakeLists.txt` |
| OV-03 job center on `bbf_jobs_list`: popover under the jobs button (frozen design), Jobs/Notifications tabs, one row per job with state icon, progress and status line, live summary text, "Clear done" hides finished jobs in this window only | DONE | `bb_shell_jobs.c` |
| UI settings persistence through `bbf_settings` (A's REQ-5 review): `bbf_appearance` + `ui.digits`, `ui.calendar`, `ui.reduce_motion` (absent = follow Windows animation setting), `ui.sidebar_collapsed`, `ui.route` (restored only if AVAILABLE, else Overview; written only on change). Unknown values → defaults in memory, not rewritten | DONE on B's side. C's store is still the stub, so the shipped build says "changes last until you close the app" | `bb_ui_state.c` |
| Settings recovery notice only when `fell_back == 2`; first run (1) shows nothing; dismissible; cleared by an explicit save | DONE | `bb_ui_state.c`, `bb_shell_settings.c` |
| F-22 online-only cloud files: `bbf_path_is_local` decides; a FORBIDDEN answer is classified as online-only from Win32 attributes (`RECALL_ON_DATA_ACCESS`, `RECALL_ON_OPEN`, `OFFLINE`) of the path and its parents, or a cloud reparse tag in the diagnostic. Localized guidance + "Try again" (re-classifies only). Nothing opens, reads or hydrates the file. Core diagnostic text is never shown | DONE; used by the LIB-01 local file check (typed or dropped path) and ready for import/relink screens | `bb_path_guard.c`, `bb_shell_paths.c` |
| `BB_UI_SELFTEST=1`: hidden real Win32 window, 16 states (routes × theme × locale × 1600×1000/1280×800, OV-03), each saved from the Win32 render via `cui_app_screenshot` into `evidence/ui-selftest/` with `manifest.tsv`; fails if a capture is missing | DONE | `bb_shell.c` |
| BB-CUI-003: accessibility tree + Windows UIA provider (fragment tree, Name/ControlType/AutomationId/bounds/focus/enabled/LiveSetting, Invoke/Toggle/SelectionItem/Value, read-only Text pattern with selection and character/word/line/paragraph units and RTL flow, focus/structure/live-region events). The shell names icon-only buttons, nav items (selected state), switches, selects, inputs; OV-03 summary is a polite live region | IMPLEMENTED; headless tree test PASS; Windows in-process UIA client walk in `BB_UI_SELFTEST` (see latest CI). Narrator NOT RUN | `third_party/cui/0003-*.patch`, `bb_shell*.c`, `bb_uia_selftest_win32.c` |
| BB-CUI-004: inline IME composition (underline, target clause, caret) in single/multi-line LTR/RTL fields, reconversion (IMR_RECONVERTSTRING/DOCUMENTFEED/CONFIRMRECONVERTSTRING), IMR_QUERYCHARPOSITION, cancel on focus loss, re-placement on DPI change; TSF IMEs through TSF's IMM32 compatibility | IMPLEMENTED; headless `test_ui_textedit` PASS; physical IME NOT RUN | `third_party/cui/0004-*.patch` |
| BB-CUI-005: multi-line RTL editing | Covered by BB-CUI-001 + 0004 (no separate patch); LIB-01 has a FA/EN text area; `test_ui_textedit` PASS | `bb_shell_showcase.c` |

## G2 intermediate checkpoint (native Windows visual artifact)
The release job of `phase02-build` builds the native shell (`ui_native=1`), runs CTest, runs `BB_UI_SELFTEST=1` on the
Windows runner and packages `blueberry-ph02-win64-<sha12>.zip` (unsigned, NOT A RELEASE) with `licenses/`. The exact
head, run, artifact name and SHA-256 values are in the `[PH02][B-UI][READY] G2` comment on PR #14. Screenshots in
`evidence/ui-selftest/` are the Windows render; `evidence/ui/` holds the headless test snapshots made on the same
runner. CI runners have no GPU, so the render path there may be CUI's GDI software fallback; the manifest records the
backend name only.

## Requests for shared changes (owner review; B does not edit these paths)
- **REQ-6 (A, `bbf_jobs.h`): cancel by job id.** The contract cancels by handle (submitter only) or by owner. The
  design's per-row "Cancel" needs `int bbf_jobs_cancel_id(bbf_jobs *js, uint64_t id)` (request only, idempotent,
  BBF_E_NOT_FOUND for unknown/finished). Until then OV-03 rows have no Cancel button.
- **REQ-7 (A, `bbf_platform.h`): refusal reason for `bbf_path_is_local`.** F-22 guidance needs a stable reason
  (`ONLINE_ONLY`, `NETWORK`, `DEVICE`, `UNSUPPORTED_LINK`) instead of parsing a diagnostic. B uses Win32 attributes
  meanwhile; the diagnostic tag is only a secondary signal.
- **REQ-8 (A, CI allow-list): not needed.** Owner decision 2026-12-08: keep run-time loading. The provider loads
  `UIAutomationCore.dll` on the first `WM_GETOBJECT` through the System32-only loader (BB-CUI-SEC-01), so the import table
  is unchanged (system DLLs + UCRT only). The secure loading behaviour needs independent review.
- **PR #20 (E-QA F-21 delta): merged** into `phase02/integration` as `e9f1bb5` with green Windows CI; integration
  checkpoint `57cd39a`. (An earlier version of this file and the d74f219 checkpoint comment wrongly said it was not
  integrated.)
- **C (REQ-5 follow-up):** (implemented in PR #15, not yet integrated) the reviewed `ui.*` keys in `bbf_settings_get/set`. B's side is tested against an
  in-memory store through a test-only seam (`bb_ui_state_set_store`); production always calls `bbf_settings_*`.
- **REQ-3 resolved** by A (configuration-aware `test_stubs`). **REQ-1, REQ-2 resolved** in CR-001 / CI.

## UIA / IME acceptance checkpoint (BB-CUI-003/004/005)
Head `d74f219c6b42f5079f7de7e956985024edfc2a9b`; push run 48076363846 and PR run 48076377754 success (release,
debug-asserts, stubs). Release and debug-asserts: 42/42 CTest; `ui selftest: ... screenshots 16/16, uia walks 7/7`.
The UIA walk is a real `IUIAutomation` client in the app process on a worker thread (`bb_uia_selftest_win32.c`):
`ElementFromHandle` + `FindAll(descendants)` for HOME-01 EN/FA, SET-01 EN/FA, LIB-01, DIR-03, HOME-01+OV-03; it passes
when every app element (FrameworkId `CUI`) that is keyboard-focusable has a name and Invoke is available. Per-state TSVs
`evidence/ui-selftest/uia_*.tsv`. Results on Windows: HOME-01 87 app elements, 23/23 focusable named; SET-01 118, 53/53,
14 edit fields with Text pattern; LIB-01 72, 36/36, 5 Text pattern; DIR-03 42, 26/26; OV-03 open 93, 26/26.
Known limits: the Text pattern is read-only and returns element bounds for ranges (no per-glyph rectangles);
ValuePattern.SetValue is not supported (typing goes through keyboard/IME); no native TSF text store (TSF IMEs use the
IMM32 compatibility layer). Narrator, Accessibility Insights and physical IME sessions are manual (TESTING.md), NOT RUN.

## Security remediation checkpoint (BB-CUI-SEC-01)
Owner-approved, narrow scope: secure loading of system DLLs. CUI patch 0005 adds `cui_win32_load_system_dll`
(`LoadLibraryExW(name, NULL, LOAD_LIBRARY_SEARCH_SYSTEM32)`, then the module path must be `<System32>\<name>`, else
released and refused; no `LoadLibraryW` fallback) and moves all four dynamic loads compiled into `blueberry.exe` to it:
`UIAutomationCore.dll` (UIA provider; fails closed: no provider), `shcore.dll`, `opengl32.dll`, `combase.dll` and
`CoreMessaging.dll`. `tests/ui/test_ui_sysdll.c` covers name and path validation everywhere and, on Windows, a planted
`UIAutomationCore.dll` and probe DLL on the search path. Details in `src/ui/third_party/cui/PROVENANCE.md`. Exact head,
CI runs and artifact checksums are in the `[PH02][B-UI][CHECKPOINT] security` comment on PR #14. Owner decisions recorded:
keep IMM32 IME (no TSF store unless manual testing shows a concrete failure); per-glyph Text geometry and further
accessibility work deferred; REQ-6/REQ-7 accepted in principle for the Core contract (no private B APIs); C's `ui.*`
keys are in PR #15, not yet integrated.

## Owner remediation 2026-12-08 (feedback on the 27f99c6 Windows artifact)
Owner: design direction, layout and section structure conditionally accepted; four corrections required. Continuation
on the same branch and Draft PR #14 from verified remote head `27f99c639eb4a98286a113f9b6f1e2871165c490`. Owner's
manual observations on 27f99c6 (Task Manager samples, not a controlled benchmark): CPU 1.4–1.9 %, RAM 50.9–53.8 MB,
GPU 5.8–13.1 %, network 0 Mbps; popover could not be dismissed reliably.

| # | Correction | State | Evidence |
|---|---|---|---|
| R4 | OV-03 Jobs/Notifications popover: one authoritative overlay state | FIXED (checkpoint 1) | `test_ui_overlay` |
| R3 | Semantic RTL/LTR icon direction resolver | FIXED (checkpoint 1) | `test_ui_icondir` |
| R2 | Idle CPU/GPU: event-driven rendering | FIXED (checkpoint 2); Windows frame counts from the CI probe; owner Task Manager re-run pending | `test_ui_idle`, `test_ui_idle_win32_{software,opengl}` |
| R1 | Hugeicons Stroke Rounded (free, MIT) replaces Lucide | DONE (checkpoint 3) | `test_ui_icons`, configure gate |

### R4 popover (reproduced, then fixed)
Reproduced headless on the 27f99c6 logic (`evidence/ov03_repro_27f99c6.txt`): second click on Notifications kept it
open; outside click and Escape were undone the next frame; navigation did not close it; the Overview button did not
toggle. Causes: two states (`sh->jobs_open` and CUI's popup) with `bb_job_center` writing `jobs_open = true` while
CUI animated a dismissed popover out (so it reopened); the bell set `jobs_open = true` without toggling and its press
counted as "outside" (it is not the anchor); a trigger tooltip opened after the popover made CUI's Escape skip it;
CUI's popup stack did not treat a press on the content scroll area as outside.
Fix (`bb_shell_jobs.c`, `bb_shell.c`, `bb_shell_views.c`): `sh->overlay` (`BB_OV_NONE/JOBS/NOTIF`) is the only state;
`bb_overlay_trigger` (Jobs button, bell, Overview "Job center") toggles on the same trigger and switches the tab on the
other; outside press (panel rectangle, triggers excluded) and Escape (palette first) close it and nothing writes it
back; Escape returns focus to the opener; any route change (sidebar, tabs, Alt+arrows, palette, programmatic) closes
it (`bb_overlay_check_route`); a renamed trigger (live locale switch) re-anchors it; triggers show the selected look;
job rows, live region and names unchanged. `test_ui_overlay`: 113 checks, EN and FA, placement under the trigger inside
the window in both locales and across live switches.

### R1 Hugeicons icon system (owner decision 2026-12-08: supersedes Lucide 0.468.0, PH02-DEC-005 baseline)
- Source and license: npm `@hugeicons/core-free-icons` 4.4.0, MIT (package.json, `LICENSE.md`, README: "free package
  includes 6,000+ icons in the Stroke Rounded style"; Pro styles are a separate product and not used). Tarball SHA-256
  `c69dae55981a6316bcfe90037dc54dab008367d032344930d1f021a3c691c3d1`, SHA-1 `4057bf3b…`, npm integrity sha512 recorded;
  upstream `github.com/hugeicons/hugeicons` (MIT) at `gitHead` `4fd1c2d5572f832eb908d401ca95a18013069abf`, whose
  `packages/core-free-icons/LICENSE.md` is byte-identical to the tarball's (SHA-256 `1658d821…`). All in
  `assets/ui/icons/HUGEICONS.lock`.
- Font: `tools/bb_hugeicons_font.py` turns each mapped icon's SVG elements (stroke 1.5, caps/joins as declared) into
  outlines (picosvg + skia-pathops), unions them, converts to TrueType quadratics (cu2qu, ≤ 0.5/1000 em) in the same
  em box CUI's icon role used (1000 upm, ascent 1000, descent 0), so sizes and positions are unchanged. Deterministic
  (fixed timestamps; regenerated twice with identical SHA-256). 182 semantic ids (all 168 `CUI_ICON_*` + 14 app-only),
  16 mirrored variants = 198 glyphs, 50 312 bytes (Lucide CUI font was built at configure time from a 0.468.0
  tarball). The tools (fonttools 4.61.1, picosvg 0.23.0, skia-pathops 0.9.2) run only when the font is regenerated;
  the build needs the standard library only.
- Manifest: `assets/ui/icons/hugeicons-map.tsv` (semantic id → Hugeicons component → rtl policy) and
  `hugeicons-glyphs.tsv` (code points, source module + SHA-256, glyph outline SHA-256, font SHA-256); shipped in the
  ZIP as `licenses/Hugeicons-4.4.0-icon-map.tsv`.
- Build gate (`tools/bb_iconfont_check.py`, configure/build time): lock SHA-256 of font, map and license; a glyph for
  every `CUI_ICON_*` code point of the pinned CUI header and for every semantic id; every icon name the shell uses
  (sources + generated sidebar table) exists. A missing glyph fails the build.
- Code: `bb_icon()` and sidebar rows draw glyphs of the icon font (the Lucide vector-stroke path, `bb_icons.h`,
  `icons.txt`, `tools/bb_icons_gen.py`, `tools/bb_iconfont.py` are removed); `bb_dir_icon()` uses Blueberry code points
  that CUI never RTL-swaps, so the R3 compensation table is gone. Semantic identifiers kept (`CUI_ICON_*`, the former
  Lucide names). No runtime download, WebView or browser component; Inter, Vazirmatn and themes unchanged.
- Mapping notes: a few Lucide concepts have no identical Hugeicons drawing: `dot` → `Record` (ring), `rotate-ccw` →
  `Undo`, `maximize-2/minimize-2` → `ArrowExpand01/ArrowShrink01`, `chevrons-up-down` → `UnfoldMore`. Visual review in
  the contact sheet (`evidence/ui/icons_hugeicons_contact_sheet.png`) and the Win32 screenshots.
- Central documentation that still names Lucide and needs synchronization by its owners (not edited by B):
  `docs/design/DESIGN_TOKENS.json` (`icons.family`/`library`, frozen), `docs/design/VISUAL_DIRECTION.md` and
  `docs/design/specifications/COMPONENT_SPECIFICATIONS.md` (icon family/stroke, frozen; owner approval needed),
  `docs/phase00/DEVELOPMENT_DECISIONS.md` / `docs/development/phase02/DECISION_LOG.md` (PH02-DEC-005 superseded by the
  owner decision of 2026-12-08), `cmake/BBDepsLock.cmake` (`BB_LUCIDE_URL`/`SHA256` now unused; a Hugeicons entry could
  move the pin from `assets/ui/icons/HUGEICONS.lock` into the central lock), `THIRD_PARTY_NOTICES.md` (replace the
  Lucide row with Hugeicons 4.4.0, MIT), and E's inventory checks that may expect `Lucide-0.468.0-CUI-icon-map.tsv`.

### R2 idle rendering (rendering lifecycle audit)
CUI is event-driven: `cui_app_frame` waits in `MsgWaitForMultipleObjectsEx` (INFINITE, or until `cui_next_wakeup`)
unless a frame ends with `cui_needs_redraw` (an animation, `cui_request_redraw`, input settling). Each wake is one
frame = one render + one present. Audit of what kept 27f99c6 awake:

| Source | 27f99c6 | Now |
|---|---|---|
| `cui_app_set_title()` after EVERY frame in `bb_shell_run` | sets `force_present` and calls `cui_request_redraw` (CUI `cui_app.c`), so every frame asked for the next: continuous rendering at the display rate (vsync / 60 Hz pacing) for the whole session, idle or not. Main cause of the observed idle CPU/GPU | title set only when it changes (`title_set`) |
| Sidebar row hover (`bb_shell.c` ~169) | `cui_request_redraw` on every frame while a row stayed hovered, and the tint was never painted. Headless before: 120/120 frames asked for another (`evidence/idle_before_hover_27f99c6.txt`) | tint painted from the previous frame's answer; one extra frame only when the hovered row changes |
| OS theme / animation setting | registry read every 120 frames (only worked because of the continuous loop) | `WM_SETTINGCHANGE`/`WM_THEMECHANGED`/`WM_SYSCOLORCHANGE` (window subclass) wake the loop; re-read once |
| Job progress | updated only because of the continuous loop | `cui_request_wakeup(0.5 s)` while a job is queued/running and the window is not minimized |
| Date line (midnight) | continuous loop | one wakeup at the next local midnight (capped at 1 h, CUI's timer range) |
| Popover / hover fades, caret blink, tooltips, toasts | CUI animations | unchanged: CUI asks only while they run |
| UIA events, IME, input | messages | unchanged (messages wake the loop; `cui__uia_sync` forces a frame only when it has queued work) |
| Textures | `cui_image_update` no redraw in frame (patch 0002) | unchanged; the shell has no per-frame texture upload |
| Minimized | continuous | no periodic wakeups; CUI skips presenting an iconic window |
| Self-test | forced `cui_request_redraw` per frame | unchanged and separate: only `BB_UI_SELFTEST=1` forces frames (fixed capture budget) |

Measurement: `test_ui_idle` (headless, every platform): after settling, 0 of 120 frames ask for another on Overview,
pointer resting on a nav row, OV-03 open, collapsed sidebar, SET-01, EN and FA; a running job asks only for a 0.5 s
wakeup. Windows: `BB_UI_IDLE_PROBE=1 blueberry.exe` runs the production loop on a hidden real window and counts frames
in three 3 s windows (idle, one WM_MOUSEMOVE onto a nav row then nothing, OV-03 open); CTest runs it once with
`CUI_RENDERER=software` and once with `CUI_RENDERER=opengl` (`test_ui_idle_win32_*`). On CI the "opengl" run gets
whatever GL the runner has (no physical GPU); these are frame/present counts, not CPU or GPU utilisation. Hardware
acceleration is not disabled. The owner's Task Manager figures need a manual re-run on the new artifact (M-PERF-01).

### R3 directional icons
`bb_icon_dir.c/.h` (portable): callers name the meaning (sidebar collapse/expand, back/forward, previous/next,
breadcrumb separator, disclosure, go) and get the physical glyph: EN collapse left / expand right, FA collapse right /
expand left; playback, skip and timeline axes are FIXED (never mirrored). `bb_dir_icon()` maps the glyph to the icon
font (since R1: Blueberry code points outside CUI's own RTL chevron/arrow swap, so no compensation is needed). Audit: sidebar
collapse/expand, top-bar Back, Overview "Open calendar" arrow use it; there is no forward button (Alt+Right only), no
app-level breadcrumb or pager; CUI's built-in pager/calendar/breadcrumb chevrons are mirrored by CUI itself in RTL
containers (semantic), playback icons are not in CUI's swap set. Rendered check before the fix
(`evidence/icondir_before_27f99c6.txt`): FA Back and FA "Open calendar" were double-mirrored (pointed the LTR way);
sidebar was right only through CUI's implicit swap. `test_ui_icondir`: resolver table + pixel read-back of each
control, EN/FA, both sidebar states, after navigation (Back enabled), two live locale round trips.

### Verified remediation checkpoint (stop point)
| Item | Value |
|---|---|
| Executable source SHA | `28ddfd87bd0bb0c3fbc731760c428af93311564a` (this handoff update is a later docs-only `[skip ci]` commit) |
| Checkpoints | `0139a15` (R4+R3; release CI failed on `-O3 -Werror=maybe-uninitialized` in two new tests), `298013d` (R2 + that fix; push 48103005864 / PR 48103022393 success), `ab94369` (`[skip ci]` WIP font assets), `28ddfd8` (R1) |
| Windows CI on `28ddfd8` | push run [48109073516](https://github.com/hassan-anari/Blueberry/actions/runs/48109073516) and PR run 48109092868: release, debug-asserts, stubs all success. Release and debug-asserts: CTest 49/49 (4 skipped, all pre-existing E/config skips); `ui selftest: ... screenshots 16/16, uia walks 7/7`; smoke GUI exit 0 |
| Artifact | `blueberry-ph02-win64-28ddfd87bd0b` (artifact id 16189133219, digest `sha256:3dd29d4e925396f672099d7ba9a07f6bd3a633490d74f8e96741b404e70ad1b0`), unsigned engineering ZIP `blueberry-ph02-win64-28ddfd87bd0b.zip` SHA-256 `22d4021b69804123eeb76d7e8b8c9f2e609fe6a21cf3c26ff2129eeb5b780bca`, `blueberry.exe` SHA-256 `8913a9be0374126be84433dbbccff7a2d2adc6233a883e4730755527793f495b`. Win32 screenshots: `evidence/ui-selftest/` in that artifact (16 states incl. OV-03 EN/FA); headless snapshots `evidence/ui/` in the debug-asserts evidence artifact (16191410308) incl. `icons_hugeicons_contact_sheet.png`, `icondir_SET-01_{en,fa}.png` |
| Import table | identical to 27f99c6 (`evidence/imports.txt`) |

### Before / after (27f99c6 → 28ddfd8)
| Measure | 27f99c6 | 28ddfd8 | Source |
|---|---|---|---|
| ZIP | 1 240 052 B | 1 241 280 B (+1 228) | `size_inventory.json` |
| `blueberry.exe` | 2 672 128 B | 2 652 672 B (−19 456: Lucide vector tables gone, one 50 KB font) | same |
| Installed | 2 719 730 B | 2 725 459 B (icon map + lock in `licenses/`) | same |
| Icon sets in the executable | Lucide 0.468.0 (vector strokes + configure-built CUI font) | Hugeicons Stroke Rounded 4.4.0 only (one font, 198 glyphs) | `test_ui_icons`, build gate |
| Frames while idle, real Win32 loop | continuous at the display rate (every frame re-set the title, which requests a redraw) – derived from CUI source, not measured on 27f99c6 | 1 frame / 3 s (the probe's own end wake) | `test_ui_idle_win32_*` on CI |
| Pointer resting on a nav row | every frame asked for another (headless 120/120) | 3 frames / 3 s on Win32; headless 0/120 after settling | `evidence/idle_before_hover_27f99c6.txt`, probe |
| OV-03 open, idle | continuous | 3 frames / 3 s | probe |
| Renderer on CI | – | software in both probe runs: `CUI_RENDERER=opengl` found no usable GL on the runner, so no OpenGL figure exists from CI; no physical GPU measurement is claimed | probe line |
| Popover dismissal | Notifications re-click, outside click, Escape, navigation failed (reproduced) | `test_ui_overlay` 113/113 | evidence + CI |
| FA directional icons | Back and "Open calendar" double-mirrored | correct; sidebar EN «/» FA »/« | `test_ui_icondir`, Win32 screenshots |
| Owner Task Manager (manual) | CPU 1.4–1.9 %, RAM 50.9–53.8 MB, GPU 5.8–13.1 %, network 0 (samples, not a controlled run) | NOT RUN on the new artifact (M-PERF-01) | owner |

Preserved: UIA provider and selftest walks (7/7), IME patch 0004 and `test_ui_textedit`, RTL shaping 0001, secure
System32 loading 0005 and `test_ui_sysdll` (planted DLL), strict CUI patch sequence 0001–0005 with unchanged SHA-256
(no CUI patch was added or modified; `PROVENANCE.md` unchanged). No `include/bbf/**`, integration, CR-002 or
non-B path was touched.

## Not run / unverified
Physical IME (Persian keyboard, CJK IME), Narrator/UIA, real DPI 125–200 % on a Windows display, high contrast, System
theme change while running, idle CPU/memory on Windows, copy/paste on Windows, OneDrive placeholder on a real account.
These are manual acceptance tests in TESTING.md; none is reported as PASS here. G01–G13 findings are not marked PASS.

## Next action
B stops at the verified remediation checkpoint `28ddfd8` (owner instruction) and is on hold for owner review.
0. Owner: re-test the `28ddfd8` artifact: M-JOB-02, M-RTL-01, M-ICON-01, M-PERF-01 (Task Manager idle CPU/GPU with the
   pointer resting on the sidebar), and approve the Lucide → Hugeicons change in the central documents listed under R1.
1. Owner / independent QA: manual M-* tests on the latest checkpoint artifact; independent review of BB-CUI-SEC-01.
2. Add per-row Cancel to OV-03 when REQ-6 lands; switch F-22 classification to the reason code when REQ-7 lands.
3. Wire SET-02/SET-05/OV-05 when D/C APIs are implemented (nothing faked before then).

## Owner review — 2026-12-08 (superseding next-action scheduling)

The owner re-tested the `28ddfd8` artifact and accepted the overall visual direction and the four remediation items qualitatively. The measured physical-GPU idle benchmark and detailed manual matrices remain unverified. See [OWNER_REVIEW_2026-12-08.md](OWNER_REVIEW_2026-12-08.md) for the closed feedback, evidence limits, and three OPEN polish requests (Overview card alignment, native transitions, Skeleton/Thinking states). UI remains on hold while C and D finish; combine these requests with final v1.2.0 service adoption. No additional implementation, merge or release authorized.

## Final pass — verified candidate (2026-12-09)

Scope: owner final pass on the accepted integration baseline `870f086f012b99eb91ea14bae1f0c9896cd197df` (contract
v1.3.0), merged into this branch as `ac1ff87`. Checkpoints 1–3 (`59e4904`, `7b6b505`, `8dc8562`) carry the service
adoption (REQ-6, REQ-7, real settings store) and owner polish (UI-POLISH-01/02/03, SET-02/SET-05/OV-05). Checkpoint 4
fixes the Windows release build only. No redesign, no new scope, no `include/bbf/**`, Core, QA or integration path touched.

### Checkpoint 4: release build fix
- Failure: push run [48172088925](https://github.com/hassan-anari/Blueberry/actions/runs/48172088925) and PR run
  [48172105712](https://github.com/hassan-anari/Blueberry/actions/runs/48172105712), release job 147852679534 (and
  147852469781): GCC `-O3 -Werror=maybe-uninitialized` in `tests/ui/test_ui_motion.c` on `dock.x` and `cr.x/y/w/h`.
  `tk_find()` writes the rectangle only when the control is found; the test read the fields even if the lookup failed.
- Fix (`c49a615`, test-only): both rectangles zero-initialised; the lookup index is kept and asserted (`CHECK(idx >= 0)`,
  one new assertion for the close control); `dock.x` / `cr.*` are read only when the lookup succeeded. The trailing-edge
  assertions (EN `dock.x > 1000`, FA `dock.x < 600`) and every other check are unchanged. No warning suppressed, no
  flag changed, no test weakened. `test_ui_motion`: 94 passed, 0 failed (release and debug-asserts, Windows).

### Stub failure (qa_cr002 JC-09) — QA observation, not a UI defect
Push run 48172088925 stubs job 147852680074: `[FAIL] cr002/JC-09: cancel_id raced with submit/finish/release: 0 calls,
500 submits` (the cancellation thread made no call while the 500 submissions ran); the PR run of the same head passed
stubs. B changed neither the QA test nor Core (E-QA / A-CORE own them). Recurrence record for independent QA:

| Run (head) | Job | JC-09 |
|---|---|---|
| 48172088925 push (`8dc8562`) | stubs 147852680074 | **FAIL**, 0 calls / 500 submits |
| 48172105712 PR (`8dc8562` merge) | stubs 147852469193 | PASS |
| 48176197816 push (`c49a615`) | stubs 147866740225 | PASS, 226 442 calls |
| 48176197816 push (`c49a615`) | debug-asserts 147866740055 | PASS, 438 567 calls |
| 48176197816 push (`c49a615`) | release 147866739601 | PASS |
| 48176207097 PR (`c49a615` merge `4382f31`) | stubs 147866777200 / debug-asserts 147866777090 / release 147866776737 | PASS (39 758 / 427 380 / 723 114 calls) |

One failure in 8 observed executions; no recurrence on the candidate. Suspected scheduling flake (the canceller thread
not scheduled before the submit loop ends); the test may need a start barrier or a minimum-calls precondition. Owner: E-QA.

### Final verification (standard matrix, no Heavy)
| Item | Value |
|---|---|
| Tested executable source SHA | `c49a61529c36290b68add2a64ea542f75cf103f0` (`--version`: `source=c49a615…`) |
| Push run | [48176197816](https://github.com/hassan-anari/Blueberry/actions/runs/48176197816): release 147866739601, debug-asserts 147866740055, stubs 147866740225 — all success |
| PR run | [48176207097](https://github.com/hassan-anari/Blueberry/actions/runs/48176207097) (merge ref `4382f31`): release, debug-asserts, stubs — all success |
| CTest | release and debug-asserts: 100 % of 62 passed; 5 skipped (qa_storage, qa_settings, qa_packages, qa_storage_mp, qa_registry_real: pre-existing E/config skips, real C/D services not in this tree) |
| UI tests | all 22 `test_ui_*` passed on Windows release and debug-asserts (tokens, theme, router, i18n, contract, settings, paths, settings_store, shell, a11y, textedit, jobs, overlay, icondir, icons, idle, idle_win32_software, idle_win32_opengl, motion, loading, services, sysdll) |
| Win32 screenshots | `screenshots 21/21` (release and debug-asserts); manifest in `evidence/ui-selftest/manifest.tsv` |
| UIA walks | `uia walks 9/9` PASS: HOME-01 EN/FA 23/23 focusable named; SET-01 EN/FA 53/53 (14 Text pattern); LIB-01 35/35 (5 Text pattern); DIR-03 26/26; HOME-01+OV-03 26/26; SET-02 EN 26/26; SET-05 FA 26/26 |
| Import table | system DLLs + UCRT + WINHTTP (accepted CR-002 D-01); allow-list check passed; UIAutomationCore loaded at run time via System32-only loader (unchanged) |
| Heavy | NOT RUN (not requested) |

Preserved and re-verified by the suites above: Hugeicons 4.4.0 font/lock gate and `test_ui_icons`, RTL and directional
icons (`test_ui_icondir`), IME patch 0004 (`test_ui_textedit`), accessibility/UIA (`test_ui_a11y`, walks), secure
System32 DLL loading (`test_ui_sysdll`), transitions and Reduce Motion (`test_ui_motion`), skeleton states
(`test_ui_loading`), event-driven idle rendering (`test_ui_idle`, `test_ui_idle_win32_*`).

### Engineering artifact (unsigned, NOT A RELEASE)
| Item | Value |
|---|---|
| Actions artifact | `blueberry-ph02-win64-c49a61529c36`, id 16224173494, 15 786 546 B, digest `sha256:c6a7654c477b84b712ce05c24781b2b9f7df3bffc2b71b8e224e5381f2cc8f4f` |
| Download | https://github.com/hassan-anari/Blueberry/actions/runs/48176197816/artifacts/16224173494 (GitHub sign-in required) |
| ZIP | `dist/blueberry-ph02-win64-c49a61529c36.zip`, 1 282 875 B, SHA-256 `2b79a2d0ce9ee90aea11fa4f52242f3cdf8984654db1fc06cdf1319e91c9a0f6` |
| `blueberry.exe` | 2 746 880 B, SHA-256 `d1b4d5e0d18b7af92bf2194fbc47bb8b0ba630ef4fdc83c68a93b4ec3c323bef` |
| Installed size | 2 820 602 B (`evidence/size_inventory.json`) |
| Evidence | same artifact: `evidence/ui-selftest/` (21 Win32 PNGs + `uia_*.tsv`), `evidence/ui/` (headless snapshots incl. dock/alignment), `SHA256SUMS.txt`, `ctest.log`, `imports.txt` |

### REQ-9 (A, `bbf_ui.h`): `bbf_ui_services` composition requirements
Contract v1.3.0 `bbf_ui_services` carries only `host`, `settings`, `jobs`. SET-02/SET-05/OV-05 therefore show "not
connected" in the product. Additive, versioned fields requested (abi/size header grows; old callers keep working):
- `bbf_pkgmgr *pkgmgr` — package manager (list, plan, install, import, pin, provider, `bbf_pkg_reconcile_pins`);
  NULL = unavailable, shown with a reason, never as loading.
- `int registry_quarantined` (or a state query) — CR-003 §6 step 1 result; when set the UI offers no pin of any kind.
- `bbf_update *update` — `bbf_update_state_get`, `bbf_update_status_json`, `bbf_update_check`.
- `bbf_store *workspace` + `const char *project_id` — the open workspace for `bbf_pin_list_json` / pin release and the
  project pins are taken for; NULL = no workspace (Pin hidden).
- The composition root must run CR-003 §6 (registry open → reconcile) before handing the handles to the UI, and keep
  them alive for `bbf_ui_run`. `jobs` must be non-NULL whenever `pkgmgr` or `update` is (all long calls run as jobs).
- No private B API; the UI binds the contract functions in `src/ui/bb_services.c` (`bb_pkg_service` / `bb_update_service`).

### `ui.route` leading slash
C's settings store (PR #15 @ `d0d3ac6`) validates `ui.route` paths and requires a leading `/`. B writes
`bb-route/1|<locale>|/<path>` and restores both the slash and the legacy no-slash form; restored only when the route
exists and is AVAILABLE, else Overview; written only on change. Any producer of `ui.route` must emit the leading slash.
Evidence: `evidence/settings_real_store_pr15_d0d3ac6.txt`, `test_ui_settings`, `test_ui_settings_store`.

### Package and update JSON consumed by the UI (cJSON; unknown keys ignored, missing values reported)
- `bbf_pkg_list_json`: root `packages[]` with `id`, `version`, `state` (`installed` | `verification_pending` |
  `broken` | `removing`; the registry's CURRENT state — a pin's `installed` key is never read, CR3-03), `kind`,
  `active` (bool), `pins` (number), `disk_bytes` (number); root `verification_pending` (count).
- Plan JSON (`bbf_pkg_plan`): root `download_bytes`, `disk_bytes`, `items[]` with `id`, `version`, `action`,
  `download_bytes`, `disk_bytes`.
- Reconcile report (`bbf_pkg_reconcile_pins`): root `ok`, `stale[]` and `verification_pending[]` (also tolerated as
  entries of `stale[]` with `reason: "verification_pending"`, which are never offered for release); entries carry
  `pin_id`, `package_id`, `version`, `reason`.
- Update: SET-05 consumes `bbf_update_check(..., &found, ...)` (the `found` out-parameter and the return code);
  `bbf_update_state_get` / `bbf_update_status_json` are bound but no field of the status document is displayed yet.

### Remaining real-service integration dependencies
- A: REQ-9 fields and composition-root wiring of CR-003 §6 (above).
- C: settings store (PR #15) integrated so `ui.*` keys persist in the shipped build (today: "changes last until you
  close the app"); `qa_settings` / `qa_storage*` currently skipped.
- D: linkable `bbf_pkg_*`, `bbf_pkg_reconcile_pins` and `bbf_update_*` implementations (none in this tree); `qa_packages`
  and `qa_registry_real` currently skipped. Until then SET-02/SET-05/OV-05 run only on labelled test fixtures.
- E-QA: JC-09 flake disposition (above); independent review of BB-CUI-SEC-01.

### Central Hugeicons documentation (owner-owned, not edited by B)
Already synchronised centrally: `docs/development/phase02/DECISION_LOG.md` (PH02-DEC-021 supersedes PH02-DEC-005),
`cmake/BBDepsLock.cmake` (`BB_HUGEICONS_URL/SHA256`), `THIRD_PARTY_NOTICES.md` (Hugeicons 4.4.0 MIT row).
Still to update by their owners: `docs/design/DESIGN_TOKENS.json` (`icons.family`/`library` still Lucide, frozen),
`docs/design/VISUAL_DIRECTION.md` and `docs/design/specifications/COMPONENT_SPECIFICATIONS.md` (icon family/stroke),
`docs/phase00/DEVELOPMENT_DECISIONS.md` (Lucide reference); after PR #14 integrates: drop `BB_LUCIDE_URL/SHA256` and the
superseded Lucide notice row; E inventory checks that may expect `Lucide-0.468.0-CUI-icon-map.tsv` (ZIP now ships
`licenses/Hugeicons-4.4.0-icon-map.tsv`).

### Not run
All manual tests in TESTING.md §B remain **NOT RUN** on this candidate (incl. M-MOT-01, M-OV-01, M-SVC-01, M-NAR-01,
M-IME-01/02, M-DPI-01, M-SEC-01). The physical-GPU idle benchmark (M-PERF-01/M-PERF-02) remains **NOT RUN**: CI has no
GPU and its "opengl" probe falls back to software; no CPU/GPU utilisation figure is claimed. Heavy CI NOT RUN.

### Next action
B stops at verified candidate `c49a615` (owner instruction). No merge, no main change, no release, no Phase 03.
Owner: manual M-* tests and the physical-GPU benchmark on the artifact above. A/C/D: REQ-9 and real services. E: JC-09.
