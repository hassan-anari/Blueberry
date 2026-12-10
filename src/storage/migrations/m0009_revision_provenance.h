/* C-STORAGE workspace schema step 9 (PH03-W02-I01, Content Domain R-01/R-02; design #78 REVISION_AND_UNDO §3-§4, owner
 * disposition #79 OD-RU-01/02/03: "Record actual restore provenance, not inferred equality alone").
 *
 * Adds ONE append-only table, entity_revision_provenance: for a revision written by a manual restore or by an Undo
 * (bb_entity_restore / bb_entity_undo), the exact refs the writer actually used, recorded in the SAME transaction as
 * the revision it describes:
 *    (kind, id, rev, sha256)        the new revision (FK to entity_revision; one provenance row per revision at most)
 *    action                         'restore' (manual restore of a stored revision) | 'undo' (compare-and-apply undo of
 *                                   one exactly identified applied change)
 *    source_rev / source_sha256     the stored revision whose payload was restored (NULL only for the undo of a create,
 *                                   which writes a tombstone)
 *    base_rev / base_sha256         the exact current head the caller supplied and the writer verified (for 'undo' it
 *                                   is the applied result ref, which had to be the head)
 *    actor                          the acting identity string supplied by the caller (not authenticated by storage)
 *    kept_fields                    JSON array of the JSON pointers that were NOT restored because they are
 *                                   stage-controlled (held from the base head), e.g. ["/stage"]; [] when none differed
 *    op_id                          the outbox op queued with the revision ('' never; NULL when the workspace is local)
 * Source and base must name stored revisions of the same entity (checked by trigger). Rows are never updated or
 * deleted (triggers). A provenance row is evidence of what this device did; it is not sent to the server (no wire
 * change; see docs/development/phase03/workstreams/W02-I01-revision-restore/INTERFACE_DELTA.md).
 *
 * Unchanged: steps 1..8 (bytes and checksums), every existing table, trigger and row; nothing is rewritten.
 * Atomicity: ONE BEGIN IMMEDIATE transaction like every step (no table rebuild, foreign keys stay on). A crash leaves
 * schema 8 unchanged; the next open runs the step again. Irreversible in the registry sense like steps 5..8: rollback
 * below 9 restores the verified pre-migration backup written by the engine before the step. */
#ifndef BB_STG_M0009_H
#define BB_STG_M0009_H

static const char *const M0009_UP[] = {
"CREATE TABLE entity_revision_provenance("
"  kind TEXT NOT NULL,"
"  id TEXT NOT NULL,"
"  rev INTEGER NOT NULL CHECK(rev >= 1),"
"  sha256 TEXT NOT NULL CHECK(length(sha256) = 64),"
"  workspace_id TEXT NOT NULL,"
"  brand_id TEXT,"
"  action TEXT NOT NULL CHECK(action IN ('restore','undo')),"
"  source_rev INTEGER CHECK(source_rev IS NULL OR source_rev >= 1),"
"  source_sha256 TEXT CHECK(source_sha256 IS NULL OR length(source_sha256) = 64),"
"  base_rev INTEGER NOT NULL CHECK(base_rev >= 1),"
"  base_sha256 TEXT NOT NULL CHECK(length(base_sha256) = 64),"
"  actor TEXT NOT NULL CHECK(length(actor) BETWEEN 1 AND 200),"
"  kept_fields TEXT NOT NULL CHECK(json_valid(kept_fields) AND json_type(kept_fields) = 'array'),"
"  op_id TEXT CHECK(op_id IS NULL OR length(op_id) = 36),"
"  created_ms INTEGER NOT NULL,"
"  PRIMARY KEY(kind, id, rev, sha256),"
"  CHECK((source_rev IS NULL) = (source_sha256 IS NULL)),"
"  CHECK(action = 'undo' OR source_rev IS NOT NULL),"
"  CHECK(rev = base_rev + 1),"
"  FOREIGN KEY(kind, id, rev, sha256) REFERENCES entity_revision(kind, id, rev, sha256),"
"  FOREIGN KEY(workspace_id) REFERENCES workspace(id)) STRICT;\n",
"CREATE TRIGGER entity_revision_provenance_refs BEFORE INSERT ON entity_revision_provenance"
"  WHEN NOT EXISTS (SELECT 1 FROM entity_revision r WHERE r.kind = NEW.kind AND r.id = NEW.id AND r.rev = NEW.base_rev"
"      AND r.sha256 = NEW.base_sha256 AND r.workspace_id = NEW.workspace_id AND r.brand_id IS NEW.brand_id)"
"    OR (NEW.source_rev IS NOT NULL AND NOT EXISTS (SELECT 1 FROM entity_revision r WHERE r.kind = NEW.kind AND r.id = NEW.id"
"      AND r.rev = NEW.source_rev AND r.sha256 = NEW.source_sha256 AND r.workspace_id = NEW.workspace_id AND r.brand_id IS NEW.brand_id))"
"    OR NOT EXISTS (SELECT 1 FROM entity_revision r WHERE r.kind = NEW.kind AND r.id = NEW.id AND r.rev = NEW.rev"
"      AND r.sha256 = NEW.sha256 AND r.parent_sha256 IS NEW.base_sha256 AND r.workspace_id = NEW.workspace_id"
"      AND r.brand_id IS NEW.brand_id) BEGIN"
"  SELECT RAISE(ABORT, 'provenance: source, base and new revision must be stored revisions of the same entity, base = parent'); END;\n",
"CREATE TRIGGER entity_revision_provenance_no_update BEFORE UPDATE ON entity_revision_provenance BEGIN"
"  SELECT RAISE(ABORT, 'immutable: revision provenance is never changed'); END;\n",
"CREATE TRIGGER entity_revision_provenance_no_delete BEFORE DELETE ON entity_revision_provenance BEGIN"
"  SELECT RAISE(ABORT, 'immutable: revision provenance is never deleted'); END;\n",
NULL };

#endif
