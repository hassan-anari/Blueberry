"""PH03-F02 independent-QA remediation (owner-approved R1-R5, 2026-12-09). Forward-only; no contract change.

R3  bb_claim_job never takes over an expired lease once `attempt >= max_attempts`: a job that keeps killing its
    worker is claimed at most max_attempts times. Such exhausted rows are listed by bb_exhausted_jobs() and finalised
    by the application under the job's own RLS scope in one transaction with their job.updated event
    (failed / cancelled, or `unknown` for kinds whose external effects are uncertain; reconciliation leaves it).
R1  jobs.result_internal (server-only jsonb, never serialised): the storage key of the attempt that won the fenced
    success commit. Exports are written per attempt; only the committed key is ever served.
R2  storage_purge_queue: durable, content-free (opaque UUID prefixes only) prefix cleanup for deleted workspaces and
    purged accounts. Each row gets an immediate pass and a final pass after the maximum lifetime of any upload
    intent issued before the deletion (limits ceiling + clock-skew margin), and is removed once the final pass ran.
QA-O5  forward-only safeguard for 0005's backfill: re-run the (idempotent) re-homing of historical account-level
    `workspace.delete` rows and fail the migration if any re-homeable row is left (e.g. a migrating role subject to
    FORCE RLS would otherwise re-home nothing silently).

Revision ID: 0006
Revises: 0005
"""
import os

from alembic import op

revision = "0006"
down_revision = "0005"
branch_labels = None
depends_on = None

APP = os.environ.get("BLUEBERRY_DB_APP_ROLE", "blueberry_app")


def upgrade():
    # ---- QA-O5: the migrating role must see every row (FORCE RLS on jobs), then the backfill postcondition must hold
    op.execute("""
DO $$
BEGIN
  IF NOT (SELECT rolsuper OR rolbypassrls FROM pg_roles WHERE rolname = current_user) THEN
    RAISE EXCEPTION 'migration 0006 must run as a role that bypasses row-level security (the owner role)';
  END IF;
END $$;
ALTER TABLE jobs DISABLE TRIGGER jobs_scope_immutable;
UPDATE jobs j SET tenant_id = l.tenant_id, workspace_id = l.workspace_id
  FROM workspace_links l
 WHERE j.kind = 'workspace.delete' AND j.tenant_id IS NULL
   AND l.workspace_id = (j.payload->>'workspace_id')::uuid AND l.tenant_id = (j.payload->>'tenant_id')::uuid;
ALTER TABLE jobs ENABLE TRIGGER jobs_scope_immutable;
DO $$
BEGIN
  IF EXISTS (SELECT 1 FROM jobs j JOIN workspace_links l
               ON l.workspace_id = (j.payload->>'workspace_id')::uuid AND l.tenant_id = (j.payload->>'tenant_id')::uuid
              WHERE j.kind = 'workspace.delete' AND j.tenant_id IS NULL) THEN
    RAISE EXCEPTION 'P-2 backfill postcondition violated: re-homeable account-level workspace.delete jobs remain';
  END IF;
END $$;
""")

    # ---- R1
    op.execute("ALTER TABLE jobs ADD COLUMN result_internal jsonb")

    # ---- R3
    op.execute("""
CREATE OR REPLACE FUNCTION bb_claim_job(worker text, lease_s integer, now_ts timestamptz)
RETURNS TABLE (job_id uuid, job_account uuid)
LANGUAGE plpgsql SECURITY DEFINER SET search_path = public, pg_temp AS $$
BEGIN
  RETURN QUERY
  WITH c AS (
    SELECT j.id FROM jobs j
     WHERE j.run_after <= now_ts
       AND (j.state = 'queued'
            OR (j.state IN ('running','cancel_requested') AND (j.lease_until IS NULL OR j.lease_until < now_ts)
                AND j.attempt < j.max_attempts))
     ORDER BY j.run_after, j.created_at
     LIMIT 1 FOR UPDATE SKIP LOCKED)
  UPDATE jobs j SET lease_owner = worker, lease_until = now_ts + make_interval(secs => lease_s),
         attempt = CASE WHEN j.state = 'queued' THEN j.attempt ELSE j.attempt + 1 END,
         state = CASE WHEN j.state = 'queued' THEN 'running' ELSE j.state END,
         version = j.version + 1, updated_at = now_ts
    FROM c WHERE j.id = c.id
  RETURNING j.id, j.account_id;
END $$;

-- Expired leases of jobs that used every attempt (a worker died max_attempts times): finalised by the application.
CREATE FUNCTION bb_exhausted_jobs(now_ts timestamptz, lim integer)
RETURNS TABLE (job_id uuid, job_account uuid)
LANGUAGE sql STABLE SECURITY DEFINER SET search_path = public, pg_temp AS $$
  SELECT j.id, j.account_id FROM jobs j
   WHERE j.state IN ('running','cancel_requested') AND (j.lease_until IS NULL OR j.lease_until < now_ts)
     AND j.attempt >= j.max_attempts
   ORDER BY j.lease_until NULLS FIRST
   LIMIT lim
$$;
""")
    op.execute(f"GRANT EXECUTE ON FUNCTION bb_exhausted_jobs(timestamptz, integer) TO {APP}")

    # ---- R2
    op.execute(r"""
CREATE TABLE storage_purge_queue (
  id           bigserial PRIMARY KEY,
  prefix       text NOT NULL UNIQUE CHECK (
                 prefix ~ '^t/[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}/(w/[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}/)?$'
              OR prefix ~ '^accounts/[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}/$'),
  reason       text NOT NULL CHECK (reason IN ('workspace_deleted','account_purged')),
  next_at      timestamptz NOT NULL,
  final_after  timestamptz NOT NULL,
  passes       integer NOT NULL DEFAULT 0,
  last_error   text,
  created_at   timestamptz NOT NULL
);
CREATE INDEX storage_purge_due ON storage_purge_queue (next_at);
""")
    op.execute(f"GRANT SELECT, INSERT, UPDATE, DELETE ON storage_purge_queue TO {APP}")
    # The personal/sole-owner tenants bb_purge_account will remove (same predicate), so their storage prefixes can be
    # queued in the purge transaction itself. Only the caller's own account can be asked about.
    op.execute("""
CREATE FUNCTION bb_purge_tenants(acct uuid) RETURNS SETOF uuid
LANGUAGE sql STABLE SECURITY DEFINER SET search_path = public, pg_temp AS $$
  SELECT m.tenant_id FROM memberships m
   WHERE m.account_id = acct AND acct = bb_account() AND m.role = 'owner'
     AND NOT EXISTS (SELECT 1 FROM memberships o WHERE o.tenant_id = m.tenant_id AND o.account_id <> acct)
$$;
""")
    op.execute(f"GRANT EXECUTE ON FUNCTION bb_purge_tenants(uuid) TO {APP}")
    op.execute(f"GRANT USAGE ON SEQUENCE storage_purge_queue_id_seq TO {APP}")


def downgrade():
    raise NotImplementedError("forward-only migrations")
