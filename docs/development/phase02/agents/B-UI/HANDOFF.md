# B-UI handoff: native UI, design system, application shell (Phase 02)

| Item | Value |
|---|---|
| Role / branch | B-UI on `phase02/native-ui`, Draft PR [#14](https://github.com/hassan-anari/Blueberry/pull/14) → `phase02/integration` |
| Baseline | Normal merge of `phase02/integration@299f3f80179af4742df9ee24bbf86e79380c92bc` (PR #17 A2, contract v1.1.0, CR-001 r4) as `aac448276039ae86ee84c3d7d0683ec067f177cf` (parents `7f09a38`, `299f3f8`). Nothing rewritten. PR #20 (E-QA F-21 delta) is not integrated yet and touches no B path. |
| Contract consumed | v1.1.0 (`bbf_jobs_list`, `bbf_settings` fell_back 0/1/2, `bbf_path_is_local`). No `include/bbf/**` edits. |
| Last verified remote SHA | In the latest `[PH02][B-UI][CHECKPOINT]` / `[READY]` comment on PR #14. |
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
| **One icon version: Lucide 0.468.0.** Shell icons are native vector strokes from the lock tarball. CUI's built-in widget icons (checkbox, select chevron, close, search, toasts, ...) use a TrueType font built at configure time from `lucide-static@0.468.0/font/lucide.ttf`: every `CUI_ICON_*` code point maps to the 0.468.0 glyph of the same name, with outlines copied byte for byte (`unlock`→`lock-open`, `plus-circle`→`circle-plus` are 0.468.0 aliases). CUI's embedded Inter/Geist/Lucide 1.x are not compiled (`CUI_DEFAULT_FONTS=OFF`). The per-glyph map with SHA-256 ships as `licenses/Lucide-0.468.0-CUI-icon-map.tsv` for E's inventory check | DONE | `tools/bb_iconfont.py`, `tools/bb_icons_gen.py`, `icons.txt` |
| Third-party licenses in the ZIP: CUI (MIT), CUI's Unicode 17 data (Unicode V3), stb (public domain or MIT), Inter and Vazirmatn (OFL 1.1), Lucide (ISC), `CUI-THIRD_PARTY.md`, plus A's dependency texts | DONE | `src/ui/CMakeLists.txt` |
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
- **REQ-8 (A, CI allow-list) with BB-CUI-003:** `UIAutomationCore.dll` (already named in A's plan) when the UIA
  provider lands; and, optionally, a CI step that runs `BB_UI_SELFTEST=1` also in `debug-asserts` with the evidence
  uploaded (it already runs; its artifact is evidence-only).
- **C (REQ-5 follow-up):** implement the reviewed `ui.*` keys in `bbf_settings_get/set`. B's side is tested against an
  in-memory store through a test-only seam (`bb_ui_state_set_store`); production always calls `bbf_settings_*`.
- **REQ-3 resolved** by A (configuration-aware `test_stubs`). **REQ-1, REQ-2 resolved** in CR-001 / CI.

## UIA / IME plan (next milestone; TB-001/TB-002/G07 stay P0, not waived)
Each item is a vendored CUI patch (`src/ui/third_party/cui/000N-*.patch`, SHA-256 in CMake, strict apply, A reviews):
1. **BB-CUI-003 UIA**: `WM_GETOBJECT` → fragment root per window; one fragment per focusable/announced node with Name
   (i18n label), ControlType, BoundingRectangle, HasKeyboardFocus; Invoke/Toggle/SelectionItem/Value; **Text pattern**
   (`ITextProvider`/`ITextRangeProvider`) for edit and multi-line controls; reading order following the layout
   direction for RTL; focus-changed and structure-changed events; `UIA_LiveRegionChangedEvent` for the OV-03 summary
   and toasts.
2. **BB-CUI-004 IME**: inline composition (`GCS_COMPSTR/CURSORPOS/ATTR/RESULTSTR`), candidate and composition windows
   placed at the caret in physical pixels per monitor DPI, reconversion (`WM_IME_REQUEST` `IMR_RECONVERTSTRING`,
   `IMR_CONFIRMRECONVERTSTRING`, `IMR_QUERYCHARPOSITION`, `IMR_DOCUMENTFEED`), TSF-compatible behaviour (Windows IMEs run
   on TSF and reach the window through the IMM32 compatibility layer; full TSF `ITextStoreACP` is a separate decision).
3. **BB-CUI-005 multi-line RTL editing**: caret by grapheme, bidi caret and selection, Home/End by visual line,
   `CF_UNICODETEXT` copy/paste, composition inside RTL Persian text.
4. Tests: headless composition-state tests; Windows `BB_UI_SELFTEST` extension that injects `WM_IME_*` and walks the
   UIA tree in-process (`IUIAutomation::ElementFromHandle`) for every AVAILABLE route; manual Narrator and IME sessions.

## Not run / unverified
Physical IME (Persian keyboard, CJK IME), Narrator/UIA, real DPI 125–200 % on a Windows display, high contrast, System
theme change while running, idle CPU/memory on Windows, copy/paste on Windows, OneDrive placeholder on a real account.
These are manual acceptance tests in TESTING.md; none is reported as PASS here. G01–G13 findings are not marked PASS.

## Next action
1. After the owner reviews G2: BB-CUI-003 (UIA provider + Text pattern + live regions), then BB-CUI-004/005.
2. Add per-row Cancel to OV-03 when REQ-6 lands; switch F-22 classification to the reason code when REQ-7 lands.
3. Wire SET-02/SET-05/OV-05 when D/C APIs are implemented (nothing faked before then).
