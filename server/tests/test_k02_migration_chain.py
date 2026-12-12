"""PH04-K02 — one linear migration chain 0001..0006 -> ag01..ag05, verified from populated Phase 03 schemas.

The populated data is produced by the real application through the live API (accounts, devices, sessions, tenants,
memberships including a brand-restricted member, workspaces, brands, entity revisions, events, outbox rows, objects
with stored bytes, export / brand / workspace / account-level jobs in several states, idempotency records, audit rows,
a deleted workspace with its deletion log and storage-purge queue row). It is copied into a dedicated database migrated
to exactly 0005 or 0006 (only the columns that schema has), then that database is upgraded to head (ag05) by the
owner role. Checks: head and single chain; every pre-existing row byte-identical (md5 of the row over the source
schema's columns); jobs, idempotency records and objects preserved; tenant isolation under FORCE RLS for the
application role (Phase 03 tables and the new Agent tables); Phase 03 remediation objects present; and the application
itself (pointed at the upgraded database as the application role) still reads the jobs and runs a queued job."""
from __future__ import annotations

import hashlib

import pytest
from sqlalchemy import create_engine, text

from blueberry_server import db, jobs
from blueberry_server.identity import Actor, load_memberships
from conftest import PG_ADMIN, PG_HOST, PG_PORT, SERVER_DIR, _admin_engine
from helpers import NOW, content, new_id, op_create

jobs.load_handlers()
pytestmark = pytest.mark.usefixtures("s3")


def _url(dbname, role):
    return f"postgresql+psycopg://{role}:{role}_dev@{PG_HOST}:{PG_PORT}/{dbname}"


def _alembic(dbname, rev):
    from alembic import command
    from alembic.config import Config
    cfg = Config(str(SERVER_DIR / "alembic.ini"))
    cfg.set_main_option("script_location", str(SERVER_DIR / "migrations"))
    cfg.attributes["url"] = _url(dbname, "blueberry_owner")
    command.upgrade(cfg, rev)


def _fresh(dbname):
    adm = _admin_engine()
    with adm.connect() as c:
        c.execute(text(f'DROP DATABASE IF EXISTS "{dbname}" WITH (FORCE)'))
        c.execute(text(f'CREATE DATABASE "{dbname}" OWNER blueberry_owner'))
    adm.dispose()
    su = create_engine(PG_ADMIN.rsplit("/", 1)[0] + f"/{dbname}", isolation_level="AUTOCOMMIT", future=True)
    with su.connect() as c:
        c.execute(text("ALTER SCHEMA public OWNER TO blueberry_owner"))
    return su


def _drop(dbname):
    adm = _admin_engine()
    with adm.connect() as c:
        c.execute(text(f'DROP DATABASE IF EXISTS "{dbname}" WITH (FORCE)'))
    adm.dispose()


def _columns(conn, table):
    return [r[0] for r in conn.execute(text(
        "SELECT column_name FROM information_schema.columns WHERE table_schema='public' AND table_name=:t "
        "ORDER BY ordinal_position"), {"t": table})]


def _tables(conn):
    return [r[0] for r in conn.execute(text(
        "SELECT table_name FROM information_schema.tables WHERE table_schema='public' AND table_type='BASE TABLE' "
        "AND table_name <> 'alembic_version' ORDER BY 1"))]


def _snapshot(conn, tables, cols):
    out = {}
    for t in tables:
        cl = ", ".join(f'"{c}"' for c in cols[t])
        out[t] = sorted(r[0] for r in conn.execute(text(f"SELECT md5(ROW({cl})::text) FROM {t}")))
    return out


@pytest.fixture
def populated(api, http, owner_engine):
    """Real data written by the live application into the main (ag05) test database."""
    import httpx
    a, b = api.user(), api.user()
    ws, (b1, b2) = api.setup_workspace(a, brands=2)
    rm = api.user()
    api.add_member(a.tenant_id, rm, "editor", [b1])                       # brand-restricted member
    wsb, (bb,) = api.setup_workspace(b)
    for who, w, br in ((a, ws, b1), (a, ws, b2), (b, wsb, bb)):
        eid = new_id()
        r = api.push(who, w, br, [op_create("content_item", eid, content())])
        assert r.status_code == 200 and r.json()["results"][0]["status"] == "accepted", r.text
        body = b"%PDF-1.7\n" + eid.encode()
        sha = hashlib.sha256(body).hexdigest()
        it = http.post("/objects/upload-intents", headers=who.hk(), json={
            "scope": {"workspace_id": w, "brand_id": br}, "purpose": "attachment", "display_name": "a.pdf",
            "mime": "application/pdf", "size": len(body), "sha256": sha,
            "consent": {"consent_id": new_id(), "granted_at": NOW, "purpose": "attachment", "asset_sha256": sha}}).json()
        assert httpx.put(it["upload"]["url"], content=body, headers=it["upload"]["headers"],
                         verify=__import__("os").environ.get("BLUEBERRY_S3_CA_BUNDLE") or True).status_code == 200
        http.post(f"/objects/{it['object']['id']}/complete", json={"sha256": sha, "size": len(body)}, headers=who.hk())
    exp = http.post("/account/export", headers=a.hk()).json()["id"]
    ws_del, _ = api.setup_workspace(a)
    deljob = http.delete(f"/workspaces/{ws_del}", headers=a.hk()).json()["id"]
    jobs.run_until_idle(20)
    with db.scoped(a.account_id) as conn:                     # queued jobs left for the upgraded DB to run
        queued_ws = str(jobs.create(conn, a.account_id, "test.sleep", tenant_id=a.tenant_id, workspace_id=ws,
                                    payload={"steps": 1, "step_s": 0.01})["id"])
        queued_brand = str(jobs.create(conn, a.account_id, "test.sleep", tenant_id=a.tenant_id, workspace_id=ws,
                                       brand_id=b2, payload={"steps": 1, "step_s": 0.01})["id"])
    with db.scoped(b.account_id) as conn:
        b_acct_job = str(jobs.create(conn, b.account_id, "test.sleep", payload={"steps": 1, "step_s": 0.01})["id"])
    return {"a": a, "b": b, "rm": rm, "ws": ws, "b1": b1, "b2": b2, "wsb": wsb, "exp": exp, "deljob": deljob,
            "queued_ws": queued_ws, "queued_brand": queued_brand, "b_acct_job": b_acct_job}


def _copy_phase03_rows(src_owner, target_su, target_owner):
    """Copies every Phase 03 table's rows (target schema's columns only) with triggers/FKs deferred by replica mode."""
    with target_owner.connect() as t:
        tables = [x for x in _tables(t)]
        cols = {x: _columns(t, x) for x in tables}
        generated = {(r[0], r[1]) for r in t.execute(text(
            "SELECT table_name, column_name FROM information_schema.columns WHERE table_schema='public' "
            "AND is_generated = 'ALWAYS'"))}
    with src_owner.connect() as s, target_su.connect() as t:
        t.execute(text("SET session_replication_role = replica"))
        for tb in tables:
            ins = [c for c in cols[tb] if (tb, c) not in generated]
            cl = ", ".join(f'"{c}"' for c in ins)
            if t.execute(text(f"SELECT EXISTS (SELECT 1 FROM {tb})")).scalar():
                continue                                   # seeded by the migrations themselves (bb_schema_info)
            rows = s.execute(text(f"SELECT {cl} FROM {tb}")).all()
            if not rows:
                continue
            t.execute(text(f"INSERT INTO {tb} ({cl}) OVERRIDING SYSTEM VALUE SELECT {cl} FROM json_populate_recordset(NULL::{tb}, :j)"),
                      {"j": __import__("json").dumps([dict(zip(ins, r)) for r in rows], default=str)})
        for (seq, tb, col) in t.execute(text("""SELECT pg_get_serial_sequence(table_name, column_name), table_name, column_name
                                                FROM information_schema.columns WHERE table_schema='public'
                                                AND column_default LIKE 'nextval%'""")).all():
            t.execute(text(f"SELECT setval('{seq}', COALESCE((SELECT max({col}) FROM {tb}), 0) + 1, false)"))
    return tables, cols


@pytest.mark.parametrize("source", ["0005", "0006"])
def test_populated_phase03_schema_upgrades_to_single_head(populated, owner_engine, monkeypatch, source):
    P = populated
    name = f"blueberry_k02_{source}"
    su = _fresh(name)
    try:
        _alembic(name, source)
        own = create_engine(_url(name, "blueberry_owner"), future=True)
        tables, cols = _copy_phase03_rows(owner_engine, su, own)
        with own.connect() as c:
            before = _snapshot(c, tables, cols)
            counts = {t: len(v) for t, v in before.items()}
        assert counts["jobs"] >= 5 and counts["idempotency_records"] >= 5 and counts["objects"] >= 3
        assert counts["accounts"] >= 3 and counts["memberships"] >= 3 and counts["events"] > 0

        _alembic(name, "head")

        with own.connect() as c:
            assert c.execute(text("SELECT version_num FROM alembic_version")).scalar() == "mg01"   # PH04-AB-INT02 merge
            assert c.execute(text("SELECT count(*) FROM alembic_version")).scalar() == 1      # one head
            after = _snapshot(c, tables, cols)
            assert after == before                     # every pre-existing row byte-identical (source columns)
            # Phase 03 remediation objects present after the combined chain
            assert c.execute(text("SELECT to_regclass('storage_purge_queue') IS NOT NULL")).scalar()
            assert c.execute(text("SELECT count(*) FROM pg_proc WHERE proname IN "
                                  "('bb_claim_job','bb_exhausted_jobs','bb_purge_tenants')")).scalar() == 3
            assert "result_internal" in _columns(c, "jobs")
            new_tables = set(_tables(c)) - set(tables)
            # PH04-AB-INT02: the Content Domain line (0007) adds revision_provenance on the way to the merged head
            expected_p03 = ({"storage_purge_queue"} if source == "0005" else set()) | {"revision_provenance"}
            assert expected_p03 <= new_tables
            assert all(t.startswith("agent_") for t in new_tables - expected_p03), new_tables
            forced = {r[0]: (r[1], r[2]) for r in c.execute(text(
                "SELECT relname, relrowsecurity, relforcerowsecurity FROM pg_class WHERE relname = ANY(:t)"),
                {"t": list(new_tables)})}
            unforced = [t for t, (en, fo) in forced.items() if not (en and fo)]
        own.dispose()
        # FORCE RLS on every new table except the documented content-free exceptions: the operator kill-switch table
        # (app role read-only, K3) and the remediation's storage purge queue (QA delta observation D-O1)
        assert set(unforced) <= {"agent_provider_controls", "storage_purge_queue"}, unforced

        app = create_engine(_url(name, "blueberry_app"), future=True)
        try:
            def seen(acct, sql, **kw):
                with app.begin() as c:
                    c.execute(text("SELECT set_config('app.account_id', :a, true)"), {"a": acct})
                    return {str(r[0]) for r in c.execute(text(sql), kw)}
            a, b, rm = P["a"].account_id, P["b"].account_id, P["rm"].account_id
            a_jobs = seen(a, "SELECT id FROM jobs")
            b_jobs = seen(b, "SELECT id FROM jobs")
            assert P["exp"] in a_jobs and P["queued_brand"] in a_jobs and P["b_acct_job"] in b_jobs
            assert not (a_jobs & b_jobs)                                      # tenant isolation preserved
            assert seen(a, "SELECT account_id FROM idempotency_records") == {a}
            assert seen(b, "SELECT account_id FROM idempotency_records") == {b}
            assert seen(a, "SELECT DISTINCT tenant_id FROM objects") == {P["a"].tenant_id}
            assert seen(b, "SELECT DISTINCT tenant_id FROM objects") == {P["b"].tenant_id}
            rm_jobs = seen(rm, "SELECT id FROM jobs")
            assert P["queued_ws"] in rm_jobs and P["queued_brand"] not in rm_jobs and P["exp"] not in rm_jobs
            assert seen(rm, "SELECT DISTINCT brand_id FROM objects") <= {P["b1"]}
            assert seen("", "SELECT id FROM jobs") == set()                       # no actor sees nothing
            assert seen(a, "SELECT id FROM agent_conversations") == set()               # Agent tables empty, RLS active
        finally:
            app.dispose()

        # the application (as the app role) reads the migrated jobs and runs the queued ones under 0006 semantics
        eng = create_engine(_url(name, "blueberry_app"), future=True)
        monkeypatch.setattr(db, "engine", lambda: eng)
        try:
            A = Actor(a, new_id(), P["a"].device_id, "active", load_memberships(a))
            assert jobs.get(A, P["exp"])["state"] == "succeeded"
            assert jobs.get(A, P["deljob"])["scope_level"] == "workspace"
            ran = set()
            while (j := jobs.run_once("k02-mig")) is not None:
                ran.add(j)
            assert {P["queued_ws"], P["queued_brand"], P["b_acct_job"]} <= ran
            assert jobs.get(A, P["queued_brand"])["state"] == "succeeded"
        finally:
            eng.dispose()
    finally:
        su.dispose()
        _drop(name)


# ------------------------------------------------------------------ PH04-AB-INT02 (IP-5): merged forward-only lines
def _cfg(dbname, script_location=None):
    from alembic.config import Config
    cfg = Config(str(SERVER_DIR / "alembic.ini"))
    cfg.set_main_option("script_location", str(script_location or (SERVER_DIR / "migrations")))
    cfg.attributes["url"] = _url(dbname, "blueberry_owner")
    return cfg


def _versions(dbname):
    eng = create_engine(_url(dbname, "blueberry_owner"), future=True)
    with eng.begin() as c:
        v = sorted(r[0] for r in c.execute(text("SELECT version_num FROM alembic_version")))
    eng.dispose()
    return v


def test_int02_single_head_in_script_directory():
    from alembic.script import ScriptDirectory
    heads = ScriptDirectory.from_config(_cfg("unused")).get_heads()
    assert heads == ["mg01"], heads
    merge = ScriptDirectory.from_config(_cfg("unused")).get_revision("mg01")
    assert set(merge.down_revision) == {"0007", "ag06"}


@pytest.mark.parametrize("start", [None, "0007", "ag06"])
def test_int02_upgrade_to_merged_head_from_each_line(start):
    """from empty, from a database at 0007 only (Content Domain) and at ag06 only (Agent) -> mg01, one row"""
    from alembic import command
    name = f"blueberry_int02_{start or 'empty'}"
    _fresh(name)
    try:
        if start:
            _alembic(name, start)
            assert _versions(name) == [start]
        _alembic(name, "head")
        assert _versions(name) == ["mg01"]
        eng = create_engine(_url(name, "blueberry_owner"), future=True)
        with eng.begin() as c:
            assert c.execute(text("SELECT to_regclass('public.revision_provenance') IS NOT NULL")).scalar()
            assert c.execute(text("SELECT to_regclass('public.agent_local_actions') IS NOT NULL")).scalar()
        eng.dispose()
        _alembic(name, "head")                       # idempotent at head
        assert _versions(name) == ["mg01"]
        # forward-only: a downgrade to either parent (or below) is refused and nothing changes
        for target in ("0007", "ag06", "0006"):
            with pytest.raises(NotImplementedError):
                command.downgrade(_cfg(name), target)
            assert _versions(name) == ["mg01"]
    finally:
        _drop(name)
