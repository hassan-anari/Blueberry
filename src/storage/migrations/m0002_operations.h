/* Migration 0002 — transactional outbox, conflicts, external asset registry, typed content references,
 * package-version pins, workspace-scope settings. Owner: C-STORAGE. Never edit after release (checksum verified).
 *
 * Reversible ONLY while every table it creates is empty except workspace_setting (whose rows are copied into a
 * pre-downgrade backup); otherwise rollback requires restoring the pre-migration backup (bb_store_rollback_plan_json
 * reports which). */
static const char *const M0002_UP[] = {
"CREATE TABLE pending_operation("
"  op_id TEXT PRIMARY KEY CHECK(length(op_id) = 36),"
"  seq INTEGER NOT NULL UNIQUE CHECK(seq >= 1),"
"  workspace_id TEXT NOT NULL,"
"  brand_id TEXT NOT NULL,"
"  entity TEXT NOT NULL CHECK(length(entity) BETWEEN 1 AND 31),"
"  entity_id TEXT NOT NULL CHECK(length(entity_id) = 36),"
"  entity_rev INTEGER NOT NULL CHECK(entity_rev >= 1),"
"  kind TEXT NOT NULL CHECK(length(kind) BETWEEN 1 AND 63),"
"  idempotency_key TEXT NOT NULL UNIQUE CHECK(length(idempotency_key) BETWEEN 1 AND 191),"
"  payload TEXT NOT NULL CHECK(json_valid(payload)),"
"  state TEXT NOT NULL CHECK(state IN ('pending','in_flight','succeeded','retry_wait','failed','unknown','conflict','blocked')),"
"  attempts INTEGER NOT NULL DEFAULT 0 CHECK(attempts >= 0),"
"  last_error TEXT,"
"  remote_ref TEXT,"
"  acked_rev INTEGER,"
"  next_attempt_ms INTEGER NOT NULL DEFAULT 0,"
"  created_ms INTEGER NOT NULL,"
"  updated_ms INTEGER NOT NULL,"
"  CHECK(acked_rev IS NULL OR acked_rev = entity_rev),"
"  FOREIGN KEY(workspace_id, brand_id) REFERENCES brand(workspace_id, id)) STRICT;\n",
"CREATE INDEX pending_operation_queue ON pending_operation(workspace_id, brand_id, state, seq);\n",
"CREATE INDEX pending_operation_entity ON pending_operation(entity, entity_id, seq);\n",
"CREATE TRIGGER pending_operation_identity BEFORE UPDATE OF op_id, seq, workspace_id, brand_id, entity, entity_id,"
"  entity_rev, kind, idempotency_key, payload, created_ms ON pending_operation"
"  WHEN NEW.op_id IS NOT OLD.op_id OR NEW.seq IS NOT OLD.seq OR NEW.workspace_id IS NOT OLD.workspace_id"
"    OR NEW.brand_id IS NOT OLD.brand_id OR NEW.entity IS NOT OLD.entity OR NEW.entity_id IS NOT OLD.entity_id"
"    OR NEW.entity_rev IS NOT OLD.entity_rev OR NEW.kind IS NOT OLD.kind OR NEW.idempotency_key IS NOT OLD.idempotency_key"
"    OR NEW.payload IS NOT OLD.payload OR NEW.created_ms IS NOT OLD.created_ms BEGIN"
"  SELECT RAISE(ABORT, 'immutable: queued operations cannot be rewritten'); END;\n",
"CREATE TRIGGER pending_operation_terminal BEFORE UPDATE OF state ON pending_operation"
"  WHEN OLD.state = 'succeeded' AND NEW.state IS NOT 'succeeded' BEGIN"
"  SELECT RAISE(ABORT, 'immutable: a succeeded operation is final'); END;\n",
"CREATE TABLE conflict("
"  id TEXT PRIMARY KEY CHECK(length(id) = 36),"
"  op_id TEXT NOT NULL REFERENCES pending_operation(op_id),"
"  workspace_id TEXT NOT NULL,"
"  brand_id TEXT NOT NULL,"
"  entity TEXT NOT NULL,"
"  entity_id TEXT NOT NULL,"
"  local_rev INTEGER NOT NULL,"
"  remote_rev INTEGER,"
"  detail TEXT,"
"  created_ms INTEGER NOT NULL,"
"  resolved_ms INTEGER,"
"  FOREIGN KEY(workspace_id, brand_id) REFERENCES brand(workspace_id, id)) STRICT;\n",
"CREATE TABLE asset("
"  id TEXT PRIMARY KEY CHECK(length(id) = 36),"
"  workspace_id TEXT NOT NULL,"
"  brand_id TEXT NOT NULL,"
"  content_id TEXT,"
"  kind TEXT NOT NULL CHECK(length(kind) BETWEEN 1 AND 40),"
"  path TEXT NOT NULL CHECK(length(path) BETWEEN 1 AND 4096),"
"  size INTEGER NOT NULL CHECK(size >= 0),"
"  mtime_ms INTEGER NOT NULL,"
"  sha256 TEXT NOT NULL CHECK(length(sha256) = 64),"
"  status TEXT NOT NULL CHECK(status IN ('ok','stale','missing','mismatch')),"
"  rev INTEGER NOT NULL DEFAULT 1 CHECK(rev >= 1),"
"  created_ms INTEGER NOT NULL,"
"  updated_ms INTEGER NOT NULL,"
"  verified_ms INTEGER NOT NULL,"
"  FOREIGN KEY(workspace_id, brand_id) REFERENCES brand(workspace_id, id),"
"  FOREIGN KEY(workspace_id, brand_id, content_id) REFERENCES content_item(workspace_id, brand_id, id)) STRICT;\n",
"CREATE INDEX asset_scope ON asset(workspace_id, brand_id, status);\n",
"CREATE TRIGGER asset_no_move BEFORE UPDATE OF id, workspace_id, brand_id, content_id ON asset"
"  WHEN NEW.id IS NOT OLD.id OR NEW.workspace_id IS NOT OLD.workspace_id OR NEW.brand_id IS NOT OLD.brand_id"
"    OR NEW.content_id IS NOT OLD.content_id BEGIN"
"  SELECT RAISE(ABORT, 'cross-brand move rejected: asset identity and scope are permanent'); END;\n",
"CREATE TRIGGER asset_no_delete BEFORE DELETE ON asset BEGIN"
"  SELECT RAISE(ABORT, 'immutable: asset records are kept (history)'); END;\n",
"CREATE TABLE asset_event("
"  seq INTEGER PRIMARY KEY,"
"  asset_id TEXT NOT NULL REFERENCES asset(id),"
"  workspace_id TEXT NOT NULL,"
"  brand_id TEXT NOT NULL,"
"  event TEXT NOT NULL CHECK(event IN ('register','verify','relink','relink_changed')),"
"  old_path TEXT,"
"  new_path TEXT,"
"  old_sha256 TEXT,"
"  new_sha256 TEXT,"
"  status TEXT NOT NULL,"
"  at_ms INTEGER NOT NULL,"
"  FOREIGN KEY(workspace_id, brand_id) REFERENCES brand(workspace_id, id)) STRICT;\n",
"CREATE TRIGGER asset_event_immutable_upd BEFORE UPDATE ON asset_event BEGIN"
"  SELECT RAISE(ABORT, 'immutable: asset history cannot change'); END;\n",
"CREATE TRIGGER asset_event_immutable_del BEFORE DELETE ON asset_event BEGIN"
"  SELECT RAISE(ABORT, 'immutable: asset history cannot be deleted'); END;\n",
"CREATE TABLE content_ref("
"  id TEXT PRIMARY KEY CHECK(length(id) = 36),"
"  workspace_id TEXT NOT NULL,"
"  brand_id TEXT NOT NULL,"
"  content_id TEXT NOT NULL,"
"  content_rev INTEGER NOT NULL,"
"  ref_kind TEXT NOT NULL CHECK(ref_kind IN ('transcript','template','export','publication','asset')),"
"  ref_id TEXT NOT NULL CHECK(length(ref_id) BETWEEN 1 AND 200),"
"  ref_rev INTEGER,"
"  created_ms INTEGER NOT NULL,"
"  FOREIGN KEY(content_id, content_rev) REFERENCES content_revision(content_id, rev),"
"  FOREIGN KEY(workspace_id, brand_id, content_id) REFERENCES content_item(workspace_id, brand_id, id)) STRICT;\n",
"CREATE TRIGGER content_ref_immutable_upd BEFORE UPDATE ON content_ref BEGIN"
"  SELECT RAISE(ABORT, 'immutable: content references cannot change'); END;\n",
"CREATE TRIGGER content_ref_immutable_del BEFORE DELETE ON content_ref BEGIN"
"  SELECT RAISE(ABORT, 'immutable: content references cannot be deleted'); END;\n",
"CREATE TABLE package_pin("
"  id TEXT PRIMARY KEY CHECK(length(id) = 36),"
"  workspace_id TEXT NOT NULL,"
"  brand_id TEXT NOT NULL,"
"  holder_kind TEXT NOT NULL CHECK(holder_kind IN ('workspace','brand','content','template')),"
"  holder_id TEXT NOT NULL CHECK(length(holder_id) = 36),"
"  package_id TEXT NOT NULL CHECK(length(package_id) BETWEEN 1 AND 128 AND package_id NOT GLOB '*[^a-z0-9._-]*'),"
"  version TEXT NOT NULL CHECK(length(version) BETWEEN 1 AND 64),"
"  created_ms INTEGER NOT NULL,"
"  released_ms INTEGER,"
"  FOREIGN KEY(workspace_id, brand_id) REFERENCES brand(workspace_id, id)) STRICT;\n",
"CREATE INDEX package_pin_live ON package_pin(package_id, version, released_ms);\n",
"CREATE TRIGGER package_pin_release_only BEFORE UPDATE ON package_pin"
"  WHEN NEW.id IS NOT OLD.id OR NEW.workspace_id IS NOT OLD.workspace_id OR NEW.brand_id IS NOT OLD.brand_id"
"    OR NEW.holder_kind IS NOT OLD.holder_kind OR NEW.holder_id IS NOT OLD.holder_id OR NEW.package_id IS NOT OLD.package_id"
"    OR NEW.version IS NOT OLD.version OR NEW.created_ms IS NOT OLD.created_ms OR OLD.released_ms IS NOT NULL BEGIN"
"  SELECT RAISE(ABORT, 'immutable: a pin references an exact package version and can only be released once'); END;\n",
"CREATE TRIGGER package_pin_no_delete BEFORE DELETE ON package_pin BEGIN"
"  SELECT RAISE(ABORT, 'immutable: pins are released, never deleted'); END;\n",
"CREATE TABLE workspace_setting("
"  k TEXT PRIMARY KEY CHECK(length(k) BETWEEN 1 AND 128),"
"  v TEXT NOT NULL CHECK(length(v) <= 65536),"
"  updated_ms INTEGER NOT NULL) STRICT;\n", NULL };

static const char *const M0002_DOWN[] = {
"DROP TABLE workspace_setting; DROP TABLE package_pin; DROP TABLE content_ref; DROP TABLE asset_event;"
"DROP TABLE asset; DROP TABLE conflict; DROP TABLE pending_operation;", NULL };
/* tables that must be empty for M0002_DOWN to be loss-free */
static const char *const M0002_DOWN_EMPTY[] = { "pending_operation", "conflict", "asset", "asset_event", "content_ref",
                                                "package_pin", NULL };
