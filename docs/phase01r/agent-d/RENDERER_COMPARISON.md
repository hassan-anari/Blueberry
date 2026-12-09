# Renderer comparison: native compositor vs libass vs text exports

## Paths and why each exists

| Path | Engine | Used for | Why |
|---|---|---|---|
| **Native compositor** (`src/render.c`, renderer 0.2.0) | FreeType 2.14.3 + HarfBuzz 11.5.1 + FriBidi 1.0.16 (PR #4 pins), CPU, premultiplied RGBA | Lab preview, MP4 burn-in, template previews/clips | per-word state machine (upcoming/active/past/highlight/price/question), per-word animation tracks with easing and stagger, gradients, glow, layered copies, word/line/pill boxes, karaoke sweep in RTL direction, subject-mask occlusion, deterministic frames (`RENDER-DETERMINISTIC`) |
| **libass** (in PR #4's minimal FFmpeg, `ass` filter) | libass 0.17.4 | not used by the Lab; reference for the `.ass` export and for players | standard interchange; players render it themselves |
| **ASS export** (`src/export.c`) | text | handing captions to other editors/players | approximation + machine-readable report of every dropped/approximated feature |
| **SRT / TXT** | text | accessibility tracks, transcripts | no styling by definition |

## Visual comparison (same document, same template, same time)

`results/renderer/renderer_vs_libass.png` — left: native compositor; right: libass rendering the `.ass` exported by bbsi
(FFmpeg 7.1 `ass` filter, Linux sandbox, fonts supplied via `fontsdir`). Mixed-script document (`fixtures/mixed_fa.asr.json`), t = 2.27 s.

Observed:
- **Shaping and bidi**: both produce correctly joined Persian and correct LTR islands (`Excel`, `VLOOKUP`, `iOS 18`) inside RTL lines.
  Visual shaping inspection is required (not only missing-glyph counts): both outputs were inspected; joins and word order match.
- **Line breaking differs**: the compositor wraps by measured pixel width per phrase; the ASS export inserts `\N` at analysis line breaks
  and libass applies its own wrapping — neon-glow and gradient-rise break lines at different words. Reported in each `.rep.txt`.
- **Karaoke**: the native sweep fills spoken words in the template's past colour; the `\kf` export renders in libass, but colours and RTL sweep
  direction of `\kf` were not verified frame-by-frame (approximation, reported).
- **Glow, gradient, entrance blur/slide, per-word fades, layers, mixed sizes**: dropped or flattened in ASS (see reports below).
- **Font weight**: fixed in this continuation — the export previously wrote the family stem (`Vazirmatn`), so libass fell back to Regular;
  it now writes `Vazirmatn Black` / `Vazirmatn Light` etc.

## Effects not representable faithfully in ASS / SRT

From the export reports (`results/renderer/*.rep.txt`) and `src/export.c`:

| Feature | ASS | SRT |
|---|---|---|
| per-word entrance slide / stagger | dropped (`\move` per word not emitted) | — |
| entrance blur | dropped (`\blur` is static) | — |
| per-word fade/opacity | dropped | — |
| gradient fill | dropped (solid PrimaryColour) | — |
| glow (static/animated) | dropped | — |
| keyframe tracks | dropped | — |
| soft shadow | approximated as hard shadow | — |
| karaoke | approximated as `\kf` | — |
| phrase fade | approximated as `\fad(150,120)` | — |
| word pill following the active word | not representable (box style is per line) | — |
| subject-mask occlusion | not representable | — |
| Persian digits | written per digit policy (same as compositor since continuation) | same |
| everything visual | — | plain text only |

## Recommendation

Keep the native compositor as the single source of truth for preview and burned-in export (one code path, deterministic,
all template primitives). Keep ASS/SRT as **interchange exports with an explicit fidelity report**, never as the preview path.
libass stays in the FFmpeg build only because PR #4 owns that configuration; the Subtitle Lab does not need it at runtime.
