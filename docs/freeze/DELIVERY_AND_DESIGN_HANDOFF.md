# Delivery and design handoff

The next stage is Product Layout & Design System, not further feasibility and not production implementation. Owner review of this docs PR precedes design approval. The following page/work-package boundaries are a proposed planning input, not a final screen count or visual design.

## Product flow
Brand setup → Discovery/manual references → content brief/30-day plan → board/calendar → script/Director/shot list → physical filming → media library/external edit → Subtitle Studio → approved final export → publish/schedule → automation/inbox → insights → approved adaptive plan. Agent context available throughout; local work remains usable without cloud. One content UUID across screens. Disabled V2 editor/YouTube/TikTok entries clearly labeled.

## Screen groups for design inventory
| Group | Required design coverage |
|---|---|
| App shell | onboarding, auth/account, workspace switch, global search, job center, notifications, settings, package manager, offline/blocked states |
| Overview | active brand, current plan, upcoming tasks, progress and actionable metrics |
| Brand | business profile, audience, tone/persona, approved memory, resources/equipment, permissions |
| Discovery | search/filters, permitted source and metrics provenance, saved references, manual import, unavailable capability |
| Planning | 30-day proposal/review, calendar day/week/month, Kanban, content detail, approval/conflict/revision |
| Agent | contextual conversation, tool progress, sources, proposal diff, approval, outage and privacy |
| Director | script/scenes, location library/photo consent, editable 3D viewport, 9:16 preview, actor/camera/light controls, shot list/checklist/storyboard/take notes/teleprompter |
| Media | external media library, file relink, preview/probe, upload/export jobs, errors |
| Subtitle | transcription/timeline, word editor, semantic provider, template browser, inspector, preview, export, package install/cancel |
| Social | connect/permissions, publishing composer/queue, upload readiness, manual fallback, rule builder/simulator, inbox, response forms/handoff |
| Analytics | post/brand metrics, missingness, comparison and recommendations, plan diff |
| Account | plan/usage/entitlements, support/security, privacy/delete; commerce gated |

Design system deliverables: actual screen inventory with route IDs and feature mapping, navigation hierarchy, desktop responsive/min-size layouts, light/dark token values, FA/EN typography and RTL interaction, icon roles, spacing/radius, form controls, timeline/canvas/table/Kanban/calendar patterns, component states (empty/loading/error/offline/disabled/busy/conflict), keyboard and accessibility. Prototype in CUI-compatible primitives, not a web framework. Design should anticipate optional packages and truthful provider capability states. No final aesthetic choices made here.

## Proposed implementation sequencing
| Phase | Work package / dependency | Exit evidence |
|---|---|---|
| Design before 02 | screen inventory → design tokens → interaction prototypes → owner approval | Approved layouts, states, feature-to-screen map |
| 02 | Shared core/build locks + design shell → DB/job/capability ABI → package manager/security → integration tests | Clean Windows artifact, storage isolation/lifecycle/recovery, signed release plan, TB-001–008 |
| 03 | Brand/workspace + canonical content/asset records → board/calendar → offline/sync contracts | CRUD/revisions/recovery/real conflicts, TB-009 |
| 04 | AI/Discovery contracts and manual fallback → eligible provider integration | G01/G10 not silently waived; TB-010/011 |
| 05 | Director final scene/assets → CPU/optional GPU → AI location and shot planning | TB-012–014, actual edit/reload/fallback |
| 06 | Media/ASR shared capability → compositor/timeline → semantic/template factory → export | TB-015–020, Persian and real Windows acceptance |
| 07 | Official Instagram provider only after eligibility → publish → rules/inbox | G02–05/TB-021, unattended schedule and ambiguity reconciliation |
| 08 | Insights → adaptive proposal | G06/TB-022 actual data |
| 09 | Release, website/account/billing, signing, security, pilot | G11/G13/TB-023/024, no unapproved blockers |
| Future | V2 editor, extra languages, subject segmentation, 3D animation, platforms | separate approved scope |

Tasks use cloud agents, early Draft PR, verified remote checkpoints and Windows artifacts per AGENTS.md. Avoid importing all feasibility branches together; keep their frozen SHAs for evidence; choose reviewed code and tests in scoped PRs with explicit merge approval. No parallel production implementation before design is approved. Cloud/provider research may be separately authorized; no provider credentials, purchases, deployment or live action in this freeze.

## Operational Agent — owner-approved V1 supplement (2026-12-09)

The Agent is a cross-module operational assistant and in-product guide, not a standalone chatbot. See [AGENT_CAPABILITY_BRIDGE.md](AGENT_CAPABILITY_BRIDGE.md) for the approved product direction, proposed capability matrix, delivery dependencies and acceptance scenarios. After Phase 03 combined acceptance, Phase 04 must define the bridge and product-help/navigation protocol and bind the actual Agent transport; Phases 05–08 deliver module-specific adapters, help and independent tests. Phase 09 must verify the combined operational scenarios, with external/production gates unchanged. Existing V2/Future editing exclusions remain in force.
