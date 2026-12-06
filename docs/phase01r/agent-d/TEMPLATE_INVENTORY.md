# Template inventory

Source of truth: `spikes/subtitle_intelligence/templates/initial/` (19, hand-written, `build_initial.py`) and `templates/post_build/` (3, Template Factory run F1).
Validated on Windows CI run 47659665084 (`ci/template_collection.py`): every package passes strict validation, renders Persian and mixed-script
frames with 0 missing glyphs inside the safe area, saves/loads pinned to its exact version, exports an animated MP4 clip, and **every declared
parameter visibly changes rendered frames** (two defects fixed in this continuation: `bb.karaoke` accent and `bb.podcast` accent had no effect → renderer 0.2.0 fix and `bb.podcast` 1.0.1).

**Result: 22 packages, 21 functional non-experimental, 21 distinct functional families, 1 experimental (`subject-depth`, needs a subject mask).**
Requirement (≥ 18 distinct functional non-experimental) met.

## Distinctness rule

A family is counted once per unique *functional signature* = layout mode + set of (target, animation primitive) tracks + background/effect/layout/style
capabilities. A recolour (same signature, different colours) would collapse into one family; none of the 22 collapsed. Pixel distance to the nearest
other template at a shared timestamp is reported in `collection.json` (`nearest`) but is a weak metric on mostly-background frames and was used only
together with the visual contact sheet (`results/windows_ci_run1/collection/contact_sheet.png`).

Previews and clips are inside artifact **B-template-collection** (`previews/<group>/<slug>.png` contact strip per package, `clips/<slug>.mp4` 9.4 s animated
clip on the portrait fixture with audio). Generated per-run table: `results/windows_ci_run1/collection/TEMPLATE_INVENTORY.generated.md`.

| # | Package | Name (fa / en) | Provenance | Status | Layout | Animation primitives | Distinguishing capabilities | Fonts | Parameters | Preview / clip |
|---|---|---|---|---|---|---|---|---|---|---|
| 1 | `bb.animated-pill@1.0.0` | قرص متحرک / Animated Pill | manual | functional | phrase | fade, scale | bg.word_pill | Vazirmatn-ExtraBold.ttf | pill, pill_hl, size, y | [preview](results/windows_ci_run1/collection/contact_sheet.png) · CI `previews/initial/animated-pill.png`, `clips/animated-pill.mp4` |
| 2 | `bb.clean-education@1.0.0` | آموزشی تمیز / Clean Educational | manual | functional | phrase | fade | bg.line_box | Vazirmatn-Medium.ttf | band, size, y | [preview](results/windows_ci_run1/collection/contact_sheet.png) · CI `previews/initial/clean-education.png`, `clips/clean-education.mp4` |
| 3 | `bb.karaoke@1.0.0` | کارائوکه / Karaoke Highlight | manual | functional | phrase | fade, karaoke | — | Vazirmatn-Bold.ttf | accent, size, y | [preview](results/windows_ci_run1/collection/contact_sheet.png) · CI `previews/initial/karaoke.png`, `clips/karaoke.mp4` |
| 4 | `bb.kinetic-energy@1.0.0` | تایپوگرافی پرانرژی / High-Energy Kinetic | manual | functional | phrase | bounce, rotate, scale, slide, trail | — | Lalezar-Regular.ttf | accent, edge, size, y | [preview](results/windows_ci_run1/collection/contact_sheet.png) · CI `previews/initial/kinetic-energy.png`, `clips/kinetic-energy.mp4` |
| 5 | `bb.layered@1.0.0` | تایپوگرافی لایه‌ای / Layered Typography | manual | functional | phrase | keyframes, pop | style.layers | Lalezar-Regular.ttf | text, size, y | [preview](results/windows_ci_run1/collection/contact_sheet.png) · CI `previews/initial/layered.png`, `clips/layered.mp4` |
| 6 | `bb.luxury-editorial@1.0.0` | ادیتوریال لوکس / Luxury Editorial | manual | functional | phrase | blur, fade, slide | style.gradient | NotoNaskhArabic[wght].ttf | gold, gold2, size, y | [preview](results/windows_ci_run1/collection/contact_sheet.png) · CI `previews/initial/luxury-editorial.png`, `clips/luxury-editorial.mp4` |
| 7 | `bb.minimal-cinematic@1.0.0` | سینمایی مینیمال / Minimal Cinematic | manual | functional | phrase | fade, slide | — | MarkaziText[wght].ttf | color, size, y | [preview](results/windows_ci_run1/collection/contact_sheet.png) · CI `previews/initial/minimal-cinematic.png`, `clips/minimal-cinematic.mp4` |
| 8 | `bb.mixed-size-editorial@1.0.0` | ادیتوریال چنداندازه / Mixed-Size Editorial | manual | functional | phrase | fade, slide | layout.mixed_size | Vazirmatn-ExtraBold.ttf | accent, contrast, size, y | [preview](results/windows_ci_run1/collection/contact_sheet.png) · CI `previews/initial/mixed-size-editorial.png`, `clips/mixed-size-editorial.mp4` |
| 9 | `bb.neon-glow@1.0.0` | نئون درخشان / Neon Glow | manual | functional | phrase | fade, glow, keyframes | style.glow | Vazirmatn-Light.ttf | glow, size, y | [preview](results/windows_ci_run1/collection/contact_sheet.png) · CI `previews/initial/neon-glow.png`, `clips/neon-glow.mp4` |
| 10 | `bb.outline@1.0.0` | تایپوگرافی دورخط / Outline Typography | manual | functional | phrase | fade, stroke | — | Vazirmatn-Black.ttf | accent, size, y | [preview](results/windows_ci_run1/collection/contact_sheet.png) · CI `previews/initial/outline.png`, `clips/outline.mp4` |
| 11 | `bb.phrase-stacking@1.0.0` | چیدمان پله‌ای / Dynamic Phrase Stacking | manual | functional | stack | fade, slide | layout.mixed_size, layout.stack | Vazirmatn-Black.ttf | accent, size, y | [preview](results/windows_ci_run1/collection/contact_sheet.png) · CI `previews/initial/phrase-stacking.png`, `clips/phrase-stacking.mp4` |
| 12 | `bb.podcast@1.0.1` | پادکست / Podcast Captions | manual | functional | phrase | color, fade | bg.box | Vazirmatn-Medium.ttf, Inter-Regular.ttf | box, accent, size, y | [preview](results/windows_ci_run1/collection/contact_sheet.png) · CI `previews/initial/podcast.png`, `clips/podcast.mp4` |
| 13 | `bb.product-price@1.0.0` | تأکید قیمت محصول / Product Price Emphasis | manual | functional | phrase | bounce, pop | — | Lalezar-Regular.ttf | price, size, y | [preview](results/windows_ci_run1/collection/contact_sheet.png) · CI `previews/initial/product-price.png`, `clips/product-price.mp4` |
| 14 | `bb.question-answer@1.0.0` | پرسش و پاسخ / Question & Answer | manual | functional | phrase | fade, slide | bg.box | Vazirmatn-Bold.ttf | qbox, size, qy | [preview](results/windows_ci_run1/collection/contact_sheet.png) · CI `previews/initial/question-answer.png`, `clips/question-answer.mp4` |
| 15 | `bb.semantic-keyword@1.0.0` | تأکید معنایی / Semantic Keyword Emphasis | manual | functional | phrase | fade, glow, scale | style.glow | Vazirmatn-Bold.ttf | accent, size, y, threshold | [preview](results/windows_ci_run1/collection/contact_sheet.png) · CI `previews/initial/semantic-keyword.png`, `clips/semantic-keyword.mp4` |
| 16 | `bb.soft-pastel@1.0.0` | پاستلی نرم / Soft Pastel | manual | functional | phrase | bg, fade, scale | bg.pill | Vazirmatn-RD-Bold.ttf | pill, text, size, y | [preview](results/windows_ci_run1/collection/contact_sheet.png) · CI `previews/initial/soft-pastel.png`, `clips/soft-pastel.mp4` |
| 17 | `bb.subject-depth@1.0.0` | عمق پشت سوژه / Subject-Aware Depth | manual | **experimental** | stack | fade, scale | effect.behind_subject, layout.mixed_size, layout.stack | Vazirmatn-Black.ttf | accent, size, y | [preview](results/windows_ci_run1/collection/contact_sheet.png) · CI `previews/initial/subject-depth.png`, `clips/subject-depth.mp4` |
| 18 | `bb.viral-bold@1.0.0` | درشت وایرال / Bold Viral | manual | functional | phrase | pop, scale | — | Vazirmatn-Black.ttf | accent, size, y | [preview](results/windows_ci_run1/collection/contact_sheet.png) · CI `previews/initial/viral-bold.png`, `clips/viral-bold.mp4` |
| 19 | `bb.word-pop@1.0.0` | پاپ تک‌واژه / Word-by-Word Pop | manual | functional | word | fade, pop | layout.word | Vazirmatn-Black.ttf | accent, size, y | [preview](results/windows_ci_run1/collection/contact_sheet.png) · CI `previews/initial/word-pop.png`, `clips/word-pop.mp4` |
| 20 | `community.gradient-rise@1.0.0` | برخاستن گرادیانی / Gradient Rise | ai-generated | functional | phrase | blur, fade, slide | layout.mixed_size, style.glow, style.gradient | Vazirmatn-ExtraBold.ttf | grad, glow, size | [preview](results/windows_ci_run1/collection/contact_sheet.png) · CI `previews/post_build/gradient-rise.png`, `clips/gradient-rise.mp4` |
| 21 | `community.sticker-tilt@1.0.1` | برچسب کج / Tilted Stickers | ai-assisted | functional | phrase | keyframes, pop | bg.word_pill | Vazirmatn-RD-Bold.ttf | sticker, sticker_hl, size | [preview](results/windows_ci_run1/collection/contact_sheet.png) · CI `previews/post_build/sticker-tilt.png`, `clips/sticker-tilt.mp4` |
| 22 | `community.typewriter-lower-third@1.0.0` | زیرنویس ماشین‌تحریری / Typewriter Lower Third | ai-generated | functional | phrase | color, opacity | bg.line_box | Vazirmatn-Light.ttf | band, accent, y | [preview](results/windows_ci_run1/collection/contact_sheet.png) · CI `previews/post_build/typewriter-lower-third.png`, `clips/typewriter-lower-third.mp4` |

Provenance: `manual` = hand-written; `ai-generated` = accepted unchanged LLM output; `ai-assisted` = LLM output revised before acceptance (see TEMPLATE_FACTORY_WORKFLOW.md).
