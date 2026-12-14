"""F4 private objects, upload consent, account deletion requests and the deletion log.

Objects are scoped (tenant, workspace, brand) with a composite FK to the brand registry and FORCE RLS. A consent is
bound to the exact asset SHA-256 and purpose and is single-use (one object). The deletion log is content-free and is
what a backup restore must replay (limits.v1.json retention_policy.account_deletion).

Revision ID: 0004
Revises: 0003
"""
import os

from alembic import op

revision = "0004"
down_revision = "0003"
branch_labels = None
depends_on = None

APP = os.environ.get("BLUEBERRY_DB_APP_ROLE", "blueberry_app")


def upgrade():
    op.execute("""
CREATE TABLE objects (
  id            uuid PRIMARY KEY,
  account_id    uuid NOT NULL,
  tenant_id     uuid NOT NULL,
  workspace_id  uuid NOT NULL,
  brand_id      uuid NOT NULL,
  purpose       text NOT NULL CHECK (purpose IN ('attachment','publication_media','asset_backup','artifact')),
  state         text NOT NULL CHECK (state IN ('pending_upload','verifying','ready','quarantined','rejected','deleted')),
  display_name  text NOT NULL,
  mime          text NOT NULL,
  size          bigint NOT NULL CHECK (size >= 0),
  sha256        text NOT NULL CHECK (sha256 ~ '^[0-9a-f]{64}$'),
  source        jsonb,
  consent_id    uuid,
  storage_key   text NOT NULL UNIQUE,
  created_at    timestamptz NOT NULL,
  intent_expires_at timestamptz,
  verified_at   timestamptz,
  rejected_at   timestamptz,
  deleted_at    timestamptz,
  reject_reason text,
  FOREIGN KEY (tenant_id, workspace_id, brand_id) REFERENCES brands(tenant_id, workspace_id, brand_id) ON DELETE CASCADE
);
CREATE INDEX objects_cleanup ON objects (state, intent_expires_at);

CREATE TABLE upload_consents (
  consent_id    uuid PRIMARY KEY,
  account_id    uuid NOT NULL,
  tenant_id     uuid NOT NULL,
  workspace_id  uuid NOT NULL,
  brand_id      uuid NOT NULL,
  purpose       text NOT NULL,
  asset_sha256  text NOT NULL,
  granted_at    timestamptz NOT NULL,
  object_id     uuid NOT NULL UNIQUE REFERENCES objects(id) ON DELETE CASCADE,
  FOREIGN KEY (tenant_id, workspace_id, brand_id) REFERENCES brands(tenant_id, workspace_id, brand_id) ON DELETE CASCADE
);

ALTER TABLE objects ENABLE ROW LEVEL SECURITY; ALTER TABLE objects FORCE ROW LEVEL SECURITY;
CREATE POLICY objects_scope ON objects USING (bb_visible(tenant_id, brand_id)) WITH CHECK (bb_visible(tenant_id, brand_id));
ALTER TABLE upload_consents ENABLE ROW LEVEL SECURITY; ALTER TABLE upload_consents FORCE ROW LEVEL SECURITY;
CREATE POLICY consents_scope ON upload_consents USING (bb_visible(tenant_id, brand_id)) WITH CHECK (bb_visible(tenant_id, brand_id));

CREATE TABLE deletion_requests (
  id           uuid PRIMARY KEY,
  account_id   uuid NOT NULL,
  state        text NOT NULL CHECK (state IN ('scheduled','cancelled','purging','completed')),
  requested_at timestamptz NOT NULL,
  purge_after  timestamptz NOT NULL,
  job_id       uuid,
  updated_at   timestamptz NOT NULL
);
CREATE UNIQUE INDEX deletion_one_active ON deletion_requests (account_id) WHERE state IN ('scheduled','purging');
ALTER TABLE deletion_requests ENABLE ROW LEVEL SECURITY; ALTER TABLE deletion_requests FORCE ROW LEVEL SECURITY;
CREATE POLICY deletion_own ON deletion_requests USING (account_id = bb_account()) WITH CHECK (account_id = bb_account());

-- Content-free deletion log (subject kind + id digest + time). Replayed before any backup restore.
CREATE TABLE deletion_log (
  id          bigserial PRIMARY KEY,
  subject     text NOT NULL,
  subject_id_sha256 text NOT NULL,
  deleted_at  timestamptz NOT NULL
);

-- Account purge runs across the account's whole footprint, including rows RLS would hide from a non-owner view
-- (other members' rows never exist in a personal tenant). Owner-run so FORCE RLS does not block cleanup; it only
-- ever deletes the given account's tenants (where it is the sole owner) and its own identity rows.
CREATE FUNCTION bb_purge_account(acct uuid) RETURNS integer
LANGUAGE plpgsql SECURITY DEFINER SET search_path = public, pg_temp AS $$
DECLARE n integer := 0; t record;
BEGIN
  IF NOT EXISTS (SELECT 1 FROM deletion_requests d WHERE d.account_id = acct AND d.state = 'purging'
                  AND d.purge_after <= now()) THEN
    RAISE EXCEPTION 'account purge requires a due deletion request in state purging' USING ERRCODE = 'insufficient_privilege';
  END IF;
  PERFORM set_config('app.purge', 'on', true);
  FOR t IN SELECT m.tenant_id FROM memberships m WHERE m.account_id = acct AND m.role = 'owner'
             AND NOT EXISTS (SELECT 1 FROM memberships o WHERE o.tenant_id = m.tenant_id AND o.account_id <> acct)
  LOOP
    DELETE FROM derived_index WHERE tenant_id = t.tenant_id;
    DELETE FROM entity_revisions WHERE tenant_id = t.tenant_id;
    DELETE FROM entity_heads WHERE tenant_id = t.tenant_id;
    DELETE FROM purge_markers WHERE tenant_id = t.tenant_id;
    DELETE FROM objects WHERE tenant_id = t.tenant_id;
    DELETE FROM jobs WHERE tenant_id = t.tenant_id;
    DELETE FROM events WHERE tenant_id = t.tenant_id;
    DELETE FROM stream_heads WHERE tenant_id = t.tenant_id;
    DELETE FROM brands WHERE tenant_id = t.tenant_id;
    DELETE FROM workspace_links WHERE tenant_id = t.tenant_id;
    DELETE FROM tenants WHERE id = t.tenant_id;
    n := n + 1;
  END LOOP;
  DELETE FROM memberships WHERE account_id = acct;
  DELETE FROM jobs WHERE account_id = acct AND tenant_id IS NULL;
  DELETE FROM idempotency_records WHERE account_id = acct;
  DELETE FROM deletion_requests WHERE account_id = acct;
  DELETE FROM accounts WHERE id = acct;
  INSERT INTO deletion_log (subject, subject_id_sha256, deleted_at)
    VALUES ('account', encode(sha256(acct::text::bytea), 'hex'), now());
  PERFORM set_config('app.purge', 'off', true);
  RETURN n;
END $$;
""")
    op.execute(f"GRANT SELECT, INSERT, UPDATE, DELETE ON objects, upload_consents, deletion_requests TO {APP}")
    op.execute(f"GRANT INSERT ON deletion_log TO {APP}")
    op.execute(f"GRANT USAGE ON SEQUENCE deletion_log_id_seq TO {APP}")
    op.execute(f"GRANT EXECUTE ON FUNCTION bb_purge_account(uuid) TO {APP}")


def downgrade():
    raise NotImplementedError("forward-only migrations")
