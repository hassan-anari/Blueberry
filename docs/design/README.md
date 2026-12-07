# Product layout — design planning checkpoint

Status: owner-approved visual direction and lightweight distribution policy; detailed layouts and implementation still pending. Based on Architecture Freeze 349a0fdf213e6e9535d27131a058e67c04b7a68e (PR #5, not merged). 46 desktop screen archetypes, 11 reusable overlay families, 4 separate web/ops surface archetypes; 5 cross-cutting contracts and 3 disabled/deferred groups are not screens. All 267 freeze requirements mapped; 251 V1, 16 deferred. Counts describe layout families, not screenshots, tabs, responsive states or separate auth wizard steps. Revised three-screen visual pilot direction approved; final screen designs, native behavior and implementation remain pending.

- [Screen inventory](SCREEN_INVENTORY.md)
- [Machine-readable mapping](SCREEN_INVENTORY.json)
- [Navigation and layout proposal](NAVIGATION_AND_LAYOUT.md)
- [Handoff](HANDOFF.md)

## Owner-approved direction (2026-12-07)

- [Visual direction](VISUAL_DIRECTION.md) — Warm Minimalist Creative Workspace, Dark/Light/System, visual-first hierarchy.
- [Initial design tokens](DESIGN_TOKENS.json) — starting palette and component metrics; actual contrast/layout validation pending.
- [Distribution and updates](DISTRIBUTION_AND_UPDATES.md) — Core-only initial download, user-triggered optional modules, verified in-app GitHub Releases updates; supplements Freeze F02/F11 and CORE-015/017–019.

## Revised pilot acceptance

- [Theme and branding](THEME_AND_BRANDING.md) — independent Dark/Light palette customization, semantic token resolver, centralized owner-configurable product identity. Blueberry remains a working name.
- Revised restrained-accent Overview / Director / Subtitle visual direction accepted in conversation. Continue remaining 43 desktop designs using the same direction. Reference images are now stored in the [approved layout gallery](layouts/README.md); do not infer functionality from mockups.

## Approved layout gallery

[Open the approved layout images](layouts/README.md) — 3/46 desktop archetypes, original revised Dark/EN PNGs; remaining 43 and Light/FA validation pending.

## Proposed layouts (drafts, not owner-approved) — 2026-12-07

- [Draft gallery with navigation](layouts/drafts/README.md) — 43 new desktop archetypes (all remaining), 11 shared overlay families, 4 external surfaces, EN/FA × Dark/Light validation variants, component state sheets.
- [Editable design source](prototype/README.md) — shared tokens → CSS, identity config, component library, application shell, per-batch screen sources, reproducible render scripts.
- [Specifications](specifications/README.md) — screen interaction specs, component specs, traceability register, validation report, open owner decisions.
