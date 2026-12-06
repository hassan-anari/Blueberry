# Canonical Project Data Model — Phase 01R-E

Implementation: `src/core/bbf_project.c` (schema v1 + migration v2), API `include/bbf/bbf_project.h`. Tests: T13 (identity), T14 (isolation), T16 (relink), T18/T22 (outbox), T23 (time).

## 1. One content identity

Every module works on the **same** `content_item` row (UUID v4 `id`). Calendar, Kanban, scripts, shot plans, Director scenes, media, takes, transcriptions, captions, exports, approvals, publishing intents, analytics and AI proposals are child rows keyed by `content_id`; none of them copies the content's title/status. T13 asserts exactly one `content_item` row after calendar, script, shot-plan, scene and board edits, and that all hang off one id after reopening. Kanban moves update `content_item.board_column/board_rank` (rev+1), never a board-local copy.

## 2. Entities and relationships

```
workspace 1─* brand 1─* creator_profile
brand 1─* content_item ─┬─* calendar_entry          (start_utc_ms, end_utc_ms, tz IANA)
                        ├─* script_rev (content_id, rev)        immutable revisions; content_item.script_head
                        ├─* shot_plan_rev (content_id, rev)     immutable; shotplan_head
                        ├─* director_scene  rel_path (inside the content folder), scene_hash, engine_build
                        ├─* media_asset  mode external|managed, path, size, fp (fingerprint), sha256, probe_json
                        │      └─* take (asset_id, shot_ref)
                        ├─* transcription_rev  engine, package_id, package_version, result_json, asset_id
                        ├─* caption_rev (content_id, rev)  transcription_id, doc_json (blueberry.caption/1), template_id, template_version
                        ├─* content_pin (v2)  kind, package_id, version   (template / font / 3D asset versions)
                        ├─* export_artifact  state, path, sha256, bytes, caption_ref
                        ├─* approval  export_id, binding_hash, schedule_json, approver, revoked_ms
                        ├─* publishing_intent  platform, approval_id, state, rev
                        ├─* analytics_snapshot  source, metrics_json
                        └─* ai_proposal  kind, provider, json, state (proposed/accepted/rejected)
pending_operation  (outbox; entity, entity_id, entity_rev, idempotency_key UNIQUE, approval_id, state)
conflict, tombstone (entity, entity_id, rev), draft (autosave), import_journal, meta
```

Template and asset **versions** are package versions (immutable, content-addressed by the signed manifest); the project references them by `(package_id, version)` in `content_pin` and `caption_rev`, and the package manager keeps pinned versions installed (`bbf_pkg_pin`, removal refused while pinned unless forced, T08/T19).

## 3. Stable identifiers and revisions

- UUID v4 for entities; `(content_id, rev)` for immutable revision tables.
- Every mutable row has `rev`; updates are `UPDATE … WHERE id=? AND brand_id=? AND rev=?` (optimistic concurrency). A stale base revision returns `BBF_E_CONFLICT` with the current revision (T13, T22).
- Deletes are soft (`deleted_ms`) plus a `tombstone(entity, id, rev)` for synchronisation.

## 4. Ownership and brand isolation (two layers)

1. **API scope**: every call takes a `bbf_scope {workspace_id, brand_id}` obtained from `bbf_scope_for(ws, brand)`. Each read/write checks the target row's brand (`own()`), including indirect access through child ids (a script id of brand A used with brand B's scope).
2. **SQLite triggers**: on every child table, `BEFORE INSERT/UPDATE` aborts when `NEW.brand_id` or `NEW.workspace_id` differs from the parent `content_item`; `content_item` cannot change brand or workspace; a content item cannot be inserted into a brand of another workspace.

T14 verifies: brand B cannot read, write scripts, update, or schedule brand A content; raw SQL inserting a child row with a mismatching brand is aborted by the trigger; moving content to another brand is rejected; a scope from another workspace is refused; no partial revision row is left after a refused write. T18 verifies the server side refuses a cross-brand mutation (403 → `failed`, not retried).

### Phase 01C cross-brand approval risk (reviewed)
Risk: an approval granted under one brand being used to publish another brand's (or a modified) content. Mitigation implemented: `approval.binding_hash` = SHA-256 over `blueberry.approval/1|content id|completed export SHA-256|caption head|package pins|title|schedule`; the approval row itself is brand-scoped by trigger; `bbf_approval_check` recomputes it before any approval-bound operation is sent. T18: captions changed after approval → publish blocked locally, never sent; publish without approval → blocked. Approvals are brand-scoped rows protected by the same triggers.

## 5. Large media
Video/audio never go into SQLite rows. `media_asset` stores the path (external: user's file, never moved or deleted; managed: copied into the workspace `media/` folder through `import_journal` + `.part` + rename), size, and a fingerprint = SHA-256 of `"<size>:" + first 1 MiB + last 1 MiB` (full SHA-256 optional). Missing media are detected by status `missing|changed|ok` and relinked by fingerprint (T16).

## 6. Time
Canonical timestamps are UTC milliseconds. `calendar_entry.tz` keeps the IANA zone the user scheduled in. Presentation uses `bbf_tz` (OS zone rules) with the `display_tz` setting; changing the display zone never rewrites stored values (T23). The earlier hard-coded +03:30 offset in the Lab calendar was removed.

## 7. Schema migration
v1 → v2 adds `content_item.pillar` and `content_pin` (backfilled from caption heads), re-creates brand triggers, inside `BEGIN IMMEDIATE`; a consistent backup (`sqlite3_backup`) is written first. T13 migrates a real v1 database fixture created by the v1 schema code; T15 kills the process during migration and verifies the database still opens at v1 with the backup present, then migrates.

Final evidence: T13, T14, T21, T22 and E04/E06/E10 (transcription, caption, scene link, export persisted and reopened) PASS on Windows CI run 47669960365 (source 4901a42).
