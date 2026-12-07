# Navigation and layout — information architecture

> Status 2026-12-08: the owner-approved navigation is the design contract in [navigation/NAVIGATION_ROUTING.md](navigation/NAVIGATION_ROUTING.md) and the canonical layouts in [layouts/README.md](layouts/README.md). This document keeps the original IA rationale; where they differ, the routing matrix governs. Native routing is Phase 02 work.

One native desktop shell, one current workspace/brand, one canonical content identity. Proposed primary navigation grouped by creator job, not backend module names:

- Home
- Strategy: Brand, Discovery
- Workspace: Content board, Calendar, Plan, Batch filming
- Production: Director, Media library, Subtitles; Video Editor disabled
- Growth: Publishing, Automation, Inbox, Analytics (capability-aware, no false live state)
- Utilities: Templates, Settings, Packages; account/workspace switch and job center always reachable

Agent is both a persistent contextual dock and a full workspace; not an obligatory wizard or substitute for manual work. Content detail opens Director, Subtitle and Publish with the same content UUID; no duplicated projects. Director/Subtitle open in focused editor mode with collapsible navigation, context breadcrumb, central work surface and inspector; return to prior context. Overview is operational, not a marketing dashboard. A local production workflow remains usable offline after packages installed. Cloud actions clearly gated by provider/permissions; don't show zero for unavailable metrics or success for unsupported operations.

Shell proposal: collapsible leading sidebar, top context bar with brand/workspace, global search, jobs, account, central content canvas, optional trailing agent dock. RTL mirrors navigation and textual panels but preserves timeline time axis and 3D coordinate semantics; explicit keyboard conventions. Director layout: scene hierarchy + central orbit viewport + portrait preview + inspector; no requirement to run GPU. Subtitle: preview + editable transcript + bottom timeline + template/style inspector; no multitrack NLE. Calendar/board use native CUI, responsive split panes rather than browser layout. Minimum window size, breakpoints, exact dimensions, states and interaction specs remain next design milestone. Visual direction and initial palette/typography are owner-approved in VISUAL_DIRECTION.md; exact component values require visual/native validation.

Every archetype must include normal, empty/loading/error, offline/blocked/unsupported where applicable; editors add dirty/recovery/busy/cancel/approval states; package install needs size/trust/dependency/version/resume states. Explicit focus, keyboard, DPI and accessible label coverage. Use one shared component for each reusable pattern, not a separate design for every menu/dialog. External web/ops layout is a separate workstream, not included in desktop mockup count.

Next: continue remaining 43 desktop archetypes following the accepted revised Overview, Director and Subtitle direction; validate Light/FA variants and detailed interaction specs before final design freeze. A screenshot does not establish CUI behavior; later native validation required.

## Optional packages and updates

First launch is Core-only. On entering a feature with missing optional engine/model/assets, offer a contextual Install with incremental size/dependencies and user confirmation. Do not auto-download; use global Job Center and Settings > Packages. Settings > Updates & diagnostics shows core version, GitHub Releases update check, notes, size, download/install/restart and recovery. No manual GitHub download after initial install; no forced update during active jobs. See [distribution contract](DISTRIBUTION_AND_UPDATES.md).

## Appearance and identity
SET-01 hosts independent Dark/Light palettes, System mode, preview/apply/reset. Resolve shared semantic tokens across modules. Product name, logo/icon and related localized display metadata come from one owner-controlled identity definition; workspace branding stays separate. See [THEME_AND_BRANDING.md](THEME_AND_BRANDING.md). No new screen archetype.

## Routing matrix (2026-12-07 reconciliation)

The application-wide screen → route → entry/exit → context → overlays → active-state contract is [navigation/NAVIGATION_ROUTING.md](navigation/NAVIGATION_ROUTING.md) (machine-readable `.json`, source `navigation/routes.py`). It is a design contract; the HTML prototype is static.
