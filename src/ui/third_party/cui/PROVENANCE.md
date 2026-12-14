# CUI patches 0001..0005 (vendored, PF-04)

| Patch | Source | SHA-256 |
|---|---|---|
| `0001-textarea-rtl-shaping.patch` (BB-CUI-001) | PR #4 `spikes/native_media/patches/cui/0001-textarea-rtl-shaping.patch` @ `0aa0039e59cdadd04ce89f8f8b50afe2a0cb2f7a` | `7a15afbedd93d46eaf3e626c96c26e25ffbb36c6650c047bd11c3c11e395d06e` |
| `0002-image-update-no-redraw-in-frame.patch` (BB-CUI-002) | same commit, `0002-image-update-no-redraw-in-frame.patch` | `53a8d5891410a51ea45e93be0efe58f2beaf82daa09186251601cf2183a97477` |
| `0003-a11y-tree-uia-provider.patch` (BB-CUI-003) | written by B-UI for Phase 02 (INTEGRATION_ENABLEMENT.md REQ-4 plan item 1), applies after 0001/0002; A reviews | `6b5aa398b11bd1b2459bbbb64b9d5143b81fedcb356080c60fb9d008cda33fa9` |
| `0004-ime-inline-composition-reconversion.patch` (BB-CUI-004) | written by B-UI (REQ-4 plan item 2), applies after 0003; A reviews | `350721dfe92c34931d419b28f2af1acd48b86d83158af1a4144ae064b533e9cb` |
| `0005-secure-system-dll-loading.patch` (BB-CUI-SEC-01) | written by B-UI, security remediation approved by the owner 2026-12-08; applies after 0004; independent security review | `bb983740c1da708995dd36a5deb9aa2f515bc13165339a691f88d12f4a5d1adf` |

- 0001/0002 copied byte-for-byte (no adaptation); 0003-0005 written by B-UI. Base: CUI `0b8113f89134d5fc6771d4e97c1be76959261a81` (lock `BB_CUI_COMMIT`), MIT.
- Applied strictly and in order, one patch at a time (`git apply --check p` then `git apply p`; 0004 builds on files 0003 adds, 0005 on 0003/0004), no `--ignore-whitespace`, no fuzz (PR #9 used
  `--ignore-whitespace`; PF-04 asks for strict application). Verified locally: 0001..0005 pass `--check` in order on the pin.
- `src/ui/CMakeLists.txt` verifies every SHA-256 value at configure time and that the checkout HEAD equals the pin.
- `.gitattributes` keeps the patches byte-exact (`-text`) on Windows checkouts.

## BB-CUI-003 (accessibility tree + UI Automation provider)
- New: `include/cui/cui_a11y.h`, `src/cui_a11y.c` (portable tree, built only while a client listens), `src/platform/cui_uia_win32.c`
  (UIA provider). Hooks: `cui_begin_frame`/`cui_end_frame` (3 calls), `WM_GETOBJECT`, `cui__plat_wait`, shutdown; one `void *a11y`
  field in `cui_ctx`; `oleaut32` linked on Windows. Nothing else in CUI changes.
- `UIAutomationCore.dll` is loaded at run time on the first `WM_GETOBJECT`: no import-table entry, nothing loaded without a client.
  Since 0005 it is loaded only through `cui_win32_load_system_dll` (System32 only, see BB-CUI-SEC-01); 0003 alone used `LoadLibraryW`.
- Provider threading: UIA threads read a deep copy published by the UI thread under a critical section; actions are queued and run
  next frame as the keyboard input a user would give (focus + Enter/Space).
- Known limits (documented, not hidden): Text pattern is read-only and reports the element bounds for text ranges (no per-glyph
  geometry yet); ValuePattern.SetValue returns UIA_E_NOTSUPPORTED (typing goes through keyboard/IME); CUI widgets the app does not
  annotate get role Button with the text inside them as the name.
- Not yet offered upstream (owner decision); the Blueberry build stays on the pin + vendored patches (no silent fork).

## BB-CUI-004 (inline IME composition, reconversion, DPI-aware candidates)
- Core: `cui_input_composition` (string, caret, target clause), `cui_composition_active`, `cui_text_field_focused`, `cui_text_field_select`
  (in `cui_a11y.h`). The focused field paints the composition spliced in at the caret (replacing the selection on commit), underlined,
  with the target clause thicker, in single-line and multi-line, LTR and RTL (bidi spans from BB-CUI-001's line model). The buffer
  changes only on commit (WM_CHAR, as before).
- Win32: `WM_IME_SETCONTEXT` hides the system composition window (candidate list kept); `WM_IME_COMPOSITION` reads GCS_COMPSTR,
  GCS_CURSORPOS, GCS_COMPATTR; `WM_IME_REQUEST` answers IMR_RECONVERTSTRING, IMR_DOCUMENTFEED, IMR_CONFIRMRECONVERTSTRING (selects
  the range so the result replaces exactly it) and IMR_QUERYCHARPOSITION; a field losing focus mid-composition cancels it;
  `WM_DPICHANGED` re-places composition/candidate windows at the new DPI (CUI already places them in client pixels at the
  window's per-monitor scale).
- TSF: Windows' current IMEs are TSF text services; they reach this IMM32-based window through TSF's IMM32 compatibility layer,
  which delivers the same messages. A native TSF text store (ITextStoreACP) is not implemented (owner decision if required).

- Also in 0004 (accessibility hardening found by the Windows UIA walk): an id the app uses twice in one frame no longer gives two
  tree elements one identity (the later becomes anonymous); before this, a UIA client walking LIB-01 could loop.

## BB-CUI-005 (multi-line RTL editing)
- No separate patch was needed: BB-CUI-001 already gives the text area per-line bidi shaping, grapheme caret steps, reading-order
  arrows, per-line Home/End and RTL selection; CUI's clipboard path uses CF_UNICODETEXT. BB-CUI-004 adds composition inside RTL text.
  Verified by `tests/ui/test_ui_textedit.c` (headless); physical keyboard checks are manual (TESTING.md M-IME-01).

## BB-CUI-SEC-01 (secure system DLL loading, patch 0005)
- Finding: 0003 loaded `UIAutomationCore.dll` with `LoadLibraryW(L"UIAutomationCore.dll")`, which searches the application
  directory (and `SetDllDirectory`, the current directory, `PATH`) before or besides System32, so a planted DLL of that name
  could run in the process. Upstream CUI had the same pattern for `shcore.dll` and `opengl32.dll`, and its composition
  loader used `LoadLibraryW(<System32>\name)` (fixed module path, but dependencies resolved with the default search).
- Fix: one loader, `cui_win32_load_system_dll(name)` (`include/cui/cui_sysdll.h`, `src/cui_sysdll.c`):
  1. the name must be a bare ASCII `*.dll` file name (no separator, drive, `..`), else `ERROR_INVALID_PARAMETER`;
  2. `LoadLibraryExW(name, NULL, LOAD_LIBRARY_SEARCH_SYSTEM32)`: the module and its dependencies come from System32 only;
     where the flag is unsupported the call fails and the loader returns NULL;
  3. trust check: `GetModuleFileNameW` of the resolved module must equal `GetSystemDirectoryW()\name` exactly (ASCII
     case-insensitive, no sub-directory, no look-alike prefix); a same-named module already resident from elsewhere is
     released and refused (`ERROR_MOD_NOT_FOUND`);
  4. fail closed: NULL on any failure, never a retry with `LoadLibraryW`. Trust is location-based (System32 is writable only
     by TrustedInstaller/administrators); no Authenticode check is made.
- Call sites moved to it: UIA provider (`UIAutomationCore.dll`; failure leaves the provider off, `WM_GETOBJECT` goes to
  `DefWindowProc`, and the load is attempted once per process), per-monitor DPI fallback (`shcore.dll`; failure falls back to
  `SetProcessDPIAware` in user32), GL entry points (`opengl32.dll`, already import-linked), DirectComposition/WinRT
  (`combase.dll`, `CoreMessaging.dll`). After 0005 `blueberry.exe` imports `LoadLibraryExW` and no `LoadLibraryW`.
- B's own sources (`src/ui/**`) load no DLL dynamically; the self-test UIA client uses `CoCreateInstance` (COM registry path).
- Regression: `tests/ui/test_ui_sysdll.c` (+ `sysdll_probe.c`, a test-only DLL never shipped).

## BB-CUI-006 (tooltip direction and wrapping, patch 0006; Phase 03 UI-POLISH-04)
- Finding: CUI lays the tooltip out as a float at the end of the frame, parented outside the control's subtree, so it
  inherited the window root's LTR direction. In the FA (RTL) UI every tooltip had an LTR paragraph: left-aligned,
  mixed FA/EN runs ordered for an LTR base and the final punctuation on the right (the logical start of an RTL line).
  A tooltip with a shortcut ("Label  ·  Keys") also never wrapped its label, so a long label overflowed the 280 px bubble.
- Fix (`src/cui_overlay.c`, `cui__tooltip_render`, CUI_TEXT_SHAPING only): the tooltip root takes the direction its anchor
  resolved to in the previous frame (`cui__prev_rtl`), so the paragraph, alignment and Bidi base follow the control it
  describes (an LTR island such as a path field keeps an LTR tooltip). The shortcut label wraps and grows within the bubble;
  the key-cap row is pinned LTR so "Ctrl K" keeps its order in an RTL tooltip. Placement is unchanged: CUI already flips
  top/bottom and clamps the bubble 8 px inside the window on every edge.
- Regression: `tests/ui/test_ui_tooltips.c` (direction, punctuation side, wrap, edge clamping in FA and EN).

## BB-CUI-007 (composer send availability, patch 0007; PH04-L02 QA-L-04 / L-O6)
- Finding (independent QA PR #70, QA-L-04 = L-O6): during an OV-07 Retry-After the Agent composer's Send stayed drawn
  enabled and its accessibility state enabled, because CUI's chat composer derives Send's availability only from
  "busy or non-empty". The model refused the send (no request), but the control lied about it.
- Fix (`include/cui/cui.h`, `src/cui_ai.c`): `cui_composer_opts.send_disabled` (appended field; zero keeps upstream
  behaviour). When set, the text field stays editable (the draft is kept and can be changed), Send is drawn in its
  disabled style, neither the button nor Enter returns `CUI_COMPOSER_SEND`; Stop while `busy` is unaffected.
- Consumer: `src/ui/bb_shell_agent.c` sets it while `bb_agent_retry_at()` is pending and exposes the same state to UIA.
- Regression: `tests/ui/agent/test_ui_agent_l02.c` (QA-L-04 section: visual, functional, UIA, draft kept, availability
  restored after expiry).

## BB-CUI-008 (Markdown inline layout: UAX #9 per line, patch 0008) — PH04-AB-INT01-R01 C-02 (QA03-F02)
- Written by B-UI/L-AGENT-UI for the combined Agent product; applies strictly after 0007; touches `src/cui_markdown.c`
  only. SHA-256 `b9e13360ba0a52f9e2d4e9331957bb46bcf5fce63c389c828a616420f095e75d` (R02; R01 was
  `b0752397141ba9d292a646e10d40e34537e36c9cc7e1daa2671a609eff812712`).
- Reuses CUI's own allocation-free UAX #9 implementation (`cui_bidi.c`, from BB-CUI-001: W1-W7, N0 paired brackets,
  N1/N2, I1/I2, L1/L2/L4) and the existing shaper; no new dependency.
- Before: `md_layout` placed wrapped pieces left to right in logical order and each piece was drawn with its own
  first-strong direction (the UI direction for neutral pieces), so in an RTL paragraph the last partial line was
  left-aligned, text around inline spans ran left to right, piece widths were measured in one direction and drawn in
  another (overlap), and bracket/number runs were misordered.
- Now: the inline block is one bidi paragraph (hard breaks are paragraph separators within it); its direction is the
  first strong character outside code spans and autolinks (dir=auto), else the UI direction. Code spans and autolinks
  are LTR units (strong L to their surroundings; their content is never reordered). Wrapping stays logical; per line:
  L1 (trailing whitespace at paragraph level), pieces of one level within one run, L2 reordering of those pieces,
  alignment at the paragraph's start edge (TEXT_LEFT means "start"; explicit center/right table alignment kept). Each
  piece is measured and drawn with its resolved direction and in one mode, so widths and glyph order agree: an
  even-level piece on the plain path, an odd-level (RTL) piece always through the shaper as its own right-to-left
  paragraph (R02, see below).
- Source bytes are untouched (logical order): copy and the Markdown result/link handling are unchanged. Link hit boxes
  follow the reordered pieces.
- Known limits (documented): explicit directional formatting characters (LRE/RLE/LRI/...) stay boundary-neutral as in
  BB-CUI-001; list markers keep the UI side (an LTR item in an RTL list aligns its text left, marker right: QA03-O2).
- Test hooks (internal, not API): `cui__md_probe` reports the laid-out pieces; `cui__md_probe_glyphs` (R02) draws
  them through `md_draw_piece` and reports each drawn glyph (piece, code point at its byte in the drawn text, pen x),
  for deterministic assertions (`tests/ui/agent/test_ui_agent_bidi.c`).
- **R02 correction (PH04-AB-INT01-R02 C-03, QA04-F01):** R01 drew an RTL piece the shaper would not touch
  (`!cui__text_needs_shaping`) by reversing it **byte by byte**. That test is also false for non-ASCII neutrals
  (U+2013 –, U+2014 —, U+00D7 ×, U+2026 …), so multi-byte UTF-8 was reversed into invalid sequences: U+FFFD glyphs,
  and the digit pieces beside them overdrawn (`10 – 12`, `14 — 16`, `2 × 3`, `5 … 7`, a paragraph starting with `—`).
  Now no manual reversal exists: an odd-level piece is measured and drawn with `text_paragraph` set to the piece and
  direction RTL, so the shaper resolves it as a right-to-left paragraph, reverses by code point keeping marks and
  joiners with their base, mirrors by level (L4, e.g. brackets and « »), and uses the font fallback chain. Even-level
  pieces are unchanged. Measurement and drawing use the same mode (`md_piece_mode`).
