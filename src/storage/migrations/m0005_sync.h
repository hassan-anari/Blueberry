/* C-STORAGE workspace schema step 5 (Phase 03, contracts/v1 SPEC §2 and §4.7 "Phase 03 storage change"):
 * content stage + legacy_status, the revisioned entity store with RFC 8785 digests, sync metadata, the remote-revision
 * cache, quarantine of unprocessable remote changes, the reconcile/ACK fields of outbox rows, typed conflict
 * resolution, autosave drafts and local workspace lifecycle.
 *
 * Atomicity: like every step it runs in ONE BEGIN IMMEDIATE transaction (bb_stg_migrate.c apply_step): the SQL below,
 * then the C backfill hook (bb_stg_m0005_backfill, bb_stg_entity.c) that writes the entity heads and revision history of
 * every existing workspace/brand/content row and the reconcile fields of existing outbox rows, then the registry row and
 * user_version. A crash anywhere leaves the database at schema 4, unchanged; reopening repeats the step from scratch.
 * The hook is identified in the step checksum by the M0005_HOOK_ID part, so a build with a different hook is a
 * different step (checksum mismatch, refused).
 *
 * Data preservation: nothing is dropped or rewritten. content_item.status keeps its Phase 02 value; stage takes it when
 * it is a ContentStage value, otherwise stage = 'draft' and the value is preserved verbatim in legacy_status (SPEC §2
 * "never drops it silently"). content_revision snapshots stay untouched (immutable). Outbox rows keep every column; the
 * new columns are filled only where the existing revision history determines them exactly (content_item ops), and
 * stay NULL ("legacy": not sendable through the Phase 03 sync path, still served by the Phase 02 lifecycle) otherwise.
 *
 * Irreversible: the step holds the authoritative digests and sync state of linked data. Rollback below 5 restores the
 * verified pre-migration backup (bbf_store_rollback_plan_json reports it). */
#ifndef BB_STG_M0005_H
#define BB_STG_M0005_H

#define M0005_STAGES "'draft','planned','scripting','pre_production','filming','editing','post_production','review','approved','scheduled','published','archived'"
#define M0005_KINDS "'workspace','brand','brand_profile','content_item','plan','brief','calendar_entry','document','asset','approval'"

#ifndef BB_STG_M0005_MACROS_ONLY
static const char *const M0005_UP[] = {
"-- hook: bb_stg_m0005_backfill v1 (entity heads + revision history + outbox reconcile fields + sync_state)\n",
/* ---- content stage (domain.v1 ContentStage) and legacy_status */
"ALTER TABLE content_item ADD COLUMN stage TEXT NOT NULL DEFAULT 'draft' CHECK(stage IN (" M0005_STAGES "));\n",
"ALTER TABLE content_item ADD COLUMN legacy_status TEXT CHECK(legacy_status IS NULL OR length(legacy_status) BETWEEN 1 AND 40);\n",
"UPDATE content_item SET stage = CASE WHEN status IN (" M0005_STAGES ") THEN status ELSE 'draft' END,"
"  legacy_status = CASE WHEN status IN (" M0005_STAGES ") THEN NULL ELSE status END;\n",
/* Phase 02 writers (bbf_content_update "status") keep stage/legacy_status consistent in bb_stg_content.c mutate() */
/* ---- local lifecycle */
"ALTER TABLE workspace ADD COLUMN archived_ms INTEGER;\n",
/* ---- revisioned entity store: one head per (kind, id), immutable revision rows keyed by (kind, id, rev, sha256)
 *      because a rev number is only unique once acknowledged (SPEC §2 "Revisions") */
"CREATE TABLE entity_head("
"  kind TEXT NOT NULL CHECK(kind IN (" M0005_KINDS ")),"
"  id TEXT NOT NULL CHECK(length(id) = 36),"
"  workspace_id TEXT NOT NULL REFERENCES workspace(id),"
"  brand_id TEXT,"
"  rev INTEGER NOT NULL CHECK(rev >= 1),"
"  parent_rev INTEGER,"
"  sha256 TEXT NOT NULL CHECK(length(sha256) = 64),"
"  data TEXT CHECK(data IS NULL OR (json_valid(data) AND json_type(data) = 'object')),"
"  deleted_ms INTEGER,"
"  created_ms INTEGER NOT NULL,"
"  updated_ms INTEGER NOT NULL,"
"  synced_rev INTEGER,"            /* last revision both sides agree on (exact ACK, reconcile applied, or pulled) */
"  synced_sha256 TEXT CHECK(synced_sha256 IS NULL OR length(synced_sha256) = 64),"
"  origin TEXT NOT NULL CHECK(origin IN ('local','remote','merge','migrated')),"
"  PRIMARY KEY(kind, id),"
"  CHECK((kind = 'workspace') = (brand_id IS NULL)),"
"  CHECK((deleted_ms IS NULL) = (data IS NOT NULL)),"
"  CHECK((rev = 1 AND parent_rev IS NULL) OR parent_rev = rev - 1),"
"  CHECK((synced_rev IS NULL) = (synced_sha256 IS NULL)),"
"  FOREIGN KEY(workspace_id, brand_id) REFERENCES brand(workspace_id, id)) STRICT;\n",
"CREATE INDEX entity_head_scope ON entity_head(workspace_id, brand_id, kind, deleted_ms);\n",
"CREATE TRIGGER entity_head_no_move BEFORE UPDATE OF kind, id, workspace_id, brand_id ON entity_head"
"  WHEN NEW.kind IS NOT OLD.kind OR NEW.id IS NOT OLD.id OR NEW.workspace_id IS NOT OLD.workspace_id"
"    OR NEW.brand_id IS NOT OLD.brand_id BEGIN"
"  SELECT RAISE(ABORT, 'immutable: entity identity and scope are permanent'); END;\n",
/* the head always names an existing revision row; it may move back to an earlier rev number only when unacknowledged
 * local revisions are rebased onto the server head (a rev is unique only once acknowledged, SPEC §2) */
"CREATE TRIGGER entity_head_names_revision_ins AFTER INSERT ON entity_head"
"  WHEN NOT EXISTS (SELECT 1 FROM entity_revision r WHERE r.kind = NEW.kind AND r.id = NEW.id AND r.rev = NEW.rev AND r.sha256 = NEW.sha256) BEGIN"
"  SELECT RAISE(ABORT, 'entity head must name a stored revision'); END;\n",
"CREATE TRIGGER entity_head_names_revision_upd AFTER UPDATE OF rev, sha256 ON entity_head"
"  WHEN NOT EXISTS (SELECT 1 FROM entity_revision r WHERE r.kind = NEW.kind AND r.id = NEW.id AND r.rev = NEW.rev AND r.sha256 = NEW.sha256) BEGIN"
"  SELECT RAISE(ABORT, 'entity head must name a stored revision'); END;\n",
"CREATE TRIGGER entity_head_no_rewind_synced BEFORE UPDATE OF rev ON entity_head"
"  WHEN NEW.rev < OLD.rev AND OLD.synced_rev IS NOT NULL AND NEW.rev < OLD.synced_rev BEGIN"
"  SELECT RAISE(ABORT, 'immutable: an acknowledged revision is never rewound'); END;\n",
/* no resurrection: a tombstone is final unless it is an unacknowledged local delete that lost a conflict */
"CREATE TRIGGER entity_head_no_resurrection BEFORE UPDATE OF deleted_ms ON entity_head"
"  WHEN OLD.deleted_ms IS NOT NULL AND NEW.deleted_ms IS NULL"
"    AND NOT (OLD.synced_rev IS NOT NULL AND OLD.synced_rev < OLD.rev) BEGIN"
"  SELECT RAISE(ABORT, 'tombstone: a deleted entity is never resurrected'); END;\n",
"CREATE TRIGGER entity_head_no_delete BEFORE DELETE ON entity_head BEGIN"
"  SELECT RAISE(ABORT, 'immutable: entities are tombstoned, never deleted'); END;\n",
"CREATE TABLE entity_revision("
"  kind TEXT NOT NULL,"
"  id TEXT NOT NULL,"
"  rev INTEGER NOT NULL CHECK(rev >= 1),"
"  sha256 TEXT NOT NULL CHECK(length(sha256) = 64),"
"  parent_rev INTEGER,"
"  parent_sha256 TEXT CHECK(parent_sha256 IS NULL OR length(parent_sha256) = 64),"
"  workspace_id TEXT NOT NULL,"
"  brand_id TEXT,"
"  op TEXT NOT NULL CHECK(op IN ('create','update','delete')),"
"  data TEXT CHECK(data IS NULL OR (json_valid(data) AND json_type(data) = 'object')),"
"  deleted INTEGER NOT NULL CHECK(deleted IN (0,1)),"
"  payload_purged INTEGER NOT NULL DEFAULT 0 CHECK(payload_purged IN (0,1)),"
"  origin TEXT NOT NULL CHECK(origin IN ('local','remote','merge','migrated')),"
"  op_id TEXT,"
"  origin_device_id TEXT,"
"  changed_fields TEXT CHECK(changed_fields IS NULL OR json_valid(changed_fields)),"
"  created_ms INTEGER NOT NULL,"
"  PRIMARY KEY(kind, id, rev, sha256),"
"  CHECK((rev = 1 AND parent_rev IS NULL) OR parent_rev = rev - 1),"
"  CHECK(deleted = 0 OR data IS NULL),"
"  CHECK(deleted = 1 OR data IS NOT NULL OR payload_purged = 1),"
"  CHECK(op <> 'delete' OR deleted = 1),"
"  FOREIGN KEY(workspace_id) REFERENCES workspace(id)) STRICT;\n",
"CREATE INDEX entity_revision_scope ON entity_revision(workspace_id, brand_id, kind);\n",
"CREATE TRIGGER entity_revision_purge_only BEFORE UPDATE ON entity_revision"
"  WHEN NOT (OLD.payload_purged = 0 AND NEW.payload_purged = 1 AND NEW.data IS NULL"
"    AND NEW.kind IS OLD.kind AND NEW.id IS OLD.id AND NEW.rev IS OLD.rev AND NEW.sha256 IS OLD.sha256"
"    AND NEW.parent_rev IS OLD.parent_rev AND NEW.parent_sha256 IS OLD.parent_sha256 AND NEW.workspace_id IS OLD.workspace_id"
"    AND NEW.brand_id IS OLD.brand_id AND NEW.op IS OLD.op AND NEW.deleted IS OLD.deleted AND NEW.origin IS OLD.origin"
"    AND NEW.op_id IS OLD.op_id AND NEW.origin_device_id IS OLD.origin_device_id AND NEW.changed_fields IS OLD.changed_fields"
"    AND NEW.created_ms IS OLD.created_ms) BEGIN"
"  SELECT RAISE(ABORT, 'immutable: a revision changes only by payload purge'); END;\n",
"CREATE TRIGGER entity_revision_no_delete BEFORE DELETE ON entity_revision BEGIN"
"  SELECT RAISE(ABORT, 'immutable: revision evidence is never deleted'); END;\n",
/* ---- outbox: reconcile query fields (SPEC §4.6) and exact-ACK digest (§4.2) */
"ALTER TABLE pending_operation ADD COLUMN op_kind TEXT CHECK(op_kind IS NULL OR op_kind IN ('create','update','delete'));\n",
"ALTER TABLE pending_operation ADD COLUMN sha256 TEXT CHECK(sha256 IS NULL OR length(sha256) = 64);\n",
"ALTER TABLE pending_operation ADD COLUMN base_rev INTEGER;\n",
"ALTER TABLE pending_operation ADD COLUMN base_sha256 TEXT CHECK(base_sha256 IS NULL OR length(base_sha256) = 64);\n",
"ALTER TABLE pending_operation ADD COLUMN changed_fields TEXT CHECK(changed_fields IS NULL OR json_valid(changed_fields));\n",
"ALTER TABLE pending_operation ADD COLUMN acked_sha256 TEXT CHECK(acked_sha256 IS NULL OR length(acked_sha256) = 64);\n",
"ALTER TABLE pending_operation ADD COLUMN server_seq INTEGER;\n",
"ALTER TABLE pending_operation ADD COLUMN resolution TEXT CHECK(resolution IS NULL OR length(resolution) <= 64);\n",
"ALTER TABLE pending_operation ADD COLUMN reconcile_state TEXT CHECK(reconcile_state IS NULL OR length(reconcile_state) <= 32);\n",
"ALTER TABLE pending_operation ADD COLUMN reconcile_ms INTEGER;\n",
"CREATE INDEX pending_operation_entity_state ON pending_operation(entity, entity_id, state, seq);\n",
"CREATE TRIGGER pending_operation_sync_identity BEFORE UPDATE OF op_kind, sha256, base_rev, base_sha256, changed_fields"
"  ON pending_operation WHEN OLD.op_kind IS NOT NULL AND (NEW.op_kind IS NOT OLD.op_kind OR NEW.sha256 IS NOT OLD.sha256"
"    OR NEW.base_rev IS NOT OLD.base_rev OR NEW.base_sha256 IS NOT OLD.base_sha256 OR NEW.changed_fields IS NOT OLD.changed_fields) BEGIN"
"  SELECT RAISE(ABORT, 'immutable: the revision identity of a queued operation cannot change'); END;\n",
/* exact ACK in the database: a synced op succeeds only with the digest it carries (null for a delete) */
"CREATE TRIGGER pending_operation_exact_ack BEFORE UPDATE OF state ON pending_operation"
"  WHEN NEW.state = 'succeeded' AND OLD.state IS NOT 'succeeded' AND NEW.op_kind IS NOT NULL"
"    AND (NEW.acked_rev IS NOT NEW.entity_rev OR NEW.acked_sha256 IS NOT NEW.sha256) BEGIN"
"  SELECT RAISE(ABORT, 'exact ack: acked revision and digest must equal the operation'); END;\n",
/* Phase 03 transitions are additive; every other move keeps the Phase 02 rules enforced by bb_stg_outbox.c */
"CREATE TRIGGER pending_operation_failed_final BEFORE UPDATE OF state ON pending_operation"
"  WHEN OLD.state = 'failed' AND NEW.state IS NOT 'failed' AND OLD.op_kind IS NOT NULL BEGIN"
"  SELECT RAISE(ABORT, 'immutable: a failed synced operation is final (a new revision is a new operation)'); END;\n",
/* ---- typed conflicts and their resolution (OV-04) */
"ALTER TABLE conflict ADD COLUMN reason TEXT CHECK(reason IS NULL OR length(reason) <= 32);\n",
"ALTER TABLE conflict ADD COLUMN remote_sha256 TEXT CHECK(remote_sha256 IS NULL OR length(remote_sha256) = 64);\n",
"ALTER TABLE conflict ADD COLUMN remote_deleted INTEGER CHECK(remote_deleted IS NULL OR remote_deleted IN (0,1));\n",
"ALTER TABLE conflict ADD COLUMN merge TEXT CHECK(merge IS NULL OR json_valid(merge));\n",
"ALTER TABLE conflict ADD COLUMN resolution TEXT CHECK(resolution IS NULL OR resolution IN ('keep_local','take_remote','merged','same_effect','discarded'));\n",
"ALTER TABLE conflict ADD COLUMN resolved_by_op TEXT;\n",
"CREATE TRIGGER conflict_resolve_once BEFORE UPDATE ON conflict WHEN OLD.resolved_ms IS NOT NULL BEGIN"
"  SELECT RAISE(ABORT, 'immutable: a resolved conflict is final'); END;\n",
"CREATE TRIGGER conflict_no_delete BEFORE DELETE ON conflict BEGIN"
"  SELECT RAISE(ABORT, 'immutable: conflict history is kept'); END;\n",
/* ---- sync metadata (link state, account, device, durable cursor, snapshot recovery) */
"CREATE TABLE sync_state("
"  workspace_id TEXT PRIMARY KEY REFERENCES workspace(id),"
"  link_state TEXT NOT NULL DEFAULT 'local' CHECK(link_state IN ('local','linked','paused','unlinked')),"
"  account_id TEXT CHECK(account_id IS NULL OR length(account_id) = 36),"
"  tenant_id TEXT CHECK(tenant_id IS NULL OR length(tenant_id) = 36),"
"  device_id TEXT CHECK(device_id IS NULL OR length(device_id) = 36),"
"  cursor TEXT CHECK(cursor IS NULL OR (length(cursor) BETWEEN 1 AND 512 AND cursor NOT GLOB '*[^A-Za-z0-9_-]*')),"
"  cursor_ms INTEGER,"
"  snapshot_state TEXT NOT NULL DEFAULT 'none' CHECK(snapshot_state IN ('none','required','in_progress')),"
"  snapshot_watermark INTEGER,"
"  paused_reason TEXT CHECK(paused_reason IS NULL OR length(paused_reason) <= 64),"
"  linked_ms INTEGER,"
"  updated_ms INTEGER NOT NULL,"
"  CHECK(link_state = 'local' OR (account_id IS NOT NULL AND tenant_id IS NOT NULL AND device_id IS NOT NULL))) STRICT;\n",
"CREATE TRIGGER sync_state_account_bound BEFORE UPDATE OF account_id, tenant_id ON sync_state"
"  WHEN OLD.account_id IS NOT NULL AND (NEW.account_id IS NOT OLD.account_id OR NEW.tenant_id IS NOT OLD.tenant_id) BEGIN"
"  SELECT RAISE(ABORT, 'account separation: a linked workspace is never moved to another account (link as copy)'); END;\n",
/* ---- remote revision cache (divergent heads; server data, purged at logout) */
"CREATE TABLE remote_revision("
"  kind TEXT NOT NULL CHECK(kind IN (" M0005_KINDS ")),"
"  id TEXT NOT NULL CHECK(length(id) = 36),"
"  rev INTEGER NOT NULL CHECK(rev >= 1),"
"  sha256 TEXT NOT NULL CHECK(length(sha256) = 64),"
"  parent_rev INTEGER,"
"  workspace_id TEXT NOT NULL REFERENCES workspace(id),"
"  brand_id TEXT,"
"  deleted INTEGER NOT NULL CHECK(deleted IN (0,1)),"
"  data TEXT CHECK(data IS NULL OR (json_valid(data) AND json_type(data) = 'object')),"
"  origin_device_id TEXT,"
"  source TEXT NOT NULL CHECK(source IN ('pull','conflict','reconcile','snapshot')),"
"  received_ms INTEGER NOT NULL,"
"  PRIMARY KEY(kind, id, rev, sha256),"
"  CHECK(deleted = 0 OR data IS NULL)) STRICT;\n",
/* ---- quarantine: change items the reader profile cannot process, kept verbatim, applied after a client update */
"CREATE TABLE sync_quarantine("
"  id TEXT PRIMARY KEY CHECK(length(id) = 36),"
"  workspace_id TEXT NOT NULL REFERENCES workspace(id),"
"  source TEXT NOT NULL CHECK(source IN ('change','snapshot')),"
"  kind TEXT CHECK(kind IS NULL OR length(kind) <= 64),"
"  entity_id TEXT CHECK(entity_id IS NULL OR length(entity_id) <= 64),"
"  rev INTEGER,"
"  reason TEXT NOT NULL CHECK(length(reason) BETWEEN 1 AND 64),"
"  detail TEXT CHECK(detail IS NULL OR length(detail) <= 512),"
"  payload TEXT NOT NULL CHECK(length(payload) <= 1048576),"
"  cursor TEXT,"
"  state TEXT NOT NULL DEFAULT 'quarantined' CHECK(state IN ('quarantined','applied','obsolete')),"
"  attempts INTEGER NOT NULL DEFAULT 0,"
"  received_ms INTEGER NOT NULL,"
"  resolved_ms INTEGER) STRICT;\n",
"CREATE INDEX sync_quarantine_open ON sync_quarantine(state, received_ms);\n",
"CREATE TRIGGER sync_quarantine_payload_immutable BEFORE UPDATE OF id, workspace_id, source, payload, received_ms ON sync_quarantine"
"  BEGIN SELECT RAISE(ABORT, 'immutable: quarantined payloads are kept verbatim (logout purges by delete + cursor reset)'); END;\n",
/* ---- autosave drafts: frequent saves without revisions; committed as one revision + outbox op */
"CREATE TABLE autosave_draft("
"  kind TEXT NOT NULL CHECK(kind IN (" M0005_KINDS ")),"
"  id TEXT NOT NULL CHECK(length(id) = 36),"
"  workspace_id TEXT NOT NULL,"
"  brand_id TEXT NOT NULL,"
"  base_rev INTEGER NOT NULL CHECK(base_rev >= 1),"
"  base_sha256 TEXT NOT NULL CHECK(length(base_sha256) = 64),"
"  data TEXT NOT NULL CHECK(json_valid(data) AND json_type(data) = 'object' AND length(data) <= 1048576),"
"  saves INTEGER NOT NULL DEFAULT 1 CHECK(saves >= 1),"
"  created_ms INTEGER NOT NULL,"
"  updated_ms INTEGER NOT NULL,"
"  PRIMARY KEY(kind, id),"
"  FOREIGN KEY(workspace_id, brand_id) REFERENCES brand(workspace_id, id),"
"  FOREIGN KEY(kind, id) REFERENCES entity_head(kind, id)) STRICT;\n", NULL };
#endif

#endif
