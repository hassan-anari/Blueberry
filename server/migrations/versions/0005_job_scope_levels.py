"""Owner-approved contract proposal P-2 (2026-12-09): explicit job scope levels, plus an outbox grant fix.

Job scope levels (contract domain.v1.json 1.1.0, Job.scope_level / Job.workspace_id):
  * account   tenant_id, workspace_id, brand_id all NULL (polled, on no stream; unchanged);
  * workspace tenant_id + workspace_id set, brand_id NULL (no artificial brand; events on scope:<ws> and every brand
              stream of the workspace, like other workspace-level events);
  * brand     all three set (unchanged).
A workspace-level job is pinned to its workspace link by a composite FK (the link row survives deletion as a
content-free tombstone, so a finished workspace.delete job stays readable by members of the tenant). Job scope is
immutable after insert. Existing account-level `workspace.delete` rows are re-homed to their workspace.

Also: the outbox relay deletes rows it published more than a day ago; the application role lacked DELETE on outbox
(found by the F4 Celery relay test).

Revision ID: 0005
Revises: 0004
"""
import os

from alembic import op

revision = "0005"
down_revision = "0004"
branch_labels = None
depends_on = None

APP = os.environ.get("BLUEBERRY_DB_APP_ROLE", "blueberry_app")


def upgrade():
    op.execute(f"GRANT DELETE ON outbox TO {APP}")
    op.execute("""
DO $$
DECLARE c text;
BEGIN
  SELECT conname INTO c FROM pg_constraint
   WHERE conrelid = 'jobs'::regclass AND contype = 'c' AND pg_get_constraintdef(oid) LIKE '%tenant_id IS NULL%';
  EXECUTE format('ALTER TABLE jobs DROP CONSTRAINT %I', c);
END $$;
ALTER TABLE jobs ADD CONSTRAINT jobs_scope_level CHECK (
  (tenant_id IS NULL AND workspace_id IS NULL AND brand_id IS NULL)
  OR (tenant_id IS NOT NULL AND workspace_id IS NOT NULL));
ALTER TABLE jobs ADD CONSTRAINT jobs_workspace_fk FOREIGN KEY (tenant_id, workspace_id)
  REFERENCES workspace_links (tenant_id, workspace_id) ON DELETE CASCADE;

SET LOCAL app.purge = 'on';
UPDATE jobs j SET tenant_id = l.tenant_id, workspace_id = l.workspace_id
  FROM workspace_links l
 WHERE j.kind = 'workspace.delete' AND j.tenant_id IS NULL
   AND l.workspace_id = (j.payload->>'workspace_id')::uuid AND l.tenant_id = (j.payload->>'tenant_id')::uuid;

CREATE FUNCTION bb_job_scope_immutable() RETURNS trigger LANGUAGE plpgsql AS $$
BEGIN
  IF NEW.id IS DISTINCT FROM OLD.id OR NEW.kind IS DISTINCT FROM OLD.kind OR NEW.account_id IS DISTINCT FROM OLD.account_id
     OR NEW.tenant_id IS DISTINCT FROM OLD.tenant_id OR NEW.workspace_id IS DISTINCT FROM OLD.workspace_id
     OR NEW.brand_id IS DISTINCT FROM OLD.brand_id THEN
    RAISE EXCEPTION 'job scope is immutable' USING ERRCODE = 'check_violation';
  END IF;
  RETURN NEW;
END $$;
CREATE TRIGGER jobs_scope_immutable BEFORE UPDATE ON jobs FOR EACH ROW EXECUTE FUNCTION bb_job_scope_immutable();
""")


def downgrade():
    raise NotImplementedError("forward-only migrations")
