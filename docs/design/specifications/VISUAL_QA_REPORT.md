# Visual regression and layout QA report — final design closure (2026-12-08)

Scope: the HTML/CSS design prototype only (`docs/design/prototype/`). This is **not** native CUI validation, accessibility certification or runtime navigation testing. Previous report (baseline `5b59797`, 252 pages, 12 → 0 geometry issues) is superseded by this one; its raw results remain in [qa/qa_geometry_baseline_5b59797.json](qa/qa_geometry_baseline_5b59797.json) and [qa/qa_geometry_final.json](qa/qa_geometry_final.json) (7951d22).

The source revision validated is the closure head recorded in [../HANDOFF.md](../HANDOFF.md). Raw results of the final run: [qa/closure-2026-12-08/](qa/closure-2026-12-08/).

## 1. Environment and commands

| Item | Value |
|---|---|
| Browser | Chromium 130.0.6723.31 (headless) via Playwright 1.48.0 (Python 3.12.16) |
| Build | Node 22.23.5, `node build.mjs` (no npm dependencies) |
| Image diff | Pillow 13.0.0 |
| Host | Linux arm64 sandbox. Re-rendering the unchanged 7951d22 source here reproduced all 110 committed images (only PLAN-03 118 px and MEDIA-02 EN Light 23 px above threshold — the same anti-aliasing noise recorded before). |
| One command | `cd docs/design/prototype && sh scripts/validate_all.sh` (exits non-zero on any failure) |

## 2. Validation matrix (derived from the source manifest, not hard-coded)

| Set | Surfaces | Variants | Pages |
|---|---|---|---|
| Full QA build (`node build.mjs --all-variants`) | 46 desktop + 11 overlays + 4 external | EN/FA × Dark/Light at 1600 × 1000 | 244 |
| | 4 compact screens (HOME-01, DIR-03, SUB-02, SOC-03) | EN Dark, FA Dark at 1280 × 800, collapsed sidebar | 8 |
| | 2 component library sheets | Dark, Light (full page) | 2 |
| **Geometry** (libraries excluded) | | | **252** |
| **Contrast** | | | **254** |
| Canonical set (`node build.mjs`) | 63 base references; 13 surfaces with EN Light/FA Dark/FA Light; 4 min-size × 2 | | **110 canonical PNGs** |
| Toast / Agent Dock targeted run | PLAN-01 (dock closed), OV-01 (dock open) | EN/FA × Dark/Light × 1600 × 1000 and 1280 × 800 | 16 |

## 3. Results

| Check | Script | Coverage | Result |
|---|---|---|---|
| A. Geometry and layout | `qa_geometry.py` | 252 pages | **PASS — 0 pages with issues** |
| A′. Toast vs Agent Dock | `qa_geometry.py` (toast check) | 16 pages | **PASS** (the same check flags all 4 OV-01 pages of 7951d22 as “obscured by Agent Dock”) |
| B. Contrast | `qa_contrast.py` | 254 pages, 25,375 measured text runs | **PASS — 0 failing runs**; minimum measured ratio ≥ 4.5 : 1 normal / ≥ 3 : 1 large |
| C. Routing contract | `qa_routes.py`, `navigation/routes.py` | 46 routes, 720 checks; sidebar 46/46 | **PASS** |
| D. Assets and internal links | `qa_links.py` | 23 Markdown files / 777 links, 541 JSON paths, 110 canonical PNGs, fonts, 272 icons | **PASS — 0 unresolved** |
| E. Requirements and traceability | `qa_requirements.py` | 267 requirements, 2,378 checks | **PASS** |
| F. Source ↔ canonical render sync | `qa_sync.py` | 110 canonical PNGs | **PASS** (≤ 200 px over threshold per page) |
| F′. Visual regression vs approved baseline | [qa/regression-2026-12-08.json](qa/regression-2026-12-08.json) | 110 pages | **PASS — every change explained** (§4) |

### A. Geometry — what is checked and excluded

Checks per page: document overflow; images larger than their box; broken images; declared size not honoured; controls and text clipped by a non-scrolling container; elements escaping their panel; sibling panel overlap; controls outside the viewport; text spilling out of controls; failed font faces; **new:** actionable toast inside the viewport and workspace, not under the sidebar and not obscured by an open Agent Dock, with its action button inside the toast. Explicit exclusions (unchanged): fixed overlays except dialogs/drawers; media boxes that crop by design (`.thumb`, `.tpl-prev`, `.canvas`, SVG); `.ellipsis`/`.clamp2` truncation (counted: 63 truncations); deliberate scroll regions (listed per page, in minimum-size renders). Missing icons now fail the build (`build.mjs`).

### B. Contrast — measurements and exclusions

WCAG 2.x ratio of computed text colour (SVG: fill) against the alpha-composited effective background; 4.5 : 1 normal, 3 : 1 large (≥ 24 px, or ≥ 18.66 px bold).

| Role / pair | Before | After |
|---|---|---|
| `textMuted` dark on background / surface / elevated | 5.04 / 4.70 / **4.34** (`#8A867C`) | 5.42 / 5.07 / 4.63 (`#8F8B80`) |
| `textMuted` light on background / surface / elevated | **4.36** / 4.72 / **3.98** (`#73716A`) | 5.13 / 5.49 / 4.68 (`#686660`) |
| DIR-05 teleprompter past line (46 px, large) on canvas `#111110` | **2.82** (`#5E5C55`) | 3.05 (`#636159`) |
| DIR-05 Light: badge / scene button on the dark canvas | **3.00 / 1.08** (light roles) | dark roles via `.cv-scope` |
| MEDIA-02 Light: canvas badges | **3.14 / 3.29** | dark roles via `.canvas` |
| `textSecondary` dark / light (unchanged) | ≥ 7.52 / ≥ 4.92 | unchanged |

Before the fix: 363 failing runs on 139 pages (mostly the fixture label, tab counts and breadcrumb separators in Light, which all use `textMuted`). The “3.9 : 1” noted in the previous report is the SET-01 palette editor's example of a rejected user colour (`#7A776F`), shown with its warning; it is the documented validation state and stays (excluded as *content*, `data-contrast-demo`).

Exclusions (reported, never counted as passes): *disabled* 514 runs (WCAG exempts inactive components; not brightened); *content* 148 (subtitle/caption previews, swatches, the SET-01 demo); *image* 660 (text over photos/thumbnails/video and SVG canvas annotations — visually inspected: overlays use scrims, canvas labels use `--cv-text`). Focus indicators and essential boundaries were not changed: `focus`/`accent` dark ≥ 8.87 : 1 on all surfaces.

### C. Routing — contract, not runtime

Route uniqueness; matrix ⇄ inventory 1:1 (46 desktop routes, HOME-01 `home`, DIR-03 `director/:id/scene/:scene`, SUB-02 `subtitles/:id`, SOC-03 `publish/:id` unchanged); 281 referenced screen IDs valid; 106 overlay references defined; parent module and sidebar entry for every screen; rendered sidebar active state 46/46; module tab or breadcrumb 36/36; Video Editor V2 disabled and never active on all 41 shell screens; identity context (content/scene/subtitle project/post + revision) for HOME-01, DIR-01, DIR-03, PLAN-04, SUB-02, SUB-04, SOC-03. **Not tested:** click-through navigation, Back behaviour and runtime context preservation — the prototype is static; these are Phase 02 native tests.

### D. Assets and links

Every relative Markdown link/image and `#anchor` in docs/design, AGENTS.md and docs/freeze/README.md resolves; every JSON asset path in SCREEN_INVENTORY.json, APPROVAL_REGISTER.json and TRACEABILITY.json exists; every canonical PNG exists, is produced by the source manifest and matches the inventory path; no stale canonical PNG; fonts (Inter, Vazirmatn) and all 272 vendored Lucide 0.468.0 icons present. After the file promotion the check found 2 stale links (SOC03_ROOT_CAUSE.md → old draft path; this report → the removed re-review anchor); both fixed by pointing to the canonical files, not by deleting references.

### E. Requirements

267 unique requirements (V1 251 / V2 9 / Future 7) — `docs/freeze/FEATURE_INVENTORY.json` byte-identical to the freeze `349a0fd` (IDs, versions, priorities, implementation statuses all `NOT_IMPLEMENTED` as frozen). Coverage = frozen set, no unknown or duplicate IDs, no duplicate screen IDs or routes, surfaces 46/11/4 (+5 cross-cutting, 2 disabled, 1 deferred), all cross-cutting surfaces still mapped. 246/251 V1 requirements have a visual reference; the other 5 (BB-CORE-001, BB-CORE-002, BB-AGT-001, BB-AGT-011, BB-AGT-015) are cross-cutting only. Register: 63 base references (59 owner-approved, 4 deferred), consistent with SCREEN_INVENTORY.json and TRACEABILITY.json.

## 4. Visual regression — every changed canonical image and why

Reference: the owner-approved bytes (7951d22 approved files + promoted drafts and regression fixes, commit `8492f03`). Changed pixel = any channel differs by more than 24.

| Change | Images | Reason |
|---|---|---|
| Fixture label text (bottom trailing corner, 24 × 420 px) | 107 of 110 | “Draft proposal — not owner-approved” → “Owner-approved design reference — not production UI” (FA likewise). Muted-text token change is below the threshold elsewhere. |
| HOME-01 FA Dark, FA Light, FA Dark min-size | 3 | Week strip = calendar week Sat 5 – Fri 11 Dec (14–20 Azar), today highlighted; EN already Mon 7 – Sun 13. [evidence](qa/HOME-01-fa-week-before-after.png) |
| OV-01 | 1 | Toast moved into the free workspace, clear of the open Agent Dock. [evidence](qa/OV-01-toast-before-after.png) |
| SOC-02, OV-11 (SOC-02 host) | 2 | Queued Story row: “Stories not verified · manual publish fallback”. [evidence](qa/SOC-02-story-state-before-after.png) |
| MEDIA-02 EN Light, FA Light | 2 | Canvas toolbar/badges use dark roles in Light (contrast). [evidence](qa/MEDIA-02-light-canvas-controls-before-after.png) |
| PLAN-03 | 1 | 118 px anti-aliasing noise, identical when re-rendering the unchanged source. |
| Component libraries (Dark, Light), DIR-05 | 3 | No pixel above threshold. |

No other layout, proportion, hierarchy, navigation, typography or control placement changed. OV-02 was checked specifically: the toast stays under the search scrim (no stacking change). Changed areas were inspected at full resolution (crops in [qa/](qa/)).

## 5. Limitations

- HTML prototype validation only: no native CUI rendering, Windows DPI scaling, IME, keyboard focus traversal, screen reader or real font fallback.
- Navigation is validated as a design contract and rendered active states; no runtime click-through, Back or context-preservation test.
- Minimum-size renders exist for the four compact screens (plus the targeted PLAN-01/OV-01 QA run); other screens' minimum-size behaviour is specified, not rendered.
- Contrast is measured on rendered prototype colours; text over photos/canvas drawings is inspected visually, not computed. Not an accessibility certification.
