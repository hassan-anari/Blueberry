"""PH04-AB-M1 (M1.3/M1.4): local action records (Agent contract 1.1.0 candidate, C2).

One row per desktop-executed tool call. The request (scope, account, bound device, op, canonical args, input
revisions, catalogue digest, policy version, expiry, digest) is immutable; only the state machine of
EXECUTION_PROTOCOL §12 advances (requested -> acknowledged | delivery_uncertain -> terminal | effect_unknown).
A terminal state is final; contradicting reports are kept as evidence, never applied. Owner-only RLS like every
Agent table. Forward-only.

Revision ID: ag06
Revises: ag05
"""
import os

from alembic import op

revision = "ag06"
down_revision = "ag05"
branch_labels = None
depends_on = None

APP = os.environ.get("BLUEBERRY_DB_APP_ROLE", "blueberry_app")


def upgrade():
    op.execute("""
CREATE TABLE agent_local_actions (
  id               uuid PRIMARY KEY,
  run_id           uuid NOT NULL,
  conversation_id  uuid NOT NULL,
  tool_call_id     uuid NOT NULL,
  device_id        uuid NOT NULL,
  op               text NOT NULL CHECK (op ~ '^[a-z][a-z0-9_]{0,31}(\\.[a-z][a-z0-9_]{0,31}){1,2}$'),
  op_version       integer NOT NULL CHECK (op_version BETWEEN 1 AND 999),
  request          jsonb NOT NULL,
  digest           text NOT NULL CHECK (digest ~ '^[0-9a-f]{64}$'),
  state            text NOT NULL CHECK (state IN ('requested','acknowledged','delivery_uncertain','effect_unknown',
                                                 'succeeded','failed','cancelled','timed_out','refused',
                                                 'expired_unexecuted')),
  expires_at       timestamptz NOT NULL,
  acknowledged_at  timestamptz,
  outcome          jsonb,
  evidence         jsonb NOT NULL DEFAULT '[]',
  created_at       timestamptz NOT NULL,
  updated_at       timestamptz NOT NULL,
  account_id uuid NOT NULL REFERENCES accounts(id) ON DELETE CASCADE,
  tenant_id uuid NOT NULL, workspace_id uuid NOT NULL, brand_id uuid NOT NULL,
  FOREIGN KEY (tenant_id, workspace_id, brand_id) REFERENCES brands(tenant_id, workspace_id, brand_id) ON DELETE CASCADE
);
CREATE UNIQUE INDEX agent_local_actions_call ON agent_local_actions (run_id, tool_call_id);
CREATE INDEX agent_local_actions_device ON agent_local_actions (account_id, device_id, state);

CREATE FUNCTION bb_local_action_guard() RETURNS trigger LANGUAGE plpgsql AS $$
BEGIN
  IF NEW.request IS DISTINCT FROM OLD.request OR NEW.digest <> OLD.digest OR NEW.device_id <> OLD.device_id
     OR NEW.op <> OLD.op OR NEW.expires_at <> OLD.expires_at THEN
    RAISE EXCEPTION 'local action request is immutable' USING ERRCODE = 'check_violation';
  END IF;
  IF OLD.state IN ('succeeded','failed','cancelled','timed_out','refused','expired_unexecuted')
     AND (NEW.state <> OLD.state OR NEW.outcome IS DISTINCT FROM OLD.outcome) THEN
    RAISE EXCEPTION 'terminal local action state is final' USING ERRCODE = 'check_violation';
  END IF;
  RETURN NEW;
END $$;
CREATE TRIGGER agent_local_actions_guard BEFORE UPDATE ON agent_local_actions
  FOR EACH ROW EXECUTE FUNCTION bb_local_action_guard();
CREATE TRIGGER agent_local_actions_scope_immutable BEFORE UPDATE ON agent_local_actions
  FOR EACH ROW EXECUTE FUNCTION bb_agent_scope_immutable();
ALTER TABLE agent_local_actions ENABLE ROW LEVEL SECURITY; ALTER TABLE agent_local_actions FORCE ROW LEVEL SECURITY;
CREATE POLICY agent_local_actions_owner ON agent_local_actions
  USING (account_id = bb_account() AND bb_visible(tenant_id, brand_id))
  WITH CHECK (account_id = bb_account() AND bb_visible(tenant_id, brand_id));
""")
    op.execute(f"GRANT SELECT, INSERT, UPDATE ON agent_local_actions TO {APP};")
    # a local tool call is recorded with side_effect 'local_request' (the effect happens on the desktop, if at all)
    op.execute("""
ALTER TABLE agent_tool_executions DROP CONSTRAINT agent_tool_executions_side_effect_check;
ALTER TABLE agent_tool_executions ADD CONSTRAINT agent_tool_executions_side_effect_check
  CHECK (side_effect IN ('none','internal_draft','internal_proposal','external','local_request'));
ALTER TABLE agent_blocks DROP CONSTRAINT agent_blocks_kind_check;
ALTER TABLE agent_blocks ADD CONSTRAINT agent_blocks_kind_check
  CHECK (kind IN ('markdown','image_ref','file_ref','citation','tool_status','artifact_ref','proposal_ref','error',
                  'local_action'));
""")


def downgrade():
    raise NotImplementedError("forward-only migrations")
