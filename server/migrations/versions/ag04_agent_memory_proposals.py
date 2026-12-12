"""Phase 04 K4: brand memory (facts + immutable revision history), conversation summaries, digest-bound proposals.

* agent_memory_facts: brand-scoped (shared by brand role permissions, not chat visibility), FORCE RLS on the brand
  scope. Retrieval reads only status='approved' rows; a PostgreSQL full-text vector (simple configuration over the
  Persian-normalised text) is the retrieval baseline (no vector database, no embedding service).
* agent_memory_revisions: one immutable row per fact revision (who, what, status, provenance). Deletion redacts the
  value of the fact and of every revision in the deleting transaction (retrieval denied before the deletion is
  acknowledged); the content-free history stays.
* agent_summaries: owner-only, deterministic extractive summaries keyed by the exact covered message ids and their
  digest; checked at use and rebuilt when they no longer match, removed with their conversation.
* agent_proposals: owner-only; digest = SHA-256 of JCS {scope, tool, ops, expires_at}; single-use consumption in the
  same transaction as the change; applied result and an undo plan (internal revisions only) are recorded.
Forward-only.

Revision ID: ag04
Revises: ag03
"""
import os

from alembic import op

revision = "ag04"
down_revision = "ag03"
branch_labels = None
depends_on = None

APP = os.environ.get("BLUEBERRY_DB_APP_ROLE", "blueberry_app")


def upgrade():
    op.execute("""
CREATE TABLE agent_memory_facts (
  id            uuid PRIMARY KEY,
  tenant_id     uuid NOT NULL,
  workspace_id  uuid NOT NULL,
  brand_id      uuid NOT NULL,
  client_request_id uuid,
  revision      bigint NOT NULL DEFAULT 1 CHECK (revision >= 1),
  category      text NOT NULL CHECK (category ~ '^[a-z][a-z0-9_]{0,31}$'),
  value_text    text NOT NULL CHECK (length(value_text) <= 2000),
  value_structured jsonb,
  origin        text NOT NULL CHECK (origin IN ('user_stated','model_inferred','imported')),
  source        jsonb,                  -- RevisionRef or NULL
  source_kind   text,
  source_id     uuid,
  source_conversation_id uuid,
  status        text NOT NULL CHECK (status IN ('proposed','approved','disabled','deleted')),
  author_account_id uuid,
  approved_by   uuid,
  search_text   text NOT NULL DEFAULT '',
  search_tsv    tsvector GENERATED ALWAYS AS (to_tsvector('simple', search_text)) STORED,
  created_at    timestamptz NOT NULL,
  updated_at    timestamptz NOT NULL,
  deleted_at    timestamptz,
  UNIQUE (brand_id, client_request_id),
  FOREIGN KEY (tenant_id, workspace_id, brand_id) REFERENCES brands(tenant_id, workspace_id, brand_id) ON DELETE CASCADE,
  CHECK ((status = 'deleted') = (deleted_at IS NOT NULL)),
  CHECK (status <> 'approved' OR approved_by IS NOT NULL)
);
CREATE INDEX agent_memory_list ON agent_memory_facts (brand_id, status, updated_at DESC, id);
CREATE INDEX agent_memory_fts ON agent_memory_facts USING gin (search_tsv) WHERE status = 'approved';
CREATE INDEX agent_memory_source ON agent_memory_facts (source_conversation_id) WHERE source_conversation_id IS NOT NULL;

CREATE TABLE agent_memory_revisions (
  fact_id       uuid NOT NULL REFERENCES agent_memory_facts(id) ON DELETE CASCADE,
  revision      bigint NOT NULL,
  tenant_id     uuid NOT NULL,
  workspace_id  uuid NOT NULL,
  brand_id      uuid NOT NULL,
  category      text NOT NULL,
  value_text    text,                   -- NULL once redacted (deleted)
  value_structured jsonb,
  origin        text NOT NULL,
  source        jsonb,
  status        text NOT NULL,
  actor_account_id uuid,
  change        text NOT NULL CHECK (change IN ('create','correct','approve','disable','enable','status','delete',
                                                'source_deleted')),
  redacted      boolean NOT NULL DEFAULT false,
  created_at    timestamptz NOT NULL,
  PRIMARY KEY (fact_id, revision),
  FOREIGN KEY (tenant_id, workspace_id, brand_id) REFERENCES brands(tenant_id, workspace_id, brand_id) ON DELETE CASCADE
);

CREATE FUNCTION bb_memory_revision_guard() RETURNS trigger LANGUAGE plpgsql AS $$
BEGIN
  IF TG_OP = 'DELETE' THEN
    IF current_setting('app.purge', true) = 'on' THEN RETURN OLD; END IF;
    RAISE EXCEPTION 'memory revisions are immutable' USING ERRCODE = 'check_violation';
  END IF;
  -- only redaction is allowed: value removed, everything else unchanged
  IF NEW.redacted AND NEW.value_text IS NULL AND NEW.value_structured IS NULL AND
     (NEW.fact_id, NEW.revision, NEW.category, NEW.origin, NEW.status, NEW.change, NEW.created_at)
     IS NOT DISTINCT FROM (OLD.fact_id, OLD.revision, OLD.category, OLD.origin, OLD.status, OLD.change, OLD.created_at)
  THEN RETURN NEW; END IF;
  RAISE EXCEPTION 'memory revisions are immutable' USING ERRCODE = 'check_violation';
END $$;
CREATE TRIGGER agent_memory_revisions_guard BEFORE UPDATE OR DELETE ON agent_memory_revisions
  FOR EACH ROW EXECUTE FUNCTION bb_memory_revision_guard();

CREATE TABLE agent_summaries (
  id              uuid PRIMARY KEY,
  conversation_id uuid NOT NULL,
  up_to_message_id uuid NOT NULL,
  covered_ids     uuid[] NOT NULL,
  covered_digest  text NOT NULL,
  text            text NOT NULL,
  version         text NOT NULL,
  created_at      timestamptz NOT NULL,
  account_id uuid NOT NULL, tenant_id uuid NOT NULL, workspace_id uuid NOT NULL, brand_id uuid NOT NULL,
  UNIQUE (conversation_id, up_to_message_id, version),
  FOREIGN KEY (conversation_id, tenant_id, workspace_id, brand_id, account_id)
     REFERENCES agent_conversations (id, tenant_id, workspace_id, brand_id, account_id) ON DELETE CASCADE
);

CREATE TABLE agent_proposals (
  id              uuid PRIMARY KEY,
  run_id          uuid,
  conversation_id uuid NOT NULL,
  tool            text NOT NULL CHECK (tool ~ '^[a-z][a-z0-9_.]{0,63}$'),
  summary         text NOT NULL CHECK (length(summary) <= 2000),
  ops             jsonb NOT NULL,
  digest          text NOT NULL CHECK (digest ~ '^[0-9a-f]{64}$'),
  state           text NOT NULL CHECK (state IN ('pending','approved','rejected','expired','applied','stale','failed')),
  expires_at      timestamptz NOT NULL,
  created_at      timestamptz NOT NULL,
  decided_at      timestamptz,
  decided_by      uuid,
  applied_ops     integer[],
  applied_result  jsonb,
  undo_ops        jsonb,
  reverts_proposal_id uuid,
  account_id uuid NOT NULL, tenant_id uuid NOT NULL, workspace_id uuid NOT NULL, brand_id uuid NOT NULL,
  FOREIGN KEY (conversation_id, tenant_id, workspace_id, brand_id, account_id)
     REFERENCES agent_conversations (id, tenant_id, workspace_id, brand_id, account_id) ON DELETE CASCADE
);
CREATE INDEX agent_proposals_pending ON agent_proposals (expires_at) WHERE state = 'pending';
""")
    for t in ("agent_memory_facts", "agent_memory_revisions"):
        op.execute(f"""
ALTER TABLE {t} ENABLE ROW LEVEL SECURITY; ALTER TABLE {t} FORCE ROW LEVEL SECURITY;
CREATE POLICY {t}_scope ON {t} USING (bb_visible(tenant_id, brand_id)) WITH CHECK (bb_visible(tenant_id, brand_id));
GRANT SELECT, INSERT, UPDATE, DELETE ON {t} TO {APP};
""")
    for t in ("agent_summaries", "agent_proposals"):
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
