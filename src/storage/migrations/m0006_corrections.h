/* C-STORAGE workspace schema step 6 (Phase 03 PH03-C02, owner decisions on CR-C-P03-01):
 *
 *  F-3  explicit outbox scope. pending_operation / conflict rows of the WORKSPACE entity carry brand_id NULL (workspace
 *       scope) instead of the first brand's id; every other row keeps its brand. Existing synced workspace ops are moved
 *       to workspace scope (the server ignores PushRequest.brand_id for workspace ops: SPEC §4.1, backend
 *       domain._target_brand), keeping op_id, seq, key, payload and revision identity byte-for-byte. Legacy (Phase 02,
 *       op_kind NULL) rows are copied unchanged. workspace_id gains a direct foreign key to workspace.
 *  F-1  effect evidence. Each op records what is proven about its server effect: 'unsent' (never handed to transport),
 *       'no_effect' (a server/reconcile answer proved nothing committed), 'uncertain' (may have been applied) or
 *       'applied'. Only unsent/no_effect ops can ever be made obsolete. Backfill is conservative.
 *  F-2  replaces_op_id: the conflicted op a rebased replacement op supersedes (audit link, immutable).
 *  O-2  content_revision_meta (side table; m0001 tables keep their column sets): the JCS digest of each snapshot
 *       (backfilled), the entity RevisionRef it projects and the purge mark. The m0001 "never changes" trigger is replaced
 *       by one allowing exactly one transition: snapshot -> {"purged":true} for a TOMBSTONED item whose evidence row was
 *       marked purged first (identity, digest and binding kept).
 *  O-3  approval_binding: the entity RevisionRef of the approved content revision, frozen at grant (trigger). m0001's
 *       approval table and its revoke-only rule are unchanged.
 *  O-2  derived_invalidation: references derived from a purged payload (approvals, content refs) are invalidated, never
 *       rewritten (their rows stay immutable provenance).
 *
 * Atomicity: ONE BEGIN IMMEDIATE transaction like every step. The step needs foreign_keys OFF for the table rebuild
 * (SQLite's documented 12-step procedure; PRAGMA foreign_keys is a no-op inside a transaction), so the engine switches
 * it off before BEGIN, runs PRAGMA foreign_key_check before COMMIT (any violation aborts the step) and switches it back
 * on after COMMIT or ROLLBACK; a crash leaves schema 5 unchanged and the next open re-enables foreign keys.
 *
 * Phase 02 steps 1-4 and Phase 03 step 5 are untouched (checksums unchanged). Irreversible: rollback below 6 restores
 * the verified pre-migration backup. Uses bb_jcs_sha256(text), a deterministic function every storage connection
 * registers (RFC 8785 digest, the same implementation the entity store uses). */
#ifndef BB_STG_M0006_H
#define BB_STG_M0006_H

static const char *const M0006_UP[] = {
"-- fk: off for table rebuild (engine-checked with foreign_key_check before commit)\n",
/* ---- F-1/F-2/F-3: pending_operation with an explicit scope */
"CREATE TABLE pending_operation_v6("
"  op_id TEXT PRIMARY KEY CHECK(length(op_id) = 36),"
"  seq INTEGER NOT NULL UNIQUE CHECK(seq >= 1),"
"  workspace_id TEXT NOT NULL REFERENCES workspace(id),"
"  brand_id TEXT,"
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
"  op_kind TEXT CHECK(op_kind IS NULL OR op_kind IN ('create','update','delete')),"
"  sha256 TEXT CHECK(sha256 IS NULL OR length(sha256) = 64),"
"  base_rev INTEGER,"
"  base_sha256 TEXT CHECK(base_sha256 IS NULL OR length(base_sha256) = 64),"
"  changed_fields TEXT CHECK(changed_fields IS NULL OR json_valid(changed_fields)),"
"  acked_sha256 TEXT CHECK(acked_sha256 IS NULL OR length(acked_sha256) = 64),"
"  server_seq INTEGER,"
"  resolution TEXT CHECK(resolution IS NULL OR length(resolution) <= 64),"
"  reconcile_state TEXT CHECK(reconcile_state IS NULL OR length(reconcile_state) <= 32),"
"  reconcile_ms INTEGER,"
"  effect TEXT NOT NULL DEFAULT 'unsent' CHECK(effect IN ('unsent','no_effect','uncertain','applied')),"
"  replaces_op_id TEXT CHECK(replaces_op_id IS NULL OR length(replaces_op_id) = 36),"
"  CHECK(acked_rev IS NULL OR acked_rev = entity_rev),"
"  CHECK(brand_id IS NOT NULL OR (entity = 'workspace' AND op_kind IS NOT NULL)),"
"  FOREIGN KEY(workspace_id, brand_id) REFERENCES brand(workspace_id, id)) STRICT;\n",
"INSERT INTO pending_operation_v6(op_id,seq,workspace_id,brand_id,entity,entity_id,entity_rev,kind,idempotency_key,payload,state,attempts,"
"  last_error,remote_ref,acked_rev,next_attempt_ms,created_ms,updated_ms,op_kind,sha256,base_rev,base_sha256,changed_fields,acked_sha256,"
"  server_seq,resolution,reconcile_state,reconcile_ms,effect)"
" SELECT op_id,seq,workspace_id,CASE WHEN entity='workspace' AND op_kind IS NOT NULL THEN NULL ELSE brand_id END,entity,entity_id,"
"  entity_rev,kind,idempotency_key,payload,state,attempts,last_error,remote_ref,acked_rev,next_attempt_ms,created_ms,updated_ms,op_kind,"
"  sha256,base_rev,base_sha256,changed_fields,acked_sha256,server_seq,resolution,reconcile_state,reconcile_ms,"
"  CASE WHEN state='succeeded' THEN 'applied'"
"       WHEN state IN ('pending','blocked') AND attempts=0 AND reconcile_state IS NULL THEN 'unsent'"
"       WHEN state IN ('conflict','failed') THEN 'no_effect'"
"       WHEN reconcile_state='not_applied' THEN 'no_effect'"
"       ELSE 'uncertain' END"
" FROM pending_operation ORDER BY seq;\n",
/* ---- conflict with the same scope rule */
"CREATE TABLE conflict_v6("
"  id TEXT PRIMARY KEY CHECK(length(id) = 36),"
"  op_id TEXT NOT NULL REFERENCES pending_operation(op_id),"
"  workspace_id TEXT NOT NULL REFERENCES workspace(id),"
"  brand_id TEXT,"
"  entity TEXT NOT NULL,"
"  entity_id TEXT NOT NULL,"
"  local_rev INTEGER NOT NULL,"
"  remote_rev INTEGER,"
"  detail TEXT,"
"  created_ms INTEGER NOT NULL,"
"  resolved_ms INTEGER,"
"  reason TEXT CHECK(reason IS NULL OR length(reason) <= 32),"
"  remote_sha256 TEXT CHECK(remote_sha256 IS NULL OR length(remote_sha256) = 64),"
"  remote_deleted INTEGER CHECK(remote_deleted IS NULL OR remote_deleted IN (0,1)),"
"  merge TEXT CHECK(merge IS NULL OR json_valid(merge)),"
"  resolution TEXT CHECK(resolution IS NULL OR resolution IN ('keep_local','take_remote','merged','same_effect','discarded')),"
"  resolved_by_op TEXT,"
"  CHECK(brand_id IS NOT NULL OR entity = 'workspace'),"
"  FOREIGN KEY(workspace_id, brand_id) REFERENCES brand(workspace_id, id)) STRICT;\n",
"INSERT INTO conflict_v6 SELECT c.id,c.op_id,c.workspace_id,"
"  CASE WHEN c.entity='workspace' AND (SELECT o.op_kind FROM pending_operation o WHERE o.op_id=c.op_id) IS NOT NULL THEN NULL ELSE c.brand_id END,"
"  c.entity,c.entity_id,c.local_rev,c.remote_rev,c.detail,c.created_ms,c.resolved_ms,c.reason,c.remote_sha256,c.remote_deleted,c.merge,"
"  c.resolution,c.resolved_by_op FROM conflict c;\n",
"DROP TABLE conflict;\n",
"DROP TABLE pending_operation;\n",
"ALTER TABLE pending_operation_v6 RENAME TO pending_operation;\n",
"ALTER TABLE conflict_v6 RENAME TO conflict;\n",
"CREATE INDEX pending_operation_queue ON pending_operation(workspace_id, brand_id, state, seq);\n",
"CREATE INDEX pending_operation_entity ON pending_operation(entity, entity_id, seq);\n",
"CREATE INDEX pending_operation_entity_state ON pending_operation(entity, entity_id, state, seq);\n",
/* the m0002 + m0005 rules, unchanged in meaning (brand_id compared with IS so a NULL scope cannot move either) */
"CREATE TRIGGER pending_operation_identity BEFORE UPDATE OF op_id, seq, workspace_id, brand_id, entity, entity_id,"
"  entity_rev, kind, idempotency_key, payload, created_ms, replaces_op_id ON pending_operation"
"  WHEN NEW.op_id IS NOT OLD.op_id OR NEW.seq IS NOT OLD.seq OR NEW.workspace_id IS NOT OLD.workspace_id"
"    OR NEW.brand_id IS NOT OLD.brand_id OR NEW.entity IS NOT OLD.entity OR NEW.entity_id IS NOT OLD.entity_id"
"    OR NEW.entity_rev IS NOT OLD.entity_rev OR NEW.kind IS NOT OLD.kind OR NEW.idempotency_key IS NOT OLD.idempotency_key"
"    OR NEW.payload IS NOT OLD.payload OR NEW.created_ms IS NOT OLD.created_ms OR NEW.replaces_op_id IS NOT OLD.replaces_op_id BEGIN"
"  SELECT RAISE(ABORT, 'immutable: queued operations cannot be rewritten'); END;\n",
"CREATE TRIGGER pending_operation_terminal BEFORE UPDATE OF state ON pending_operation"
"  WHEN OLD.state = 'succeeded' AND NEW.state IS NOT 'succeeded' BEGIN"
"  SELECT RAISE(ABORT, 'immutable: a succeeded operation is final'); END;\n",
"CREATE TRIGGER pending_operation_sync_identity BEFORE UPDATE OF op_kind, sha256, base_rev, base_sha256, changed_fields"
"  ON pending_operation WHEN OLD.op_kind IS NOT NULL AND (NEW.op_kind IS NOT OLD.op_kind OR NEW.sha256 IS NOT OLD.sha256"
"    OR NEW.base_rev IS NOT OLD.base_rev OR NEW.base_sha256 IS NOT OLD.base_sha256 OR NEW.changed_fields IS NOT OLD.changed_fields) BEGIN"
"  SELECT RAISE(ABORT, 'immutable: the revision identity of a queued operation cannot change'); END;\n",
"CREATE TRIGGER pending_operation_exact_ack BEFORE UPDATE OF state ON pending_operation"
"  WHEN NEW.state = 'succeeded' AND OLD.state IS NOT 'succeeded' AND NEW.op_kind IS NOT NULL"
"    AND (NEW.acked_rev IS NOT NEW.entity_rev OR NEW.acked_sha256 IS NOT NEW.sha256) BEGIN"
"  SELECT RAISE(ABORT, 'exact ack: acked revision and digest must equal the operation'); END;\n",
"CREATE TRIGGER pending_operation_failed_final BEFORE UPDATE OF state ON pending_operation"
"  WHEN OLD.state = 'failed' AND NEW.state IS NOT 'failed' AND OLD.op_kind IS NOT NULL BEGIN"
"  SELECT RAISE(ABORT, 'immutable: a failed synced operation is final (a new revision is a new operation)'); END;\n",
/* F-1: proven effect never regresses; obsolete only from proven unsent/no-effect; obsolete is permanent */
"CREATE TRIGGER pending_operation_effect_monotonic BEFORE UPDATE OF effect ON pending_operation"
"  WHEN OLD.effect = 'applied' AND NEW.effect IS NOT 'applied'"
"    OR NEW.effect = 'unsent' AND OLD.effect IS NOT 'unsent' BEGIN"
"  SELECT RAISE(ABORT, 'immutable: proven operation effect cannot regress'); END;\n",
"CREATE TRIGGER pending_operation_obsolete_proven BEFORE UPDATE OF resolution ON pending_operation"
"  WHEN NEW.resolution IS 'obsolete' AND OLD.resolution IS NOT 'obsolete'"
"    AND NOT (OLD.state IN ('pending','blocked') AND NEW.state = 'blocked' AND OLD.effect IN ('unsent','no_effect')) BEGIN"
"  SELECT RAISE(ABORT, 'obsolete only for operations proven never sent or without effect'); END;\n",
"CREATE TRIGGER pending_operation_obsolete_final BEFORE UPDATE ON pending_operation"
"  WHEN OLD.resolution IS 'obsolete' AND (NEW.resolution IS NOT 'obsolete' OR NEW.state IS NOT OLD.state) BEGIN"
"  SELECT RAISE(ABORT, 'immutable: an obsolete operation stays blocked until the state-machine amendment (F-1) is applied'); END;\n",
/* effect follows the state machine where the state itself proves it; code records the rest (server/reconcile answers) */
"CREATE TRIGGER pending_operation_effect_sent AFTER UPDATE OF state ON pending_operation"
"  WHEN NEW.state IN ('in_flight','unknown','retry_wait') AND NEW.effect IN ('unsent','no_effect') BEGIN"
"  UPDATE pending_operation SET effect='uncertain' WHERE op_id=NEW.op_id; END;\n",
"CREATE TRIGGER pending_operation_effect_applied AFTER UPDATE OF state ON pending_operation"
"  WHEN NEW.state = 'succeeded' AND NEW.effect IS NOT 'applied' BEGIN"
"  UPDATE pending_operation SET effect='applied' WHERE op_id=NEW.op_id; END;\n",
"CREATE TRIGGER pending_operation_effect_none AFTER UPDATE OF state ON pending_operation"
"  WHEN NEW.state IN ('conflict','failed') AND OLD.state IN ('in_flight','conflict','unknown') AND NEW.effect = 'uncertain' BEGIN"
"  UPDATE pending_operation SET effect='no_effect' WHERE op_id=NEW.op_id; END;\n",
"CREATE TRIGGER conflict_resolve_once BEFORE UPDATE ON conflict WHEN OLD.resolved_ms IS NOT NULL BEGIN"
"  SELECT RAISE(ABORT, 'immutable: a resolved conflict is final'); END;\n",
"CREATE TRIGGER conflict_no_delete BEFORE DELETE ON conflict BEGIN"
"  SELECT RAISE(ABORT, 'immutable: conflict history is kept'); END;\n",
/* ---- O-2/O-3: content revision evidence in a side table (the m0001 tables keep their exact column sets) */
"CREATE TABLE content_revision_meta("
"  content_id TEXT NOT NULL,"
"  rev INTEGER NOT NULL,"
"  snapshot_sha256 TEXT NOT NULL CHECK(length(snapshot_sha256) = 64),"
"  entity_rev INTEGER CHECK(entity_rev IS NULL OR entity_rev >= 1),"
"  entity_sha256 TEXT CHECK(entity_sha256 IS NULL OR length(entity_sha256) = 64),"
"  payload_purged INTEGER NOT NULL DEFAULT 0 CHECK(payload_purged IN (0,1)),"
"  purged_ms INTEGER,"
"  PRIMARY KEY(content_id, rev),"
"  CHECK((entity_rev IS NULL) = (entity_sha256 IS NULL)),"
"  CHECK((payload_purged = 1) = (purged_ms IS NOT NULL)),"
"  FOREIGN KEY(content_id, rev) REFERENCES content_revision(content_id, rev)) STRICT;\n",
/* every existing revision: digest of its snapshot as stored; entity binding where it is exact: an item whose entity history
 * is purely local (m0005 backfill or local writes, both projected 1:1 onto the Phase 02 counter) and the number is unique.
 * An item that ever adopted a remote or merged revision stays unbound (its approvals keep the legacy counter rule). */
"INSERT INTO content_revision_meta(content_id, rev, snapshot_sha256, entity_rev, entity_sha256)"
" SELECT c.content_id, c.rev, bb_jcs_sha256(c.snapshot),"
"  CASE WHEN x.n = 1 THEN c.rev END, CASE WHEN x.n = 1 THEN x.sha END"
" FROM content_revision c LEFT JOIN (SELECT r.id, r.rev, count(*) n, max(r.sha256) sha FROM entity_revision r WHERE r.kind='content_item' GROUP BY r.id, r.rev) x"
"   ON x.id = c.content_id AND x.rev = c.rev AND NOT EXISTS (SELECT 1 FROM entity_revision o WHERE o.kind='content_item' AND o.id=c.content_id AND o.origin NOT IN ('migrated','local'))"
" WHERE bb_jcs_sha256(c.snapshot) IS NOT NULL;\n",
"CREATE TRIGGER content_revision_meta_on_insert AFTER INSERT ON content_revision BEGIN"
"  INSERT INTO content_revision_meta(content_id, rev, snapshot_sha256) VALUES(NEW.content_id, NEW.rev, bb_jcs_sha256(NEW.snapshot)); END;\n",
/* evidence changes in exactly two ways: one-time binding to the entity revision it projects, one-time purge mark */
"CREATE TRIGGER content_revision_meta_rules BEFORE UPDATE ON content_revision_meta"
"  WHEN NOT (NEW.content_id IS OLD.content_id AND NEW.rev IS OLD.rev AND NEW.snapshot_sha256 IS OLD.snapshot_sha256 AND ("
"      (OLD.entity_rev IS NULL AND NEW.entity_rev IS NOT NULL AND NEW.payload_purged IS OLD.payload_purged AND NEW.purged_ms IS OLD.purged_ms)"
"   OR (OLD.payload_purged = 0 AND NEW.payload_purged = 1 AND NEW.entity_rev IS OLD.entity_rev AND NEW.entity_sha256 IS OLD.entity_sha256"
"        AND EXISTS (SELECT 1 FROM content_item c WHERE c.id = OLD.content_id AND c.deleted_ms IS NOT NULL)))) BEGIN"
"  SELECT RAISE(ABORT, 'immutable: content revision evidence changes only by entity binding or purge of a tombstoned item'); END;\n",
"CREATE TRIGGER content_revision_meta_no_delete BEFORE DELETE ON content_revision_meta BEGIN"
"  SELECT RAISE(ABORT, 'immutable: content revision evidence is never deleted'); END;\n",
/* the m0001 rule, replaced by: the snapshot changes only to the purge marker, after its evidence was marked purged */
"DROP TRIGGER content_revision_immutable_upd;\n",
"CREATE TRIGGER content_revision_purge_only BEFORE UPDATE ON content_revision"
"  WHEN NOT (NEW.content_id IS OLD.content_id AND NEW.rev IS OLD.rev AND NEW.parent_rev IS OLD.parent_rev"
"    AND NEW.workspace_id IS OLD.workspace_id AND NEW.brand_id IS OLD.brand_id AND NEW.op IS OLD.op AND NEW.created_ms IS OLD.created_ms"
"    AND NEW.snapshot = '{\"purged\":true}' AND OLD.snapshot IS NOT '{\"purged\":true}'"
"    AND EXISTS (SELECT 1 FROM content_revision_meta m WHERE m.content_id = OLD.content_id AND m.rev = OLD.rev AND m.payload_purged = 1"
"      AND m.snapshot_sha256 = bb_jcs_sha256(OLD.snapshot))"
"    AND EXISTS (SELECT 1 FROM content_item c WHERE c.id = OLD.content_id AND c.deleted_ms IS NOT NULL)) BEGIN"
"  SELECT RAISE(ABORT, 'immutable: content revisions cannot change'); END;\n",
/* the content revision at the projected Phase 02 counter is the one the new entity head revision produced */
"CREATE TRIGGER entity_head_binds_content_ins AFTER INSERT ON entity_head WHEN NEW.kind = 'content_item' BEGIN"
"  UPDATE content_revision_meta SET entity_rev = NEW.rev, entity_sha256 = NEW.sha256 WHERE content_id = NEW.id"
"    AND rev = (SELECT c.rev FROM content_item c WHERE c.id = NEW.id) AND entity_rev IS NULL; END;\n",
"CREATE TRIGGER entity_head_binds_content_upd AFTER UPDATE OF rev, sha256 ON entity_head WHEN NEW.kind = 'content_item' BEGIN"
"  UPDATE content_revision_meta SET entity_rev = NEW.rev, entity_sha256 = NEW.sha256 WHERE content_id = NEW.id"
"    AND rev = (SELECT c.rev FROM content_item c WHERE c.id = NEW.id) AND entity_rev IS NULL; END;\n",
"CREATE TRIGGER content_item_no_resurrection_after_purge BEFORE UPDATE OF deleted_ms ON content_item"
"  WHEN OLD.deleted_ms IS NOT NULL AND NEW.deleted_ms IS NULL"
"    AND EXISTS (SELECT 1 FROM content_revision_meta m WHERE m.content_id = OLD.id AND m.payload_purged = 1) BEGIN"
"  SELECT RAISE(ABORT, 'purged content is never resurrected'); END;\n",
/* ---- O-3: an approval binds the entity RevisionRef of the content revision it approves (frozen at grant) */
"CREATE TABLE approval_binding("
"  approval_id TEXT PRIMARY KEY REFERENCES approval(id),"
"  entity_rev INTEGER,"
"  entity_sha256 TEXT CHECK(entity_sha256 IS NULL OR length(entity_sha256) = 64),"
"  CHECK((entity_rev IS NULL) = (entity_sha256 IS NULL))) STRICT;\n",
"INSERT INTO approval_binding SELECT a.id, m.entity_rev, m.entity_sha256 FROM approval a"
"  LEFT JOIN content_revision_meta m ON m.content_id = a.content_id AND m.rev = a.content_rev;\n",
"CREATE TRIGGER approval_binding_on_grant AFTER INSERT ON approval BEGIN"
"  INSERT INTO approval_binding SELECT NEW.id, m.entity_rev, m.entity_sha256 FROM (SELECT 1) LEFT JOIN content_revision_meta m"
"    ON m.content_id = NEW.content_id AND m.rev = NEW.content_rev; END;\n",
"CREATE TRIGGER approval_binding_immutable BEFORE UPDATE ON approval_binding BEGIN"
"  SELECT RAISE(ABORT, 'immutable: an approval binding cannot change'); END;\n",
"CREATE TRIGGER approval_binding_no_delete BEFORE DELETE ON approval_binding BEGIN"
"  SELECT RAISE(ABORT, 'immutable: an approval binding cannot be deleted'); END;\n",
/* ---- O-2: invalidation of references derived from a purged payload */
"CREATE TABLE derived_invalidation("
"  subject TEXT NOT NULL CHECK(subject IN ('approval','content_ref','autosave_draft','remote_revision')),"
"  subject_id TEXT NOT NULL CHECK(length(subject_id) BETWEEN 1 AND 200),"
"  workspace_id TEXT NOT NULL REFERENCES workspace(id),"
"  reason TEXT NOT NULL CHECK(reason IN ('payload_purged','entity_deleted')),"
"  entity_kind TEXT NOT NULL,"
"  entity_id TEXT NOT NULL CHECK(length(entity_id) = 36),"
"  invalidated_ms INTEGER NOT NULL,"
"  PRIMARY KEY(subject, subject_id)) STRICT;\n",
"CREATE TRIGGER derived_invalidation_append_only BEFORE UPDATE ON derived_invalidation BEGIN"
"  SELECT RAISE(ABORT, 'immutable: invalidation evidence is append-only'); END;\n",
"CREATE TRIGGER derived_invalidation_no_delete BEFORE DELETE ON derived_invalidation BEGIN"
"  SELECT RAISE(ABORT, 'immutable: invalidation evidence is append-only'); END;\n", NULL };

#endif
