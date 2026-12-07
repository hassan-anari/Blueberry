# Owner decisions — final design closure

Status: **finalized 2026-12-08.** The owner approved the final design outcome; the design is frozen at the closure revision recorded in [../HANDOFF.md](../HANDOFF.md). Design approval is **not** implementation acceptance. Register: [../APPROVAL_REGISTER.json](../APPROVAL_REGISTER.json).

## Approvals

| Decision | Date | Result |
|---|---|---|
| Canonical design system | 2026-12-07 | The second agent's system (shell, sidebar and active navigation style, header and breadcrumb, module tabs, components, typography, Lucide icons, spacing, panel composition, restrained accent, Dark/Light, EN/FA, RTL/LTR) is the single authoritative reference. No parallel system. |
| 42 desktop layouts, 11 shared overlay families, 2 component libraries | 2026-12-07 | Approved. |
| HOME-01, DIR-03, SUB-02 (redesigned) and SOC-03 (repaired after rejection) | 2026-12-08 | Approved and promoted to canonical paths with EN/FA × Dark/Light and 1280 × 800 minimum-size renders. Routes unchanged: `home`, `director/:id/scene/:scene`, `subtitles/:id`, `publish/:id`. |
| Eight regression corrections — AGENT-01, AUTO-02, AUTO-03, PLAN-01, PLAN-04, SET-01, OV-01, OV-02 | 2026-12-08 | Approved and promoted (visible Agent progress bars, Select sizing, DM preview dimensions, RTL-safe notification placement, Persian alignment, language-select sizing, consistent shared overlays). |
| Base design inventory | 2026-12-08 | 46 desktop archetypes + 11 shared overlay families + 2 component library references + 4 deferred external surfaces = **63**. Counts are archetypes, not PNG files. |
| WEB-01, WEB-02, OPS-01, OPS-02 | 2026-12-07 / 2026-12-08 | Visually acceptable; website, billing, administration backend and Template Factory development deferred. Their requirements stay documented. |

## Finalized design decisions (2026-12-08)

1. **Editor canvas palette.** The theme-independent `--cv-*` roles are approved and now live in `DESIGN_TOKENS.json` → `canvas` (generated into the prototype CSS; values unchanged, so the Director viewport and Post Composer phone frame look the same). Application theme colours, editor canvas colours, user content colours, brand colours and rendered subtitle colours are separate classes; theme switching never changes user content colours. App components drawn on a canvas (`.canvas`, `.cv-scope`) use the dark roles in Light mode, so canvas toolbars and badges keep their contrast.
2. **Calendar week.** The Overview *This week* strip uses the Calendar module's calendar week: Persian UI Saturday start, English UI Monday start. Explicitly labelled analytics periods (“Last 7 days”) stay rolling. Same timezone and locale semantics as PLAN-02.
3. **RTL semantic axes.** Timelines, flow-builder canvases, media playheads, time axes, 3D coordinates and gizmos stay left-to-right in Persian and English; shell, navigation, text alignment and contextual panels mirror.
4. **Default appearance.** Theme mode default **System**, fallback **Dark**; independent user-configurable Dark and Light palettes with preview, apply, cancel, reset and validation (THEME_AND_BRANDING.md).
5. **Product identity.** “Blueberry” and the berry mark remain temporary, centrally configured (`prototype/identity.json`, THEME_AND_BRANDING.md). Stable application/package identifiers, data paths, signing identity, update trust and release architecture are unchanged.
6. **Fixture imagery.** AI-generated fictional fixtures may stay in the design repository for documentation and prototype rendering only. Never bundled into Core resources, used as user data, presented as real analytics/provider data, downloaded at startup or shipped as UI. Every render carries the label “Design fixture data · Owner-approved design reference — not production UI”.
7. **Instagram.** The only active V1 social target. Provider eligibility and verification gates stay in force; Stories publishing and ice-breakers are shown as not verified/unavailable until practical verification succeeds; manual fallback paths stay (e.g. the queued Story in SOC-02 now states “Stories not verified · manual publish fallback”). No live provider calls were made.
8. **Text contrast.** Measured, not assumed: the “3.9 : 1” value in the earlier QA report was the SET-01 palette-editor *example* of a rejected user colour (`#7A776F`), which is the documented validation state and is kept. The real shortfall was the `textMuted` role (dark `#8A867C` = 4.34 : 1 on elevated; light `#73716A` = 3.98 : 1 on elevated). `textMuted` is now dark `#8F8B80` (≥ 4.63 : 1 on background/surface/elevated) and light `#686660` (≥ 4.68 : 1). Disabled and decorative elements were not brightened. See [VISUAL_QA_REPORT.md](VISUAL_QA_REPORT.md).
9. **Icons.** `sort-desc` and `form-input` do not exist in Lucide 0.468.0. No screen used them; they were only listed in the vendored-icon manifest. Replaced by the valid equivalents `arrow-down-wide-narrow` and `rectangle-ellipsis` (vendored from lucide-static 0.468.0), and the build now fails on any missing icon.
10. **Agent Dock and notifications.** Actionable toasts render in the free workspace between the sidebar and an open overlay Agent Dock (`.toast-zone`, logical insets, mirror-safe), never under the dock; validated with dock open/closed, EN/FA, Dark/Light, 1600 × 1000 and 1280 × 800.

## Still open — not design decisions (carried to Phase 02 and release)

- Native CUI implementation and validation: DPI scaling, IME, keyboard focus traversal, screen reader, real font fallback, native navigation/Back/context preservation.
- Provider gates: Instagram eligibility and capability verification (Stories, ice-breakers, follow check, timed deletion), search provider G01/G10.
- Optional resources: GPU Director pack, semantic subtitle model and other on-demand packs (never auto-downloaded).
- Release prerequisites: signing identity, GitHub Releases verification/rollback, update trust — per the architecture freeze.
- Final product name and logo (temporary identity remains centrally configurable).
