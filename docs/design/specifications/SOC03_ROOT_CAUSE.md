# SOC-03 Post Composer — root cause and correction

Status: corrected and **owner-approved 2026-12-08** (canonical). Rejected render kept as historical defect evidence: [layouts/history/rejected/SOC-03-Post-Composer-5b59797.png](../layouts/history/rejected/SOC-03-Post-Composer-5b59797.png). Canonical render: [layouts/SOC-03-Post-Composer.png](../layouts/SOC-03-Post-Composer.png) (its former draft path, `layouts/drafts/SOC-03-Post-Composer.png`, exists at 7951d22).

## What was measured (not assumed)

The built prototype page `out/en-dark/SOC-03-Post-Composer.html` from baseline `5b59797` was loaded in headless Chromium at 1600 × 1000, and the DOM geometry and computed styles were read:

| Element | Declared size | Rendered size | Computed `display` |
|---|---|---|---|
| Cover thumb 1 (`creator-talk.jpg`, 9:16 fixture) | `width:50px;height:70px` | **960 × 1720** | `inline` |
| Cover thumbs 2–4 (16:9 fixtures) | `width:50px;height:70px` | **960 × 535** each | `inline` |
| Document | 1600 × 1000 viewport | **4206 × 1944** scroll size | — |

The three columns themselves were sized correctly (360 px / 1fr / 340 px). The defect was the cover strip.

## Root cause

1. `.thumb` (shared component, `base.css`) is rendered as a `<span>` and **declared no `display` value**, so it is `display:inline`. It only behaved as a box when its parent was a flex or grid container, because flex/grid items are blockified. Every earlier use was inside a flex row, which hid the latent bug.
2. In SOC-03 the cover strip wrapped each thumb in `<span style="display:block;flex:none;…">` so it could carry the selection outline. Inside that block wrapper `.thumb` stayed **inline**. Per CSS 2.1 §10.3.1 / §10.6.1, `width` and `height` do not apply to non-replaced inline elements, so the 50 × 70 box was ignored.
3. The `<img>` inside uses `width:100%;height:100%`. With no sized block to resolve against, it fell back to its **intrinsic size** (960 × 1720 and 960 × 535). The `flex:none` wrappers then grew to the image size, and the cover row overflowed the 360 px column. The column was not a clipping or scroll container, so the images painted across the caption editor, the readiness panel and below the viewport. The document grew to 4206 × 1944, and the Reel preview and controls appeared clipped and overlapped.
4. **Why it shipped:** the render script only checked that each screenshot was produced. SOC-03's visual check was made on a render from before the cover-strip markup change, and the screen was not re-inspected afterwards. There were no geometry assertions.

## Correction (in the editable source, not the PNG)

- **Component level** (`src/base.css`): `.thumb { display: block; … }`, so a thumb now honours its box in any parent. This changed the renders of approved screens with the same latent pattern (AUTO-03 DM preview, AGENT-01 list progress). Those renders are listed for targeted re-review; the approved files are unchanged.
- **Composer** (`src/screens/06-subtitle-publishing.mjs`):
  - The preview is sized by `height:100%; max-height:520px; aspect-ratio:9/16` inside a `min-height:0` canvas, giving 283 × 510 in the 360 × 720 canvas. Nothing has a fixed pixel height that can overflow.
  - The cover strip uses fixed 50 × 70 thumbs, which now honour their box.
  - The caption overlay is inset clear of the Reel action icons. The handle is isolated with `<bdi dir="ltr">`.
  - The caption editor height is set so that hashtags are not clipped. Hashtag chips (add, remove, suggested) and a CTA select were added, as the brief's "CTA and hashtag controls" asked.
  - A History section fills the readiness column. Schedule stays disabled until approval.
  - At minimum size the centre column becomes a deliberate scroll region (`.scrolly`), and rows that would overflow wrap.
- **Process**: `scripts/qa_geometry.py` adds browser-level checks. These cover a declared size that is not honoured (`sizeMismatch`), document overflow, images larger than their box, content clipped by non-scrolling containers, elements escaping their panel, overlap of sibling panels, controls outside the viewport, text spilling out of controls, broken images and failed fonts. Intentional overlays and scroll regions are excluded explicitly. On the baseline source this check flags SOC-03 in all four variants (`docOverflow`, 4 × `sizeMismatch`).

## Evidence after the fix

| Check | Baseline 5b59797 | After |
|---|---|---|
| Document size, EN Dark | 4206 × 1944 | 1600 × 1000 |
| Cover thumbs | 960 × 1720 / 960 × 535, `inline` | 50 × 70, `block` (all 4) |
| Reel preview | clipped | 283 × 510 (exact 9:16) in a 360 × 720 canvas |
| `qa_geometry.py`, SOC-03 × 4 variants + 2 min-size | 6 issues per variant | 0 |
| Visual inspection | — | EN Dark, EN Light, FA Dark, FA Light and min-size EN/FA reviewed at full resolution |

Raw results: [qa/qa_geometry_baseline_5b59797.json](qa/qa_geometry_baseline_5b59797.json), [qa/qa_geometry_final.json](qa/qa_geometry_final.json).
