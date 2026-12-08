# Blueberry — Warm Minimalist Creative Workspace

Owner-approved direction, 2026-12-07. The owner accepted the revised three-screen Dark-mode pilot direction after requesting less beige emphasis. This records the accepted style baseline, not pixel-perfect approval or final component-level acceptance.

## References and selection

The owner supplied four reference images and their Dribbble links. Use them as inspiration, not copied assets/layouts or product parity claims.

| Reference | Adopt | Avoid |
|---|---|---|
| [TraceRocket](https://dribbble.com/shots/27815966-TraceRocket-ERP-Web-Dashboard-for-Aerospace) | Flat neutral structure, quiet dividers, compact collapsible navigation, restrained status colors | Dense industrial tables, tiny text, unexplained icon-only actions |
| [Finance Dashboard](https://dribbble.com/shots/27567784-Finance-Dashboard-Design) | Clear metric hierarchy, meaningful large numbers, simple charts, varied visual emphasis | Oversized empty cards, orange-heavy branding, rounded web-app decoration |
| [Transcope](https://dribbble.com/shots/27389630-Enterprise-Logistics-Web-Dashboard) | Primary visual inspiration: warm graphite, sand accent, layered surfaces, purposeful imagery | Repeated dense cards, promotional banners, overly small labels |
| [Shakuro CRM](https://dribbble.com/shots/27319724-CRM-Dashboard-for-Team-Workflow-Management) | Light mode, quiet components, contextual selection actions, subtle table structure | Table-first design for every module |

The earlier 40/30/20/10 weighting is qualitative inspiration, not a design metric. No reference artwork is licensed for reuse by this approval.

## Theme and token baseline
Dark is the primary visual identity; Light and System are first-class modes. Default initial mode (owner-confirmed 2026-12-08): System, falling back to Dark if detection fails; user choice persists locally. Dark/Light switching must not reset editor state, reload unnecessary engines or lose focus. Canvas/video/3D may use neutral dark working surfaces in either theme. Theme-independent media colors must not be changed by chrome.

| Role | Dark | Light |
|---|---|---|
| background | #141413 | #F3F2EF |
| surface | #1B1B19 | #FAFAF8 |
| elevated | #232320 | #E9E8E4 |
| border | #34332F | #DAD9D4 |
| accent | #C9C3A3 | #292824 |
| text | #F2F0EA | #222220 |
| textSecondary | #B7B3A8 | #64635D |
| onAccent | #24231E | #FAFAF8 |
| focus | #C9C3A3 | #595545 |
| success | #84B899 | #326B48 |
| warning | #CEB477 | #785716 |
| error | #D18A84 | #A43F39 |
| info | #8CA9C8 | #365F89 |

See [DESIGN_TOKENS.json](DESIGN_TOKENS.json). Background/surface/accent values follow the owner-approved palette; secondary text, on-accent/focus and contrast-adjusted light semantic values are initial implementation proposals. Validate WCAG-style text/control contrast, color-independent status labels, focus visibility and DPI on actual CUI. Do not rely on color alone. No mandatory gradients, blur, glassmorphism or extra graphics dependencies.

Typography: pinned Inter and Vazirmatn, logical 14–15 px main text, 12–13 px secondary (never use low contrast/tiny text for essential information), 24–28 px page headings. Hugeicons Stroke Rounded 4.4.0 (PH02-DEC-021, superseding Lucide) 18–20 px typical; text or tooltip for unfamiliar icon actions. 4/8 px spacing system, 36–40 px standard controls, 6–8 px control radius, 10–12 px cards. Exact responsive measurements remain design-stage work. Reduced motion and keyboard access required.

## Restrained accent and customization
- Beige is a sparse emphasis color, never a dominant background. Neutral surfaces for sidebar, cards, inspectors and timeline tracks; thin selection outlines, subtle indicators, one main action; chart colors communicate meaning, not decoration. Approximate 70/20/10 visual hierarchy is a heuristic, not a measured pixel quota.
- Both Dark and Light palettes are independently configurable with semantic tokens and preview/apply/reset. System follows OS mode and uses the matching palette. See [theme and identity contract](THEME_AND_BRANDING.md).
- Product name Blueberry remains a working title; display identity and branding assets are centralized, not hardcoded in pages.

## Interaction rules
- Visual first, content first: thumbnails, previews, storyboard, progress and simple charts should communicate outcomes; do not make a dashboard of decorative statistics.
- One clear primary action per task context. Keep frequent actions discoverable; advanced controls in inspectors, menus and expandable sections. Do not hide essential safety, consent, errors or job status.
- Contextual selection actions appear only when relevant. Prefer labeled actions over ambiguous icon-only buttons. Avoid multiple competing primary buttons or gratuitous nested cards.
- Overview shows current creative work and actionable next tasks; Discovery and Media use thumbnail galleries; Content Board uses visual cards; Calendar shows scheduled content; Director uses scene/shot previews; Subtitles show real template preview and editable transcript/timeline; Automation is visual flow plus readable rule details; Analytics uses meaningful charts and explicit missingness.
- Persistent shell stays light; focused editors collapse sidebar/agent/inspector as needed. FA/EN and RTL/LTR mirror textual layout; preserve semantic time/coordinate axes and mixed-script editing.
- Optional module route is a useful preview/install state, not a crash, disabled mystery icon or automatic download. Installed modules appear as usable; future V2 entries remain explicitly disabled. Update notice should be calm and nonblocking.
- Design normal, empty, loading, offline, unavailable, install, error, busy/cancel, dirty/conflict, approval and recovery states only where relevant; use reusable patterns.

## Next visual milestone
Revised Overview, Director Scene Editor and Subtitle Studio visual direction approved by owner. Continue remaining 43 desktop archetypes in the agreed series; Light/FA validation and exact component specs remain pending. Generated references are visual direction only: Director photorealistic imagery/animation controls and Subtitle English transcript/Translate must not imply implemented V1 capabilities; use approximate editable room/actor/camera/light and portrait preview, Persian transcription with mixed-script support, no active translation or multitrack editor. Keep navigation consistent and disabled future entries explicit. Do not start production implementation from this document.

The original accepted revised pilot images are stored in [layouts/README.md](layouts/README.md), keyed by screen ID. They are documentation only, not runtime resources.

## Final design closure (2026-12-08)

All 46 desktop archetypes, 11 shared overlays and both component libraries are owner-approved and frozen; see [specifications/OWNER_DECISIONS.md](specifications/OWNER_DECISIONS.md) for the finalized decisions (canvas palette, calendar week, RTL semantic axes, System/Dark default, temporary identity, fixture imagery, Instagram gates, contrast). Canonical gallery: [layouts/README.md](layouts/README.md).
