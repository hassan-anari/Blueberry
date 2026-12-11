# PH07-PUB-I01 — local Publishing workspace and SOC-03 Post Composer (plan)

Baseline: `d64b27b4919062ade047cfb8a4f85ea6c2b34fd3` (head of `phase03/integration` and `integration/ph04-agent-int02`
at task start; promoted common baseline). Branch `phase07/pub-i01-publishing-composer`, Draft PR into
`phase03/integration`. No merge, promotion, deployment or live provider activation.

## Frozen inputs
- Approved SOC-03 design: `docs/design/layouts/SOC-03-Post-Composer.png` (+ EN/FA x Dark/Light, min-size render),
  `docs/design/specifications/SCREEN_SPECIFICATIONS.md#SOC-03`, `SOC03_ROOT_CAUSE.md`; SOC-02 queue spec.
- Navigation: `publish` (SOC-02), `publish/:id` (SOC-03) carry cnt + post + export rev + caption rev
  (`docs/design/navigation/NAVIGATION_ROUTING.md`).
- Roadmap Phase 07 (`docs/phase00/ROADMAP.md`), DD-011 (live Meta gates open), BE-009 (Instagram-only V1, verified
  upload / approved revision before desktop-off scheduling), `domain.v1` ContentFormat (reel/image/carousel),
  `PublicationRef` (server-authoritative identity bridge; Phase 07 owns behaviour), `roles.v1` (`publish`).
- Content Domain: native contract 1.5.0 entity API (`bbf_storage_sync.h`), asset registry (`bbf_storage_ext.h`
  v1.1.0), storage stage/authority policy (PH03-W02-I02, enforced inside every entity write), W01 Content Workspace
  service (`bb_content.h`), Shared UX kit (`bb_ui_kit.h`, BB-UX02).

## Scope (implemented in this task)
1. SOC-03 composer opened on the exact canonical content identity (`publish/<content uuid>`, opener revision checked).
2. Media: existing content assets (`asset` entities of the content) verified against the local asset registry
   (deep SHA-256 re-check); optional "Add export file" registers a local export through the admitted registry API.
3. Caption + hashtag editing with Instagram limits (2,200 characters, 30 hashtags), code-point exact, never truncated.
4. Instagram format preview (Reel 9:16, Image 4:5, Carousel 4:5 with item dots; Story visible but gated).
5. Local publication draft persisted as ONE revisioned `document` child of the content item (no second database),
   bound to its exact base on every save; unsaved edits kept as storage autosave for restart recovery.
6. Truthful readiness checklist; live account / upload / schedule / Stories rows are BLOCKED with their gate.
7. Manual publishing fallback: copy caption + hashtags, open the verified media file location, step list. Never marks
   anything published.
8. SOC-02 local Publishing workspace: the local drafts of the open brand; server queue states stated unavailable.

## Not in scope / gated
Live Instagram connection, upload, scheduling, Stories publishing, first comment, AI caption suggestions, cover frame
extraction, server publication state, approval requests to a server (W-5), linked-workspace draft sync.

## Contract position
No public contract is admitted. Two proposals are recorded (CONTRACT_PROPOSALS.md): PUB-CR-01 interchange schema
`blueberry.publication_draft.v1` for `document` bodies; PUB-CR-02 asset entity <-> registry binding by identical id.
Until admitted, drafts are written only in never-linked local workspaces (linked: read-only with the reason).
