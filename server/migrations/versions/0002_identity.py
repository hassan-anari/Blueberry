"""F2 identity, sessions, tenancy, idempotency records and audit.

Token values are never stored: only SHA-256 of opaque bbat_/bbrt_ tokens and of invite/verification/recovery codes.
Tenancy tables carry row-level security keyed on bb_account(); memberships are written only through the
SECURITY DEFINER function bb_create_personal_tenant (registration), never by the application role directly.

Revision ID: 0002
Revises: 0001
"""
import os

from alembic import op

revision = "0002"
down_revision = "0001"
branch_labels = None
depends_on = None

APP = os.environ.get("BLUEBERRY_DB_APP_ROLE", "blueberry_app")


def upgrade():
    op.execute("""
CREATE TABLE accounts (
  id               uuid PRIMARY KEY,
  email            text NOT NULL CHECK (email = lower(email) AND length(email) BETWEEN 3 AND 254),
  password_hash    text NOT NULL,
  display_name     text NOT NULL CHECK (length(display_name) BETWEEN 1 AND 200),
  locale           text NOT NULL CHECK (locale IN ('fa','en')),
  calendar         text NOT NULL DEFAULT 'solar_hijri' CHECK (calendar IN ('solar_hijri','gregorian')),
  time_zone        text NOT NULL DEFAULT 'Asia/Tehran',
  status           text NOT NULL CHECK (status IN ('pending_verification','active','locked','deletion_pending','deleted')),
  created_at       timestamptz NOT NULL,
  verified_at      timestamptz,
  password_changed_at timestamptz NOT NULL
);
CREATE UNIQUE INDEX accounts_email_uq ON accounts (email);

-- Operator-issued, single-use, email-bound invites (SPEC §3).
CREATE TABLE invites (
  id          uuid PRIMARY KEY,
  code_sha256 text NOT NULL UNIQUE,
  email       text NOT NULL CHECK (email = lower(email)),
  created_at  timestamptz NOT NULL,
  expires_at  timestamptz NOT NULL,
  used_at     timestamptz,
  used_by     uuid REFERENCES accounts(id) ON DELETE SET NULL
);

-- Single-use verification and recovery tokens (hash only).
CREATE TABLE email_tokens (
  token_sha256 text PRIMARY KEY,
  account_id   uuid NOT NULL REFERENCES accounts(id) ON DELETE CASCADE,
  purpose      text NOT NULL CHECK (purpose IN ('verify_email','recovery')),
  created_at   timestamptz NOT NULL,
  expires_at   timestamptz NOT NULL,
  used_at      timestamptz
);
CREATE INDEX email_tokens_account ON email_tokens (account_id, purpose);

-- Deterministic test delivery (BLUEBERRY_MAIL_DELIVERY=capture). Not an email provider: nothing leaves the server.
-- The plain code is held only here, for the development/test reader, and is deleted on use or expiry.
CREATE TABLE dev_mail_capture (
  id          bigserial PRIMARY KEY,
  to_email    text NOT NULL,
  purpose     text NOT NULL,
  code        text NOT NULL,
  created_at  timestamptz NOT NULL,
  account_id  uuid REFERENCES accounts(id) ON DELETE CASCADE
);

-- Account/device binding: a device id (client-generated) is registered per account.
CREATE TABLE devices (
  account_id  uuid NOT NULL REFERENCES accounts(id) ON DELETE CASCADE,
  id          uuid NOT NULL,
  name        text NOT NULL,
  platform    text NOT NULL CHECK (platform = 'windows'),
  os_version  text,
  app_version text,
  created_at  timestamptz NOT NULL,
  PRIMARY KEY (account_id, id)
);

CREATE TABLE sessions (
  id            uuid PRIMARY KEY,
  account_id    uuid NOT NULL,
  device_id     uuid NOT NULL,
  created_at    timestamptz NOT NULL,
  last_used_at  timestamptz NOT NULL,
  absolute_expires_at timestamptz NOT NULL,
  idle_expires_at     timestamptz NOT NULL,
  revoked_at    timestamptz,
  revoke_reason text CHECK (revoke_reason IN ('logout','remote_revoke','refresh_reuse','device_mismatch',
                    'password_change','password_reset','account_deletion','superseded','session_limit')),
  FOREIGN KEY (account_id, device_id) REFERENCES devices(account_id, id) ON DELETE CASCADE
);
CREATE INDEX sessions_account ON sessions (account_id) WHERE revoked_at IS NULL;
-- One live session per device (SPEC §2: account 1-* session (1 device each)).
CREATE UNIQUE INDEX sessions_one_per_device ON sessions (account_id, device_id) WHERE revoked_at IS NULL;

CREATE TABLE refresh_tokens (
  token_sha256 text PRIMARY KEY,
  session_id   uuid NOT NULL REFERENCES sessions(id) ON DELETE CASCADE,
  generation   integer NOT NULL CHECK (generation >= 1),
  created_at   timestamptz NOT NULL,
  expires_at   timestamptz NOT NULL,
  rotated_at   timestamptz,
  UNIQUE (session_id, generation)
);

CREATE TABLE access_tokens (
  token_sha256 text PRIMARY KEY,
  session_id   uuid NOT NULL REFERENCES sessions(id) ON DELETE CASCADE,
  expires_at   timestamptz NOT NULL
);
CREATE INDEX access_tokens_session ON access_tokens (session_id);

-- Login / recovery throttling (auth.login_attempts_per_15min). Keys are SHA-256 digests, never raw emails.
CREATE TABLE auth_attempts (
  id         bigserial PRIMARY KEY,
  bucket     text NOT NULL,
  key_sha256 text NOT NULL,
  at         timestamptz NOT NULL
);
CREATE INDEX auth_attempts_lookup ON auth_attempts (bucket, key_sha256, at);

CREATE TABLE tenants (
  id         uuid PRIMARY KEY,
  kind       text NOT NULL CHECK (kind IN ('personal','team')),
  name       text NOT NULL,
  created_at timestamptz NOT NULL
);

CREATE TABLE memberships (
  tenant_id  uuid NOT NULL REFERENCES tenants(id) ON DELETE CASCADE,
  account_id uuid NOT NULL REFERENCES accounts(id) ON DELETE CASCADE,
  role       text NOT NULL CHECK (role IN ('owner','admin','editor','reviewer','viewer')),
  brand_ids  uuid[],
  created_at timestamptz NOT NULL,
  PRIMARY KEY (tenant_id, account_id)
);
CREATE INDEX memberships_account ON memberships (account_id);

-- Is (tenant, brand) inside the current actor's scope? brand NULL = workspace-level row.
-- SECURITY DEFINER so policies on other tables can consult memberships without recursive RLS.
CREATE FUNCTION bb_visible(t uuid, b uuid) RETURNS boolean
LANGUAGE sql STABLE SECURITY DEFINER SET search_path = public, pg_temp AS $$
  SELECT EXISTS (
    SELECT 1 FROM memberships m
     WHERE m.tenant_id = t AND m.account_id = bb_account()
       AND (b IS NULL OR m.brand_ids IS NULL OR b = ANY (m.brand_ids)))
$$;

CREATE FUNCTION bb_member_of(t uuid) RETURNS boolean
LANGUAGE sql STABLE SECURITY DEFINER SET search_path = public, pg_temp AS $$
  SELECT EXISTS (SELECT 1 FROM memberships m WHERE m.tenant_id = t AND m.account_id = bb_account())
$$;

-- Registration: one personal tenant whose single member is the owner (SPEC §2). Only path that writes memberships.
CREATE FUNCTION bb_create_personal_tenant(acct uuid, tenant uuid, tname text, at timestamptz) RETURNS void
LANGUAGE plpgsql SECURITY DEFINER SET search_path = public, pg_temp AS $$
BEGIN
  IF EXISTS (SELECT 1 FROM memberships WHERE account_id = acct) THEN
    RAISE EXCEPTION 'account already has a tenant';
  END IF;
  INSERT INTO tenants (id, kind, name, created_at) VALUES (tenant, 'personal', tname, at);
  INSERT INTO memberships (tenant_id, account_id, role, brand_ids, created_at) VALUES (tenant, acct, 'owner', NULL, at);
END $$;

ALTER TABLE tenants ENABLE ROW LEVEL SECURITY;
ALTER TABLE tenants FORCE ROW LEVEL SECURITY;
CREATE POLICY tenants_member ON tenants FOR SELECT USING (bb_member_of(id));

ALTER TABLE memberships ENABLE ROW LEVEL SECURITY;   -- not FORCE: the owner-run SECURITY DEFINER helpers read it
CREATE POLICY memberships_same_tenant ON memberships FOR SELECT USING (bb_member_of(tenant_id));

-- HTTP and sync idempotency records, scope (account, scope, key); scope = endpoint+resource, or 'sync:<device>'.
CREATE TABLE idempotency_records (
  account_id   uuid NOT NULL,
  scope        text NOT NULL,
  key          text NOT NULL,
  fingerprint  text NOT NULL,
  state        text NOT NULL CHECK (state IN ('in_progress','done')),
  lease_until  timestamptz,
  status_code  integer,
  response     jsonb,
  created_at   timestamptz NOT NULL,
  expires_at   timestamptz NOT NULL,
  PRIMARY KEY (account_id, scope, key)
);
CREATE INDEX idempotency_expiry ON idempotency_records (expires_at);
ALTER TABLE idempotency_records ENABLE ROW LEVEL SECURITY;
ALTER TABLE idempotency_records FORCE ROW LEVEL SECURITY;
CREATE POLICY idempotency_own ON idempotency_records USING (account_id = bb_account()) WITH CHECK (account_id = bb_account());

-- Audit: actor, scope, action, revision, outcome, trace id. No content, tokens or secrets.
CREATE TABLE audit_log (
  id          bigserial PRIMARY KEY,
  at          timestamptz NOT NULL,
  account_id  uuid,
  tenant_id   uuid,
  workspace_id uuid,
  brand_id    uuid,
  action      text NOT NULL,
  target_kind text,
  target_id   uuid,
  rev         bigint,
  outcome     text NOT NULL,
  trace_id    text
);
CREATE INDEX audit_account ON audit_log (account_id, at);
""")
    for t in ("accounts", "invites", "email_tokens", "devices", "sessions", "refresh_tokens", "access_tokens"):
        op.execute(f"GRANT SELECT, INSERT, UPDATE, DELETE ON {t} TO {APP}")
    op.execute(f"GRANT SELECT, INSERT, DELETE ON dev_mail_capture, auth_attempts TO {APP}")
    op.execute(f"GRANT USAGE ON SEQUENCE dev_mail_capture_id_seq, auth_attempts_id_seq, audit_log_id_seq TO {APP}")
    op.execute(f"GRANT SELECT ON tenants, memberships TO {APP}")
    op.execute(f"GRANT SELECT, INSERT, UPDATE, DELETE ON idempotency_records TO {APP}")
    op.execute(f"GRANT INSERT ON audit_log TO {APP}")
    op.execute(f"GRANT EXECUTE ON FUNCTION bb_visible(uuid, uuid), bb_member_of(uuid), "
               f"bb_create_personal_tenant(uuid, uuid, text, timestamptz) TO {APP}")


def downgrade():
    raise NotImplementedError("forward-only migrations")
