# Blueberry design prototype (design-only)

Editable, reproducible source for the proposed desktop layouts. **Prototype technology only** — HTML/CSS is used to
draw and screenshot mockups; it is not, and must not become, a dependency of the production application (C99 + CUI).

| Path | Purpose |
|---|---|
| `../DESIGN_TOKENS.json` | Single source of semantic colour tokens (Dark/Light). `build.mjs` emits `out/tokens.css` from it. |
| `identity.json` | Centralized product display identity (name, logo, publisher, about). Technical IDs kept separate. |
| `src/base.css` | Shared component styles; uses semantic CSS variables only (no page-specific hex colours). |
| `src/components.mjs` | Shared component library and application shell (sidebar, top bar, buttons, inputs, tabs, panels, Kanban cards, calendar cells, timeline tracks, inspectors, flow nodes, AI conversation, overlays). |
| `src/screens/*.mjs` | One file per delivery batch; each screen is a composition of shared components plus its spec metadata. |
| `assets/fonts` | Inter + Vazirmatn (OFL, vendored woff2). |
| `assets/icons` | Vendored Lucide SVG subset (ISC). `scripts/icons.txt` lists them. |
| `assets/fixtures` | AI-generated fictional photos used as **design fixture data** only — documentation and prototype rendering; never bundled into Core resources, used as user data, presented as real analytics/provider data, downloaded at startup or shipped as UI. |
| `scripts/render.py` | Headless Chromium screenshots (1600×1000 @1x; 1280×800 for `compact` screens). `--canonical` writes every surface to its canonical path in `../layouts/` (all surfaces are owner-approved or deferred in `../APPROVAL_REGISTER.json` since 2026-12-08); `--all --outroot DIR` writes QA renders elsewhere for regression diffs. |
| `scripts/qa_geometry.py` | Browser-level layout QA (overflow, clipping, unhonoured sizes, overlap, off-screen controls, broken assets) for every built page. |
| `scripts/gen_docs.mjs` | Generates galleries, approval register table, screen specs and traceability. |
| `../navigation/routes.py` | Navigation/routing matrix source; validates rendered sidebar state. |

## Reproduce

```sh
cd docs/design/prototype
node build.mjs                         # Node ≥ 18, no npm dependencies (canonical set: 110 pages)
pip install playwright==1.48.0 pillow && python3 -m playwright install chromium
python3 scripts/render.py --canonical  # canonical PNGs -> ../layouts/ (variants/, min-size/, shared/, components/, deferred/external/)
node scripts/gen_docs.mjs && python3 ../navigation/routes.py
sh scripts/validate_all.sh             # full validation: geometry, contrast, routing, requirements, links, render sync
```

| Validation script | Checks |
|---|---|
| `scripts/qa_geometry.py` | Layout geometry and toast/Agent Dock placement on every built page |
| `scripts/qa_contrast.py` | WCAG text-contrast ratios (normal 4.5, large 3) with explicit exclusions |
| `scripts/qa_routes.py` | Routing matrix vs inventory and rendered navigation state (design contract) |
| `scripts/qa_requirements.py` | 267 frozen requirements, traceability and approval-status consistency |
| `scripts/qa_links.py` | Internal Markdown links/anchors, JSON asset paths, canonical PNG inventory, fonts, icons |
| `scripts/qa_sync.py` | Canonical PNGs equal a fresh render of the source |

Variants: `en-dark` (primary review set, every screen), and `en-light`, `fa-dark`, `fa-light` for screens flagged
`validate: true`. Every screen also builds in any variant by passing `--variants fa-dark` etc.; Persian strings
fall back to English where a screen has not been fully translated (see specifications/VALIDATION.md).
