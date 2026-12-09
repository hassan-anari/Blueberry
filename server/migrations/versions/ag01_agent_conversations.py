"""Phase 04 K1: owner-bound conversations, branches, messages, ordered typed blocks and message attachments.

Revision identifiers of the Agent line use the distinct prefix `ag` so they never compete with the Phase 03
remediation migrations (0006+). At integration (PH04-K02) the Agent line was re-parented onto the accepted Phase 03
remediation head `0006` (phase03/backend @ 0bf324d), giving one linear chain 0001..0006, ag01..ag05 (see
docs/development/phase04/agents/K-AGENT-BACKEND/MIGRATIONS.md). Forward-only.

Isolation (defence in depth below the application check, SPEC §3):
  * every table carries tenant_id/workspace_id/brand_id with a composite FK to the brand registry;
  * every child carries its conversation's (scope, owner) and a composite FK to the conversation, so a message can
    never be attached to another owner's or another brand's conversation;
  * FORCE ROW LEVEL SECURITY: a row is visible only inside the actor's brand scope AND to its owner account
    (conversations are owner-only regardless of role);
  * scope and owner are immutable (trigger); a completed block is immutable (trigger).

Revision ID: ag01
Revises: 0006
"""
import os

from alembic import op

revision = "ag01"
down_revision = "0006"
branch_labels = None
depends_on = None

APP = os.environ.get("BLUEBERRY_DB_APP_ROLE", "blueberry_app")

TABLES = ("agent_conversations", "agent_branches", "agent_messages", "agent_blocks", "agent_message_attachments")


def upgrade():
    op.execute("""
CREATE TABLE agent_conversations (
  id               uuid PRIMARY KEY,
  account_id       uuid NOT NULL REFERENCES accounts(id) ON DELETE CASCADE,
  tenant_id        uuid NOT NULL,
  workspace_id     uuid NOT NULL,
  brand_id         uuid NOT NULL,
  client_request_id uuid NOT NULL,
  title            text NOT NULL CHECK (length(title) BETWEEN 1 AND 500),
  title_source     text NOT NULL CHECK (title_source IN ('user','auto','fallback')),
  content_id       uuid,
  active_branch_id uuid NOT NULL,
  revision         bigint NOT NULL DEFAULT 1 CHECK (revision >= 1),
  search_text      text NOT NULL DEFAULT '',
  created_at       timestamptz NOT NULL,
  updated_at       timestamptz NOT NULL,
  archived_at      timestamptz,
  deleted_at       timestamptz,
  UNIQUE (account_id, client_request_id),
  UNIQUE (id, tenant_id, workspace_id, brand_id, account_id),
  FOREIGN KEY (tenant_id, workspace_id, brand_id) REFERENCES brands(tenant_id, workspace_id, brand_id) ON DELETE CASCADE
);
CREATE INDEX agent_conversations_list ON agent_conversations (account_id, brand_id, updated_at DESC, id);

CREATE TABLE agent_branches (
  id               uuid PRIMARY KEY,
  conversation_id  uuid NOT NULL,
  account_id       uuid NOT NULL,
  tenant_id        uuid NOT NULL,
  workspace_id     uuid NOT NULL,
  brand_id         uuid NOT NULL,
  parent_branch_id uuid REFERENCES agent_branches(id) ON DELETE CASCADE,
  fork_parent_message_id uuid,           -- the message the branch forks after (NULL = forks at the root)
  head_message_id  uuid,                  -- last message on the branch path (NULL = empty branch)
  created_at       timestamptz NOT NULL,
  UNIQUE (id, conversation_id),
  FOREIGN KEY (conversation_id, tenant_id, workspace_id, brand_id, account_id)
     REFERENCES agent_conversations (id, tenant_id, workspace_id, brand_id, account_id) ON DELETE CASCADE
);
CREATE INDEX agent_branches_conv ON agent_branches (conversation_id, created_at);

CREATE TABLE agent_messages (
  id                uuid PRIMARY KEY,
  conversation_id   uuid NOT NULL,
  branch_id         uuid NOT NULL,
  parent_message_id uuid REFERENCES agent_messages(id) ON DELETE CASCADE,
  client_message_id uuid,
  account_id        uuid NOT NULL,
  tenant_id         uuid NOT NULL,
  workspace_id      uuid NOT NULL,
  brand_id          uuid NOT NULL,
  role              text NOT NULL CHECK (role IN ('user','assistant','system_notice')),
  revision          bigint NOT NULL DEFAULT 1 CHECK (revision >= 1),
  status            text NOT NULL CHECK (status IN ('pending','streaming','completed','partial','failed','cancelled')),
  depth             integer NOT NULL CHECK (depth >= 1),
  run_id            uuid,
  context           jsonb,                -- SendMessage.context (content RevisionRef, planning period), validated
  search_text       text NOT NULL DEFAULT '',
  created_at        timestamptz NOT NULL,
  updated_at        timestamptz NOT NULL,
  UNIQUE (conversation_id, client_message_id),
  UNIQUE (id, conversation_id),
  FOREIGN KEY (branch_id, conversation_id) REFERENCES agent_branches (id, conversation_id) ON DELETE CASCADE,
  FOREIGN KEY (conversation_id, tenant_id, workspace_id, brand_id, account_id)
     REFERENCES agent_conversations (id, tenant_id, workspace_id, brand_id, account_id) ON DELETE CASCADE
);
CREATE INDEX agent_messages_parent ON agent_messages (parent_message_id);
CREATE INDEX agent_messages_conv ON agent_messages (conversation_id, created_at);

CREATE TABLE agent_blocks (
  message_id    uuid NOT NULL,
  conversation_id uuid NOT NULL,
  block_id      uuid NOT NULL UNIQUE,
  ordinal       integer NOT NULL CHECK (ordinal BETWEEN 0 AND 999),
  kind          text NOT NULL CHECK (kind IN ('markdown','image_ref','file_ref','citation','tool_status','artifact_ref',
                                                 'proposal_ref','error')),
  state         text NOT NULL CHECK (state IN ('pending','streaming','complete','partial','error')),
  revision      bigint NOT NULL DEFAULT 1 CHECK (revision >= 1),
  required      boolean NOT NULL DEFAULT false,
  fallback_text text NOT NULL DEFAULT '' CHECK (length(fallback_text) <= 2000),
  payload       jsonb NOT NULL,
  sha256        text CHECK (sha256 IS NULL OR sha256 ~ '^[0-9a-f]{64}$'),
  account_id    uuid NOT NULL,
  tenant_id     uuid NOT NULL,
  workspace_id  uuid NOT NULL,
  brand_id      uuid NOT NULL,
  PRIMARY KEY (message_id, ordinal),
  FOREIGN KEY (message_id, conversation_id) REFERENCES agent_messages (id, conversation_id) ON DELETE CASCADE,
  FOREIGN KEY (conversation_id, tenant_id, workspace_id, brand_id, account_id)
     REFERENCES agent_conversations (id, tenant_id, workspace_id, brand_id, account_id) ON DELETE CASCADE
);

CREATE TABLE agent_message_attachments (
  message_id    uuid NOT NULL,
  conversation_id uuid NOT NULL,
  position      integer NOT NULL CHECK (position BETWEEN 0 AND 19),
  object_id     uuid NOT NULL,
  object_sha256 text NOT NULL CHECK (object_sha256 ~ '^[0-9a-f]{64}$'),
  consent_id    uuid NOT NULL,
  account_id    uuid NOT NULL,
  tenant_id     uuid NOT NULL,
  workspace_id  uuid NOT NULL,
  brand_id      uuid NOT NULL,
  PRIMARY KEY (message_id, position),
  UNIQUE (message_id, object_id),
  FOREIGN KEY (message_id, conversation_id) REFERENCES agent_messages (id, conversation_id) ON DELETE CASCADE,
  FOREIGN KEY (conversation_id, tenant_id, workspace_id, brand_id, account_id)
     REFERENCES agent_conversations (id, tenant_id, workspace_id, brand_id, account_id) ON DELETE CASCADE
);

-- Scope and owner never change (conversation bound to one brand for life, SPEC §6).
CREATE FUNCTION bb_agent_scope_immutable() RETURNS trigger LANGUAGE plpgsql AS $$
BEGIN
  IF NEW.account_id IS DISTINCT FROM OLD.account_id OR NEW.tenant_id IS DISTINCT FROM OLD.tenant_id
     OR NEW.workspace_id IS DISTINCT FROM OLD.workspace_id OR NEW.brand_id IS DISTINCT FROM OLD.brand_id THEN
    RAISE EXCEPTION 'agent scope and owner are immutable' USING ERRCODE = 'check_violation';
  END IF;
  RETURN NEW;
END $$;

-- A complete block is immutable; corrections create a new branch (SPEC §6). Purge (app.purge) may redact.
CREATE FUNCTION bb_agent_block_immutable() RETURNS trigger LANGUAGE plpgsql AS $$
BEGIN
  IF OLD.state = 'complete' AND current_setting('app.purge', true) IS DISTINCT FROM 'on' THEN
    RAISE EXCEPTION 'complete blocks are immutable' USING ERRCODE = 'check_violation';
  END IF;
  IF NEW.block_id IS DISTINCT FROM OLD.block_id OR NEW.kind IS DISTINCT FROM OLD.kind
     OR NEW.ordinal IS DISTINCT FROM OLD.ordinal OR NEW.message_id IS DISTINCT FROM OLD.message_id THEN
    RAISE EXCEPTION 'block identity is immutable' USING ERRCODE = 'check_violation';
  END IF;
  RETURN NEW;
END $$;
CREATE TRIGGER agent_blocks_immutable BEFORE UPDATE ON agent_blocks FOR EACH ROW EXECUTE FUNCTION bb_agent_block_immutable();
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
