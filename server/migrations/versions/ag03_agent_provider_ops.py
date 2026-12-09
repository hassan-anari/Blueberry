"""Phase 04 K3: provider kill switch / runtime controls, durable quota counters and usage reservations.

* agent_provider_controls: server-wide runtime override per provider or provider/model (`enabled`, revision-guarded,
  reason, actor). Read by every admission and before every provider call; changed only by the operator CLI (no
  public or desktop route). No secret values are stored here (secrets stay in server configuration).
* agent_quota_counters: per account, quota name and period: limit, used, reserved. Reservations take a row lock in
  PostgreSQL (the spend/usage ledger is never Redis).
* agent_usage_reservations: one per provider attempt (and per run for agent_runs_daily); settled with the measured
  or estimated amount, released when unused, kept `held_unknown` while the usage is unknown (never treated as zero).
Owner-only RLS on the account-bound tables. Forward-only.

Revision ID: ag03
Revises: ag02
"""
import os

from alembic import op

revision = "ag03"
down_revision = "ag02"
branch_labels = None
depends_on = None

APP = os.environ.get("BLUEBERRY_DB_APP_ROLE", "blueberry_app")


def upgrade():
    op.execute("""
CREATE TABLE agent_provider_controls (
  target      text PRIMARY KEY CHECK (target ~ '^[a-z][a-z0-9_-]{0,31}(/[A-Za-z0-9._:/-]{1,127})?$'),
  enabled     boolean NOT NULL,
  revision    bigint NOT NULL DEFAULT 1,
  reason      text NOT NULL CHECK (length(reason) <= 500),
  changed_by  text NOT NULL CHECK (length(changed_by) <= 200),
  changed_at  timestamptz NOT NULL
);

CREATE TABLE agent_quota_counters (
  account_id   uuid NOT NULL REFERENCES accounts(id) ON DELETE CASCADE,
  name         text NOT NULL CHECK (name IN ('agent_runs_daily','agent_tokens_monthly','attachments_daily')),
  period_start timestamptz NOT NULL,
  resets_at    timestamptz NOT NULL,
  quota_limit  bigint NOT NULL CHECK (quota_limit >= 0),
  used         bigint NOT NULL DEFAULT 0 CHECK (used >= 0),
  reserved     bigint NOT NULL DEFAULT 0 CHECK (reserved >= 0),
  PRIMARY KEY (account_id, name, period_start)
);

CREATE TABLE agent_usage_reservations (
  id           uuid PRIMARY KEY,
  account_id   uuid NOT NULL REFERENCES accounts(id) ON DELETE CASCADE,
  name         text NOT NULL,
  period_start timestamptz NOT NULL,
  run_id       uuid,
  attempt_id   uuid,
  amount       bigint NOT NULL CHECK (amount >= 0),
  settled      bigint,
  state        text NOT NULL CHECK (state IN ('reserved','settled','released','held_unknown')),
  created_at   timestamptz NOT NULL,
  updated_at   timestamptz NOT NULL,
  FOREIGN KEY (account_id, name, period_start) REFERENCES agent_quota_counters (account_id, name, period_start) ON DELETE CASCADE
);
CREATE INDEX agent_usage_reservations_run ON agent_usage_reservations (run_id);
""")
    for t in ("agent_quota_counters", "agent_usage_reservations"):
        op.execute(f"""
ALTER TABLE {t} ENABLE ROW LEVEL SECURITY; ALTER TABLE {t} FORCE ROW LEVEL SECURITY;
CREATE POLICY {t}_own ON {t} USING (account_id = bb_account()) WITH CHECK (account_id = bb_account());
GRANT SELECT, INSERT, UPDATE, DELETE ON {t} TO {APP};
""")
    # Runtime controls: the application reads them; only the operator CLI (owner/migration role) writes them.
    op.execute(f"GRANT SELECT ON agent_provider_controls TO {APP}")


def downgrade():
    raise NotImplementedError("forward-only migrations")
