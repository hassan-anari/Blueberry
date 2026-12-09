"""PH03-E02 — migration 0005 on a POPULATED revision-0004 database (the author's CI exercised it only empty).

A dedicated database is migrated to 0004 by the real Alembic chain as the BYPASSRLS owner role, populated with
generated, representative rows shaped exactly as the 0004-era code wrote them (commit 7b33762: account-level
`workspace.delete` with payload {workspace_id, tenant_id}; account-level `account.export` / `account.purge`; brand-level
jobs), plus unrelated domain, event, outbox, object and identity rows. It is then upgraded to 0005 and checked for:
backfill/scope classification, preservation of every other column, untouched unrelated data, the new constraints and
trigger, the outbox DELETE grant, and authorization/pollability through the candidate's own job code under FORCE RLS
as the application role. No production data, no live deployment."""
from __future__ import annotations

import datetime as dt
import hashlib
import json
import os
import uuid

import pytest
from sqlalchemy import create_engine, text

from blueberry_server import db, jobs
from blueberry_server.identity import Actor
from blueberry_server.problems import ApiError

import bb_author_conftest as harness

jobs.load_handlers()
MIG_DB = os.environ.get("BB_TEST_MIG_DB", "blueberry_qa_mig")
pytestmark = pytest.mark.nodb          # does not use the shared per-test TRUNCATE fixture


def U():
    return str(uuid.uuid4())


T0 = dt.datetime(2026, 12, 1, 8, 0, tzinfo=dt.timezone.utc)
SHA = hashlib.sha256(b"x").hexdigest()


def _url(role: str) -> str:
    host, port = harness.PG_HOST, harness.PG_PORT
    return f"postgresql+psycopg://{role}:{role}_dev@{host}:{port}/{MIG_DB}"


def _alembic(rev: str):
    from alembic import command
    from alembic.config import Config
    cfg = Config(str(harness.SERVER_DIR / "alembic.ini"))
    cfg.set_main_option("script_location", str(harness.SERVER_DIR / "migrations"))
    cfg.attributes["url"] = _url("blueberry_owner")
    command.upgrade(cfg, rev)


@pytest.fixture(scope="module")
def world(database):
    adm = harness._admin_engine()
    with adm.connect() as c:
        c.execute(text(f'DROP DATABASE IF EXISTS "{MIG_DB}" WITH (FORCE)'))
        c.execute(text(f'CREATE DATABASE "{MIG_DB}" OWNER blueberry_owner'))
    adm.dispose()
    a2 = create_engine(harness.PG_ADMIN.rsplit("/", 1)[0] + f"/{MIG_DB}", isolation_level="AUTOCOMMIT", future=True)
    with a2.connect() as c:
        c.execute(text("ALTER SCHEMA public OWNER TO blueberry_owner"))
    a2.dispose()
    _alembic("0004")
    owner = create_engine(_url("blueberry_owner"), future=True)
    w = _populate(owner)
    w["before"] = _snapshot(owner)
    w["jobs_before"] = _jobs(owner)
    _alembic("0005")
    w["owner"] = owner
    yield w
    owner.dispose()


def _populate(eng) -> dict:
    w = {k: U() for k in ("A", "M", "C", "T1", "T2", "W1", "W2", "W3", "B1", "B2", "B3", "E1", "D1", "D2")}
    j = {k: U() for k in ("exp_ok", "exp_q", "purge_c", "brand_ok", "brand_q", "wsdel_deleted_ok", "wsdel_q",
                          "wsdel_cancelled", "wsdel_other_tenant", "wsdel_mismatch", "wsdel_nolink")}
    w["J"] = j
    ins = lambda c, sql, **p: c.execute(text(sql), p)
    with eng.begin() as c:
        for a, email in (("A", "a@example.test"), ("M", "m@example.test"), ("C", "c@example.test")):
            ins(c, """INSERT INTO accounts (id, email, password_hash, display_name, locale, status, created_at,
                      password_changed_at) VALUES (:i, :e, 'argon2-placeholder', :d, 'fa', 'active', :t, :t)""",
                i=w[a], e=email, d=a, t=T0)
            ins(c, """INSERT INTO devices (account_id, id, name, platform, app_version, created_at)
                      VALUES (:a, :d, 'PC', 'windows', '0.3.0', :t)""", a=w[a], d=w["D1"], t=T0)
        for t, a in (("T1", "A"), ("T2", "C")):
            ins(c, "INSERT INTO tenants (id, kind, name, created_at) VALUES (:i, 'personal', :n, :t)", i=w[t], n=t, t=T0)
            ins(c, "INSERT INTO memberships (tenant_id, account_id, role, created_at) VALUES (:t, :a, 'owner', :at)",
                t=w[t], a=w[a], at=T0)
        # M: brand-restricted editor of T1 (team membership set up as the owner role, as the author's tests do)
        ins(c, """INSERT INTO memberships (tenant_id, account_id, role, brand_ids, created_at)
                  VALUES (:t, :a, 'editor', ARRAY[CAST(:b AS uuid)], :at)""", t=w["T1"], a=w["M"], b=w["B1"], at=T0)
        for ws, t, a, state in (("W1", "T1", "A", "linked"), ("W2", "T1", "A", "deleted"), ("W3", "T2", "C", "linked")):
            ins(c, """INSERT INTO workspace_links (workspace_id, tenant_id, name, linked_by, linked_at, state, last_seq)
                      VALUES (:w, :t, :n, :a, :at, :s, 2)""", w=w[ws], t=w[t], n=ws, a=w[a], at=T0, s=state)
        for b, ws, t in (("B1", "W1", "T1"), ("B2", "W1", "T1"), ("B3", "W3", "T2")):
            ins(c, "INSERT INTO brands (brand_id, tenant_id, workspace_id, created_at) VALUES (:b, :t, :w, :at)",
                b=w[b], t=w[t], w=w[ws], at=T0)
        data = {"title": "historic", "stage": "draft", "tags": []}
        ins(c, """INSERT INTO entity_heads (kind, id, tenant_id, workspace_id, brand_id, rev, sha256, created_at, updated_at,
                  data, server_seq) VALUES ('content_item', :i, :t, :w, :b, 1, :s, :at, :at, CAST(:d AS jsonb), 2)""",
            i=w["E1"], t=w["T1"], w=w["W1"], b=w["B1"], s=SHA, at=T0, d=json.dumps(data))
        ins(c, """INSERT INTO entity_revisions (kind, id, rev, tenant_id, workspace_id, brand_id, sha256, deleted,
                  server_seq, created_at, data) VALUES ('content_item', :i, 1, :t, :w, :b, :s, false, 2, :at, CAST(:d AS jsonb))""",
            i=w["E1"], t=w["T1"], w=w["W1"], b=w["B1"], s=SHA, at=T0, d=json.dumps(data))
        for s_, b in ((f"scope:{w['W1']}", None), (f"scope:{w['W1']}:{w['B1']}", w["B1"])):
            ins(c, "INSERT INTO stream_heads (stream, tenant_id, workspace_id, brand_id, last_seq) VALUES (:s, :t, :w, :b, 1)",
                s=s_, t=w["T1"], w=w["W1"], b=b)
            ins(c, """INSERT INTO events (stream, seq, tenant_id, event_brand_id, type, created_at, data)
                      VALUES (:s, 1, :t, :b, 'sync.changed', :at, CAST(:d AS jsonb))""",
                s=s_, t=w["T1"], b=w["B1"], at=T0, d=json.dumps({"workspace_id": w["W1"], "brand_id": w["B1"], "server_seq": 2}))
        ins(c, """INSERT INTO objects (id, account_id, tenant_id, workspace_id, brand_id, purpose, state, display_name, mime,
                  size, sha256, storage_key, created_at, verified_at) VALUES (:i, :a, :t, :w, :b, 'attachment', 'ready',
                  'brief.pdf', 'application/pdf', 1, :s, :k, :at, :at)""",
            i=U(), a=w["A"], t=w["T1"], w=w["W1"], b=w["B1"], s=SHA, k=f"t/{w['T1']}/w/{w['W1']}/b/{w['B1']}/o/x", at=T0)
        ins(c, """INSERT INTO outbox (topic, payload, created_at, published_at, attempts)
                  VALUES ('job.dispatch', CAST(:p AS jsonb), :at, :at, 1)""", p=json.dumps({"job_id": j["exp_ok"]}),
            at=T0 - dt.timedelta(days=3))

        def job(key, acct, kind, state, payload, tenant=None, ws=None, brand=None, result=None, finished=False, ver=1):
            ins(c, """INSERT INTO jobs (id, account_id, tenant_id, workspace_id, brand_id, kind, state, payload, result_ref,
                      version, run_after, dedupe_key, created_at, updated_at, finished_at, attempt)
                      VALUES (:i, :a, :t, :w, :b, :k, :s, CAST(:p AS jsonb), CAST(:r AS jsonb), :v, :at, :dk, :at, :at, :f, 1)""",
                i=j[key], a=w[acct], t=tenant and w[tenant], w=ws and w[ws], b=brand and w[brand], k=kind, s=state,
                p=json.dumps(payload), r=json.dumps(result) if result else None, v=ver, at=T0, dk=f"{kind}:{key}",
                f=T0 + dt.timedelta(minutes=1) if finished else None)

        wsdel = lambda ws, t: {"workspace_id": w[ws], "tenant_id": w[t]}
        job("exp_ok", "A", "account.export", "succeeded", {}, result={"kind": "account_export", "id": j["exp_ok"],
                                                                        "rev": 1, "sha256": SHA}, finished=True, ver=4)
        job("exp_q", "A", "account.export", "queued", {})
        job("purge_c", "A", "account.purge", "cancelled", {"deletion_id": U()}, finished=True, ver=2)
        job("brand_ok", "A", "object.verify", "succeeded", {"object_id": U()}, "T1", "W1", "B1", finished=True, ver=3)
        job("brand_q", "A", "test.sleep", "queued", {"steps": 1, "step_s": 0.01}, "T1", "W1", "B2")
        job("wsdel_deleted_ok", "A", "workspace.delete", "succeeded", wsdel("W2", "T1"), finished=True, ver=4)
        job("wsdel_q", "A", "workspace.delete", "queued", wsdel("W1", "T1"))
        job("wsdel_cancelled", "A", "workspace.delete", "cancelled", wsdel("W1", "T1"), finished=True, ver=2)
        job("wsdel_other_tenant", "C", "workspace.delete", "succeeded", wsdel("W3", "T2"), finished=True, ver=4)
        job("wsdel_mismatch", "A", "workspace.delete", "failed", wsdel("W3", "T1"), finished=True, ver=6)   # corrupt pair
        job("wsdel_nolink", "A", "workspace.delete", "succeeded", {"workspace_id": U(), "tenant_id": w["T1"]},
            finished=True, ver=4)
    return w


UNRELATED = ["accounts", "devices", "tenants", "memberships", "workspace_links", "brands", "entity_heads",
             "entity_revisions", "stream_heads", "events", "objects", "outbox", "idempotency_records", "audit_log"]


def _snapshot(eng) -> dict:
    with eng.begin() as c:
        return {t: c.execute(text(f"SELECT md5(coalesce(string_agg(x::text, '|' ORDER BY x::text), '')) FROM {t} x"))
                .scalar() for t in UNRELATED}


def _jobs(eng) -> dict:
    with eng.begin() as c:
        return {str(r["id"]): dict(r) for r in c.execute(text("SELECT * FROM jobs")).mappings()}


# ------------------------------------------------------------------ checks

def test_head_is_0005_and_unrelated_data_is_untouched(world):
    with world["owner"].begin() as c:
        assert c.execute(text("SELECT version_num FROM alembic_version")).scalar() == "0005"
        assert c.execute(text("SELECT rolbypassrls FROM pg_roles WHERE rolname = current_user")).scalar() is True
    assert _snapshot(world["owner"]) == world["before"]


def test_backfill_and_scope_classification(world):
    w, J = world, world["J"]
    after = _jobs(w["owner"])
    before = w["jobs_before"]
    assert set(after) == set(before)                                      # nothing lost, nothing added
    expect = {  # job -> (tenant, workspace, brand) after 0005
        "exp_ok": (None, None, None), "exp_q": (None, None, None), "purge_c": (None, None, None),
        "brand_ok": ("T1", "W1", "B1"), "brand_q": ("T1", "W1", "B2"),
        "wsdel_deleted_ok": ("T1", "W2", None), "wsdel_q": ("T1", "W1", None), "wsdel_cancelled": ("T1", "W1", None),
        "wsdel_other_tenant": ("T2", "W3", None),
        "wsdel_mismatch": (None, None, None),      # payload tenant does not own the workspace: left account-level
        "wsdel_nolink": (None, None, None),        # no link row: left account-level (still owner-pollable)
    }
    for k, (t, ws, b) in expect.items():
        row = after[J[k]]
        got = tuple(str(row[c]) if row[c] else None for c in ("tenant_id", "workspace_id", "brand_id"))
        assert got == (t and w[t], ws and w[ws], b and w[b]), k
        assert jobs.scope_level(row) == ("account" if t is None else "workspace" if b is None else "brand"), k
        for col in before[J[k]]:
            if col not in ("tenant_id", "workspace_id"):
                assert row[col] == before[J[k]][col], (k, col)            # state/version/result/times preserved


def test_constraints_trigger_and_grants_exist(world):
    with world["owner"].begin() as c:
        cons = {r[0]: r[1] for r in c.execute(text(
            "SELECT conname, pg_get_constraintdef(oid) FROM pg_constraint WHERE conrelid='jobs'::regclass"))}
        assert "jobs_scope_level" in cons and "jobs_workspace_fk" in cons
        assert not any("(tenant_id IS NULL) = (brand_id IS NULL)" in d for d in cons.values())   # old rule dropped
        assert c.execute(text("SELECT count(*) FROM pg_trigger WHERE tgname='jobs_scope_immutable'")).scalar() == 1
        assert c.execute(text("SELECT has_table_privilege('blueberry_app', 'outbox', 'DELETE')")).scalar() is True
    app = create_engine(_url("blueberry_app"), future=True)
    try:
        with app.begin() as c:
            c.execute(text("SELECT set_config('app.account_id', '', true)"))
            assert c.execute(text("DELETE FROM outbox WHERE published_at < now() - interval '1 day'")).rowcount == 1
    finally:
        app.dispose()


@pytest.fixture
def on_mig_db(world, monkeypatch):
    """Points the candidate's own data access at the migrated database as the APPLICATION role (FORCE RLS)."""
    # VALIDATION COPY (PH03-F02): the current application code requires the current schema head (0006: purge queue,
    # bounded claim, result_internal). The 0004 -> 0005 checks above ran on the 0005 schema exactly as in the original;
    # tests that execute the application are run after the forward-only upgrade to head (0005 -> 0006).
    _alembic("head")
    eng = create_engine(_url("blueberry_app"), future=True)
    monkeypatch.setattr(db, "engine", lambda: eng)
    yield world
    eng.dispose()


def _actor(w, who):
    from blueberry_server.identity import load_memberships
    return Actor(w[who], U(), w["D1"], "active", load_memberships(w[who]))


def test_authorization_and_pollability_after_upgrade(on_mig_db):
    w, J = on_mig_db, on_mig_db["J"]
    A, M, C = _actor(w, "A"), _actor(w, "M"), _actor(w, "C")
    # owner: every own job readable, levels on the wire, 1.0 `scope` never fabricates a brand
    for k in J:
        if k == "wsdel_other_tenant":
            continue
        body = jobs.get(A, J[k])
        if body["scope_level"] != "brand":
            assert body["scope"] is None
    assert jobs.get(A, J["wsdel_deleted_ok"])["workspace_id"] == w["W2"]          # deleted workspace: still pollable
    # restricted member of T1 (brand B1): sees the re-homed workspace jobs and B1's job, never B2's or account jobs
    assert jobs.get(M, J["wsdel_deleted_ok"])["scope_level"] == "workspace"
    assert jobs.get(M, J["brand_ok"])["scope_level"] == "brand"
    for k in ("brand_q", "exp_ok", "purge_c", "wsdel_other_tenant", "wsdel_mismatch", "wsdel_nolink"):
        with pytest.raises(ApiError) as e:
            jobs.get(M, J[k])
        assert e.value.code == "not_found", k
    listed = {j["id"] for j in jobs.list_(M, w["W1"], None, None, 50)["items"]}
    assert listed == {J["wsdel_q"], J["wsdel_cancelled"], J["brand_ok"]}
    # the other tenant sees only its own re-homed job
    assert jobs.get(C, J["wsdel_other_tenant"])["scope_level"] == "workspace"
    with pytest.raises(ApiError):
        jobs.get(C, J["wsdel_deleted_ok"])
    # account listing of A: only account-level rows (incl. the two left account-level)
    acct = {j["id"] for j in jobs.list_(A, None, None, None, 50)["items"]}
    assert acct == {J["exp_ok"], J["exp_q"], J["purge_c"], J["wsdel_mismatch"], J["wsdel_nolink"]}


def test_historic_queued_workspace_delete_runs_after_upgrade(on_mig_db, owner_engine):
    """The re-homed queued workspace.delete executes under the new code. Observation QA-O2: it purges the workspace's
    other jobs, including the re-homed historical `wsdel_cancelled` row that stayed pollable before 0005."""
    w, J = on_mig_db, on_mig_db["J"]
    with w["owner"].begin() as c:     # only the target is due (keep the test independent of other handlers)
        c.execute(text("UPDATE jobs SET run_after = now() + interval '1 day' WHERE state='queued' AND id <> :i"),
                  {"i": J["wsdel_q"]})
    assert jobs.run_once("mig-worker") == J["wsdel_q"]
    A = _actor(w, "A")
    done = jobs.get(A, J["wsdel_q"])
    assert (done["state"], done["scope_level"]) == ("succeeded", "workspace")
    with w["owner"].begin() as c:
        assert c.execute(text("SELECT state FROM workspace_links WHERE workspace_id=:w"), {"w": w["W1"]}).scalar() == "deleted"
        left = {str(r[0]) for r in c.execute(text("SELECT id FROM jobs WHERE workspace_id=:w"), {"w": w["W1"]})}
        assert c.execute(text("SELECT count(*) FROM events WHERE data->'job'->>'id' = :j"), {"j": J["wsdel_q"]}).scalar() == 0
    # VALIDATION COPY (PH03-F02, QA-O2 remediation approved by the owner): the original recorded that the historical
    # `wsdel_cancelled` row was purged. The remediation keeps content-free workspace.delete records pollable; brand jobs
    # are still removed. Original assertions: `left == {wsdel_q}` and `jobs.get(A, wsdel_cancelled)` raises.
    assert left == {J["wsdel_q"], J["wsdel_cancelled"]}
    assert J["brand_ok"] not in left and J["brand_q"] not in left
    assert jobs.get(A, J["wsdel_cancelled"])["state"] == "cancelled"
