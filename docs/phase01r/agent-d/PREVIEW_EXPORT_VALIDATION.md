# Preview / export validation

Question: does the Lab preview (360x640, `bb_subtitle_lab`) show the same captions as the burned-in export (1080x1920)?
The two paths call the same functions (`bbsi_video_frame_at` → `bbsi_render_frame` → `bbsi_composite_over`) but that was **not**
taken as proof; geometry, frames and timing were measured. Harness: `ci/template_collection.py` (section "preview/export"),
`ci/media_tests.py`, `bbsi layout` (normalised word boxes).

Windows numbers: CI run 47659665084 (windows-2025, source 27902a6), file `results/windows_ci_run1/collection/collection.json`.
Linux sandbox numbers were identical for geometry and within 1 dB for codec PSNR.

## 1. Layout (geometry) — layout differences

Word boxes from `bbsi layout` at 360x640 and 1080x1920, compared in normalised coordinates (fraction of frame), long Persian
document (`fixtures/long_fa.asr.json`, 2 lines per phrase):

| Template | max normalised |Δ| of x / y / width over all words | line + phrase assignment |
|---|---|---|
| karaoke (Vazirmatn Bold, stroke) | 0.00185 | identical |
| mixed-size-editorial (mixed sizes, highlight scaling) | 0.0037 | identical |
| gradient-rise (post-build, ExtraBold, blur/slide) | 0.00371 | identical |

0.0037 of 360 px = 1.3 px at preview size: hinting/rounding of glyph advances at the smaller pixel size. **No layout difference**:
same line breaks, same phrase grouping, same anchors and safe area (safe-area rectangle differs by < 0.001 normalised).

## 2. Pre-encode compositor frames — rasterisation differences

Overlay rendered at 360x640 vs rendered at 1080x1920 and Lanczos-downscaled to 360x640, gradient background, same timestamps:

| Template | PSNR (dB) at 3 timestamps |
|---|---|
| karaoke | 31.54 / 32.34 / 35.09 |
| mixed-size-editorial | 33.74 / 40.08 / 35.66 |
| gradient-rise | 38.84 / 43.48 / 43.71 |

These are **not** pixel-identical and are not expected to be: glyphs are rasterised at a different pixel size (stroke and
blur radii are relative to the em size, so edge anti-aliasing differs). Pre-encode frames at the **same** size are byte-identical
across runs (`RENDER-DETERMINISTIC`), which is what makes the export reproducible.

## 3. Preview path vs decoded export — codec differences

`bbsi frame` (decode + composite: the Lab's preview code path) vs the exported MP4 decoded at the same timestamps on the 30 fps output grid,
both at 540x960 (Windows encoder `h264_mf`, Linux `libx264`):

| Template | PSNR (dB), Windows h264_mf |
|---|---|
| karaoke | 39.26 / 38.07 / 38.94 |
| mixed-size-editorial | 39.40 / 39.52 / 38.95 |
| gradient-rise | 39.42 / 39.48 / 38.95 |

Uniform ~39 dB across templates = H.264 at 6 Mbps quantisation, not caption differences. **Final encoded output is not
pixel-identical to the preview** and is not claimed to be.

## 4. Timing

- The preview evaluates captions at the displayed frame's timestamp on the export grid (`t_k = k·den/num`); the exporter uses the same grid.
- VFR mapping: the frame shown at t is the last decoded frame with pts ≤ t (`VFR-PTS-MAPPING`: t=500 ms → pts 466.667 ms on the 21.8 fps VFR fixture).
- Export duration equals source duration within one output frame for 24/30/60 fps, VFR and rotated sources (`EXPORT-*`, Windows PASS).
- A/V: flash/beep fixture, three events, offset 0.0 ms in the source and in the export after PCM→AAC transcode (`AV-SYNC`, Windows PASS).

## 5. Other cases

| Case | Evidence |
|---|---|
| word reveal boundaries / highlight transitions | template collection renders 20+ timestamps per template across word boundaries; parameter checks compare those frames |
| multi-line Persian, mixed script | layout comparison above uses 2-line Persian; mixed-script frame in every package preview |
| different fonts | 7 font families across the compared templates (Vazirmatn weights, Lalezar, Markazi, Noto Naskh) |
| template parameter changes | every parameter of every package changes rendered frames (collection harness) |
| reloaded projects | Lab `save_reload` (byte-identical serialisation) + Factory `V-03` (pinned project renders a byte-identical frame after a template update) |
| optional masks | per-frame mask sequence path in the exporter (`--mask-dir`, indexed by output frame); see SUBJECT_SEGMENTATION_REPORT.md |
| visual inspection | `results/windows_ci_run1/lab/lab_en.png`, `lab_fa.png` (Lab preview), `collection/contact_sheet.png` |

## Verdict

Preview and export are equivalent in layout (≤ 0.004 normalised), timing (same frame grid) and content; remaining differences are
rasterisation scale (preview is smaller) and H.264 encoding.
