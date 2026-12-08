# B-UI handoff: native UI, design system, application shell (Phase 02)

| Item | Value |
|---|---|
| Role / branch | B-UI on `phase02/native-ui`, Draft PR [#14](https://github.com/hassan-anari/Blueberry/pull/14) → `phase02/integration` |
| Base | `phase02/integration@0b499421cc89db648535dce2583aa41826ffb998` (G0 accepted). `378ec7b` on integration only changes docs and is not merged here yet. |
| Contract consumed | v1.0.0, contract SHA `b6e0efc1be17e76dab25fe748ec29d8b5767caf5`. No `include/bbf/**` edits. |
| Last verified remote SHA | The previous checkpoint is in this file. The current SHA is in the latest `[PH02][B-UI][CHECKPOINT]` comment on PR #14. |
| Previous checkpoint | `69966865fda15e37256aa8b6425a765ec77f3b07` (checkpoint 2) |

## Owned paths (OWNERSHIP.md)
`src/ui/**`, `assets/ui/**`, `assets/i18n/**`, `tests/ui/**`, `docs/development/phase02/agents/B-UI/**`. This branch
changes nothing outside them. It removes the G0 seeds `src/ui/bbf_ui_seed_stub.c` and `tests/ui/test_ui_seed.c`,
which B now owns.

## What is real (status)

| Area | State | Where |
|---|---|---|
| Build-time token generation from `DESIGN_TOKENS.json` (revision checked; 16 roles, editable/derived sets, typography, spacing, radius, contrast, 26 canvas roles kept as a separate class) | DONE | `src/ui/tools/bb_ui_gen.py` → `gen/bb_ui_gen.{c,h}`; SHA-256 of every input is embedded |
| One semantic theme resolver: System default with Dark fallback, independent Dark/Light palettes, derived roles, WCAG contrast/focus/semantic validation with safe correction, preview/apply/cancel/reset/reset-all, versioned persistence mapping (`bbf_appearance`), corrupt → defaults + reported | DONE | `src/ui/bb_theme.c` |
| Product identity: one owner-controlled source, length-validated at build | DONE | `assets/ui/identity.json` |
| FA/EN catalogs (288 keys, parity enforced at build), Persian digits/separators, LRI/PDI isolation for paths, RTL detection | DONE | `assets/i18n/*.json`, `src/ui/bb_i18n.c` |
| Calendar: Jalali↔Gregorian, FA week starts Saturday, EN week starts Monday | DONE | `bb_i18n.c` |
| Route registry from `NAVIGATION_ROUTING.json`: 46 archetypes + 11 overlays (+ internal LIB-01), canonical IDs/patterns, params, most-specific match, parent-module active state, module tab rails, bounded back/forward, overlays kept out of history, versioned restore with Overview fallback, title search | DONE | `src/ui/bb_router.c` |
| Availability policy: only HOME-01, SET-01, OV-02, OV-03 (and LIB-01) are `AVAILABLE`. Every other route shows an honest "Not available in this version" placeholder. | DONE | `bb_router.c`, `bb_shell_views.c` |
| `bbf_ui.h` contract implementation | DONE (see contract note below) | `src/ui/bbf_ui.c` |
| CUI pin `0b8113f` + vendored BB-CUI-001/002 applied strictly (PF-04): SHA-256 checked, `--check` first, no `--ignore-whitespace`, HEAD must equal the pin | DONE (built on Linux and with a MinGW cross build) | `src/ui/third_party/cui/` |
| Native shell on CUI: sidebar (252/68 px, 3 px indicator, V2 disabled), 74 px top bar, module tab rail, Settings rail, OV-01 dock shell, OV-02 search palette, OV-03 job center and notifications sheets, RTL mirroring, shortcuts (Ctrl K, Ctrl J, Alt ←/→, Ctrl Shift L) | DONE (headless verified) | `src/ui/bb_shell*.c` |
| HOME-01 with real local state only: empty and unavailable states, "—" never 0, a real week strip in both calendars, job status read from A's service | DONE | `bb_shell_views.c` |
| SET-01: language (live, keeps the route), calendar, week start, theme mode, reduce motion, digits, Dark/Light palette editors with live validation and "Use #…" correction, live preview, Apply/Cancel/Reset | DONE | `bb_shell_settings.c` |
| Component showcase: normal/focus/disabled/busy/error/empty/offline/conflict | DONE | `bb_shell_showcase.c` |
| Icons: Lucide 0.468.0 (lock pin, ISC) flattened at build time into native vector strokes (1.75 px), with RTL mirroring for directional icons | DONE (sidebar/panels); top-bar buttons use CUI's embedded Lucide glyph font (see gaps) | `tools/bb_icons_gen.py`, `icons.txt` |
| Fonts: Inter 4.1 (400/500/600) + Vazirmatn 33.003 (400/500/600) from the lock, embedded, one stack (Vazirmatn as Persian fallback). OFL/MIT/ISC licenses staged in `stage/Blueberry/licenses/` | DONE | `tools/bb_embed.py`, `CMakeLists.txt` |
| Win32 window backend (`bb_shell_run`), OS dark/light following in System mode, `BB_UI_SELFTEST=1` hidden-window smoke mode | Source done; MinGW cross build links. **Windows run NOT RUN** (see blocker) | `bb_shell.c` |

## Contract note (`bbf_ui_new`)
A build without CUI (`BB_UI_NATIVE=OFF`, the default while `BB_FETCH_DEPS=OFF`) cannot open a window. In that case
`bbf_ui_new` returns `BBF_E_NOT_IMPLEMENTED` and says why. A's G0 tests, smoke check and gui exit code 3 therefore stay
valid unchanged. With `BB_UI_NATIVE=ON` it succeeds with NULL host/settings/jobs: the UI states what each missing
service means. `tests/contract/test_stubs.c:96` (A-owned) asserts the stub result and fails in native builds (REQ-3).

## Tests

| Command | Result |
|---|---|
| `cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug && cmake --build build && ctest --test-dir build` (portable, Linux gcc 14.2) | 12/12 PASS: A's 7 + B's 5 (`test_ui_tokens`, `test_ui_theme`, `test_ui_router`, `test_ui_i18n`, `test_ui_contract`) |
| same, Release | 12/12 PASS |
| Windows CI on checkpoint 1 `2508dc29248d…` | PASS: [push 47948619330](https://github.com/hassan-anari/Blueberry/actions/runs/47948619330), [PR 47948628815](https://github.com/hassan-anari/Blueberry/actions/runs/47948628815). Portable core only. |
| `-DBB_FETCH_DEPS=ON` (native headless, Linux) | B 6/6 PASS. `test_ui_shell` 99 checks: Tab/Shift+Tab traversal with named focus, Enter activation, Alt ←/→, Ctrl K/Esc, Ctrl J, theme+locale switch keeping route/params/history, RTL mirroring by pixel, token→pixel checks, 37 snapshots. A's `test_stubs` FAILS as expected (REQ-3). |
| MinGW-w64 cross build, `BB_FETCH_DEPS=ON`, Release, static | Links. `blueberry.exe` is 2,383,360 B. It imports ADVAPI32, comdlg32, dwmapi, GDI32, IMM32, KERNEL32, msvcrt*, ole32, OPENGL32, SHELL32, USER32 (*Debian MinGW uses msvcrt; CI uses UCRT). **Not a Windows result.** |

Headless frame cost: HOME-01 at 1600x1000@1x, single-thread software renderer, about 20 ms CPU per frame on the Linux dev
host (`evidence/ui/headless_metrics.json`). This is not a Windows idle/CPU measurement.

## Visual comparison
`tests/ui/test_ui_shell.c` writes `HOME-01`, `SET-01`, `LIB-01` and one placeholder (`DIR-03`) in Dark/Light × EN/FA at
1600x1000 (standard sidebar) and 1280x800 (collapsed rail), plus HOME-01 collapsed at 1600x1000, the SET-01 rejected-colour
state (`#7A776F`, 3.9:1), and 125/150/200 % scale renders. In CI they go to `evidence/ui/` (uploaded with the
workflow evidence once the native build runs there). Locally they are in `build/ui-evidence/`. The references are
`docs/design/layouts/*.png` and `variants/*`. Design fixture images are never loaded by the product. The comparison
images are development evidence only.

Known visual differences:
- Overview has no fixture media or fictional analytics by design. Its sections show empty or unavailable states until C/A data exists.
- Top-bar icon buttons use CUI's Lucide glyph font (1.69 shapes).
- The approved prototype uses an image logo. The identity is `builtin:placeholder-mark`, drawn as a Lucide glyph.
- The Settings info banner uses CUI's info tone.

## Blockers and requests (raised on PR #14; the owner coordinates)
- **REQ-1 (A, CI): BLOCKER for the G2 Windows artifact.** `phase02-build.yml` configures with `-DBB_FETCH_DEPS=OFF`, so the
  native shell is not compiled in CI. Needed: configure with `-DBB_FETCH_DEPS=ON` (CUI by pinned commit plus fonts/Lucide from
  the lock, all SHA-verified). Extend the DLL whitelist with the system DLLs GDI32, IMM32, OPENGL32, dwmapi, ole32,
  comdlg32 and SHELL32. Replace the GUI smoke `test $rc = 3` with `BB_UI_SELFTEST=1 blueberry.exe` (expects exit 0 and a
  "ui selftest: 30 frames" line). Package `stage/Blueberry/licenses/` in the ZIP, because the fonts are embedded under OFL.
- **REQ-2 (A, contract): job list.** `bbf_jobs.h` has no way to enumerate jobs (owner/title/progress/state) for the job
  center (OV-03). The UI shows only the active count or the honest unavailable state.
- **REQ-3 (A, tests).** `tests/contract/test_stubs.c:96` must accept a real `bbf_ui_new` when the native backend is built
  (for example, check `bb`-independent behaviour: NULL/ABI errors and a non-success code only when the backend is absent).
- **REQ-4 (A, CUI gap, no silent fork).** CUI `0b8113f` has no UI Automation provider. Its header states "text areas, IME
  composition and explicit bidi formatting are unsupported". TB-001/TB-002/G07 (UIA names/roles, inline IME composition in
  multi-line text) need either a reviewed CUI patch (BB-CUI-003+) or an owner decision. The vendor patch set is not changed here.
- **REQ-5 (C, settings).** The UI writes the appearance only through `bbf_settings_set_appearance`. Key/schema proposal:
  `bbf_appearance` as is, plus generic keys `ui.digits` (`follow|latin|persian`), `ui.calendar` (`jalali|gregorian`),
  `ui.reduce_motion` (`0|1`), `ui.sidebar_collapsed` (`0|1`) and `ui.route` (`bb-route/1|<locale>|<path>`, restored with
  fallback). Until C lands, SET-01 says changes last only until the app closes.
- **PH02-DEC-005 (owner).** The Lucide 0.468.0 pin is used for the vector icons. CUI's embedded font (1.69) is still used inside
  CUI widgets.

## Not run / unverified
Windows GUI run, physical IME (Persian keyboard, candidate window), Narrator/UIA, real DPI at 100/125/150/200 % on Windows,
System theme change on Windows, high contrast, resize/minimum layout in a real window, idle CPU and memory on Windows,
copy/paste on Windows. Proposed matrix once REQ-1 lands: windows-2025 CI (`BB_UI_SELFTEST`), then owner checks on Windows 11
x64 at 100/125/150/200 % with EN-US and FA keyboards, Narrator, and Light/Dark/High-contrast.

## Next action
1. After REQ-1: dispatch `phase02-build` on the exact head and record the run, artifact SHA-256 and snapshots, then post `[PH02][B-UI][READY] G2 artifact request`.
2. Wire SET-02/SET-05 and OV-05 to D's package API and C's storage once their contracts are implemented (nothing is faked before then).
3. Persist the UI keys through C (REQ-5). Restore the last route on start.
