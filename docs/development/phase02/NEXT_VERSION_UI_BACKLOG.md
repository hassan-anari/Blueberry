# Approved next-version UI backlog (PH02-DEC-027)

Owner-approved on 2026-12-09 for the next implementation cycle. **None of these is implemented in Phase 02**: the Phase 02 closure candidate contains no change for them. Implementation owner: B-UI (`src/ui/**`). Each item needs automated regressions (screenshots in FA and EN, light and dark) and E review when implemented. Frozen design files change only through an owner revision recorded in DECISION_LOG.

Earlier polish items UI-POLISH-01..03 were the three owner items kept in Phase 02 (Overview alignment, transitions/Reduce Motion, Skeleton/Thinking), delivered with UI PR #14.

| ID | Title | Scope (owner text) | Acceptance notes |
|---|---|---|---|
| UI-POLISH-04 | RTL tooltips | Correct paragraph direction, alignment, mixed-script Bidi, punctuation, wrapping and positioning across **all** tooltips | FA and mixed FA/EN tooltip screenshots at the edges of the window; punctuation at the logical end; no clipped tooltips |
| UI-POLISH-05 | Main header | Replace the oversized search input with a compact search button that opens the **existing** search modal. Preserve keyboard access and shortcuts. Improve icon sizing, spacing and hit areas for Profile, Jobs, Notifications, Help and Search | shortcut still opens search; UIA names and focus order unchanged or improved; hit areas meet the component spec |
| UI-POLISH-06 | Back navigation | One consistent shared back-navigation control on every page, with a larger icon and an appropriate hit area. Correct semantic direction for FA/EN | the same component on every page; the arrow follows reading direction (RTL mirror); keyboard and UIA invoke |
| UI-POLISH-07 | Overview header | Use exactly the same header structure as other pages (for example Agent workspace). Show only the standard back-navigation control and the Overview title. Remove the local workspace subtitle, the date line and the redundant "Continue working" heading in this header area, and **do not replace them with other metadata**. Preserve the actual content cards below | header screenshot matches the shared header; content cards unchanged |
| UI-POLISH-08 | Semantic icon audit | Keep Hugeicons Stroke Rounded. Review the complete icon mapping for semantic relevance, especially Discovery, Updates and navigation, and choose more appropriate glyphs from the accepted Hugeicons family. **Do not introduce a second icon library** | updated `Hugeicons-4.4.0-icon-map.tsv` + regenerated font under `HUGEICONS.lock` (same package and version, MIT); configure-time coverage gate passes |
