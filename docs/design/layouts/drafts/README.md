# Corrected layouts — owner re-review gallery

> **Status: corrected proposals pending owner re-review — NOT owner-approved.** Approved work is in [../README.md](../README.md).

Four desktop layouts, each in English Dark (primary), English Light, Persian Dark and Persian Light at 1600 × 1000, plus minimum-size renders (1280 × 800, collapsed 68 px sidebar) in English Dark and Persian Dark. Built from the same editable source and tokens as the approved screens (`docs/design/prototype/`).

| ID | Screen | Route | EN Dark | EN Light | FA Dark | FA Light | Min-size EN | Min-size FA |
|---|---|---|---|---|---|---|---|---|
| HOME-01 | Overview | `home` | [PNG](HOME-01-Overview.png) | [PNG](variants/en-light/HOME-01-Overview.png) | [PNG](variants/fa-dark/HOME-01-Overview.png) | [PNG](variants/fa-light/HOME-01-Overview.png) | [PNG](min-size/en-dark/HOME-01-Overview.png) | [PNG](min-size/fa-dark/HOME-01-Overview.png) |
| DIR-03 | Director Scene Editor | `director/:id/scene/:scene` | [PNG](DIR-03-Director-Scene-Editor.png) | [PNG](variants/en-light/DIR-03-Director-Scene-Editor.png) | [PNG](variants/fa-dark/DIR-03-Director-Scene-Editor.png) | [PNG](variants/fa-light/DIR-03-Director-Scene-Editor.png) | [PNG](min-size/en-dark/DIR-03-Director-Scene-Editor.png) | [PNG](min-size/fa-dark/DIR-03-Director-Scene-Editor.png) |
| SUB-02 | Subtitle Studio | `subtitles/:id` | [PNG](SUB-02-Subtitle-Studio.png) | [PNG](variants/en-light/SUB-02-Subtitle-Studio.png) | [PNG](variants/fa-dark/SUB-02-Subtitle-Studio.png) | [PNG](variants/fa-light/SUB-02-Subtitle-Studio.png) | [PNG](min-size/en-dark/SUB-02-Subtitle-Studio.png) | [PNG](min-size/fa-dark/SUB-02-Subtitle-Studio.png) |
| SOC-03 | Post Composer | `publish/:id` | [PNG](SOC-03-Post-Composer.png) | [PNG](variants/en-light/SOC-03-Post-Composer.png) | [PNG](variants/fa-dark/SOC-03-Post-Composer.png) | [PNG](variants/fa-light/SOC-03-Post-Composer.png) | [PNG](min-size/en-dark/SOC-03-Post-Composer.png) | [PNG](min-size/fa-dark/SOC-03-Post-Composer.png) |

## HOME-01 — Overview

![HOME-01 EN Dark](HOME-01-Overview.png)

Rebuilt as the workspace dashboard in the canonical shell: continue-working cards open the module where work stopped (same content ID), attention list for blockers, this-week strip, pipeline, plan progress, 7-day results with denominators, Agent suggestions, jobs/sync. Every actionable element has a documented destination (NAVIGATION_ROUTING.md).

Superseded reference: [2026-12-07 pilot](../history/pilot-2026-12-07/HOME-01-Overview.png) · Spec: [SCREEN_SPECIFICATIONS.md#home-01](../../specifications/SCREEN_SPECIFICATIONS.md#home-01) · Routing: [NAVIGATION_ROUTING.md](../../navigation/NAVIGATION_ROUTING.md)

## DIR-03 — Director Scene Editor

![DIR-03 EN Dark](DIR-03-Director-Scene-Editor.png)

Rebuilt as a native Director Studio tab (Script · Scene editor · Shot list · Teleprompter · Locations) with scene switcher, approximate editable 3D viewport (CPU idle, GPU optional), hierarchy, asset library with missing pack, 9:16 portrait preview from Camera A, transforms/FOV inspector, planned path (no animation), revisions s6/s7 and storyboard link.

Superseded reference: [2026-12-07 pilot](../history/pilot-2026-12-07/DIR-03-Director-Scene-Editor.png) · Spec: [SCREEN_SPECIFICATIONS.md#dir-03](../../specifications/SCREEN_SPECIFICATIONS.md#dir-03) · Routing: [NAVIGATION_ROUTING.md](../../navigation/NAVIGATION_ROUTING.md)

## SUB-02 — Subtitle Studio

![SUB-02 EN Dark](SUB-02-Subtitle-Studio.png)

Rebuilt in the Subtitle module tabs: Persian transcript with word timing, low-confidence and script-deviation marks, emphasis and timing locks; synced 9:16 preview; style inspector with contextual template strip (drawer, no route change); optional semantic model install; single-source bounded trim; cue/word/audio timeline (LTR); Export → SUB-04 with exact revision.

Superseded reference: [2026-12-07 pilot](../history/pilot-2026-12-07/SUB-02-Subtitle-Studio.png) · Spec: [SCREEN_SPECIFICATIONS.md#sub-02](../../specifications/SCREEN_SPECIFICATIONS.md#sub-02) · Routing: [NAVIGATION_ROUTING.md](../../navigation/NAVIGATION_ROUTING.md)

## SOC-03 — Post Composer

![SOC-03 EN Dark](SOC-03-Post-Composer.png)

Repaired rejected screen: bounded 9:16 preview (aspect-ratio, max-height), fixed cover strip, caption editor with hashtag chips and CTA select, AI suggestion, first comment, account/time, readiness, approval, manual fallback, history; Schedule disabled until approval.

Superseded reference: [rejected render](../history/rejected/SOC-03-Post-Composer-5b59797.png) · [root cause](../../specifications/SOC03_ROOT_CAUSE.md) · Spec: [SCREEN_SPECIFICATIONS.md#soc-03](../../specifications/SCREEN_SPECIFICATIONS.md#soc-03) · Routing: [NAVIGATION_ROUTING.md](../../navigation/NAVIGATION_ROUTING.md)

## Targeted re-review of fixes to approved screens

The regression pass found and fixed layout defects in shared CSS that also touched approved screens. Approved images are unchanged; the corrected renders are here for the owner to accept or reject. Details: [VISUAL_QA_REPORT.md](../../specifications/VISUAL_QA_REPORT.md).

| Screen | Defect fixed | Approved (before) | Corrected (after) |
|---|---|---|---|
| PLAN-01 | undo toast was off-screen in Persian (RTL transform); recentred in all variants | [before](../PLAN-01-Content-Board.png) | [after](regression-fixes/PLAN-01-Content-Board.png) |
| PLAN-04 | Persian hook in details now right-aligned (dir=auto) — source/render drift in the approved PNG | [before](../PLAN-04-Content-Detail.png) | [after](regression-fixes/PLAN-04-Content-Detail.png) |
| AGENT-01 | progress bar inside list item was collapsed (now visible) | [before](../AGENT-01-AI-Agent-Workspace.png) | [after](regression-fixes/AGENT-01-AI-Agent-Workspace.png) |
| AUTO-02 | condition select overflowed the inspector (now truncates with ellipsis); EN Dark + EN Light | [before](../AUTO-02-Rule-Flow-Builder.png) | [after](regression-fixes/AUTO-02-Rule-Flow-Builder.png) |
| AUTO-03 | DM preview image now honours its 180 px box (was cropped by an inline .thumb) | [before](../AUTO-03-Response-Library.png) | [after](regression-fixes/AUTO-03-Response-Library.png) |
| SET-01 | content-language select overflowed the left column (now contained) | [before](../SET-01-General-Appearance.png) | [after](regression-fixes/SET-01-General-Appearance.png) |
| OV-01 | undo toast recentred (shared with PLAN-01 host) | [before](../shared/OV-01-Contextual-Agent-Dock.png) | [after](regression-fixes/shared/OV-01-Contextual-Agent-Dock.png) |
| OV-02 | undo toast recentred (shared with PLAN-01 host) | [before](../shared/OV-02-Global-Search-Workspace-Switch.png) | [after](regression-fixes/shared/OV-02-Global-Search-Workspace-Switch.png) |

Fix-affected variants: [en-light/AUTO-02-Rule-Flow-Builder](regression-fixes/variants/en-light/AUTO-02-Rule-Flow-Builder.png) · [en-light/PLAN-01-Content-Board](regression-fixes/variants/en-light/PLAN-01-Content-Board.png) · [en-light/SET-01-General-Appearance](regression-fixes/variants/en-light/SET-01-General-Appearance.png) · [fa-dark/PLAN-01-Content-Board](regression-fixes/variants/fa-dark/PLAN-01-Content-Board.png) · [fa-light/PLAN-01-Content-Board](regression-fixes/variants/fa-light/PLAN-01-Content-Board.png)

PNG files under drafts/: 37 (16 corrected variants + 8 min-size + 13 regression-fix renders).
