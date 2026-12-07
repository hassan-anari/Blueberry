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

## Design status — owner review reconciled (2026-12-07)

The second-agent design system is the canonical visual and structural reference: one shell, one component system, one token set. The original pilots are historical.

- [Owner-approved gallery](layouts/README.md) — 42 desktop layouts, 11 shared overlay families, 2 component libraries (Dark/Light).
- [Corrected layouts — owner re-review gallery](layouts/drafts/README.md) — HOME-01, DIR-03, SUB-02, SOC-03 in EN/FA × Dark/Light + 1280 × 800; also fixes to approved screens awaiting targeted re-review. **Not owner-approved.**
- [Deferred external surfaces](layouts/deferred/README.md) — WEB-01, WEB-02, OPS-01, OPS-02 (visually acceptable, development deferred).
- [Approval register](APPROVAL_REGISTER.json) · [as table](specifications/APPROVAL_REGISTER.md)
- [Navigation and routing matrix](navigation/NAVIGATION_ROUTING.md) — design contract; prototype navigation is static.
- [Visual regression & layout QA report](specifications/VISUAL_QA_REPORT.md) · [SOC-03 root cause](specifications/SOC03_ROOT_CAUSE.md)
- [Editable design source](prototype/README.md) · [Specifications](specifications/README.md) · [Owner decisions](specifications/OWNER_DECISIONS.md)

The design is **not frozen**: it stops at the owner re-review gate for the four corrected layouts. No production implementation is started.
