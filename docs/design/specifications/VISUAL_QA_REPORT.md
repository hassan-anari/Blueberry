# Visual regression and layout QA report

Scope: the HTML/CSS design prototype only (`docs/design/prototype/`), rendered in headless Chromium 130 through Playwright 1.48.0. This is **not** native CUI runtime validation. Baseline: `5b59797`.

## 1. What was tested

| Set | Surfaces | Variants | Viewport | Pages |
|---|---|---|---|---|
| Desktop layouts | 46 (42 approved + 4 corrected) | EN Dark, EN Light, FA Dark, FA Light | 1600 × 1000 | 184 |
| Shared overlays | 11 | same 4 | 1600 × 1000 | 44 |
| External, deferred | 4 | same 4 | 1600 × 1000 | 16 |
| Corrected screens, minimum size | 4 | EN Dark, FA Dark, collapsed 68 px sidebar | **1280 × 800** | 8 |
| Component libraries | 2 | Dark, Light (full page) | 1600 wide | visual only |
| **Total automated pages** | | | | **252** |

## 2. Method

1. **Automated geometry** (`prototype/scripts/qa_geometry.py`, run after `node build.mjs --all-variants`). For each page it checks:
   - document overflow
   - images larger than their box
   - broken images
   - declared size not honoured
   - controls and text clipped by a non-scrolling container
   - elements escaping their panel
   - overlap of sibling panels
   - controls outside the viewport
   - text spilling out of controls
   - truncation counts
   - failed font faces

   **Explicit exclusions:**
   - fixed overlays (dialogs, drawers, toasts, the dock)
   - media boxes that crop by design (`.thumb`, `.tpl-prev`, `.canvas`, SVG)
   - `.ellipsis` / `.clamp2` truncation, which is counted separately
   - deliberate scroll regions (`overflow:auto/scroll`), which are listed per page and not treated as clipping
2. **Pixel regression**: every approved screen and variant was re-rendered from the corrected source and diffed against the approved PNG. A pixel counts as changed if any channel differs by more than 24. Changes under 200 px were treated as antialiasing and ignored.
3. **Visual inspection**:
   - The four corrected screens were inspected at full resolution in all 4 variants plus both minimum-size renders, and iterated until clean.
   - All approved desktop screens and overlays were inspected on contact sheets at 30 % scale in EN Light, FA Dark and FA Light: [qa/contact-sheets/](qa/contact-sheets/).
   - Changed approved screens were inspected as before/after crops at full resolution.
4. **Navigation state**: the sidebar active state of every desktop screen was compared with the routing matrix. Result: 46/46 match ([NAVIGATION_ROUTING.md §5](../navigation/NAVIGATION_ROUTING.md)).

## 3. Results

| Run | Pages | Pages with issues | Notes |
|---|---|---|---|
| Baseline source (`5b59797`) | 232 | **12** | SOC-03 × 4 (document overflow, 4 unhonoured thumb sizes); PLAN-01, OV-01, OV-02 FA × 2 each (undo toast off-screen in RTL); AUTO-02 EN × 2 (condition select clipped by inspector) |
| Final source | 252 | **0** | 13 deliberate scroll regions, all in minimum-size renders; no failed fonts or broken images |

### Defects found and fixed

| # | Defect | Root cause | Fix | Screens whose render changed |
|---|---|---|---|---|
| 1 | SOC-03 broken layout | `.thumb` inline in a block parent | `.thumb{display:block}` plus composer rework ([SOC03_ROOT_CAUSE.md](SOC03_ROOT_CAUSE.md)) | SOC-03; also AUTO-03 (DM preview now its intended 180 px), AGENT-01 (list progress bar now visible) |
| 2 | Undo toast off-screen in Persian | `inset-inline-start:50%` combined with `translateX(-30%)`, which does not mirror | Centred, full-width, mirror-safe wrapper | PLAN-01 (all 4 variants), OV-01 and OV-02 (PLAN-01 host) |
| 3 | Select wider than its inspector or column | Grid cell `span` without `min-width:0` | `.frow > span{min-width:0}` | AUTO-02 (EN Dark, EN Light), SET-01 (EN Dark, EN Light) |
| 4 | Source/render drift | The PLAN-04 PNG predates the shared `dir=auto` key-value fix | None needed; the current source renders the Persian hook right-aligned | PLAN-04 |

**Approved images were not overwritten.** The corrected renders are in [layouts/drafts/regression-fixes/](../layouts/drafts/README.md#targeted-re-review-of-fixes-to-approved-screens) for targeted owner re-review: AGENT-01, AUTO-02, AUTO-03, PLAN-01, PLAN-04, SET-01, OV-01, OV-02, plus 5 variant files. Every other approved screen re-rendered within the antialiasing threshold (PLAN-03: 165 px; MEDIA-02 EN Light: 23 px).

### Other checks

- **Missing assets.** 0 broken images and 0 failed fonts. Icons `sort-desc` and `form-input` are absent from Lucide 0.468.0 and render an empty placeholder (build warning; approved screens unchanged). New icons for DIR-03 (`armchair`, `lamp`, `backpack`, `panel-left-close`) were vendored.
- **Hardcoded colours.**
  - Theme chrome uses semantic tokens throughout (`var(--…)`, 155 uses in base.css).
  - The new DIR-03 viewport and SOC-03 phone frame use a new theme-independent canvas palette (`--cv-*`, base.css), which is proposed for owner confirmation.
  - Remaining literal hex values in screen sources are content data or approved canvas drawings:
    - brand palette swatches (BRAND-01, SET-01)
    - subtitle template colours (SUB-02/03)
    - axis colours and approved Director diagrams (DIR-01/02/04)
    - external-site art (WEB/OPS)
  - They were left unchanged so approved renders are not altered.
- **RTL.** On all 61 surfaces the sidebar, tabs, inspectors and breadcrumbs mirror. Time axes, flow canvas, 3D coordinates and gizmo, and playheads stay left to right, as designed. Persian digits, Jalali dates and ZWNJ render correctly in the corrected screens.
- **States.** The corrected screens show disabled (Schedule before approval, Video Editor V2), not-installed (GPU renderer, nature pack, semantic model), warning (low confidence, ±0.3 m room estimate), autosaved and approval states. Empty, error and loading states are specified per screen in SCREEN_SPECIFICATIONS.md and are not separately rendered.

## 4. Limitations

- This is HTML prototype validation, not native CUI: no DPI scaling, IME, screen reader, keyboard focus traversal or real font fallback.
- Interactive transitions are not executable. Navigation is verified as a contract and through the rendered active state only.
- Approved screens were reviewed in FA and Light on 30 % contact sheets. They were not each inspected at full resolution, and fine bidi punctuation in generated fixture strings may still need care.
- Minimum-size (1280 × 800) and collapsed-sidebar renders exist only for the four corrected screens. Other screens' minimum-size behaviour is specified, not rendered.
- Contrast was not instrumented. Secondary text `#7A776F` on the dark surface is about 3.9 : 1 and remains an owner decision.
