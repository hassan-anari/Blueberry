# Persian Text Editing Report — Phase 01R-E

Text stack: CUI text areas with BB-CUI-001 (HarfBuzz shaping, FriBidi bidi, caret by reading order), Vazirmatn v33.003 for Persian and Inter 4.1 for Latin. Tests inject input events into the real CUI context (headless, software renderer) and assert on the stored UTF-8 text.

## 1. Checks
| Check | Assertion |
|---|---|
| `text.type_persian_zwnj` | typed "می‌رویم" keeps U+200C (ZWNJ) in storage |
| `text.mixed_latin_digits` | "Blueberry 2026" typed inside an RTL paragraph is stored in logical order |
| `text.undo` / `text.redo` | Ctrl+Z removes the last insertion, Ctrl+Y restores it |
| `text.copy` / `text.paste` | Ctrl+A, Ctrl+C put the Persian text on the clipboard; Ctrl+V inserts it |
| `text.select_all_replace` | typing over a full selection replaces it exactly ("متن جایگزین") |
| `text.word_selection` | from the logical start, Ctrl+Shift+Left (= forward in RTL) selects **exactly** the first word; typing X yields `"X" + original text after that word` byte-for-byte (the following space is kept) |
| `text.multiline_persian` | Enter at the end then typing "خط دوم" stores `original + "\n" + "خط دوم"` |
| `text.ime_caret_rect` | CUI reports the caret rectangle to the platform for IME candidate-window placement |
| screenshots | `ui_text_after_edit_fa`, DPI text screens fa at 100–200 % |

History: `text.word_selection` was a false PASS before 83b5894 (it accepted an X inserted anywhere). 83b5894 required X at the start and the word gone; pass 3 requires the exact expected string. The RTL direction mapping (logical next word = visual left) is asserted, not assumed.

## 2. Evidence encoding
UI evidence (`ui_results.jsonl`) is written as UTF-8 with JSON escaping of control characters (83b5894); the Persian strings in details are readable in the uploaded artifacts.

## 3. Limits (NOT RUN / OPEN)
- Real Windows IME composition (Persian standard keyboard is a direct layout; composition matters for other IMEs): CUI does not draw composition text inline. **OPEN**.
- Physical keyboard layouts (Persian standard vs legacy), AltGr, ZWNJ via Shift+Space on a real keyboard: **NOT RUN** (owner test in WINDOWS_VALIDATION_GUIDE).
- Grapheme-cluster deletion edge cases with combining marks (ـِ ـً), Arabic-Indic vs Persian digits input normalization, line breaking quality on long mixed paragraphs: **not systematically tested**.
- Caption text (subtitles) is rendered by libass in the media module, not by CUI; its shaping is covered only by the E05 export producing a file, not by visual inspection.
