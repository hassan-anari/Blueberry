/* Migration 0001 — identity, scope and canonical content (base schema; not reversible).
 * Owner: C-STORAGE. Never edit a released migration: its SHA-256 is recorded in schema_migration.checksum and every
 * open verifies it. Changes go into a new migration.
 *
 * Design: every scoped row carries workspace_id + brand_id; composite foreign keys (not triggers) make a child row
 * reference only a parent in the same workspace AND brand. Timestamps are INTEGER UTC ms (typeof enforced by STRICT).
 * Revisions are immutable rows with an exact parent link (rev = parent_rev + 1). Content items are tombstoned
 * (deleted_ms), never physically deleted, so revision history and approvals keep referential integrity. */
static const char *const M0001_UP[] = {
"CREATE TABLE meta("
"  k TEXT PRIMARY KEY CHECK(length(k) BETWEEN 1 AND 64),"
"  v TEXT NOT NULL) STRICT;\n",
"CREATE TABLE schema_migration("
"  version INTEGER PRIMARY KEY CHECK(version >= 1),"
"  name TEXT NOT NULL,"
"  checksum TEXT NOT NULL CHECK(length(checksum) = 64),"
"  applied_ms INTEGER NOT NULL,"
"  reversible INTEGER NOT NULL CHECK(reversible IN (0,1))) STRICT;\n",
"CREATE TABLE workspace("
"  id TEXT PRIMARY KEY CHECK(length(id) = 36),"
"  name TEXT NOT NULL CHECK(length(name) BETWEEN 1 AND 200),"
"  created_ms INTEGER NOT NULL,"
"  rev INTEGER NOT NULL DEFAULT 1 CHECK(rev >= 1)) STRICT;\n",
"CREATE TABLE brand("
"  id TEXT PRIMARY KEY CHECK(length(id) = 36),"
"  workspace_id TEXT NOT NULL REFERENCES workspace(id),"
"  name TEXT NOT NULL CHECK(length(name) BETWEEN 1 AND 200),"
"  locale TEXT NOT NULL CHECK(locale IN ('fa','en')),"
"  rev INTEGER NOT NULL DEFAULT 1 CHECK(rev >= 1),"
"  created_ms INTEGER NOT NULL,"
"  updated_ms INTEGER NOT NULL,"
"  archived_ms INTEGER,"
"  UNIQUE(workspace_id, id)) STRICT;\n",
"CREATE TABLE content_item("
"  id TEXT PRIMARY KEY CHECK(length(id) = 36),"
"  workspace_id TEXT NOT NULL,"
"  brand_id TEXT NOT NULL,"
"  title TEXT NOT NULL CHECK(length(title) BETWEEN 1 AND 500),"
"  status TEXT NOT NULL DEFAULT 'draft' CHECK(length(status) BETWEEN 1 AND 40),"
"  rev INTEGER NOT NULL CHECK(rev >= 1),"
"  created_ms INTEGER NOT NULL,"
"  updated_ms INTEGER NOT NULL,"
"  deleted_ms INTEGER,"
"  UNIQUE(workspace_id, brand_id, id),"
"  FOREIGN KEY(workspace_id, brand_id) REFERENCES brand(workspace_id, id)) STRICT;\n",
"CREATE INDEX content_item_scope ON content_item(workspace_id, brand_id, deleted_ms, updated_ms);\n",
"CREATE TABLE content_revision("
"  content_id TEXT NOT NULL,"
"  rev INTEGER NOT NULL CHECK(rev >= 1),"
"  parent_rev INTEGER,"
"  workspace_id TEXT NOT NULL,"
"  brand_id TEXT NOT NULL,"
"  op TEXT NOT NULL CHECK(op IN ('create','update','delete')),"
"  snapshot TEXT NOT NULL CHECK(json_valid(snapshot)),"
"  created_ms INTEGER NOT NULL,"
"  PRIMARY KEY(content_id, rev),"
"  CHECK((rev = 1 AND parent_rev IS NULL) OR parent_rev = rev - 1),"
"  FOREIGN KEY(workspace_id, brand_id, content_id) REFERENCES content_item(workspace_id, brand_id, id)) STRICT;\n",
"CREATE TABLE approval("
"  id TEXT PRIMARY KEY CHECK(length(id) = 36),"
"  workspace_id TEXT NOT NULL,"
"  brand_id TEXT NOT NULL,"
"  content_id TEXT NOT NULL,"
"  content_rev INTEGER NOT NULL,"
"  approver TEXT NOT NULL CHECK(length(approver) BETWEEN 1 AND 200),"
"  granted_ms INTEGER NOT NULL,"
"  revoked_ms INTEGER,"
"  FOREIGN KEY(content_id, content_rev) REFERENCES content_revision(content_id, rev),"
"  FOREIGN KEY(workspace_id, brand_id, content_id) REFERENCES content_item(workspace_id, brand_id, id)) STRICT;\n",
/* history and provenance are append-only */
"CREATE TRIGGER content_revision_immutable_upd BEFORE UPDATE ON content_revision BEGIN"
"  SELECT RAISE(ABORT, 'immutable: content revisions cannot change'); END;\n",
"CREATE TRIGGER content_revision_immutable_del BEFORE DELETE ON content_revision BEGIN"
"  SELECT RAISE(ABORT, 'immutable: content revisions cannot be deleted'); END;\n",
"CREATE TRIGGER content_item_no_delete BEFORE DELETE ON content_item BEGIN"
"  SELECT RAISE(ABORT, 'immutable: content items are tombstoned, never deleted'); END;\n",
"CREATE TRIGGER content_item_no_move BEFORE UPDATE OF id, workspace_id, brand_id ON content_item"
"  WHEN NEW.id IS NOT OLD.id OR NEW.workspace_id IS NOT OLD.workspace_id OR NEW.brand_id IS NOT OLD.brand_id BEGIN"
"  SELECT RAISE(ABORT, 'cross-brand move rejected: content identity and scope are permanent'); END;\n",
"CREATE TRIGGER content_item_rev_monotonic BEFORE UPDATE OF rev ON content_item WHEN NEW.rev <= OLD.rev BEGIN"
"  SELECT RAISE(ABORT, 'immutable: revision numbers only increase'); END;\n",
"CREATE TRIGGER brand_no_move BEFORE UPDATE OF id, workspace_id ON brand"
"  WHEN NEW.id IS NOT OLD.id OR NEW.workspace_id IS NOT OLD.workspace_id BEGIN"
"  SELECT RAISE(ABORT, 'cross-workspace move rejected'); END;\n",
"CREATE TRIGGER brand_no_delete BEFORE DELETE ON brand BEGIN"
"  SELECT RAISE(ABORT, 'immutable: brands are archived, never deleted'); END;\n",
"CREATE TRIGGER approval_no_delete BEFORE DELETE ON approval BEGIN"
"  SELECT RAISE(ABORT, 'immutable: approval provenance cannot be deleted'); END;\n",
"CREATE TRIGGER approval_revoke_only BEFORE UPDATE ON approval"
"  WHEN NEW.id IS NOT OLD.id OR NEW.workspace_id IS NOT OLD.workspace_id OR NEW.brand_id IS NOT OLD.brand_id"
"    OR NEW.content_id IS NOT OLD.content_id OR NEW.content_rev IS NOT OLD.content_rev OR NEW.approver IS NOT OLD.approver"
"    OR NEW.granted_ms IS NOT OLD.granted_ms OR OLD.revoked_ms IS NOT NULL BEGIN"
"  SELECT RAISE(ABORT, 'immutable: an approval can only be revoked once'); END;\n", NULL };
