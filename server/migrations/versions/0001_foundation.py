"""F1 foundation: role checks, actor helper, schema metadata and application-role grants.

The application role (BLUEBERRY_DB_APP_ROLE, default blueberry_app) must exist, be NOSUPERUSER and NOBYPASSRLS. The
migration refuses to run otherwise, so a misconfigured deployment cannot silently disable RLS.

Revision ID: 0001
Revises:
"""
import os

from alembic import op

revision = "0001"
down_revision = None
branch_labels = None
depends_on = None

APP_ROLE = os.environ.get("BLUEBERRY_DB_APP_ROLE", "blueberry_app")


def upgrade():
    op.execute(f"""
DO $$
DECLARE r record;
BEGIN
  SELECT rolsuper, rolbypassrls INTO r FROM pg_roles WHERE rolname = '{APP_ROLE}';
  IF NOT FOUND THEN RAISE EXCEPTION 'application role {APP_ROLE} does not exist'; END IF;
  IF r.rolsuper OR r.rolbypassrls THEN
    RAISE EXCEPTION 'application role {APP_ROLE} must be NOSUPERUSER NOBYPASSRLS';
  END IF;
  -- The owner role (running this migration) owns the tables and the SECURITY DEFINER helpers (event append, job
  -- claim, cross-scope existence checks); those helpers must see past FORCE ROW LEVEL SECURITY.
  SELECT rolsuper, rolbypassrls INTO r FROM pg_roles WHERE rolname = current_user;
  IF NOT (r.rolsuper OR r.rolbypassrls) THEN
    RAISE EXCEPTION 'migration/owner role must have BYPASSRLS';
  END IF;
END $$;
""")
    op.execute("""
CREATE TABLE bb_schema_info (
  key   text PRIMARY KEY,
  value text NOT NULL
);
INSERT INTO bb_schema_info VALUES ('contract', 'blueberry.* 1.0.0 (contracts/v1)'), ('app_role', '%s');

-- Current actor for row-level security. Empty or unset means no actor: every scoped policy denies.
CREATE FUNCTION bb_account() RETURNS uuid LANGUAGE sql STABLE PARALLEL SAFE AS $$
  SELECT NULLIF(current_setting('app.account_id', true), '')::uuid
$$;
""" % APP_ROLE)
    op.execute(f"GRANT USAGE ON SCHEMA public TO {APP_ROLE}")
    op.execute(f"GRANT SELECT ON bb_schema_info TO {APP_ROLE}")
    op.execute(f"GRANT EXECUTE ON FUNCTION bb_account() TO {APP_ROLE}")


def downgrade():
    raise NotImplementedError("forward-only migrations")
