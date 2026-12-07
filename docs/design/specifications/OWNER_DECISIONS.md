# Owner decisions

## Recorded (owner review of Batches 00–10, 2026-12-07, baseline 5b59797)

- The second agent's design system is canonical: shell, sidebar, header and breadcrumb, module tabs, components, tokens, Agent Dock, Dark/Light, FA/EN and RTL. The three original pilots are historical references only.
- Approved: 42 desktop layouts, 11 shared overlay families, both component libraries (Dark, Light).
- Redesign required: HOME-01, DIR-03, SUB-02. Rejected: SOC-03. All four are corrected and pending re-review.
- WEB-01, WEB-02, OPS-01 and OPS-02 are visually acceptable; implementation is deferred.
- Restrained-accent policy kept. Since the owner approved the second agent's navigation architecture, this answers the earlier open items on the sidebar set (AI Agent entry and disabled Video Editor V2) and the active-navigation style.

## Open — needed before the design can be declared frozen

1. **Re-review the four corrected layouts** (HOME-01, DIR-03, SUB-02, SOC-03) in EN/FA × Dark/Light and at minimum size: [layouts/drafts/README.md](../layouts/drafts/README.md).
2. **Targeted re-review of QA fixes to approved screens**: AGENT-01, AUTO-02, AUTO-03, PLAN-01, PLAN-04, SET-01, OV-01, OV-02. Accept these and the corrected renders replace the approved files; reject and the approved files stay as they are. See [VISUAL_QA_REPORT.md](VISUAL_QA_REPORT.md).
3. **Canvas palette tokens** (`--cv-*`): a theme-independent palette for editor viewports, used by DIR-03 and the SOC-03 phone frame. Confirm adding it to DESIGN_TOKENS.json.
4. **Overview week strip**: a rolling 7 days from today, versus a calendar week starting Saturday (FA) or Monday (EN).
5. **Flow and timeline direction in RTL**: kept left to right, as in the approved AUTO-02 and MEDIA-02. Confirm this as final.
6. **Default theme mode**: System with Dark fallback.
7. **Product name and logo**: "Blueberry" and the berry mark remain placeholders in `prototype/identity.json`.
8. **Instagram Stories and ice-breakers**: shown as *not verified*.
9. **Calendar week start in EN**: Monday, versus Saturday everywhere.
10. **Fixture imagery**: AI-generated fictional photos. Keep them in the repository, or replace them before merge.
11. **Secondary text contrast**: `#7A776F` on the dark surface is about 3.9 : 1. Raise it, or accept it for non-essential metadata.
12. **Carried gates** (not design decisions): search provider G01/G10, GPU pack, release signing.
