/* C-STORAGE workspace schema step 10 = 0010_research (PH04-DISC-I01, Discovery and research workspace; DISC-01 / DISC-02 /
 * DISC-03). Number fixed by native 1.7.0 (BB-PRODUCT-INT05, OD-4 / DA-7); the next claimant takes step 11.
 *
 * Adds the LOCAL-ONLY research records of a brand: research sessions, user-provided sources (references) and findings.
 * They are not an admitted common.v1 EntityKind (entity_head CHECKs the admitted kinds), never enter the sync outbox and
 * are never sent to a server. The tables mirror the entity revision rules of steps 5 / 6 exactly:
 *    research_revision   append-only revision evidence (kind, id, rev) with the RFC 8785 (JCS) SHA-256 of `data`, the
 *                        parent digest, op, changed fields and its position scope_seq in the dense per-(workspace,
 *                        brand, kind) revision sequence (PH04-DISC-I02 bounded listing); never updated, never deleted
 *    research_head       the current revision of each record; identity and scope (kind, id, workspace, brand) are
 *                        permanent, the head always names a stored revision with the same digest, a tombstone is final
 *                        (no resurrection), rows are never deleted (triggers)
 *    identity_key        research_source only: the canonical source key computed by storage from data.url
 *                        (bb_stg_research.c research_source_key); at most ONE live source per (workspace, brand, key)
 * Every row binds its workspace AND brand (foreign keys to workspace / brand): a research record always belongs to exactly
 * one brand of one workspace.
 *
 * Unchanged: steps 1..9 (bytes and checksums), every existing table, trigger and row. Atomicity: ONE BEGIN IMMEDIATE
 * transaction like every step (additive, no table rebuild, foreign keys stay on); a crash leaves schema 9 unchanged and
 * the next open runs the step again. Reversible while empty (down drops both tables when research_revision has no row);
 * with data, rollback below 10 restores the verified pre-migration backup the engine writes before the step. That
 * restore returns the WHOLE workspace database to the backup instant: every write after the upgrade is reverted (briefs,
 * content, brand profile, calendar, research); the verified pre-restore snapshot bbf_store_restore keeps is the way
 * back (INTERFACE_DELTA.md section 7). */
#ifndef BB_STG_M0010_H
#define BB_STG_M0010_H

#define M0010_KINDS "'research_session','research_source','research_finding'"

static const char *const M0010_UP[] = {
"CREATE TABLE research_revision("
"  kind TEXT NOT NULL CHECK(kind IN (" M0010_KINDS ")),"
"  id TEXT NOT NULL CHECK(length(id) = 36),"
"  rev INTEGER NOT NULL CHECK(rev >= 1),"
"  sha256 TEXT NOT NULL CHECK(length(sha256) = 64),"
"  parent_sha256 TEXT CHECK(parent_sha256 IS NULL OR length(parent_sha256) = 64),"
"  workspace_id TEXT NOT NULL REFERENCES workspace(id),"
"  brand_id TEXT NOT NULL REFERENCES brand(id),"
"  op TEXT NOT NULL CHECK(op IN ('create','update','delete')),"
"  data TEXT CHECK(data IS NULL OR (json_valid(data) AND json_type(data) = 'object')),"
"  deleted INTEGER NOT NULL CHECK(deleted IN (0,1)),"
"  changed_fields TEXT CHECK(changed_fields IS NULL OR (json_valid(changed_fields) AND json_type(changed_fields) = 'array')),"
"  created_ms INTEGER NOT NULL,"
"  scope_seq INTEGER NOT NULL CHECK(scope_seq >= 1),"
"  PRIMARY KEY(kind, id, rev),"
"  CHECK((rev = 1) = (parent_sha256 IS NULL)),"
"  CHECK((rev = 1) = (op = 'create')),"
"  CHECK((op = 'delete') = (deleted = 1)),"
"  CHECK((deleted = 1) = (data IS NULL))) STRICT;\n",
/* PH04-DISC-I02: the per-(workspace, brand, kind) revision sequence that orders bounded listings (keyset paging and
 * snapshots, bbf_research_list_json): unique, dense, strictly increasing, assigned in the write transaction */
"CREATE UNIQUE INDEX research_revision_scope ON research_revision(workspace_id, brand_id, kind, scope_seq);\n",
"CREATE TRIGGER research_revision_seq BEFORE INSERT ON research_revision"
"  WHEN NEW.scope_seq IS NOT (SELECT COALESCE(MAX(q.scope_seq), 0) + 1 FROM research_revision q WHERE q.workspace_id = NEW.workspace_id"
"    AND q.brand_id = NEW.brand_id AND q.kind = NEW.kind) BEGIN"
"  SELECT RAISE(ABORT, 'research revision must take the next position of its scope sequence'); END;\n",
"CREATE TRIGGER research_revision_no_update BEFORE UPDATE ON research_revision BEGIN"
"  SELECT RAISE(ABORT, 'immutable: research revision evidence is never changed'); END;\n",
"CREATE TRIGGER research_revision_no_delete BEFORE DELETE ON research_revision BEGIN"
"  SELECT RAISE(ABORT, 'immutable: research revision evidence is never deleted'); END;\n",
/* a revision continues its own record in its own scope: rev n+1 names rev n's digest as its parent */
"CREATE TRIGGER research_revision_chain BEFORE INSERT ON research_revision"
"  WHEN NEW.rev > 1 AND NOT EXISTS (SELECT 1 FROM research_revision p WHERE p.kind = NEW.kind AND p.id = NEW.id"
"    AND p.rev = NEW.rev - 1 AND p.sha256 = NEW.parent_sha256 AND p.workspace_id = NEW.workspace_id AND p.brand_id = NEW.brand_id"
"    AND p.deleted = 0) BEGIN"
"  SELECT RAISE(ABORT, 'research revision must continue the stored parent of the same record and scope'); END;\n",
"CREATE TABLE research_head("
"  kind TEXT NOT NULL CHECK(kind IN (" M0010_KINDS ")),"
"  id TEXT NOT NULL CHECK(length(id) = 36),"
"  workspace_id TEXT NOT NULL REFERENCES workspace(id),"
"  brand_id TEXT NOT NULL REFERENCES brand(id),"
"  rev INTEGER NOT NULL CHECK(rev >= 1),"
"  sha256 TEXT NOT NULL CHECK(length(sha256) = 64),"
"  data TEXT CHECK(data IS NULL OR (json_valid(data) AND json_type(data) = 'object')),"
"  deleted_ms INTEGER,"
"  created_ms INTEGER NOT NULL,"
"  updated_ms INTEGER NOT NULL,"
"  identity_key TEXT CHECK(identity_key IS NULL OR length(identity_key) BETWEEN 1 AND 2048),"
"  PRIMARY KEY(kind, id),"
"  CHECK((kind = 'research_source') = (identity_key IS NOT NULL)),"
"  CHECK((deleted_ms IS NULL) = (data IS NOT NULL)),"
"  FOREIGN KEY(kind, id, rev) REFERENCES research_revision(kind, id, rev)) STRICT;\n",
"CREATE INDEX research_head_scope ON research_head(workspace_id, brand_id, kind, deleted_ms);\n",
/* source identity: one LIVE source per canonical key in a brand (a tombstone frees the key; ids are never reused) */
"CREATE UNIQUE INDEX research_source_identity ON research_head(workspace_id, brand_id, identity_key)"
"  WHERE kind = 'research_source' AND deleted_ms IS NULL;\n",
"CREATE TRIGGER research_head_no_move BEFORE UPDATE OF kind, id, workspace_id, brand_id, identity_key, created_ms ON research_head"
"  WHEN NEW.kind IS NOT OLD.kind OR NEW.id IS NOT OLD.id OR NEW.workspace_id IS NOT OLD.workspace_id"
"    OR NEW.brand_id IS NOT OLD.brand_id OR NEW.identity_key IS NOT OLD.identity_key OR NEW.created_ms IS NOT OLD.created_ms BEGIN"
"  SELECT RAISE(ABORT, 'immutable: research identity, scope and source key are permanent'); END;\n",
"CREATE TRIGGER research_head_names_revision_ins AFTER INSERT ON research_head"
"  WHEN NOT EXISTS (SELECT 1 FROM research_revision r WHERE r.kind = NEW.kind AND r.id = NEW.id AND r.rev = NEW.rev"
"    AND r.sha256 = NEW.sha256 AND r.workspace_id = NEW.workspace_id AND r.brand_id = NEW.brand_id AND r.deleted = (NEW.deleted_ms IS NOT NULL)) BEGIN"
"  SELECT RAISE(ABORT, 'research head must name a stored revision of its scope'); END;\n",
"CREATE TRIGGER research_head_names_revision_upd AFTER UPDATE ON research_head"
"  WHEN NEW.rev <> OLD.rev + 1 OR NOT EXISTS (SELECT 1 FROM research_revision r WHERE r.kind = NEW.kind AND r.id = NEW.id"
"    AND r.rev = NEW.rev AND r.sha256 = NEW.sha256 AND r.deleted = (NEW.deleted_ms IS NOT NULL)) BEGIN"
"  SELECT RAISE(ABORT, 'research head moves one stored revision forward at a time'); END;\n",
"CREATE TRIGGER research_head_no_resurrection BEFORE UPDATE ON research_head WHEN OLD.deleted_ms IS NOT NULL BEGIN"
"  SELECT RAISE(ABORT, 'tombstone: a deleted research record is never changed again'); END;\n",
"CREATE TRIGGER research_head_no_delete BEFORE DELETE ON research_head BEGIN"
"  SELECT RAISE(ABORT, 'immutable: research records are tombstoned, never deleted'); END;\n",
NULL
};
static const char *const M0010_DOWN[] = { "DROP TABLE research_head;", "DROP TABLE research_revision;", NULL };
static const char *const M0010_DOWN_EMPTY[] = { "research_revision", NULL };
#endif
