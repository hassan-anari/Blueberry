# Native contract 1.7.0 — release notes (engineering; not a product release)

1.7.0 is additive over 1.6.0. Existing 1.6.0 callers compile and behave unchanged.

New (opt-in headers, include them explicitly):
- `bbf/bbf_content_batch.h`: atomic plan application (`bbf_content_create_staged_batch`), exact local plan approval
  (`bbf_plan_approve`, `bbf_plan_approval_state_json`), board snapshot and canonical board digest
  (`bbf_board_snapshot_json`, `bbf_board_digest`). Up to 200 items per application; boards above 10 000 heads refuse
  with `board_too_large`. Plan approval is local and unlinked stores only.
- `bbf/bbf_storage_research.h`: local research sessions, sources and findings of one brand (create, exact-base update and
  delete, get, bounded list and history pages of at most 100 items and 1 MiB with snapshot cursors, canonical source key).
  Research never leaves the device.

Data:
- Workspace schema step 10 (`0010_research`), additive; reversible while empty, otherwise by the verified pre-migration
  backup (the whole database returns to the backup instant).
- `domain.v1` 1.2.0 / `compat.v1` 1.1.0: four optional PlanData members (S-W06-1). Clients send them only to servers that
  advertise `blueberry.domain` >= 1.2.0; queued plan operations are held (`version_gated`) otherwise.

Not in 1.7.0: online publishing, provider-fetched analytics, linked plan approval, new document or entity kinds, server
migrations. Publishing drafts and Analytics records remain local-only product data.
