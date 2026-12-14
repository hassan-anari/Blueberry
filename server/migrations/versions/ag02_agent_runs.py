"""Phase 04 K2: durable Agent runs, per-run event streams, steps, provider attempts and tool execution records.

* One generating run per branch: partial unique index over the generating states (agent.generating_runs_per_branch
  has ceiling 1). A concurrent second send loses with a unique violation, answered 409 active_run.
* Per-run event stream `run:<run_id>`: seq allocated under the run row lock (UPDATE agent_runs SET last_event_seq =
  last_event_seq + 1), so it is gap-free and commit-ordered. Events are immutable.
* Fencing: every worker write carries the run's current lease token (rotated on each claim); a stale worker that
  lost its lease cannot append events, change blocks or finish the run (WHERE lease_token = :token).
* Tool executions: unique (run_id, idempotency_key); an execution left `started` by a dead worker is never re-run
  blindly: recovery marks it `unknown` and the run `unknown` (reconciliation).
Owner-only FORCE RLS as in ag01. Forward-only.

Revision ID: ag02
Revises: ag01
"""
import os

from alembic import op

revision = "ag02"
down_revision = "ag01"
branch_labels = None
depends_on = None

APP = os.environ.get("BLUEBERRY_DB_APP_ROLE", "blueberry_app")
TABLES = ("agent_runs", "agent_run_events", "agent_steps", "agent_tool_executions", "agent_provider_attempts")


def upgrade():
    op.execute("""
CREATE TABLE agent_runs (
  id                uuid PRIMARY KEY,
  conversation_id   uuid NOT NULL,
  branch_id         uuid NOT NULL,
  input_message_id  uuid NOT NULL,
  output_message_id uuid,
  attempt_of        uuid REFERENCES agent_runs(id) ON DELETE SET NULL,
  account_id        uuid NOT NULL,
  tenant_id         uuid NOT NULL,
  workspace_id      uuid NOT NULL,
  brand_id          uuid NOT NULL,
  state             text NOT NULL CHECK (state IN ('queued','running','waiting_approval','cancel_requested','completed',
                                                   'failed','cancelled','unknown')),
  partial           boolean NOT NULL DEFAULT false,
  last_event_seq    bigint NOT NULL DEFAULT 0 CHECK (last_event_seq >= 0),
  agent_mode        text NOT NULL CHECK (agent_mode IN ('auto','answer_only','plan')),
  route_mode        text NOT NULL CHECK (route_mode IN ('fast','auto','advanced')),
  route_id          text,
  config_version    text,
  policy_version    text NOT NULL,
  job_id            uuid,
  lease_token       text,
  dispatch_count    integer NOT NULL DEFAULT 0,
  provider_attempts integer NOT NULL DEFAULT 0,
  tool_calls        integer NOT NULL DEFAULT 0,
  deadline_at       timestamptz NOT NULL,
  usage             jsonb,
  error             jsonb,
  context_refs      jsonb NOT NULL DEFAULT '[]',
  cancel_requested_at timestamptz,
  created_at        timestamptz NOT NULL,
  updated_at        timestamptz NOT NULL,
  finished_at       timestamptz,
  FOREIGN KEY (input_message_id, conversation_id) REFERENCES agent_messages (id, conversation_id) ON DELETE CASCADE,
  FOREIGN KEY (branch_id, conversation_id) REFERENCES agent_branches (id, conversation_id) ON DELETE CASCADE,
  FOREIGN KEY (conversation_id, tenant_id, workspace_id, brand_id, account_id)
     REFERENCES agent_conversations (id, tenant_id, workspace_id, brand_id, account_id) ON DELETE CASCADE,
  UNIQUE (id, conversation_id, account_id)
);
CREATE UNIQUE INDEX agent_runs_one_generating ON agent_runs (branch_id)
  WHERE state IN ('queued','running','waiting_approval','cancel_requested');
CREATE INDEX agent_runs_conv ON agent_runs (conversation_id, created_at);
CREATE INDEX agent_runs_recover ON agent_runs (state, updated_at) WHERE state IN ('queued','running','cancel_requested');

CREATE TABLE agent_run_events (
  run_id          uuid NOT NULL,
  seq             bigint NOT NULL CHECK (seq >= 1),
  conversation_id uuid NOT NULL,
  type            text NOT NULL,
  data            jsonb NOT NULL,
  must_understand boolean NOT NULL DEFAULT false,
  created_at      timestamptz NOT NULL,
  account_id      uuid NOT NULL,
  tenant_id       uuid NOT NULL,
  workspace_id    uuid NOT NULL,
  brand_id        uuid NOT NULL,
  PRIMARY KEY (run_id, seq),
  FOREIGN KEY (run_id, conversation_id, account_id) REFERENCES agent_runs (id, conversation_id, account_id) ON DELETE CASCADE
);
CREATE INDEX agent_run_events_created ON agent_run_events (created_at);

CREATE TABLE agent_steps (
  id          uuid PRIMARY KEY,
  run_id      uuid NOT NULL,
  conversation_id uuid NOT NULL,
  ordinal     integer NOT NULL,
  label       text NOT NULL CHECK (length(label) <= 2000),
  status      text NOT NULL CHECK (status IN ('pending','running','done','failed','skipped')),
  created_at  timestamptz NOT NULL,
  updated_at  timestamptz NOT NULL,
  account_id  uuid NOT NULL, tenant_id uuid NOT NULL, workspace_id uuid NOT NULL, brand_id uuid NOT NULL,
  UNIQUE (run_id, ordinal),
  FOREIGN KEY (run_id, conversation_id, account_id) REFERENCES agent_runs (id, conversation_id, account_id) ON DELETE CASCADE
);

CREATE TABLE agent_tool_executions (
  id              uuid PRIMARY KEY,              -- tool_call_id
  run_id          uuid NOT NULL,
  conversation_id uuid NOT NULL,
  tool            text NOT NULL CHECK (tool ~ '^[a-z][a-z0-9_.]{0,63}$'),
  idempotency_key text NOT NULL,
  args            jsonb,                         -- canonical validated arguments (NULL when rejected before validation)
  args_sha256     text NOT NULL CHECK (args_sha256 ~ '^[0-9a-f]{64}$'),
  side_effect     text NOT NULL CHECK (side_effect IN ('none','internal_draft','internal_proposal','external')),
  status          text NOT NULL CHECK (status IN ('started','succeeded','failed','rejected','unknown')),
  reason          text,
  outcome         jsonb,
  started_at      timestamptz NOT NULL,
  finished_at     timestamptz,
  account_id  uuid NOT NULL, tenant_id uuid NOT NULL, workspace_id uuid NOT NULL, brand_id uuid NOT NULL,
  UNIQUE (run_id, idempotency_key),
  FOREIGN KEY (run_id, conversation_id, account_id) REFERENCES agent_runs (id, conversation_id, account_id) ON DELETE CASCADE
);

CREATE TABLE agent_provider_attempts (
  id              uuid PRIMARY KEY,
  run_id          uuid NOT NULL,
  conversation_id uuid NOT NULL,
  attempt_no      integer NOT NULL CHECK (attempt_no >= 1),
  provider_id     text NOT NULL,
  model           text NOT NULL,
  route_id        text NOT NULL,
  config_version  text NOT NULL,
  upstream_provider text,
  state           text NOT NULL CHECK (state IN ('started','succeeded','failed','interrupted')),
  error_class     text,
  finish_reason   text,
  visible_output  boolean NOT NULL DEFAULT false,
  latency_ms      integer,
  ttft_ms         integer,
  input_tokens    integer, output_tokens integer,
  measured        boolean NOT NULL DEFAULT false,
  cost_micro_usd  bigint,
  cost_state      text NOT NULL DEFAULT 'unknown' CHECK (cost_state IN ('zero','measured','estimated','unknown')),
  started_at      timestamptz NOT NULL,
  finished_at     timestamptz,
  account_id  uuid NOT NULL, tenant_id uuid NOT NULL, workspace_id uuid NOT NULL, brand_id uuid NOT NULL,
  UNIQUE (run_id, attempt_no),
  FOREIGN KEY (run_id, conversation_id, account_id) REFERENCES agent_runs (id, conversation_id, account_id) ON DELETE CASCADE
);

CREATE FUNCTION bb_agent_event_append_only() RETURNS trigger LANGUAGE plpgsql AS $$
BEGIN
  IF TG_OP = 'DELETE' AND current_setting('app.purge', true) = 'on' THEN RETURN OLD; END IF;
  RAISE EXCEPTION 'run events are immutable' USING ERRCODE = 'check_violation';
END $$;
CREATE TRIGGER agent_run_events_append_only BEFORE UPDATE OR DELETE ON agent_run_events
  FOR EACH ROW EXECUTE FUNCTION bb_agent_event_append_only();
""")
    for t in TABLES:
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
