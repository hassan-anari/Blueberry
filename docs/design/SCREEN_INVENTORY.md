# Screen inventory — proposal

46 desktop archetypes, 11 shared surfaces, 4 separate web/operator surfaces. All 267 features mapped to one or more screen or system boundaries; mapping is design coverage, not implementation.

## Access

| ID | Surface | Route / boundary | Coverage |
|---|---|---|---|
| AUTH-01 | Sign in / register | auth | Signed-out local work availability explicit; cloud requires account. |
| AUTH-02 | Recovery / session | auth/recovery | Recovery, expiry, retry, return to prior context. |
| AUTH-03 | Workspace chooser | workspaces | Create/select workspace and brand; preserve isolation. |
| AUTH-04 | Brand onboarding | onboarding | Wizard steps; website assist optional; manual path. |

## Overview & planning

| ID | Surface | Route / boundary | Coverage |
|---|---|---|---|
| HOME-01 | Overview | home | Current plan, upcoming tasks, actionable metrics, blockers. |
| PLAN-01 | Content board | work/board | Kanban, filters, stage settings, archive. |
| PLAN-02 | Calendar | work/calendar | Day/week/month, production vs publish dates, Jalaali/Gregorian. |
| PLAN-03 | Plan builder / review | work/plan | 30-day horizon editable, preview diff and approve; no silent replacement. |
| PLAN-04 | Content detail | work/content/:id | Canonical content identity with brief, tasks, revisions, files and publication references. |
| PLAN-05 | Batch filming | work/batches | Group shots, checklist and take notes. |

## Brand

| ID | Surface | Route / boundary | Coverage |
|---|---|---|---|
| BRAND-01 | Brand profile / strategy | brand/profile | Tabs: profile, audience, goals, voice, visual kit, pillars, offers, constraints. |
| BRAND-02 | Resources & equipment | brand/resources | Equipment, crew, linked locations. |
| BRAND-03 | Memory & persona | brand/memory | Provenance, proposals vs approved, revisions, delete/redact. |
| BRAND-04 | Team & approvals | brand/team | Roles, invites, publishing approval, assignment. |

## Discovery

| ID | Surface | Route / boundary | Coverage |
|---|---|---|---|
| DISC-01 | Research / search | discovery | Permitted provider, filter/sort, watchlist/hashtag modes, manual fallback; G01/G10. |
| DISC-02 | Inspiration library | discovery/saved | Saved references and manual link import. |
| DISC-03 | Reference detail / brief | discovery/ref/:id | Source/observed metrics and missingness, pattern analysis, brief handoff. |

## Agent

| ID | Surface | Route / boundary | Coverage |
|---|---|---|---|
| AGENT-01 | Agent workspace | agent | Chat/history, tool progress, citations, proposal review, outage, budget. Also global contextual dock. |

## Director

| ID | Surface | Route / boundary | Coverage |
|---|---|---|---|
| DIR-01 | Director project / script | director/:id/script | Script versions, speaking time, scene breakdown, filming prep. |
| DIR-02 | Location library | director/locations | Location cards, consented photo import, measurements and uncertainty. |
| DIR-03 | Scene editor | director/:id/scene/:scene | Main viewport, portrait preview, scene hierarchy, camera/light/actor inspector, assets, CPU/GPU state. |
| DIR-04 | Shot list / storyboard | director/:id/shots | Shot table, still previews, direction, checklist, export. |
| DIR-05 | Teleprompter | director/:id/teleprompter | Focused native view, speed, scene nav, return to shot. |

## Media

| ID | Surface | Route / boundary | Coverage |
|---|---|---|---|
| MEDIA-01 | Media library | media | Asset tags, file fingerprints, relink, storage, externally edited masters. |
| MEDIA-02 | Asset detail / preview | media/:asset | Probe, playback, waveform, metadata, relink and unsupported format. |

## Subtitle

| ID | Surface | Route / boundary | Coverage |
|---|---|---|---|
| SUB-01 | Subtitle project chooser | subtitles | Choose existing content or import; package needs and job state. |
| SUB-02 | Subtitle Studio | subtitles/:id | Video preview, transcript, timeline, template and style inspector, semantic provider, bounded single-source trim only; no NLE. |
| SUB-03 | Template catalog | templates | Filter, preview, install, pin, presets, fonts; common packages; reuse as Studio browser. |
| SUB-04 | Export review | subtitles/:id/export | Output format/quality/encoder, path, progress/cancel/error and revision fingerprint. |

## Social

| ID | Surface | Route / boundary | Coverage |
|---|---|---|---|
| SOC-01 | Connections | social/accounts | Official account connection, capability/permission states; future platforms disabled. |
| SOC-02 | Publishing queue | publish | Scheduled/blocked/unknown/published; manual reminder instead of timed deletion. |
| SOC-03 | Post composer | publish/:id | Media type, caption, cover, readiness, upload, approve/schedule/manual export. |
| AUTO-01 | Automation rules | automation | Rules list, activation/version, audit, eligible status. |
| AUTO-02 | Rule / flow builder | automation/:rule | Triggers, matching, flow/actions, responses, follow unknown, policy preview; simulator. |
| AUTO-03 | Response library | automation/responses | Reusable responses, FAQ/menu and product cards conditional. |
| AUTO-04 | Forms & leads | automation/forms | Form editor, consent, responses, export/dedupe. |
| AUTO-05 | Delivery audit | automation/audit | Versions, attempts, suppression, unknown and handoff. |
| INBOX-01 | Unified inbox | inbox | Three-pane conversation/comments, notes, tags, assignment, eligible reply, AI drafts. |

## Analytics

| ID | Surface | Route / boundary | Coverage |
|---|---|---|---|
| ANL-01 | Analytics overview | analytics | Account dates, available metrics, pillars, age-normalized comparisons; missing null. |
| ANL-02 | Content insights | analytics/content/:id | Exact remote ID/revision, snapshots, retention only if available, attribution limits. |
| ANL-03 | Review & experiments | analytics/review | Performance review, experiment tracking, proposal diff and approve. |

## Settings

| ID | Surface | Route / boundary | Coverage |
|---|---|---|---|
| SET-01 | General & appearance | settings/general | UI locale, Dark/Light/System, independent palette presets/customization, preview/apply/reset, keyboard/scaling and operational languages. |
| SET-02 | Packages & resources | settings/packages | Optional module/resource catalog, installed status and exact versions, size/dependency confirmation, download/update/remove, pins, rollback, offline import; no automatic first-launch pack downloads. |
| SET-03 | Storage, sync & recovery | settings/storage | Autosave, cache, outbox, conflicts, backup/recovery, relink. |
| SET-04 | Account, privacy & support | settings/account | Session, usage, subscription gated, delete/export data, diagnostics/support. |
| SET-05 | Updates & diagnostics | settings/diagnostics | Installed core version, GitHub Releases check, release notes, download size, in-app update and restart, rollback/recovery, module lifecycle and diagnostics. |

## Shared overlays

| ID | Surface | Route / boundary | Coverage |
|---|---|---|---|
| OV-01 | Contextual agent dock | shared_surface | Global right/leading dock (mirror per locale), linked content scope. |
| OV-02 | Global search / workspace switch | shared_surface | Overlay; route to exact item. |
| OV-03 | Job center / notifications | shared_surface | Cross-module jobs, downloads and update staging, progress/cancel where supported; no forced restart during active work. |
| OV-04 | Approval / diff / conflict | shared_surface | Reusable revision-aware modal/sheet; approve exact digest. |
| OV-05 | Resource install / missing pack | shared_surface | Contextual install on first use: required vs optional dependencies, incremental download/installed size, consent, verification, retry/cancel/offline import; keep other workflows usable. |
| OV-06 | Media import / relink / consent | shared_surface | Shared file picker and consent, no raw upload by default. |
| OV-07 | Capability unavailable / reconnect | shared_surface | Honest offline, disabled, permission, unsupported and provider outage states. |
| OV-08 | Template preset / version detail | shared_surface | Reusable browser detail, install and pin. |
| OV-09 | Recover / destructive confirmation | shared_surface | Recover before destructive operations, explicit impact. |
| OV-10 | Transcription setup / model selection | shared_surface | Local model settings, glossary, optional permitted audio-only provider; consent. |
| OV-11 | Publication readiness / delivery details | shared_surface | Verify revision/upload, manual fallback and unknown state. |

## Web/operator surfaces (separate from desktop)

| ID | Surface | Route / boundary | Coverage |
|---|---|---|---|
| WEB-01 | Public product / downloads | external_surface | Public product site and initial lightweight core download from approved GitHub Release; subsequent updates in-app. |
| WEB-02 | Account / billing portal | external_surface | Approved provider only; subscription/usage/privacy. |
| OPS-01 | Support / administration | external_surface | Role-scoped operator console; not creator shell. |
| OPS-02 | Template Factory | external_surface | Internal authoring, validation, previews, signing/publication; not seller storefront. |

## Cross-cutting implementation (not screens)

| ID | Surface | Route / boundary | Coverage |
|---|---|---|---|
| SYS-01 | Native shell and persistence | cross_cutting | Core-only distribution, versioned packages and verified GitHub Releases updater, storage/recovery, ABI, centralized semantic theme and product identity config; no dedicated route needed. |
| SYS-02 | AI service and evaluation | cross_cutting | Adapter, permission, injection and evaluation contracts. |
| SYS-03 | Provider and scheduler jobs | cross_cutting | Durable service operation; user sees real states. |
| SYS-04 | Media / render / licensing | cross_cutting | Engine and rights acceptance separate from UI. |
| SYS-05 | Automation policy and isolation | cross_cutting | Eligibility, no unauthorized effects and tenant isolation. |

## Disabled/deferred (not active screens)

| ID | Surface | Route / boundary | Coverage |
|---|---|---|---|
| FUT-EDITOR | Video Editor — V2 | disabled_placeholder | No active editor route or simulated operations. |
| FUT-PLATFORMS | YouTube/TikTok and other platforms | disabled_placeholder | Visible disabled capability entries only. |
| FUT-LATER | Deferred capabilities | deferred | No V1 UI work for mobile companion, translation, character animation or animated previs. |

Exact per-feature mapping in SCREEN_INVENTORY.json. Page routes are stable internal identifiers, not web URLs or required separate windows. Detail route instances share a single layout. Tabs, drawers, wizard steps and states require subsequent interaction specs; do not inflate count into independent pages. No V2 editor or future platform implementation.

## 2026-12-07 owner direction

Visual direction, Core-only installation, user-triggered packages and in-app GitHub Releases update flow approved; no new desktop archetypes. SET-02/SET-05, OV-03/OV-05, WEB-01 and SYS-01 carry updated requirements. See VISUAL_DIRECTION.md and DISTRIBUTION_AND_UPDATES.md. Exact per-feature coverage remains in JSON.

Revised visual pilot direction accepted; SET-01 and SYS-01 include configurable palettes and centralized product display identity. See THEME_AND_BRANDING.md. Counts unchanged.

## Design status (final owner approval 2026-12-08 — design frozen)

- All 46 desktop layouts, 11 shared overlay families and 2 component libraries are **owner-approved** — [canonical gallery](layouts/README.md). HOME-01, DIR-03, SUB-02 and SOC-03 (corrected after the 2026-12-07 review) and the eight regression corrections (AGENT-01, AUTO-02, AUTO-03, PLAN-01, PLAN-04, SET-01, OV-01, OV-02) were approved on 2026-12-08 and promoted to canonical paths.
- WEB-01, WEB-02, OPS-01, OPS-02 are **visually acceptable, deferred** — [deferred](layouts/deferred/README.md).
- Original pilots kept as historical references: [history/pilot-2026-12-07](layouts/history/pilot-2026-12-07/). Register: [APPROVAL_REGISTER.json](APPROVAL_REGISTER.json). Routing: [navigation/NAVIGATION_ROUTING.md](navigation/NAVIGATION_ROUTING.md).

No change to requirement coverage, route count or screen IDs. Design approval is not implementation acceptance.
