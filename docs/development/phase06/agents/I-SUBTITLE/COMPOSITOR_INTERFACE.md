# I-SUBTITLE — shared subtitle compositor interface (`bbsc.h`, interface version 1)

Owner: I-SUBTITLE. Source: `engines/subtitle/src/compositor/` (static library target `bb_subtitle_compositor`).
Transferred from PR #8 tested source `9cceb5dea7b0da5ddbd0b10956ed58e78a5429a7` (`render.c`, `template.c`, `png.c`,
`tpl_internal.h`, `fa_text.c` parts) behind a new internal interface; changes are listed in the file headers.

Freeze F06: one native FreeType/HarfBuzz/FriBidi compositor for preview **and** export. `subtitle@1 render_preview` uses
it today; a future `render@1` engine links the same static library and calls the same functions per output frame, so
preview and export cannot diverge. This is an **internal** C interface between owned components, not a contract file;
changing it does not change contract v1.

## 1. Model
- Input: the presentation view of a *validated* `blueberry.subtitle.v1` document (`bbsc_scene_desc`): resolved `Style`
  (`bbsc_style`), ordered non-overlapping cues (`bbsc_cue`), words (`bbsc_word`: text, start/end µs, emphasis,
  highlight), `rules.max_chars_per_line`, media reference size, optional template (`template_json` whose bytes the
  caller verified against `StyleRef.template_sha256`, its directory, `params` JSON), font directories.
- Output: caller-owned **premultiplied BGRA8** buffer (`bgra8_premul`), cleared to transparent, any size 16..8192.
- Time: `t_us` (media microseconds) is the **only** time input. No wall clock, no input events, no hidden playback
  state: same scene + same `t_us` ⇒ byte-identical frame, in any evaluation order (seek forward/backward, repeat).
  Cue visibility is `[start_us, end_us)`.
- Scaling: pixel values are in media space and scale uniformly by `min(out_w/ref_w, out_h/ref_h)`.

## 2. Functions
| Function | Contract |
|---|---|
| `bbsc_scene_new(desc, w, h, &scene, &err)` | validates the descriptor, copies all strings, opens fonts (one FreeType library + HarfBuzz fonts per scene), parses/validates the template. Errors: `BBSC_E_ARG`, `BBSC_E_FONT` (Style family+weight not installed), `BBSC_E_TEMPLATE` (schema/limits/script keys), `BBSC_E_UNSUPPORTED` (capability not in this build), `BBSC_E_NOMEM`. |
| `bbsc_scene_render(scene, t_us, bgra, stride, cancel, &stats)` | draws the frame; polls `*cancel` between cues ⇒ `BBSC_CANCELLED`, scene stays reusable. |
| `bbsc_scene_render_ex(..., cancel, poll, poll_ctx, &stats, &err)` (PH06-I02) | as above, plus bounded polling inside rasterisation, blur and compositing; limits ⇒ `BBSC_E_UNSUPPORTED`, allocation ⇒ `BBSC_E_NOMEM` (message in `err`); a partial bitmap is never cached |
| `bbsc_png_encode_ex(..., poll, poll_ctx)` (PH06-I02) | streaming encoder, same bytes as `bbsc_png_encode` |
| `bbsc_builtin_template_json()` (PH06-I02) | bytes of the built-in static template (`BBSC_BUILTIN_TEMPLATE_ID/VERSION`) |
| limits `BBSC_MAX_EM_PX` 600, `BBSC_MAX_EFFECT_PX` 256, `BBSC_MAX_OFFSET_PX` 16384, `BBSC_MAX_COVERAGE` 64 Mi px | checked at scene creation (Style) and at draw time (every effect radius) |
| `bbsc_scene_active_cue(scene, t_us)` | index of the visible cue or −1. |
| `bbsc_scene_layout` / `bbsc_scene_word_box` / `bbsc_scene_word_glyphs` | shaped layout introspection in visual order (tests, hit testing, future editor). |
| `bbsc_capabilities(&n)` / `bbsc_renderer_version()` | template capability whitelist / animation primitive inventory of the build. |
| `bbsc_png_encode` / `bbsc_free` | deterministic PNG (un-premultiplied RGBA8, zlib level 6, no ancillary chunks). |
| `bbsc_scene_free` | releases everything the scene allocated (no global caches). |

## 3. Text pipeline
UTF-8 → FriBidi (UAX #9, paragraph level from the cue direction) → script/direction runs →
HarfBuzz shaping per run with the font chain (Style family at its weight → Vazirmatn → Inter at the same weight → Noto
Emoji monochrome) → greedy line wrap on word boundaries by display length (`max_chars_per_line`; words never split) →
FreeType outline rasterisation with outline (stroke), shadow (offset + blur), background (line box / word pill), word
highlight. ZWNJ (U+200C), diacritics (kasra/fatha/shadda/tanwin), Persian and Latin digits, Persian punctuation and
`«»` are covered by the typography tests (X/T suites, `bbsub_tests.c`).

## 4. Style vs template precedence (IR-02)
The resolved Style always wins for typography, colours, outline, shadow, background, semantic highlight colour and anchor, subject to the template's independent active-word animation. Owner interpretation D1 (PH06-I-QA02; OWNER_DISPOSITION_IQA02.md): `Style.highlight` controls emphasis on `CueWord.highlight` words; `states.active` and its template colour parameter identify the currently spoken word. BB-SUB-011 / `word_highlight` refers to that active-word feature. `highlight: null` does not independently disable active-word animation. Studio exposes separate Active Word and Emphasis controls; no frozen schema change is required.
Optional Style members are tri-state: **absent** ⇒ template/default, **`null`** ⇒ explicitly none, **value** ⇒ override.
Templates contribute animation, layout mode and alignment only.

PH06-I02 (F8), applied uniformly in `bbsc_scene.c apply_style`:
| Member | Template concept | null | value |
|---|---|---|---|
| `outline` | base stroke + state stroke overrides | no stroke in any state | Style colour/width (state accent colours stay template animation) |
| `shadow` | base drop shadow + state shadow overrides | none in any state | Style shadow |
| `highlight` | `states.highlight` (words with `CueWord.highlight`) | no fill/gradient/stroke/glow colour from that state | Style colour |
| `background` | phrase box / line box / word pill | removed, together with the foreground paired with a word pill (active-state fill and stroke width), so the active word keeps the Style fill/outline | Style colour for every background colour (word pill: normal and important-word pill) |
The active-word state (`states.active`) is template animation and keeps the template's colours.

## 5. Templates (declarative data, `blueberry.template/1`)
Strict schema, bounded values, primitive whitelist, capability check, user parameters bound to JSON paths with ranges.
No scripting: script-like keys, unknown or undeclared primitives and oversized documents are refused (test M03).
Removed from the PR #8 whitelist because no contract input carries the data: `semantic.price`, `semantic.question`,
`effect.behind_subject`, `semantic.force_highlight`, `price_style`, `question_background` (IR-01) — templates needing
them are refused, never emulated. Inventory: 13 templates in `bb.tpl.core` 1.0.0 (`SUBTITLE_ENGINE.md §5`).

## 6. Threading and memory
A scene is single-threaded; distinct scenes are independent and may render concurrently (test L01: 4 threads ×
5 renders, identical output). `subtitle@1` creates a scene per request, so module instances need no locks around the
compositor. Memory plateau is checked over 120 scene cycles (K05), 150 renders (L02) and 25 module load/unload cycles
(L03).

## 7. Use by a future `render@1`
Link `bb_subtitle_compositor`; build one scene per (document, output size); call `bbsc_scene_render` at each output
frame's presentation time (media clock), composite the premultiplied frame over video. No change to this interface is
needed for that; `render@1` itself is out of PH06-I01 scope.
