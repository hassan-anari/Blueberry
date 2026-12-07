# Product layout and design — frozen design baseline

Status: **design frozen — owner-approved final design (2026-12-08)**; implementation pending (Phase 02). Based on Architecture Freeze 349a0fdf213e6e9535d27131a058e67c04b7a68e (PR #5). 46 desktop screen archetypes, 11 reusable overlay families, 4 separate web/ops surface archetypes; 5 cross-cutting contracts and 3 disabled/deferred groups are not screens. All 267 freeze requirements mapped; 251 V1, 16 deferred. Counts describe layout families, not screenshots, tabs, responsive states or separate auth wizard steps. Revised three-screen visual pilot direction approved; final screen designs, native behavior and implementation remain pending.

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

## Design status — final owner approval, design frozen (2026-12-08)

The second-agent design system is the canonical visual and structural reference: one shell, one component system, one token set. **Design approval is not implementation acceptance**; native implementation is Phase 02.

- [Canonical owner-approved gallery](layouts/README.md) — 46 desktop archetypes, 11 shared overlay families, 2 component libraries (Dark/Light) + 4 deferred external surfaces = 63 base design references; 110 canonical PNGs (primary EN Dark, EN Light/FA Dark/FA Light validation variants, 1280 × 800 minimum-size renders).
- [Deferred external surfaces](layouts/deferred/README.md) — WEB-01, WEB-02, OPS-01, OPS-02 (visually acceptable, development deferred).
- [Approval register](APPROVAL_REGISTER.json) · [as table](specifications/APPROVAL_REGISTER.md) · [Owner decisions (final)](specifications/OWNER_DECISIONS.md)
- [Design tokens](DESIGN_TOKENS.json) — theme roles, theme-independent editor canvas palette (`canvas`, `--cv-*`), contrast targets, System/Dark default.
- [Navigation and routing matrix](navigation/NAVIGATION_ROUTING.md) — design contract; prototype navigation is static.
- [Final visual QA and validation report](specifications/VISUAL_QA_REPORT.md) · [Theme/localization validation](specifications/VALIDATION.md) · [SOC-03 root cause](specifications/SOC03_ROOT_CAUSE.md)
- [Editable design source](prototype/README.md) · [Specifications](specifications/README.md) · [Traceability](specifications/TRACEABILITY.md)
- History (not canonical): [2026-12-07 pilots](layouts/history/pilot-2026-12-07/) and the [rejected SOC-03 render](layouts/history/rejected/SOC-03-Post-Composer-5b59797.png). The former draft galleries are closed ([path map](layouts/drafts/README.md)).

Open gates (not design decisions): native CUI validation (DPI, IME, focus, screen reader, navigation), Instagram capability verification, optional resource packs, release signing and update trust — see [specifications/OWNER_DECISIONS.md](specifications/OWNER_DECISIONS.md#still-open--not-design-decisions-carried-to-phase-02-and-release).
