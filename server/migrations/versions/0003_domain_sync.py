"""F3 domain revisions, sync, revision evidence, purge markers, events, durable outbox and jobs.

Database-enforced scope defence:
  * every scoped table carries tenant_id/workspace_id/brand_id and FORCE ROW LEVEL SECURITY keyed on bb_visible();
  * composite foreign keys pin a row's (tenant, workspace[, brand]) to the workspace link and brand registry, and a
    revision's scope to its entity head, so a row cannot reference another tenant's or brand's scope;
  * triggers keep scope immutable (content_item_no_move / brand_no_move / asset_no_move server equivalents) and
    revision rows append-only (payload purge is the only permitted change, under app.purge).
Sequences: server_seq is allocated per workspace under the workspace row lock, and event seq per stream identity
under the stream row lock, so commit order equals sequence order and both are gap-free.

Revision ID: 0003
Revises: 0002
"""
import os

from alembic import op

revision = "0003"
down_revision = "0002"
branch_labels = None
depends_on = None

APP = os.environ.get("BLUEBERRY_DB_APP_ROLE", "blueberry_app")
NIL = "00000000-0000-0000-0000-000000000000"


def upgrade():
    op.execute(f"""
CREATE TABLE workspace_links (
  workspace_id   uuid PRIMARY KEY,
  tenant_id      uuid NOT NULL REFERENCES tenants(id) ON DELETE CASCADE,
  name           text NOT NULL,
  linked_by      uuid NOT NULL,
  linked_at      timestamptz NOT NULL,
  state          text NOT NULL CHECK (state IN ('linked','unlinked','deleted')),
  last_seq       bigint NOT NULL DEFAULT 0,
  purge_floor_seq bigint NOT NULL DEFAULT 0,
  UNIQUE (tenant_id, workspace_id)
);

CREATE TABLE brands (
  brand_id     uuid PRIMARY KEY,
  tenant_id    uuid NOT NULL,
  workspace_id uuid NOT NULL,
  created_at   timestamptz NOT NULL,
  UNIQUE (tenant_id, workspace_id, brand_id),
  FOREIGN KEY (tenant_id, workspace_id) REFERENCES workspace_links(tenant_id, workspace_id) ON DELETE CASCADE
);

CREATE TABLE entity_heads (
  kind          text NOT NULL CHECK (kind IN ('workspace','brand','brand_profile','content_item','plan','brief',
                                              'calendar_entry','document','asset','approval')),
  id            uuid NOT NULL,
  tenant_id     uuid NOT NULL,
  workspace_id  uuid NOT NULL,
  brand_id      uuid,
  scope_brand   uuid GENERATED ALWAYS AS (COALESCE(brand_id, '{NIL}'::uuid)) STORED,
  rev           bigint NOT NULL CHECK (rev >= 1),
  parent_rev    bigint,
  sha256        text NOT NULL CHECK (sha256 ~ '^[0-9a-f]{{64}}$'),
  created_at    timestamptz NOT NULL,
  updated_at    timestamptz NOT NULL,
  deleted_at    timestamptz,
  origin_device_id uuid,
  data          jsonb,
  server_seq    bigint NOT NULL,
  PRIMARY KEY (kind, id),
  UNIQUE (kind, id, tenant_id, workspace_id, scope_brand),
  FOREIGN KEY (tenant_id, workspace_id) REFERENCES workspace_links(tenant_id, workspace_id) ON DELETE CASCADE,
  FOREIGN KEY (tenant_id, workspace_id, brand_id) REFERENCES brands(tenant_id, workspace_id, brand_id) ON DELETE CASCADE,
  CHECK ((kind = 'workspace') = (brand_id IS NULL)),
  CHECK (kind <> 'workspace' OR id = workspace_id),
  CHECK (kind NOT IN ('brand','brand_profile') OR id = brand_id),
  CHECK ((deleted_at IS NULL) = (data IS NOT NULL)),
  CHECK ((rev = 1) = (parent_rev IS NULL))
);
CREATE INDEX entity_heads_changes ON entity_heads (workspace_id, server_seq);
CREATE INDEX entity_heads_list ON entity_heads (workspace_id, kind, id);

-- Revision rows: immutable. RevisionEvidence = every column except data (content-free), which survives payload purge.
CREATE TABLE entity_revisions (
  kind          text NOT NULL,
  id            uuid NOT NULL,
  rev           bigint NOT NULL CHECK (rev >= 1),
  tenant_id     uuid NOT NULL,
  workspace_id  uuid NOT NULL,
  brand_id      uuid,
  scope_brand   uuid GENERATED ALWAYS AS (COALESCE(brand_id, '{NIL}'::uuid)) STORED,
  parent_rev    bigint,
  sha256        text NOT NULL,
  deleted       boolean NOT NULL,
  origin_device_id uuid,
  origin_op_id  uuid,
  server_seq    bigint NOT NULL,
  created_at    timestamptz NOT NULL,
  data          jsonb,
  payload_purged boolean NOT NULL DEFAULT false,
  PRIMARY KEY (kind, id, rev),
  FOREIGN KEY (kind, id, tenant_id, workspace_id, scope_brand)
     REFERENCES entity_heads (kind, id, tenant_id, workspace_id, scope_brand) ON DELETE CASCADE DEFERRABLE INITIALLY DEFERRED,
  CHECK (NOT deleted OR data IS NULL),
  CHECK ((rev = 1) = (parent_rev IS NULL))
);

-- Content-free purge marker after a tombstone is purged; kept until account deletion (SPEC §4.5).
CREATE TABLE purge_markers (
  kind         text NOT NULL,
  id           uuid NOT NULL,
  tenant_id    uuid NOT NULL,
  workspace_id uuid NOT NULL,
  brand_id     uuid,
  final_rev    bigint NOT NULL,
  sha256       text NOT NULL,
  purged_at    timestamptz NOT NULL,
  PRIMARY KEY (kind, id),
  FOREIGN KEY (tenant_id, workspace_id) REFERENCES workspace_links(tenant_id, workspace_id) ON DELETE CASCADE
);

-- Derived retrieval data (search rows; future indexes/embeddings register here). Every deletion invalidates the
-- rows of the deleted subject in the same transaction (limits.v1.json retention_policy.derived_retrieval_data).
CREATE TABLE derived_index (
  subject_kind text NOT NULL,
  subject_id   uuid NOT NULL,
  tenant_id    uuid NOT NULL,
  workspace_id uuid,
  brand_id     uuid,
  source_rev   bigint,
  index_name   text NOT NULL,
  content      text NOT NULL,
  created_at   timestamptz NOT NULL,
  PRIMARY KEY (index_name, subject_kind, subject_id)
);

-- Event streams: scope:<ws> and scope:<ws>:<brand>, each with its own gap-free seq.
CREATE TABLE stream_heads (
  stream       text PRIMARY KEY,
  tenant_id    uuid NOT NULL,
  workspace_id uuid NOT NULL,
  brand_id     uuid,
  last_seq     bigint NOT NULL DEFAULT 0,
  first_retained_seq bigint NOT NULL DEFAULT 1,
  FOREIGN KEY (tenant_id, workspace_id) REFERENCES workspace_links(tenant_id, workspace_id) ON DELETE CASCADE
);

CREATE TABLE events (
  stream         text NOT NULL REFERENCES stream_heads(stream) ON DELETE CASCADE,
  seq            bigint NOT NULL CHECK (seq >= 1),
  tenant_id      uuid NOT NULL,
  event_brand_id uuid,
  type           text NOT NULL,
  created_at     timestamptz NOT NULL,
  data           jsonb NOT NULL,
  must_understand boolean NOT NULL DEFAULT false,
  PRIMARY KEY (stream, seq)
);
CREATE INDEX events_created ON events (created_at);

-- Durable outbox: written in the same transaction as the domain change; a relay publishes wake-ups (Redis) and job
-- dispatches (Celery) at least once. Content-free.
CREATE TABLE outbox (
  id           bigserial PRIMARY KEY,
  topic        text NOT NULL CHECK (topic IN ('stream.wake','job.dispatch')),
  payload      jsonb NOT NULL,
  created_at   timestamptz NOT NULL,
  published_at timestamptz,
  attempts     integer NOT NULL DEFAULT 0
);
CREATE INDEX outbox_pending ON outbox (id) WHERE published_at IS NULL;

CREATE TABLE jobs (
  id           uuid PRIMARY KEY,
  account_id   uuid NOT NULL,
  tenant_id    uuid,
  workspace_id uuid,
  brand_id     uuid,
  kind         text NOT NULL CHECK (kind ~ '^[a-z][a-z0-9_.]{{0,63}}$'),
  state        text NOT NULL CHECK (state IN ('queued','running','cancel_requested','succeeded','failed','cancelled','unknown')),
  progress     double precision CHECK (progress IS NULL OR (progress >= 0 AND progress <= 1)),
  stage        text,
  attempt      integer NOT NULL DEFAULT 1 CHECK (attempt >= 1),
  max_attempts integer NOT NULL DEFAULT 5,
  payload      jsonb NOT NULL DEFAULT '{{}}',
  result_ref   jsonb,
  error        jsonb,
  version      bigint NOT NULL DEFAULT 1 CHECK (version >= 1),
  lease_owner  text,
  lease_until  timestamptz,
  run_after    timestamptz NOT NULL,
  dedupe_key   text UNIQUE,
  created_at   timestamptz NOT NULL,
  updated_at   timestamptz NOT NULL,
  finished_at  timestamptz,
  -- Job.scope is a brand Scope or null (account-level, polled): a scoped job always names its brand.
  CHECK ((tenant_id IS NULL) = (workspace_id IS NULL) AND (tenant_id IS NULL) = (brand_id IS NULL)),
  FOREIGN KEY (tenant_id, workspace_id, brand_id) REFERENCES brands(tenant_id, workspace_id, brand_id) ON DELETE CASCADE
);
CREATE INDEX jobs_claim ON jobs (run_after) WHERE state IN ('queued','running','cancel_requested');
CREATE INDEX jobs_scope ON jobs (workspace_id, created_at);
CREATE INDEX jobs_account ON jobs (account_id, created_at);

-- ---------------------------------------------------------------- triggers
CREATE FUNCTION bb_scope_immutable() RETURNS trigger LANGUAGE plpgsql AS $$
BEGIN
  IF NEW.kind IS DISTINCT FROM OLD.kind OR NEW.id IS DISTINCT FROM OLD.id OR NEW.tenant_id IS DISTINCT FROM OLD.tenant_id
     OR NEW.workspace_id IS DISTINCT FROM OLD.workspace_id OR NEW.brand_id IS DISTINCT FROM OLD.brand_id THEN
    RAISE EXCEPTION 'entity scope is immutable' USING ERRCODE = 'check_violation';
  END IF;
  IF NEW.rev < OLD.rev THEN
    RAISE EXCEPTION 'entity rev cannot decrease' USING ERRCODE = 'check_violation';
  END IF;
  RETURN NEW;
END $$;
CREATE TRIGGER entity_heads_scope_immutable BEFORE UPDATE ON entity_heads FOR EACH ROW EXECUTE FUNCTION bb_scope_immutable();

CREATE FUNCTION bb_revision_append_only() RETURNS trigger LANGUAGE plpgsql AS $$
BEGIN
  IF current_setting('app.purge', true) = 'on' THEN
    IF TG_OP = 'DELETE' THEN RETURN OLD; END IF;
    IF NEW.data IS NULL AND NEW.payload_purged AND
       (NEW.kind, NEW.id, NEW.rev, NEW.tenant_id, NEW.workspace_id, NEW.sha256, NEW.deleted, NEW.server_seq)
       IS NOT DISTINCT FROM (OLD.kind, OLD.id, OLD.rev, OLD.tenant_id, OLD.workspace_id, OLD.sha256, OLD.deleted, OLD.server_seq)
    THEN RETURN NEW; END IF;
  END IF;
  RAISE EXCEPTION 'revision rows are immutable' USING ERRCODE = 'check_violation';
END $$;
CREATE TRIGGER entity_revisions_append_only BEFORE UPDATE OR DELETE ON entity_revisions
  FOR EACH ROW EXECUTE FUNCTION bb_revision_append_only();

CREATE FUNCTION bb_workspace_scope_immutable() RETURNS trigger LANGUAGE plpgsql AS $$
BEGIN
  IF NEW.tenant_id IS DISTINCT FROM OLD.tenant_id OR NEW.workspace_id IS DISTINCT FROM OLD.workspace_id THEN
    RAISE EXCEPTION 'workspace link tenant is immutable' USING ERRCODE = 'check_violation';
  END IF;
  RETURN NEW;
END $$;
CREATE TRIGGER workspace_links_immutable BEFORE UPDATE ON workspace_links FOR EACH ROW EXECUTE FUNCTION bb_workspace_scope_immutable();

-- ---------------------------------------------------------------- RLS
ALTER TABLE workspace_links ENABLE ROW LEVEL SECURITY; ALTER TABLE workspace_links FORCE ROW LEVEL SECURITY;
CREATE POLICY ws_read ON workspace_links FOR SELECT USING (bb_member_of(tenant_id));
CREATE POLICY ws_insert ON workspace_links FOR INSERT WITH CHECK (bb_visible(tenant_id, NULL) AND linked_by = bb_account());
CREATE POLICY ws_update ON workspace_links FOR UPDATE USING (bb_member_of(tenant_id)) WITH CHECK (bb_member_of(tenant_id));
CREATE POLICY ws_delete ON workspace_links FOR DELETE USING (bb_member_of(tenant_id));
""")
    for t in ("brands", "entity_heads", "entity_revisions", "purge_markers", "derived_index"):
        op.execute(f"""
ALTER TABLE {t} ENABLE ROW LEVEL SECURITY; ALTER TABLE {t} FORCE ROW LEVEL SECURITY;
CREATE POLICY {t}_scope ON {t} USING (bb_visible(tenant_id, brand_id)) WITH CHECK (bb_visible(tenant_id, brand_id));
""")
    op.execute("""
ALTER TABLE stream_heads ENABLE ROW LEVEL SECURITY; ALTER TABLE stream_heads FORCE ROW LEVEL SECURITY;
CREATE POLICY stream_heads_scope ON stream_heads USING (bb_visible(tenant_id, brand_id)) WITH CHECK (bb_visible(tenant_id, brand_id));
ALTER TABLE events ENABLE ROW LEVEL SECURITY; ALTER TABLE events FORCE ROW LEVEL SECURITY;
CREATE POLICY events_scope ON events USING (bb_visible(tenant_id, event_brand_id)) WITH CHECK (bb_visible(tenant_id, event_brand_id));
ALTER TABLE jobs ENABLE ROW LEVEL SECURITY; ALTER TABLE jobs FORCE ROW LEVEL SECURITY;
CREATE POLICY jobs_scope ON jobs
  USING ((tenant_id IS NULL AND account_id = bb_account()) OR (tenant_id IS NOT NULL AND bb_visible(tenant_id, brand_id)))
  WITH CHECK ((tenant_id IS NULL AND account_id = bb_account()) OR (tenant_id IS NOT NULL AND bb_visible(tenant_id, brand_id)));

-- Existence checks the contract requires across scopes (id_collision), answering only a boolean.
CREATE FUNCTION bb_workspace_linked_elsewhere(ws uuid, t uuid) RETURNS boolean
LANGUAGE sql STABLE SECURITY DEFINER SET search_path = public, pg_temp AS $$
  SELECT EXISTS (SELECT 1 FROM workspace_links WHERE workspace_id = ws AND tenant_id <> t)
$$;
CREATE FUNCTION bb_entity_exists_anywhere(k text, eid uuid) RETURNS boolean
LANGUAGE sql STABLE SECURITY DEFINER SET search_path = public, pg_temp AS $$
  SELECT EXISTS (SELECT 1 FROM entity_heads WHERE kind = k AND id = eid)
      OR EXISTS (SELECT 1 FROM purge_markers WHERE kind = k AND id = eid)
$$;


-- Atomic event append to every stream identity the event belongs to (SPEC §5.3), in the caller's transaction.
-- Workspace-level events (ev_brand NULL) go to scope:<ws> and every scope:<ws>:<brand>; a brand event goes to
-- scope:<ws> and scope:<ws>:<brand>. The stream_heads row lock serialises allocation: gap-free, commit-ordered seq.
CREATE FUNCTION bb_append_event(t uuid, ws uuid, ev_brand uuid, typ text, payload jsonb, mu boolean, at timestamptz)
RETURNS integer
LANGUAGE plpgsql SECURITY DEFINER SET search_path = public, pg_temp AS $$
DECLARE s record; n integer := 0; next_seq bigint;
BEGIN
  IF NOT bb_visible(t, ev_brand) THEN
    RAISE EXCEPTION 'event outside caller scope' USING ERRCODE = 'insufficient_privilege';
  END IF;
  INSERT INTO stream_heads (stream, tenant_id, workspace_id, brand_id) VALUES ('scope:' || ws, t, ws, NULL)
    ON CONFLICT (stream) DO NOTHING;
  INSERT INTO stream_heads (stream, tenant_id, workspace_id, brand_id)
    SELECT 'scope:' || ws || ':' || b.brand_id, t, ws, b.brand_id FROM brands b
     WHERE b.tenant_id = t AND b.workspace_id = ws AND (ev_brand IS NULL OR b.brand_id = ev_brand)
    ON CONFLICT (stream) DO NOTHING;
  FOR s IN SELECT stream FROM stream_heads
            WHERE tenant_id = t AND workspace_id = ws
              AND (brand_id IS NULL OR ev_brand IS NULL OR brand_id = ev_brand)
            ORDER BY stream FOR UPDATE
  LOOP
    UPDATE stream_heads SET last_seq = last_seq + 1 WHERE stream = s.stream RETURNING last_seq INTO next_seq;
    INSERT INTO events (stream, seq, tenant_id, event_brand_id, type, created_at, data, must_understand)
      VALUES (s.stream, next_seq, t, ev_brand, typ, at, payload, mu);
    n := n + 1;
  END LOOP;
  RETURN n;
END $$;

-- Worker lease claim across accounts (workers then act under the job's account with RLS).
CREATE FUNCTION bb_claim_job(worker text, lease_s integer, now_ts timestamptz)
RETURNS TABLE (job_id uuid, job_account uuid)
LANGUAGE plpgsql SECURITY DEFINER SET search_path = public, pg_temp AS $$
BEGIN
  RETURN QUERY
  WITH c AS (
    SELECT j.id FROM jobs j
     WHERE j.run_after <= now_ts
       AND (j.state = 'queued' OR (j.state IN ('running','cancel_requested') AND (j.lease_until IS NULL OR j.lease_until < now_ts)))
     ORDER BY j.run_after, j.created_at
     LIMIT 1 FOR UPDATE SKIP LOCKED)
  UPDATE jobs j SET lease_owner = worker, lease_until = now_ts + make_interval(secs => lease_s),
         attempt = CASE WHEN j.state = 'queued' THEN j.attempt ELSE j.attempt + 1 END,
         state = CASE WHEN j.state = 'queued' THEN 'running' ELSE j.state END,
         version = j.version + 1, updated_at = now_ts
    FROM c WHERE j.id = c.id
  RETURNING j.id, j.account_id;
END $$;

CREATE FUNCTION bb_job_account(jid uuid) RETURNS uuid
LANGUAGE sql STABLE SECURITY DEFINER SET search_path = public, pg_temp AS $$ SELECT account_id FROM jobs WHERE id = jid $$;
""")
    for t in ("workspace_links", "brands", "entity_heads", "purge_markers", "derived_index", "stream_heads", "events", "jobs"):
        op.execute(f"GRANT SELECT, INSERT, UPDATE, DELETE ON {t} TO {APP}")
    op.execute(f"GRANT SELECT, INSERT, UPDATE, DELETE ON entity_revisions TO {APP}")
    op.execute(f"GRANT SELECT, INSERT, UPDATE ON outbox TO {APP}")
    op.execute(f"GRANT USAGE ON SEQUENCE outbox_id_seq TO {APP}")
    op.execute(f"GRANT EXECUTE ON FUNCTION bb_workspace_linked_elsewhere(uuid, uuid), bb_entity_exists_anywhere(text, uuid), "
               f"bb_claim_job(text, integer, timestamptz), bb_job_account(uuid), "
               f"bb_append_event(uuid, uuid, uuid, text, jsonb, boolean, timestamptz) TO {APP}")


def downgrade():
    raise NotImplementedError("forward-only migrations")
