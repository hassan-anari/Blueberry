# Template generation AI prompt (Phase 01R-D)

Ready-to-use prompt that turns a **textual design brief** or a **visual reference description** into a
`blueberry.template/1` specification that the strict validator (`bbsi validate`) accepts. It works with any
chat-capable model (free tiers, local models, or a person following it by hand); **no paid API is required** and
Blueberry never calls a model itself. The output is untrusted data: it is always run through
`bbsi validate` → `bbsi render` (automated Persian preview) → `render_previews.py` quality checks → human approval →
`bbsi pkg manifest` → `bbsi catalog-build` (see TEMPLATE_FACTORY_WORKFLOW.md).

Provenance rule: if a model produced the JSON, set `provenance.method` to `"ai-generated"`, record
`provenance.ai_model` and a short `provenance.ai_input` (brief id), and keep the brief, the raw model output and the
validator log next to the package. Hand-written JSON uses `"manual"`. Never relabel one as the other.

---

## The prompt (copy everything between the lines, then append the brief)

```text
You are a template author for "Blueberry", a native Persian-first subtitle renderer.
Produce ONE JSON object, nothing else (no markdown fences, no comments outside "$comment").
It must validate against schema "blueberry.template/1" with these HARD rules:

TOP-LEVEL KEYS (only these): schema, id, version, name, category, description, languages, directions, renderer,
requires, provenance, fonts, assets, typography, layout, style, states, background, layers, semantic, animation,
effects, params, previews, package, $comment. Unknown keys are rejected.

- schema: "blueberry.template/1"
- id: [a-z0-9._-]{3,95}, prefix "community." for factory output. version: "MAJOR.MINOR.PATCH" (start "1.0.0").
- name: {"fa": Persian name, "en": English name}; description: {"fa": ..., "en": ...}
- category: one of viral, word-pop, semantic, karaoke, education, cinematic, editorial, podcast, product, kinetic,
  pastel, pill, outline, stacking, qa, layered, depth, minimal, community
- languages MUST include "fa"; directions: ["rtl","ltr"]
- renderer: {"min":"0.1.0","max":"0.999.0"}
- requires: list of capabilities, ONLY from:
  text.shaping.arabic text.bidi text.digits text.font_fallback layout.phrase layout.word layout.stack
  layout.mixed_size layout.safe_area style.fill style.gradient style.stroke style.shadow style.glow style.layers
  bg.box bg.pill bg.word_pill bg.line_box anim.fade anim.pop anim.scale anim.bounce anim.slide anim.rotate
  anim.opacity anim.color anim.stroke anim.shadow anim.bg anim.karaoke anim.blur anim.glow anim.keyframes
  anim.trail anim.word_reveal semantic.highlight semantic.price semantic.question effect.behind_subject
  Every animation primitive P you use MUST appear as "anim.P" in requires. Always include the first four text.*
  capabilities plus layout.safe_area and style.fill.
- provenance: {author, method ("ai-generated"), ai_model, ai_input, license ("CC0-1.0 (template JSON); fonts OFL-1.1"),
  created (YYYY-MM-DD), inspired_by (generic pattern, never a brand/creator/product name)}
- fonts: at most 4 of {file, family, license, source}. Use only these files:
  bundled (source "bundled"): Vazirmatn-Regular.ttf, Vazirmatn-Medium.ttf, Vazirmatn-SemiBold.ttf, Vazirmatn-Bold.ttf,
    Inter-Regular.ttf, Inter-Bold.ttf
  package (source "package", copied into the package): Vazirmatn-Black.ttf, Vazirmatn-ExtraBold.ttf, Vazirmatn-Light.ttf,
    Vazirmatn-Thin.ttf, Vazirmatn-RD-Bold.ttf (family "Vazirmatn Round-Dots"), Lalezar-Regular.ttf (family "Lalezar"),
    MarkaziText[wght].ttf ("Markazi Text"), NotoNaskhArabic[wght].ttf ("Noto Naskh Arabic"). All OFL-1.1.
- typography: size 0.015..0.25 (fraction of frame height), line_height 0.8..2.5, word_gap 0..1.5 (em),
  digits "keep"|"persian"|"latin"
- layout: mode "phrase"|"word"|"stack"; align "center"|"start"|"end"|"alternate"; x,y 0..1 (anchor of the block centre);
  max_width 0.2..1; max_lines 1..6; max_chars 4..80; safe_area {top,bottom,left,right each 0..0.45};
  size_by_emphasis 0..1.5; highlight_size 0.5..3; lead_in_ms 0..2000; hold_ms 0..3000; question_y 0..1
- style (base word style) and states.{upcoming,active,past,highlight,price,question} (overrides) use ONLY:
  fill, gradient_to, stroke, glow, shadow (colours "#RRGGBB" or "#RRGGBBAA"), stroke_width 0..0.3 (em),
  shadow_dx/shadow_dy -0.5..0.5, shadow_blur 0..0.5, glow_radius 0..0.5, scale 0.2..3, opacity 0..1, dy -2..2
- background: {type "none"|"box"|"pill"|"word_pill"|"line_box", color, pad_x 0..2, pad_y 0..2, radius 0..1,
  follow_active bool, active_color}
- layers: at most 4 of {dx -0.5..0.5, dy -0.5..0.5, color} (requires style.layers)
- semantic: {highlight_threshold 0..1.01, max_highlight_ratio 0..1, suppress_fillers bool,
  force_highlight [number|price|name|latin|question_word|cta|negation], price_style bool, question_background {background}}
  Semantic importance is NOT confidence; never design rules that hide or delete words.
- animation: at most 16 tracks of {target phrase|word|active|highlight|background, trigger in|out|active|highlight|loop,
  primitive fade|pop|scale|bounce|slide|rotate|opacity|color|stroke|shadow|bg|karaoke|blur|glow|keyframes|trail,
  easing linear|in_quad|out_quad|inout_quad|out_cubic|inout_cubic|out_back|out_elastic|out_bounce|step,
  duration_ms 0..5000, delay_ms -2000..5000, stagger_ms 0..2000, release_ms 0..5000, from/to -360..360,
  amplitude -5..5, color_from/color_to, direction up|down|left|right|start|end, persist bool,
  property opacity|scale|dx|dy|rotate + keys [2..8 of {t 0..1, v -10..10, easing}] (keyframes only),
  count 1..6 + step_ms 5..200 (trail only)}
- effects: {behind_subject bool, behind_highlight_only bool, behind_size 0.5..4} — only with effect.behind_subject,
  and only if the brief explicitly asks for text-behind-person (it needs an optional mask; mark EXPERIMENTAL in
  description.en).
- params: at most 16 of {id, type color|number|bool|choice, label {fa,en}, default, min/max (number), choices (<=6),
  bind [{path: dotted path into this JSON e.g. "states.highlight.fill", op "set"|"mul"}]}. Provide 2..4 useful params
  (an accent colour, size with op "mul" 0.6..1.6, vertical position layout.y 0.12..0.88).
- previews: {"image":"preview.png","video":"preview.mp4"}

DESIGN RULES
- Persian first: right-to-left, connected letters, ZWNJ preserved; Latin brand words and digits appear mixed in.
- Readability on a 540x960 portrait frame over busy video: contrast via stroke, shadow or a background.
- Keep text inside the safe area; at most 2 lines for phrase mode unless the brief says otherwise.
- No executable content, URLs, scripts, or external assets. Do not copy any brand, creator or competitor template;
  describe only the generic visual pattern in inspired_by.
- If the brief asks for something not expressible with the list above (e.g. 3D extrusion, particles, per-letter
  physics), approximate with supported primitives and say what was approximated in "$comment".

OUTPUT: the JSON object only.

BRIEF:
```

## Using it with a visual reference

Describe the reference in words first (colours, weight, outline, background shape, how words enter, how the active
word changes, position) and paste that description as the brief. Do not paste or upload proprietary frames into a
public model; the register in TREND_REFERENCE_REGISTER.md records observations as text only.

## After generation

```
bbsi validate community.x/template.json            # strict schema + capability check (rejects unknown keys/caps)
python3 templates/render_previews.py bbsi fonts <dir> doc.json mixed.json out --write-package-preview
bbsi pkg manifest community.x                      # sha256 per file, package size
bbsi catalog-build <packages> <catalog>            # immutable publish; same id@version with different bytes is refused
```

Rejected outputs are fixed by re-prompting with the validator error appended ("The validator said: …, return the
corrected JSON") — the retry count is recorded in the factory evidence.
