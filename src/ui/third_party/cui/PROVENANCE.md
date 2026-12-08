# CUI patches BB-CUI-001..004 (vendored, PF-04)

| Patch | Source | SHA-256 |
|---|---|---|
| `0001-textarea-rtl-shaping.patch` (BB-CUI-001) | PR #4 `spikes/native_media/patches/cui/0001-textarea-rtl-shaping.patch` @ `0aa0039e59cdadd04ce89f8f8b50afe2a0cb2f7a` | `7a15afbedd93d46eaf3e626c96c26e25ffbb36c6650c047bd11c3c11e395d06e` |
| `0002-image-update-no-redraw-in-frame.patch` (BB-CUI-002) | same commit, `0002-image-update-no-redraw-in-frame.patch` | `53a8d5891410a51ea45e93be0efe58f2beaf82daa09186251601cf2183a97477` |
| `0003-a11y-tree-uia-provider.patch` (BB-CUI-003) | written by B-UI for Phase 02 (INTEGRATION_ENABLEMENT.md REQ-4 plan item 1), applies after 0001/0002; A reviews | `6b5aa398b11bd1b2459bbbb64b9d5143b81fedcb356080c60fb9d008cda33fa9` |
| `0004-ime-inline-composition-reconversion.patch` (BB-CUI-004) | written by B-UI (REQ-4 plan item 2), applies after 0003; A reviews | `350721dfe92c34931d419b28f2af1acd48b86d83158af1a4144ae064b533e9cb` |

- Copied byte-for-byte (no adaptation). Base: CUI `0b8113f89134d5fc6771d4e97c1be76959261a81` (lock `BB_CUI_COMMIT`), MIT.
- Applied strictly and in order, one patch at a time (`git apply --check p` then `git apply p`; 0004 builds on files 0003 adds), no `--ignore-whitespace`, no fuzz (PR #9 used
  `--ignore-whitespace`; PF-04 asks for strict application). Verified locally: both patches pass `--check` on the pin.
- `src/ui/CMakeLists.txt` verifies both SHA-256 values at configure time and that the checkout HEAD equals the pin.
- `.gitattributes` keeps the patches byte-exact (`-text`) on Windows checkouts.

## BB-CUI-003 (accessibility tree + UI Automation provider)
- New: `include/cui/cui_a11y.h`, `src/cui_a11y.c` (portable tree, built only while a client listens), `src/platform/cui_uia_win32.c`
  (UIA provider). Hooks: `cui_begin_frame`/`cui_end_frame` (3 calls), `WM_GETOBJECT`, `cui__plat_wait`, shutdown; one `void *a11y`
  field in `cui_ctx`; `oleaut32` linked on Windows. Nothing else in CUI changes.
- `UIAutomationCore.dll` is loaded with `LoadLibraryW` on the first `WM_GETOBJECT`: no import-table entry, nothing loaded without a client.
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
