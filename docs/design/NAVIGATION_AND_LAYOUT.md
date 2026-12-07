# Navigation and layout — proposed information architecture

One native desktop shell, one current workspace/brand, one canonical content identity. Proposed primary navigation grouped by creator job, not backend module names:

- Home
- Strategy: Brand, Discovery
- Workspace: Content board, Calendar, Plan, Batch filming
- Production: Director, Media library, Subtitles; Video Editor disabled
- Growth: Publishing, Automation, Inbox, Analytics (capability-aware, no false live state)
- Utilities: Templates, Settings, Packages; account/workspace switch and job center always reachable

Agent is both a persistent contextual dock and a full workspace; not an obligatory wizard or substitute for manual work. Content detail opens Director, Subtitle and Publish with the same content UUID; no duplicated projects. Director/Subtitle open in focused editor mode with collapsible navigation, context breadcrumb, central work surface and inspector; return to prior context. Overview is operational, not a marketing dashboard. A local production workflow remains usable offline after packages installed. Cloud actions clearly gated by provider/permissions; don't show zero for unavailable metrics or success for unsupported operations.

Shell proposal: collapsible leading sidebar, top context bar with brand/workspace, global search, jobs, account, central content canvas, optional trailing agent dock. RTL mirrors navigation and textual panels but preserves timeline time axis and 3D coordinate semantics; explicit keyboard conventions. Director layout: scene hierarchy + central orbit viewport + portrait preview + inspector; no requirement to run GPU. Subtitle: preview + editable transcript + bottom timeline + template/style inspector; no multitrack NLE. Calendar/board use native CUI, responsive split panes rather than browser layout. Minimum window size, breakpoints, exact dimensions, theme palette, typography scale, states and interaction specs remain next design milestone; use pinned fonts/icons. No aesthetics finalized.

Every archetype must include normal, empty/loading/error, offline/blocked/unsupported where applicable; editors add dirty/recovery/busy/cancel/approval states; package install needs size/trust/dependency/version/resume states. Explicit focus, keyboard, DPI and accessible label coverage. Use one shared component for each reusable pattern, not a separate design for every menu/dialog. External web/ops layout is a separate workstream, not included in desktop mockup count.

Next: owner reviews grouping and counts, then design tokens and 3 representative reference layouts (Overview, Director, Subtitle) to lock visual direction before rolling out all screens. A screenshot does not establish CUI behavior; later native validation required.
