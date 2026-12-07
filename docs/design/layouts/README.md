# Blueberry layouts — canonical owner-approved gallery (design frozen)

Final owner approval 2026-12-08 (2026-12-08); first owner review 2026-12-07 against `5b59797`. Register: [APPROVAL_REGISTER.json](../APPROVAL_REGISTER.json) · [APPROVAL_REGISTER.md](../specifications/APPROVAL_REGISTER.md). Every canonical PNG here is a render of the canonical editable source in [../prototype/](../prototype/README.md). Design approval is not implementation acceptance.

| Set | Count | Location |
|---|---|---|
| Owner-approved desktop archetypes | 46 | this folder |
| Owner-approved shared overlay families | 11 | [shared/](shared/) |
| Owner-approved component library references (Dark, Light) | 2 | [components/](components/) |
| Visually accepted external surfaces (development deferred) | 4 | [deferred/](deferred/README.md) |
| **Base design references** | **63** | |
| Validation variants (EN Light, FA Dark, FA Light) | 13 surfaces | [variants/](variants/) |
| Minimum-size renders (1280 × 800, collapsed sidebar; EN Dark, FA Dark) | 4 screens | [min-size/](min-size/) |
| Historical references (not canonical) | 4 PNG | [history/](history/) |

Canonical PNG files (excluding history): 110. Total PNG files under layouts/: 114.

## Desktop layouts (46)

| ID | Screen | Route | Primary (EN Dark) | Variants and minimum size |
|---|---|---|---|---|
| AUTH-01 | Sign in / Register | `auth` | [PNG](AUTH-01-Sign-in-Register.png) | — |
| AUTH-02 | Recovery / Session | `auth/recovery` | [PNG](AUTH-02-Recovery-Session.png) | — |
| AUTH-03 | Workspace Chooser | `workspaces` | [PNG](AUTH-03-Workspace-Chooser.png) | — |
| AUTH-04 | Brand Onboarding | `onboarding` | [PNG](AUTH-04-Brand-Onboarding.png) | [en-light](variants/en-light/AUTH-04-Brand-Onboarding.png) · [fa-dark](variants/fa-dark/AUTH-04-Brand-Onboarding.png) · [fa-light](variants/fa-light/AUTH-04-Brand-Onboarding.png) |
| HOME-01 | Overview | `home` | [PNG](HOME-01-Overview.png) | [en-light](variants/en-light/HOME-01-Overview.png) · [fa-dark](variants/fa-dark/HOME-01-Overview.png) · [fa-light](variants/fa-light/HOME-01-Overview.png) · [min en-dark](min-size/en-dark/HOME-01-Overview.png) · [min fa-dark](min-size/fa-dark/HOME-01-Overview.png) |
| PLAN-01 | Content Board | `work/board` | [PNG](PLAN-01-Content-Board.png) · regression correction: undo toast was off-screen in Persian (RTL transform); recentred in all variants | [en-light](variants/en-light/PLAN-01-Content-Board.png) · [fa-dark](variants/fa-dark/PLAN-01-Content-Board.png) · [fa-light](variants/fa-light/PLAN-01-Content-Board.png) |
| PLAN-02 | Calendar | `work/calendar` | [PNG](PLAN-02-Calendar.png) | [en-light](variants/en-light/PLAN-02-Calendar.png) · [fa-dark](variants/fa-dark/PLAN-02-Calendar.png) · [fa-light](variants/fa-light/PLAN-02-Calendar.png) |
| PLAN-03 | Plan Builder / Review | `work/plan` | [PNG](PLAN-03-Plan-Builder-Review.png) | — |
| PLAN-04 | Content Detail | `work/content/:id` | [PNG](PLAN-04-Content-Detail.png) · regression correction: Persian hook in details now right-aligned (dir=auto) — source/render drift in the approved PNG | — |
| PLAN-05 | Batch Filming | `work/batches` | [PNG](PLAN-05-Batch-Filming.png) | — |
| BRAND-01 | Brand Profile & Strategy | `brand/profile` | [PNG](BRAND-01-Brand-Profile-Strategy.png) | — |
| BRAND-02 | Resources & Equipment | `brand/resources` | [PNG](BRAND-02-Resources-Equipment.png) | — |
| BRAND-03 | Memory & Persona | `brand/memory` | [PNG](BRAND-03-Memory-Persona.png) | — |
| BRAND-04 | Team & Approvals | `brand/team` | [PNG](BRAND-04-Team-Approvals.png) | — |
| DISC-01 | Research / Search | `discovery` | [PNG](DISC-01-Research-Search.png) | — |
| DISC-02 | Inspiration Library | `discovery/saved` | [PNG](DISC-02-Inspiration-Library.png) | — |
| DISC-03 | Reference Detail / Brief | `discovery/ref/:id` | [PNG](DISC-03-Reference-Detail-Brief.png) | — |
| AGENT-01 | AI Agent Workspace | `agent` | [PNG](AGENT-01-AI-Agent-Workspace.png) · regression correction: progress bar inside list item was collapsed (now visible) | — |
| DIR-01 | Director Project / Script | `director/:id/script` | [PNG](DIR-01-Director-Project-Script.png) | — |
| DIR-02 | Location Library | `director/locations` | [PNG](DIR-02-Location-Library.png) | — |
| DIR-03 | Director Scene Editor | `director/:id/scene/:scene` | [PNG](DIR-03-Director-Scene-Editor.png) | [en-light](variants/en-light/DIR-03-Director-Scene-Editor.png) · [fa-dark](variants/fa-dark/DIR-03-Director-Scene-Editor.png) · [fa-light](variants/fa-light/DIR-03-Director-Scene-Editor.png) · [min en-dark](min-size/en-dark/DIR-03-Director-Scene-Editor.png) · [min fa-dark](min-size/fa-dark/DIR-03-Director-Scene-Editor.png) |
| DIR-04 | Shot List / Storyboard | `director/:id/shots` | [PNG](DIR-04-Shot-List-Storyboard.png) | [en-light](variants/en-light/DIR-04-Shot-List-Storyboard.png) · [fa-dark](variants/fa-dark/DIR-04-Shot-List-Storyboard.png) · [fa-light](variants/fa-light/DIR-04-Shot-List-Storyboard.png) |
| DIR-05 | Teleprompter | `director/:id/teleprompter` | [PNG](DIR-05-Teleprompter.png) | — |
| MEDIA-01 | Media Library | `media` | [PNG](MEDIA-01-Media-Library.png) | — |
| MEDIA-02 | Asset Detail / Preview | `media/:asset` | [PNG](MEDIA-02-Asset-Detail-Preview.png) | [en-light](variants/en-light/MEDIA-02-Asset-Detail-Preview.png) · [fa-dark](variants/fa-dark/MEDIA-02-Asset-Detail-Preview.png) · [fa-light](variants/fa-light/MEDIA-02-Asset-Detail-Preview.png) |
| SUB-01 | Subtitle Project Chooser | `subtitles` | [PNG](SUB-01-Subtitle-Project-Chooser.png) | — |
| SUB-02 | Subtitle Studio | `subtitles/:id` | [PNG](SUB-02-Subtitle-Studio.png) | [en-light](variants/en-light/SUB-02-Subtitle-Studio.png) · [fa-dark](variants/fa-dark/SUB-02-Subtitle-Studio.png) · [fa-light](variants/fa-light/SUB-02-Subtitle-Studio.png) · [min en-dark](min-size/en-dark/SUB-02-Subtitle-Studio.png) · [min fa-dark](min-size/fa-dark/SUB-02-Subtitle-Studio.png) |
| SUB-03 | Template Catalog | `templates` | [PNG](SUB-03-Template-Catalog.png) | — |
| SUB-04 | Export Review | `subtitles/:id/export` | [PNG](SUB-04-Export-Review.png) | — |
| SOC-01 | Connections | `social/accounts` | [PNG](SOC-01-Connections.png) | — |
| SOC-02 | Publishing Queue | `publish` | [PNG](SOC-02-Publishing-Queue.png) | — |
| SOC-03 | Post Composer | `publish/:id` | [PNG](SOC-03-Post-Composer.png) | [en-light](variants/en-light/SOC-03-Post-Composer.png) · [fa-dark](variants/fa-dark/SOC-03-Post-Composer.png) · [fa-light](variants/fa-light/SOC-03-Post-Composer.png) · [min en-dark](min-size/en-dark/SOC-03-Post-Composer.png) · [min fa-dark](min-size/fa-dark/SOC-03-Post-Composer.png) |
| AUTO-01 | Automation Rules | `automation` | [PNG](AUTO-01-Automation-Rules.png) | — |
| AUTO-02 | Rule / Flow Builder | `automation/:rule` | [PNG](AUTO-02-Rule-Flow-Builder.png) · regression correction: condition select overflowed the inspector (now truncates with ellipsis); EN Dark + EN Light | [en-light](variants/en-light/AUTO-02-Rule-Flow-Builder.png) · [fa-dark](variants/fa-dark/AUTO-02-Rule-Flow-Builder.png) · [fa-light](variants/fa-light/AUTO-02-Rule-Flow-Builder.png) |
| AUTO-03 | Response Library | `automation/responses` | [PNG](AUTO-03-Response-Library.png) · regression correction: DM preview image now honours its 180 px box (was cropped by an inline .thumb) | — |
| AUTO-04 | Forms & Leads | `automation/forms` | [PNG](AUTO-04-Forms-Leads.png) | — |
| AUTO-05 | Delivery Audit | `automation/audit` | [PNG](AUTO-05-Delivery-Audit.png) | — |
| INBOX-01 | Unified Inbox | `inbox` | [PNG](INBOX-01-Unified-Inbox.png) | — |
| ANL-01 | Analytics Overview | `analytics` | [PNG](ANL-01-Analytics-Overview.png) | — |
| ANL-02 | Content Insights | `analytics/content/:id` | [PNG](ANL-02-Content-Insights.png) | — |
| ANL-03 | Review & Experiments | `analytics/review` | [PNG](ANL-03-Review-Experiments.png) | — |
| SET-01 | General & Appearance | `settings/general` | [PNG](SET-01-General-Appearance.png) · regression correction: content-language select overflowed the left column (now contained) | [en-light](variants/en-light/SET-01-General-Appearance.png) · [fa-dark](variants/fa-dark/SET-01-General-Appearance.png) · [fa-light](variants/fa-light/SET-01-General-Appearance.png) |
| SET-02 | Packages & Resources | `settings/packages` | [PNG](SET-02-Packages-Resources.png) | — |
| SET-03 | Storage, Sync & Recovery | `settings/storage` | [PNG](SET-03-Storage-Sync-Recovery.png) | — |
| SET-04 | Account, Privacy & Support | `settings/account` | [PNG](SET-04-Account-Privacy-Support.png) | — |
| SET-05 | Updates & Diagnostics | `settings/diagnostics` | [PNG](SET-05-Updates-Diagnostics.png) | — |

## Shared overlay families (11, not counted as desktop archetypes)

| ID | Overlay | Primary | Variants |
|---|---|---|---|
| OV-01 | Contextual Agent Dock | [PNG](shared/OV-01-Contextual-Agent-Dock.png) · regression correction: undo toast recentred (shared with PLAN-01 host) | — |
| OV-02 | Global Search / Workspace Switch | [PNG](shared/OV-02-Global-Search-Workspace-Switch.png) · regression correction: undo toast recentred (shared with PLAN-01 host) | — |
| OV-03 | Job Center / Notifications | [PNG](shared/OV-03-Job-Center-Notifications.png) | — |
| OV-04 | Approval / Diff / Conflict | [PNG](shared/OV-04-Approval-Diff-Conflict.png) | [en-light](variants/en-light/shared/OV-04-Approval-Diff-Conflict.png) · [fa-dark](variants/fa-dark/shared/OV-04-Approval-Diff-Conflict.png) · [fa-light](variants/fa-light/shared/OV-04-Approval-Diff-Conflict.png) |
| OV-05 | Resource Install / Missing Pack | [PNG](shared/OV-05-Resource-Install-Missing-Pack.png) | [en-light](variants/en-light/shared/OV-05-Resource-Install-Missing-Pack.png) · [fa-dark](variants/fa-dark/shared/OV-05-Resource-Install-Missing-Pack.png) · [fa-light](variants/fa-light/shared/OV-05-Resource-Install-Missing-Pack.png) |
| OV-06 | Media Import / Relink / Consent | [PNG](shared/OV-06-Media-Import-Relink-Consent.png) | — |
| OV-07 | Capability Unavailable / Reconnect | [PNG](shared/OV-07-Capability-Unavailable-Reconnect.png) | — |
| OV-08 | Template Preset / Version Detail | [PNG](shared/OV-08-Template-Preset-Version-Detail.png) | — |
| OV-09 | Recover / Destructive Confirmation | [PNG](shared/OV-09-Recover-Destructive-Confirmation.png) | — |
| OV-10 | Transcription Setup / Model Selection | [PNG](shared/OV-10-Transcription-Setup-Model-Selection.png) | — |
| OV-11 | Publication Readiness / Delivery Details | [PNG](shared/OV-11-Publication-Readiness-Delivery.png) | — |

## Component libraries

[Dark](components/LIB-01-Component-Library-Dark.png) · [Light](components/LIB-01-Component-Library-Light.png) — [COMPONENT_SPECIFICATIONS.md](../specifications/COMPONENT_SPECIFICATIONS.md)

## Promoted at closure (2026-12-08)

The four corrected layouts were promoted from the former `drafts/` gallery with their EN/FA × Dark/Light and minimum-size renders: [HOME-01](HOME-01-Overview.png) `home` · [DIR-03](DIR-03-Director-Scene-Editor.png) `director/:id/scene/:scene` · [SUB-02](SUB-02-Subtitle-Studio.png) `subtitles/:id` · [SOC-03](SOC-03-Post-Composer.png) `publish/:id`. The eight approved regression corrections (PLAN-01, PLAN-04, AGENT-01, AUTO-02, AUTO-03, SET-01, OV-01, OV-02) replaced their earlier canonical renders; the superseded revisions remain reachable in Git history at `7951d224c60dd881fac8fc494a982c06d414992e`. See [drafts/README.md](drafts/README.md) for the old → new path map.

## History (not canonical)

- [history/pilot-2026-12-07/](history/pilot-2026-12-07/) — the three original pilot images (HOME-01, DIR-03, SUB-02), byte-identical to their original blobs; historical visual-direction references, superseded by the canonical layouts above.
- [history/rejected/SOC-03-Post-Composer-5b59797.png](history/rejected/SOC-03-Post-Composer-5b59797.png) — the rejected render, kept as defect evidence ([SOC03_ROOT_CAUSE.md](../specifications/SOC03_ROOT_CAUSE.md)).
