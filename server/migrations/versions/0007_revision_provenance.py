"""PH03-W02-I01 Content Domain R-01/R-02: restore / undo provenance. Forward-only; no contract change.

revision_provenance: for a revision written by a server-side manual restore or compare-and-apply undo
(blueberry_server.revision), the exact refs the writer actually verified and used, written in the SAME transaction as
the revision (domain.apply_op): the new revision (kind, id, rev, sha256), action restore|undo, the restored source
revision (rev, sha256; NULL only for the undo of a create, which writes a tombstone), the exact base head the caller
supplied (for undo: the applied result ref), the acting account and device, and the stage-controlled JSON pointers that
were held from the base instead of restored. Rows are append-only (the purge escape `app.purge = on` used by the
retention/account-deletion paths for entity_revisions applies here too, so a purged entity takes its provenance with
it); references are checked by trigger; RLS = the same bb_visible(tenant_id, brand_id) policy as entity_revisions.

Migrations 0001..0006 are unchanged.

Revision ID: 0007
Revises: 0006
"""
import os

from alembic import op

revision = "0007"
down_revision = "0006"
branch_labels = None
depends_on = None

APP = os.environ.get("BLUEBERRY_DB_APP_ROLE", "blueberry_app")


def upgrade():
    op.execute("""
CREATE TABLE revision_provenance (
  kind              text NOT NULL,
  id                uuid NOT NULL,
  rev               bigint NOT NULL CHECK (rev >= 2),
  sha256            text NOT NULL CHECK (length(sha256) = 64),
  tenant_id         uuid NOT NULL,
  workspace_id      uuid NOT NULL,
  brand_id          uuid,
  action            text NOT NULL CHECK (action IN ('restore', 'undo')),
  source_rev        bigint CHECK (source_rev IS NULL OR source_rev >= 1),
  source_sha256     text CHECK (source_sha256 IS NULL OR length(source_sha256) = 64),
  base_rev          bigint NOT NULL CHECK (base_rev >= 1),
  base_sha256       text NOT NULL CHECK (length(base_sha256) = 64),
  actor_account_id  uuid NOT NULL,
  actor_device_id   uuid,
  kept_fields       jsonb NOT NULL CHECK (jsonb_typeof(kept_fields) = 'array'),
  origin_op_id      uuid NOT NULL,
  created_at        timestamptz NOT NULL,
  PRIMARY KEY (kind, id, rev),
  FOREIGN KEY (kind, id, rev) REFERENCES entity_revisions (kind, id, rev) ON DELETE CASCADE,
  CHECK ((source_rev IS NULL) = (source_sha256 IS NULL)),
  CHECK (action = 'undo' OR source_rev IS NOT NULL),
  CHECK (rev = base_rev + 1)
);

CREATE FUNCTION bb_provenance_refs() RETURNS trigger LANGUAGE plpgsql AS $$
BEGIN
  IF NOT EXISTS (SELECT 1 FROM entity_revisions r WHERE r.kind = NEW.kind AND r.id = NEW.id AND r.rev = NEW.rev
                   AND r.sha256 = NEW.sha256 AND r.parent_rev = NEW.base_rev AND r.tenant_id = NEW.tenant_id
                   AND r.workspace_id = NEW.workspace_id AND r.brand_id IS NOT DISTINCT FROM NEW.brand_id)
     OR NOT EXISTS (SELECT 1 FROM entity_revisions r WHERE r.kind = NEW.kind AND r.id = NEW.id AND r.rev = NEW.base_rev
                   AND r.sha256 = NEW.base_sha256)
     OR (NEW.source_rev IS NOT NULL AND NOT EXISTS (SELECT 1 FROM entity_revisions r WHERE r.kind = NEW.kind
                   AND r.id = NEW.id AND r.rev = NEW.source_rev AND r.sha256 = NEW.source_sha256)) THEN
    RAISE EXCEPTION 'provenance: source, base and new revision must be stored revisions of the same entity, base = parent'
      USING ERRCODE = 'check_violation';
  END IF;
  RETURN NEW;
END $$;
CREATE TRIGGER revision_provenance_refs BEFORE INSERT ON revision_provenance
  FOR EACH ROW EXECUTE FUNCTION bb_provenance_refs();

CREATE FUNCTION bb_provenance_append_only() RETURNS trigger LANGUAGE plpgsql AS $$
BEGIN
  IF TG_OP = 'DELETE' AND current_setting('app.purge', true) = 'on' THEN RETURN OLD; END IF;
  RAISE EXCEPTION 'revision provenance rows are immutable' USING ERRCODE = 'check_violation';
END $$;
CREATE TRIGGER revision_provenance_append_only BEFORE UPDATE OR DELETE ON revision_provenance
  FOR EACH ROW EXECUTE FUNCTION bb_provenance_append_only();

ALTER TABLE revision_provenance ENABLE ROW LEVEL SECURITY; ALTER TABLE revision_provenance FORCE ROW LEVEL SECURITY;
CREATE POLICY revision_provenance_scope ON revision_provenance
  USING (bb_visible(tenant_id, brand_id)) WITH CHECK (bb_visible(tenant_id, brand_id));
""")
    op.execute(f"GRANT SELECT, INSERT ON revision_provenance TO {APP}")


def downgrade():
    raise NotImplementedError("forward-only migrations")
