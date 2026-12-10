# PH03-W01 Content Workspace — HANDOFF

Branch `phase03/content-workspace` from `ae1ebf1bd69102f6d6ca37c857a4d0865cbc554c` (INT02 foundation + owner decisions P03-D-24..31).
Draft PR targets `phase03/integration-candidate`. No merge, no force-push.

## Frozen inputs

- AGENTS.md (owner policy 2026-12-06).
- docs/design/specifications/SCREEN_SPECIFICATIONS.md — PLAN-01 Content Board (`work/board`), PLAN-04 Content Detail (`work/content/:id`).
- docs/design/navigation/NAVIGATION_ROUTING.{md,json} — canonical routes, context `cnt` + content revision.
- docs/design/layouts/PLAN-01-Content-Board.png, PLAN-04-Content-Detail.png; DESIGN_TOKENS.json; VISUAL_DIRECTION.md.
- contracts/v1/schemas/domain.v1.json (ContentItemData, BriefData), include/bbf/bbf_storage.h, bbf_storage_sync.h (native 1.4.0), bbf_ui.h (REQ-9 context).
- Decision P03-D-26: approval UI deferred to Phase 04.

## Checkpoints

| # | Content | Remote SHA |
|---|---|---|
| 0 | Branch + this handoff (plan only, unverified, [skip ci]) | see PR |

## Status

Checkpoint 0: scope inventory in progress (IMPLEMENTATION_MATRIX.md next). No code yet.

## Next action

Publish the finite implementation matrix (PLAN-01/PLAN-04 requirement → admitted storage/composition operation or exact blocker).
