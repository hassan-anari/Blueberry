# Persian typography validation

Validation combines **automated checks** (`bbsi_tests`, template collection harness) with **visual inspection** of rendered frames.
Missing-glyph counts alone were not accepted as proof of shaping: every sheet below was inspected by eye for joining,
word order, ZWNJ, digits and clipping.

Fonts (all OFL-1.1, SHA-256 in `spikes/subtitle_intelligence/fonts/FONTS.lock` and package manifests): Vazirmatn v33.003
(Regular/Medium/SemiBold/Bold base; Light/ExtraBold/Black/RD-Bold in packages), Inter 4.1, Lalezar, Markazi Text, Noto Naskh Arabic,
Noto Emoji (monochrome fallback, google/fonts @ 8b0a1d0f).

## Evidence

| Sheet | Content |
|---|---|
| `results/typography/typography_sheet.png` | 8 templates on real-style sentences: stroke + Persian digits, price emphasis with mixed size, glow with an LTR brand island, word pill behind a ZWNJ word (درباره‌ی), question box with Persian question mark, gradient + mixed script, layered shadow, line box with emoji fallback and Latin terms |
| `results/typography/mixed_script_before_digit_fix.png` | defect found in this continuation: Persian digit display converted digits inside Latin terms (`MP4` → `MP۴`, `1080p` → `۱۰۸۰p`) |
| `results/typography/mixed_script_after_digit_fix_mixed-size-editorial.png` | after the fix: `MP4`, `1080p` intact |
| `results/renderer/renderer_vs_libass.png` | same text in the native compositor and libass |
| CI: `F-evidence/collection/contact_sheet.png`, `previews/*/<slug>.png` | every package: 4 Persian frames, customised params, mixed-script frame |

## Checklist

| Item | How verified | Result |
|---|---|---|
| Contextual shaping (initial/medial/final/isolated) | `SHAPING-CONTEXTUAL-FORMS` (glyph ids differ from isolated forms) + visual sheets | PASS |
| Bidirectional order, RTL paragraph with LTR islands (Excel, VLOOKUP, iOS 18, Galaxy) | `BIDI-RTL-ORDER`, `BIDI-MIXED-LTR-ISLAND` + visual | PASS |
| ZWNJ / half-space (می‌کنیم، نسخه‌ی، درباره‌ی) | `SHAPING-ZWNJ-ONE-WORD` (one word, non-joining at ZWNJ) + visual | PASS |
| Persian / Latin digits | `TYPO-DIGITS-LATIN-TERMS-KEPT`; policy shared by compositor and ASS export | PASS after fix |
| English terms inside Persian | visual (sheets) | PASS |
| Multi-line wrapping | pixel-width wrapping per phrase; identical line assignment at 360x640 and 1080x1920 (PREVIEW_EXPORT_VALIDATION) | PASS |
| Per-word highlighting / animation | template collection: every template's frames change across word boundaries; karaoke fill direction follows bidi level (RTL sweep) | PASS |
| Mixed text sizes | product-price, mixed-size-editorial (sheet) | PASS |
| Font fallback | emoji → Noto Emoji (`font_fallbacks=1`, `missing_glyphs=0`); missing template font → explicit error (`RENDER-MISSING-FONT-ERROR`, `VAL-TPL-MISSING-FONT`) | PASS (defect fixed: emoji fallback font was referenced but never shipped) |
| Stroke, shadow, glow, background shapes, gradient | sheet + collection previews | PASS |
| Easing / animation boundaries | `RENDER-GAP-EMPTY` (nothing drawn between phrases), deterministic frames, keyframe templates | PASS |
| Safe area | `LAYOUT-SAFE-AREA` + preview harness checks text pixels inside the safe rectangle for every template | PASS |
| Logical-to-visual word mapping | `bbsi_render_hit` / `bbsi render`-`layout` give doc word id per visual box; Lab click-to-select uses it | PASS (CLI-verified; interactive click NOT RUN in CI) |

## Known limitations

- Colour emoji are rendered monochrome (Noto Emoji outline font); colour emoji needs a COLR/CBDT path (renderer update).
- Per-letter effects (typewriter by letter, letter drop) are intentionally not offered: they expose disconnected forms mid-word in Arabic script.
- Kashida (tatweel) justification is not implemented; lines are centred/start-aligned without stretching.
