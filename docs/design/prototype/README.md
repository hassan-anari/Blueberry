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
| `assets/fixtures` | AI-generated fictional photos used as **design fixture data** only. |
| `scripts/render.py` | Headless Chromium screenshots (1600×1000 @1x) → `../layouts/drafts/`. |

## Reproduce

```sh
cd docs/design/prototype
node build.mjs                         # Node ≥ 18, no npm dependencies
pip install playwright==1.48.0 && python3 -m playwright install chromium
python3 scripts/render.py              # writes ../layouts/drafts/*.png and drafts/variants/<variant>/*.png
node build.mjs --only PLAN-01 && python3 scripts/render.py --only PLAN-01   # single screen
```

Variants: `en-dark` (primary review set, every screen), and `en-light`, `fa-dark`, `fa-light` for screens flagged
`validate: true`. Every screen also builds in any variant by passing `--variants fa-dark` etc.; Persian strings
fall back to English where a screen has not been fully translated (see specifications/VALIDATION.md).
