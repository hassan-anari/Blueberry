# Blueberry layouts — owner-approved gallery

Owner review of Batches 00–10 against baseline `5b59797` (2026-12-07). Register: [APPROVAL_REGISTER.json](../APPROVAL_REGISTER.json) · [APPROVAL_REGISTER.md](../specifications/APPROVAL_REGISTER.md).

| Set | Count | Location |
|---|---|---|
| Owner-approved desktop layouts | 42 | this folder |
| Owner-approved shared overlay families | 11 | [shared/](shared/) |
| Owner-approved component libraries (Dark, Light) | 2 | [components/](components/) |
| Approved validation variants (EN Light, FA Dark, FA Light) | 9 screens | [variants/](variants/) |
| **Corrected layouts pending owner re-review** | 4 | [drafts/](drafts/README.md) |
| Visually acceptable external surfaces (deferred) | 4 | [deferred/](deferred/README.md) |
| Historical pilots (superseded) and the rejected SOC-03 render | 4 | [history/](history/) |

Approved images are kept byte-identical to the reviewed baseline. Where the QA pass fixed a defect in an approved screen, the corrected render sits in [drafts/regression-fixes/](drafts/README.md#targeted-re-review-of-fixes-to-approved-screens) and the approved file here is unchanged until the owner accepts the fix.

## Desktop layouts (42)

| ID | Screen | Route | Primary (EN Dark) | Variants |
|---|---|---|---|---|
| AUTH-01 | Sign in / Register | `auth` | [PNG](AUTH-01-Sign-in-Register.png) | — |
| AUTH-02 | Recovery / Session | `auth/recovery` | [PNG](AUTH-02-Recovery-Session.png) | — |
| AUTH-03 | Workspace Chooser | `workspaces` | [PNG](AUTH-03-Workspace-Chooser.png) | — |
| AUTH-04 | Brand Onboarding | `onboarding` | [PNG](AUTH-04-Brand-Onboarding.png) | [en-light](variants/en-light/AUTH-04-Brand-Onboarding.png) · [fa-dark](variants/fa-dark/AUTH-04-Brand-Onboarding.png) · [fa-light](variants/fa-light/AUTH-04-Brand-Onboarding.png) |
| HOME-01 | Overview | `home` | **Corrected — pending owner re-review** → [drafts](drafts/HOME-01-Overview.png) | — |
| PLAN-01 | Content Board | `work/board` | [PNG](PLAN-01-Content-Board.png) · fix awaiting targeted re-review: [after](drafts/regression-fixes/PLAN-01-Content-Board.png) | [en-light](variants/en-light/PLAN-01-Content-Board.png) · [fa-dark](variants/fa-dark/PLAN-01-Content-Board.png) · [fa-light](variants/fa-light/PLAN-01-Content-Board.png) |
| PLAN-02 | Calendar | `work/calendar` | [PNG](PLAN-02-Calendar.png) | [en-light](variants/en-light/PLAN-02-Calendar.png) · [fa-dark](variants/fa-dark/PLAN-02-Calendar.png) · [fa-light](variants/fa-light/PLAN-02-Calendar.png) |
| PLAN-03 | Plan Builder / Review | `work/plan` | [PNG](PLAN-03-Plan-Builder-Review.png) | — |
| PLAN-04 | Content Detail | `work/content/:id` | [PNG](PLAN-04-Content-Detail.png) · fix awaiting targeted re-review: [after](drafts/regression-fixes/PLAN-04-Content-Detail.png) | — |
| PLAN-05 | Batch Filming | `work/batches` | [PNG](PLAN-05-Batch-Filming.png) | — |
| BRAND-01 | Brand Profile & Strategy | `brand/profile` | [PNG](BRAND-01-Brand-Profile-Strategy.png) | — |
| BRAND-02 | Resources & Equipment | `brand/resources` | [PNG](BRAND-02-Resources-Equipment.png) | — |
| BRAND-03 | Memory & Persona | `brand/memory` | [PNG](BRAND-03-Memory-Persona.png) | — |
| BRAND-04 | Team & Approvals | `brand/team` | [PNG](BRAND-04-Team-Approvals.png) | — |
| DISC-01 | Research / Search | `discovery` | [PNG](DISC-01-Research-Search.png) | — |
| DISC-02 | Inspiration Library | `discovery/saved` | [PNG](DISC-02-Inspiration-Library.png) | — |
| DISC-03 | Reference Detail / Brief | `discovery/ref/:id` | [PNG](DISC-03-Reference-Detail-Brief.png) | — |
| AGENT-01 | AI Agent Workspace | `agent` | [PNG](AGENT-01-AI-Agent-Workspace.png) · fix awaiting targeted re-review: [after](drafts/regression-fixes/AGENT-01-AI-Agent-Workspace.png) | — |
| DIR-01 | Director Project / Script | `director/:id/script` | [PNG](DIR-01-Director-Project-Script.png) | — |
| DIR-02 | Location Library | `director/locations` | [PNG](DIR-02-Location-Library.png) | — |
| DIR-03 | Director Scene Editor | `director/:id/scene/:scene` | **Corrected — pending owner re-review** → [drafts](drafts/DIR-03-Director-Scene-Editor.png) | — |
| DIR-04 | Shot List / Storyboard | `director/:id/shots` | [PNG](DIR-04-Shot-List-Storyboard.png) | [en-light](variants/en-light/DIR-04-Shot-List-Storyboard.png) · [fa-dark](variants/fa-dark/DIR-04-Shot-List-Storyboard.png) · [fa-light](variants/fa-light/DIR-04-Shot-List-Storyboard.png) |
| DIR-05 | Teleprompter | `director/:id/teleprompter` | [PNG](DIR-05-Teleprompter.png) | — |
| MEDIA-01 | Media Library | `media` | [PNG](MEDIA-01-Media-Library.png) | — |
| MEDIA-02 | Asset Detail / Preview | `media/:asset` | [PNG](MEDIA-02-Asset-Detail-Preview.png) | [en-light](variants/en-light/MEDIA-02-Asset-Detail-Preview.png) · [fa-dark](variants/fa-dark/MEDIA-02-Asset-Detail-Preview.png) · [fa-light](variants/fa-light/MEDIA-02-Asset-Detail-Preview.png) |
| SUB-01 | Subtitle Project Chooser | `subtitles` | [PNG](SUB-01-Subtitle-Project-Chooser.png) | — |
| SUB-02 | Subtitle Studio | `subtitles/:id` | **Corrected — pending owner re-review** → [drafts](drafts/SUB-02-Subtitle-Studio.png) | — |
| SUB-03 | Template Catalog | `templates` | [PNG](SUB-03-Template-Catalog.png) | — |
| SUB-04 | Export Review | `subtitles/:id/export` | [PNG](SUB-04-Export-Review.png) | — |
| SOC-01 | Connections | `social/accounts` | [PNG](SOC-01-Connections.png) | — |
| SOC-02 | Publishing Queue | `publish` | [PNG](SOC-02-Publishing-Queue.png) | — |
| SOC-03 | Post Composer | `publish/:id` | **Corrected — pending owner re-review** → [drafts](drafts/SOC-03-Post-Composer.png) | — |
| AUTO-01 | Automation Rules | `automation` | [PNG](AUTO-01-Automation-Rules.png) | — |
| AUTO-02 | Rule / Flow Builder | `automation/:rule` | [PNG](AUTO-02-Rule-Flow-Builder.png) · fix awaiting targeted re-review: [after](drafts/regression-fixes/AUTO-02-Rule-Flow-Builder.png) | [en-light](variants/en-light/AUTO-02-Rule-Flow-Builder.png) · [fa-dark](variants/fa-dark/AUTO-02-Rule-Flow-Builder.png) · [fa-light](variants/fa-light/AUTO-02-Rule-Flow-Builder.png) |
| AUTO-03 | Response Library | `automation/responses` | [PNG](AUTO-03-Response-Library.png) · fix awaiting targeted re-review: [after](drafts/regression-fixes/AUTO-03-Response-Library.png) | — |
| AUTO-04 | Forms & Leads | `automation/forms` | [PNG](AUTO-04-Forms-Leads.png) | — |
| AUTO-05 | Delivery Audit | `automation/audit` | [PNG](AUTO-05-Delivery-Audit.png) | — |
| INBOX-01 | Unified Inbox | `inbox` | [PNG](INBOX-01-Unified-Inbox.png) | — |
| ANL-01 | Analytics Overview | `analytics` | [PNG](ANL-01-Analytics-Overview.png) | — |
| ANL-02 | Content Insights | `analytics/content/:id` | [PNG](ANL-02-Content-Insights.png) | — |
| ANL-03 | Review & Experiments | `analytics/review` | [PNG](ANL-03-Review-Experiments.png) | — |
| SET-01 | General & Appearance | `settings/general` | [PNG](SET-01-General-Appearance.png) · fix awaiting targeted re-review: [after](drafts/regression-fixes/SET-01-General-Appearance.png) | [en-light](variants/en-light/SET-01-General-Appearance.png) · [fa-dark](variants/fa-dark/SET-01-General-Appearance.png) · [fa-light](variants/fa-light/SET-01-General-Appearance.png) |
| SET-02 | Packages & Resources | `settings/packages` | [PNG](SET-02-Packages-Resources.png) | — |
| SET-03 | Storage, Sync & Recovery | `settings/storage` | [PNG](SET-03-Storage-Sync-Recovery.png) | — |
| SET-04 | Account, Privacy & Support | `settings/account` | [PNG](SET-04-Account-Privacy-Support.png) | — |
| SET-05 | Updates & Diagnostics | `settings/diagnostics` | [PNG](SET-05-Updates-Diagnostics.png) | — |

## Shared overlay families (11, not counted as desktop archetypes)

| ID | Overlay | Primary | Variants |
|---|---|---|---|
| OV-01 | Contextual Agent Dock | [PNG](shared/OV-01-Contextual-Agent-Dock.png) · fix awaiting targeted re-review: [after](drafts/regression-fixes/shared/OV-01-Contextual-Agent-Dock.png) | — |
| OV-02 | Global Search / Workspace Switch | [PNG](shared/OV-02-Global-Search-Workspace-Switch.png) · fix awaiting targeted re-review: [after](drafts/regression-fixes/shared/OV-02-Global-Search-Workspace-Switch.png) | — |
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

## History

- [history/pilot-2026-12-07/](history/pilot-2026-12-07/) — the three original pilot images (HOME-01, DIR-03, SUB-02), byte-identical to their original blobs; historical visual-direction references, superseded by the corrected proposals in drafts/.
- [history/rejected/SOC-03-Post-Composer-5b59797.png](history/rejected/SOC-03-Post-Composer-5b59797.png) — the rejected render, kept as root-cause evidence ([SOC03_ROOT_CAUSE.md](../specifications/SOC03_ROOT_CAUSE.md)).

PNG files under layouts/: 127.
