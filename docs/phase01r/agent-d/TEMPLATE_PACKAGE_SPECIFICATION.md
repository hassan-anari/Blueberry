# Template package specification — `blueberry.template/1`

Parser/validator: `spikes/subtitle_intelligence/src/template.c` (strict: unknown keys rejected at every level).
Package/catalog: `src/catalog.c`. Renderer capability whitelist: `bbsi caps` (renderer **0.2.0**).

## 1. Security boundary: data only

- A package is a **flat folder** of ≤ 32 files, ≤ 24 MiB, extensions `.json .ttf .otf .png .jpg .jpeg .webp .mp4 .txt .md` only.
  Anything else (`.dll`, `.exe`, scripts) is rejected (`PKG-REJECT-EXECUTABLE`).
- `template.json` ≤ 256 KiB, no unknown keys (a `"script"` key is rejected: `TPL-REJECT-UNKNOWN-KEY(script)`).
- File references (fonts, assets, previews) must be bare names: no `/`, `\`, `:`, `..`, leading `.` (`VAL-TPL-FONT-TRAVERSAL`,
  `VAL-TPL-FONT-DRIVE-PATH`, `VAL-TPL-PREVIEW-ABSOLUTE`). Declared assets must exist in the package (`VAL-TPL-MISSING-ASSET`).
- `manifest.json` lists SHA-256 + size of every file; installation and activation verify every hash (`CAT-TAMPER-DETECTED`).
- Every numeric field has a bounded range; NaN/overflow rejected (`TPL-REJECT-OUT-OF-RANGE`, `VAL-TPL-NUMERIC-OVERFLOW`).

## 2. Capability negotiation

`requires[]` lists every capability the template uses; each must be in the renderer whitelist, otherwise the package is rejected with
`BBSI_ECAP` before rendering (`TPL-REJECT-UNKNOWN-CAPABILITY`). Every animation primitive used must also be declared
(`TPL-REJECT-UNDECLARED-PRIMITIVE`). `renderer.min/max` bounds the renderer version (`TPL-REJECT-RENDERER-VERSION`).

Renderer 0.2.0 capabilities:

```
text.shaping.arabic text.bidi text.digits text.font_fallback
layout.phrase layout.word layout.stack layout.mixed_size layout.safe_area
style.fill style.gradient style.stroke style.shadow style.glow style.layers
bg.box bg.pill bg.word_pill bg.line_box
anim.fade anim.pop anim.scale anim.bounce anim.slide anim.rotate anim.opacity anim.color anim.stroke anim.shadow anim.bg
anim.karaoke anim.blur anim.glow anim.keyframes anim.trail anim.word_reveal
semantic.highlight semantic.price semantic.question effect.behind_subject
```

New combinations of these primitives ship as data with no application rebuild. A **new** primitive (e.g. `bg.every_word_pill`, texture
fills, particles) requires a renderer update and a new capability name; older renderers then refuse the template cleanly.

## 3. Sections

| Key | Meaning |
|---|---|
| `schema`, `id` (`[a-z0-9._-]{3,95}`), `version` (semver, immutable), `name{fa,en}`, `category`, `description{fa,en}` | identity |
| `languages`, `directions` | `["fa","en"]`, `["rtl","ltr"]` |
| `renderer{min,max}`, `requires[]` | compatibility |
| `provenance{author,method,inspired_by,license,created,ai_model,ai_input}` | `method` ∈ `manual`, `ai-assisted`, `ai-generated` |
| `fonts[{file,family,license,sha256,source}]` | 1–4 fonts; `source: bundled` (base app fonts) or `package` |
| `assets[{file,sha256,license,role}]` | ≤ 8 images; reserved (no primitive consumes them yet) |
| `typography{size,line_height,word_gap,digits}` | size relative to output height; digits `keep|persian|latin` |
| `layout{mode,align,x,y,max_width,max_lines,max_chars,safe_area{top,bottom,left,right},size_by_emphasis,highlight_size,lead_in_ms,hold_ms,question_y}` | normalised coordinates |
| `style` / `states{upcoming,active,past,highlight,price,question}` | fill, gradient_to, stroke(+width), shadow(+dx,dy,blur), glow(+radius), scale, opacity, dy |
| `background{type: box|pill|word_pill|line_box, color, pad_x, pad_y, radius, follow_active, active_color}` | shapes |
| `layers[{dx,dy,color}]` | ≤ 4 offset copies (layered/3D look) |
| `semantic{highlight_threshold,max_highlight_ratio,suppress_fillers,force_highlight,price_style,question_background}` | uses semantic scores; never alters text |
| `animation[]` | tracks: `target` phrase|word|active|highlight|background, `trigger` in|out|active|highlight|loop, `primitive`, `easing` (linear, in/out/inout quad, out/inout cubic, out_back, out_elastic, out_bounce, step), `duration_ms`, `delay_ms`, `stagger_ms`, `release_ms`, `from`, `to`, `amplitude`, `color_from/to`, `direction`, `keys[{t,v,easing}]` (2–8) |
| `effects{behind_subject,behind_highlight_only,behind_size}` | experimental subject-mask effect |
| `params[]` | ≤ 16 user parameters (below) |
| `previews{image,video}` | bare file names inside the package |

## 4. Parameters

`{id, type: color|number|bool|choice, default, min, max, choices, label{fa,en}, bind[{path, op: set|mul}]}`.
Bindings may target only presentation sections (`typography. layout. style. states. background. semantic. effects.`) and, since
renderer 0.2.0, an **existing** animation track's `color_to|color_from|amplitude|duration_ms` via `animation.<index>.<field>`
(`TPL-BIND-ANIMATION-FIELD`; bad index / primitive change rejected). Values are validated against bounds (`PARAM-REJECT-OUT-OF-RANGE`).
The collection harness verifies that **every** declared parameter visibly changes rendered frames.

## 5. Versioning and pinning

A published `id@version` is immutable: republishing different content under the same version is refused by `catalog-build`
and by installation (`CAT-IMMUTABLE-VERSION`, Factory `V-05`). Projects store `id`, `version`, `sha256`, `params`; updates install
side by side; activation chooses the default for *new* projects; a missing pinned version is an explicit error (`CAT-MISSING-VERSION`).
