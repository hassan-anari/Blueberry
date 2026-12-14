"""Phase 04 K5: typed artifacts with immutable revisions.

An artifact is owner-only (it is produced inside a private conversation) and brand-scoped; every revision is an
immutable row (kind, schema, typed data and/or a file produced by a trusted deterministic exporter and stored as a
private object of purpose `artifact`). Conversations pin exact revisions through artifact_ref blocks. Deletion is a
tombstone that blocks new download intents and removes the stored bytes; revision rows keep their content-free
metadata. Forward-only.

Revision ID: ag05
Revises: ag04
"""
import os

from alembic import op

revision = "ag05"
down_revision = "ag04"
branch_labels = None
depends_on = None

APP = os.environ.get("BLUEBERRY_DB_APP_ROLE", "blueberry_app")


def upgrade():
    op.execute("""
CREATE TABLE agent_artifacts (
  id              uuid PRIMARY KEY,
  conversation_id uuid,
  run_id          uuid,
  current_revision bigint NOT NULL DEFAULT 1,
  deleted_at      timestamptz,
  created_at      timestamptz NOT NULL,
  updated_at      timestamptz NOT NULL,
  account_id uuid NOT NULL REFERENCES accounts(id) ON DELETE CASCADE,
  tenant_id uuid NOT NULL, workspace_id uuid NOT NULL, brand_id uuid NOT NULL,
  FOREIGN KEY (tenant_id, workspace_id, brand_id) REFERENCES brands(tenant_id, workspace_id, brand_id) ON DELETE CASCADE
);

CREATE TABLE agent_artifact_revisions (
  artifact_id   uuid NOT NULL REFERENCES agent_artifacts(id) ON DELETE CASCADE,
  revision      bigint NOT NULL CHECK (revision >= 1),
  kind          text NOT NULL CHECK (kind IN ('content_plan','script','shot_list','location_assessment',
                                              'analytics_summary','calendar_proposal','generated_file')),
  schema        text NOT NULL CHECK (schema ~ '^blueberry\\.[a-z0-9_.]+\\.v[0-9]+$'),
  status        text NOT NULL CHECK (status IN ('building','ready','failed','deleted')),
  data          jsonb,
  data_sha256   text,
  inputs        jsonb NOT NULL DEFAULT '[]',
  generator_name text NOT NULL,
  generator_version text NOT NULL,
  object_id     uuid,
  display_name  text,
  mime          text,
  size          bigint,
  file_sha256   text CHECK (file_sha256 IS NULL OR file_sha256 ~ '^[0-9a-f]{64}$'),
  summary       text NOT NULL DEFAULT '',
  created_at    timestamptz NOT NULL,
  account_id uuid NOT NULL, tenant_id uuid NOT NULL, workspace_id uuid NOT NULL, brand_id uuid NOT NULL,
  PRIMARY KEY (artifact_id, revision),
  FOREIGN KEY (tenant_id, workspace_id, brand_id) REFERENCES brands(tenant_id, workspace_id, brand_id) ON DELETE CASCADE
);

CREATE FUNCTION bb_artifact_revision_guard() RETURNS trigger LANGUAGE plpgsql AS $$
BEGIN
  IF TG_OP = 'DELETE' THEN
    IF current_setting('app.purge', true) = 'on' THEN RETURN OLD; END IF;
    RAISE EXCEPTION 'artifact revisions are immutable' USING ERRCODE = 'check_violation';
  END IF;
  -- building -> ready|failed (once), and deletion (status deleted, payload removed) are the only changes
  IF OLD.status = 'building' AND NEW.status IN ('ready','failed') AND NEW.revision = OLD.revision
     AND NEW.kind = OLD.kind AND NEW.schema = OLD.schema THEN RETURN NEW; END IF;
  IF NEW.status = 'deleted' AND NEW.data IS NULL AND NEW.revision = OLD.revision AND NEW.kind = OLD.kind
     AND NEW.file_sha256 IS NOT DISTINCT FROM OLD.file_sha256 THEN RETURN NEW; END IF;
  RAISE EXCEPTION 'artifact revisions are immutable' USING ERRCODE = 'check_violation';
END $$;
CREATE TRIGGER agent_artifact_revisions_guard BEFORE UPDATE OR DELETE ON agent_artifact_revisions
  FOR EACH ROW EXECUTE FUNCTION bb_artifact_revision_guard();
""")
    for t in ("agent_artifacts", "agent_artifact_revisions"):
        op.execute(f"""
CREATE TRIGGER {t}_scope_immutable BEFORE UPDATE ON {t} FOR EACH ROW EXECUTE FUNCTION bb_agent_scope_immutable();
ALTER TABLE {t} ENABLE ROW LEVEL SECURITY; ALTER TABLE {t} FORCE ROW LEVEL SECURITY;
CREATE POLICY {t}_owner ON {t}
  USING (account_id = bb_account() AND bb_visible(tenant_id, brand_id))
  WITH CHECK (account_id = bb_account() AND bb_visible(tenant_id, brand_id));
GRANT SELECT, INSERT, UPDATE, DELETE ON {t} TO {APP};
""")


def downgrade():
    raise NotImplementedError("forward-only migrations")
