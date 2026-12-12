"""PH03-F02 — regressions for the independent-QA findings QA-F1..F5 (R1-R5) and observations O2/O5/O7.

Real PostgreSQL (FORCE RLS, NOBYPASSRLS app role), Redis-free paths, the real S3-compatible store over TLS and the
live API. Interleavings are made deterministic in-process (a paused thread inside a real S3 call or a real database
transaction)."""
from __future__ import annotations

import datetime as dt
import hashlib
import os
import threading
import time

import httpx
import pytest
from sqlalchemy import create_engine, text

from blueberry_server import config, db, idem, jobs, lifecycle, objects
from blueberry_server.config import settings
from blueberry_server.problems import utcnow
from conftest import SERVER_DIR
from helpers import NOW, assert_problem, new_id

jobs.load_handlers()
pytestmark = pytest.mark.usefixtures("s3")
CA = os.environ.get("BLUEBERRY_S3_CA_BUNDLE") or True
PDF = b"%PDF-1.7\n" + os.urandom(2048)


def _job(owner_engine, jid):
    with owner_engine.begin() as c:
        return c.execute(text("SELECT * FROM jobs WHERE id=:i"), {"i": str(jid)}).mappings().first()


def _exists(key):
    return objects._head(key) is not None


def _put_raw(key, body=b"x"):
    objects.s3().put_object(Bucket=settings().s3_bucket, Key=key, Body=body)


def _upload_intent(http, u, ws, b, body=PDF):
    sha = hashlib.sha256(body).hexdigest()
    req = {"scope": {"workspace_id": ws, "brand_id": b}, "purpose": "attachment", "display_name": "a.pdf",
           "mime": "application/pdf", "size": len(body), "sha256": sha,
           "consent": {"consent_id": new_id(), "granted_at": NOW, "purpose": "attachment", "asset_sha256": sha}}
    r = http.post("/objects/upload-intents", json=req, headers=u.hk())
    assert r.status_code == 201, r.text
    return r.json()


def _put(intent, body=PDF):
    up = intent["upload"]
    return httpx.put(up["url"], content=body, headers=up["headers"], verify=CA, timeout=20)


def _key_of(owner_engine, oid):
    with owner_engine.begin() as c:
        return c.execute(text("SELECT storage_key FROM objects WHERE id=:i"), {"i": oid}).scalar()


class _GatedS3:
    def __init__(self, real, thread_name):
        self.real, self.thread_name = real, thread_name
        self.entered, self.release = threading.Event(), threading.Event()

    def __getattr__(self, name):
        return getattr(self.real, name)

    def put_object(self, **kw):
        if threading.current_thread().name == self.thread_name:
            self.entered.set()
            assert self.release.wait(30)
        return self.real.put_object(**kw)


# ------------------------------------------------------------------ R1 (QA-F1)

def test_r1_stale_export_attempt_never_replaces_the_published_result(api, http, owner_engine, monkeypatch):
    u = api.user()
    real = objects.s3()
    gate = _GatedS3(real, "stale-export")
    monkeypatch.setattr(objects, "s3", lambda: gate)
    monkeypatch.setattr(settings(), "job_lease_s", 1)
    jid = http.post("/account/export", headers=u.hk()).json()["id"]
    t = threading.Thread(target=jobs.run_once, args=("W1",), name="stale-export", daemon=True)
    t.start()
    assert gate.entered.wait(20)
    time.sleep(1.6)
    assert jobs.run_once("W2") == jid
    won = _job(owner_engine, jid)
    assert won["state"] == "succeeded" and won["attempt"] == 2
    key = won["result_internal"]["storage_key"]
    assert key.startswith(lifecycle.export_prefix(u.account_id, jid)) and key.split("/")[-1].startswith("2-")
    assert won["result_internal"]["sha256"] == won["result_ref"]["sha256"]
    gate.release.set()
    t.join(20)
    after = _job(owner_engine, jid)
    assert (after["result_ref"], after["result_internal"], after["version"]) == \
           (won["result_ref"], won["result_internal"], won["version"])
    # the losing attempt removed its own late write; only the published object remains
    assert lifecycle._list_prefix(lifecycle.export_prefix(u.account_id, jid)) == [key]
    monkeypatch.setattr(objects, "s3", lambda: real)
    intent = http.post(f"/account/export/{jid}/download-intents", headers=u.h).json()
    got = httpx.get(intent["download"]["url"], verify=CA, timeout=20)
    assert got.status_code == 200 and len(got.content) == intent["size"]
    assert hashlib.sha256(got.content).hexdigest() == intent["sha256"] == won["result_ref"]["sha256"]


def test_r1_sweep_removes_unpublished_attempt_objects_and_expiry_removes_all(api, http, owner_engine, monkeypatch):
    u = api.user()
    jid = http.post("/account/export", headers=u.hk()).json()["id"]
    jobs.run_until_idle(5)
    win = lifecycle.export_key(u.account_id, jid)
    orphan = lifecycle.attempt_export_key(u.account_id, jid, "1-deadbeefdeadbeef")   # a dead attempt's late write
    _put_raw(orphan)
    # a running export's attempt objects are never touched
    with db.scoped(u.account_id) as conn:
        running = str(jobs.create(conn, u.account_id, "account.export", payload={})["id"])
    with owner_engine.begin() as c:
        c.execute(text("UPDATE jobs SET state='running', lease_owner='x', lease_until=now() + interval '1 hour', "
                       "run_after = now() + interval '1 day' WHERE id=:i"), {"i": running})
    inflight = lifecycle.attempt_export_key(u.account_id, running, "1-0000000000000000")
    _put_raw(inflight)
    stats = lifecycle.sweep(utcnow())
    assert stats["export_attempts"] >= 1
    assert _exists(win) and not _exists(orphan) and _exists(inflight)
    # retention expiry removes the whole job prefix (and stays private / purge semantics unchanged)
    stats = lifecycle.sweep(utcnow() + dt.timedelta(days=limit_days() + 1))
    assert not _exists(win)
    u = api.session(u, u.device_id)                       # the far-future sweep expired the access token
    assert_problem(http.post(f"/account/export/{jid}/download-intents", headers=u.h), "entity_deleted", 410)


def limit_days():
    return config.limit("retention.account_export_days")


# ------------------------------------------------------------------ R2 (QA-F2)

def test_r2_workspace_purge_queue_two_passes_and_isolation(api, http, owner_engine):
    u = api.user()
    ws, (b,) = api.setup_workspace(u)
    ws2, (b2,) = api.setup_workspace(u)                      # unaffected workspace, same tenant
    other = api.user()
    wo, (bo,) = api.setup_workspace(other)                    # another tenant
    keep = []
    for (who, w, br) in ((u, ws2, b2), (other, wo, bo)):
        it = _upload_intent(http, who, w, br)
        assert _put(it).status_code == 200
        assert http.post(f"/objects/{it['object']['id']}/complete", json={"sha256": hashlib.sha256(PDF).hexdigest(),
                         "size": len(PDF)}, headers=who.hk()).json()["state"] == "ready"
        keep.append(_key_of(owner_engine, it["object"]["id"]))
    late = _upload_intent(http, u, ws, b)
    late_key = _key_of(owner_engine, late["object"]["id"])
    t_req = utcnow()
    jid = http.delete(f"/workspaces/{ws}", headers=u.hk()).json()["id"]
    jobs.run_until_idle(10)
    assert _job(owner_engine, jid)["state"] == "succeeded"
    prefix = f"t/{u.tenant_id}/w/{ws}/"
    with owner_engine.begin() as c:
        row = c.execute(text("SELECT * FROM storage_purge_queue WHERE prefix=:p"), {"p": prefix}).mappings().first()
    # immediate pass done; final pass after the maximum intent lifetime (ceiling) + skew, measured after the request
    ceiling = config.limits_table()["limits"]["objects.upload_intent_ttl_s"]["ceiling"]
    assert row["passes"] == 1 and row["reason"] == "workspace_deleted"
    assert row["final_after"] >= t_req + dt.timedelta(seconds=ceiling + lifecycle.PURGE_SKEW_S - 5)
    assert set(row.keys()) == {"id", "prefix", "reason", "next_at", "final_after", "passes", "last_error", "created_at"}
    assert _put(late).status_code == 200 and _exists(late_key)        # no immediate revocation of issued URLs
    lifecycle.sweep(utcnow() + dt.timedelta(seconds=60))               # before final_after: nothing due
    assert _exists(late_key)
    lifecycle.sweep(row["final_after"] + dt.timedelta(seconds=1))
    assert not _exists(late_key)
    assert all(_exists(k) for k in keep)                                # never another workspace's / tenant's bytes
    with owner_engine.begin() as c:
        assert c.execute(text("SELECT count(*) FROM storage_purge_queue WHERE prefix=:p"), {"p": prefix}).scalar() == 0


def test_r2_purge_queue_survives_a_worker_crash_and_restart(api, http, owner_engine):
    """A pass claimed by a process that died is retried after the claim expires; the row is durable."""
    u = api.user()
    ws, (b,) = api.setup_workspace(u)
    it = _upload_intent(http, u, ws, b)
    assert _put(it).status_code == 200
    key = _key_of(owner_engine, it["object"]["id"])
    prefix = f"t/{u.tenant_id}/w/{ws}/"
    with db.system() as conn:
        lifecycle.queue_storage_purge(conn, [prefix], "workspace_deleted")
    now = utcnow() + dt.timedelta(seconds=1)
    with owner_engine.begin() as c:                                    # simulate: claimed, then the process died
        c.execute(text("UPDATE storage_purge_queue SET next_at = :t WHERE prefix=:p"),
                  {"t": now + dt.timedelta(seconds=lifecycle.PURGE_CLAIM_S), "p": prefix})
    assert lifecycle.process_storage_purges(now) == 0 and _exists(key)
    assert lifecycle.process_storage_purges(now + dt.timedelta(seconds=lifecycle.PURGE_CLAIM_S + 1)) == 1
    assert not _exists(key)
    with owner_engine.begin() as c:
        c.execute(text("DELETE FROM storage_purge_queue WHERE prefix=:p"), {"p": prefix})


def test_r2_account_purge_queues_tenant_and_account_prefixes(api, http, owner_engine, monkeypatch):
    u = api.user()
    ws, (b,) = api.setup_workspace(u)
    late = _upload_intent(http, u, ws, b)
    late_key = _key_of(owner_engine, late["object"]["id"])
    lim = dict(config.limits())
    lim["retention.account_deletion_grace_days"] = 0
    monkeypatch.setattr(config, "limits", lambda: lim)
    assert http.post("/account/deletion", json={"password": u.password}, headers=u.hk()).status_code == 202
    time.sleep(0.05)
    jobs.run_until_idle(20)
    with owner_engine.begin() as c:
        q = {r["prefix"]: r["reason"] for r in c.execute(text("SELECT prefix, reason FROM storage_purge_queue")).mappings()}
    assert q.get(f"t/{u.tenant_id}/") == "account_purged" and q.get(f"accounts/{u.account_id}/") == "account_purged"
    assert _put(late).status_code == 200
    lifecycle.sweep(utcnow() + dt.timedelta(days=1))
    assert not _exists(late_key)


def test_r2_prefix_guard_rejects_malformed_prefixes():
    for bad in ("t/", "t/abc/", "accounts/", f"t/{new_id()}", f"t/{new_id()}/w/", "", "../"):
        with pytest.raises(ValueError):
            lifecycle._delete_prefix(bad)


# ------------------------------------------------------------------ R3 (QA-F3)

@pytest.mark.parametrize("kind,expected", [("test.sleep", "failed"), ("workspace.delete", "unknown")])
def test_r3_takeovers_are_bounded_and_exhaustion_is_finalised_with_an_event(api, owner_engine, kind, expected):
    u = api.user()
    ws, (b,) = api.setup_workspace(u)
    with db.scoped(u.account_id) as conn:
        if kind == "test.sleep":
            jid = str(jobs.create(conn, u.account_id, kind, tenant_id=u.tenant_id, workspace_id=ws, brand_id=b,
                                  payload={"steps": 1}, max_attempts=3)["id"])
        else:
            jid = str(jobs.create(conn, u.account_id, kind, tenant_id=u.tenant_id, workspace_id=ws,
                                  payload={"workspace_id": ws, "tenant_id": u.tenant_id}, max_attempts=3)["id"])
    t0 = utcnow()
    claims = 0
    with owner_engine.begin() as c:
        for i in range(8):
            got = c.execute(text("SELECT job_id FROM bb_claim_job(:w, 1, :n)"),
                            {"w": f"crashy-{i}", "n": t0 + dt.timedelta(seconds=2 * i)}).first()
            claims += got is not None
    j = _job(owner_engine, jid)
    assert claims == 3 and j["attempt"] == 3 and j["state"] == "running"
    assert jobs.reap_exhausted(t0 + dt.timedelta(seconds=60)) == 1
    done = _job(owner_engine, jid)
    assert done["state"] == expected and done["lease_owner"] is None and done["version"] == j["version"] + 1
    assert done["error"]["code"] == "internal_error"
    with owner_engine.begin() as c:
        evs = [r[0]["job"] for r in c.execute(text(
            "SELECT data FROM events WHERE stream=:s AND data->'job'->>'id'=:j ORDER BY seq"), {"s": f"scope:{ws}", "j": jid})]
    assert evs and evs[-1]["state"] == expected and evs[-1]["version"] == done["version"]
    assert jobs.reap_exhausted(t0 + dt.timedelta(seconds=120)) == 0     # idempotent


def test_r3_exhausted_cancel_request_ends_cancelled(api, owner_engine):
    u = api.user()
    with db.scoped(u.account_id) as conn:
        jid = str(jobs.create(conn, u.account_id, "test.sleep", payload={"steps": 1}, max_attempts=1)["id"])
    t0 = utcnow()
    with owner_engine.begin() as c:
        assert c.execute(text("SELECT job_id FROM bb_claim_job('w', 1, :n)"), {"n": t0}).first() is not None
        c.execute(text("UPDATE jobs SET state='cancel_requested' WHERE id=:i"), {"i": jid})
        assert c.execute(text("SELECT job_id FROM bb_claim_job('w2', 1, :n)"),
                         {"n": t0 + dt.timedelta(seconds=5)}).first() is None
    assert jobs.reap_exhausted(t0 + dt.timedelta(seconds=5)) == 1
    assert _job(owner_engine, jid)["state"] == "cancelled"


# ------------------------------------------------------------------ R4 (QA-F4)

def test_r4_editor_cannot_cancel_owners_workspace_deletion(api, http):
    owner = api.user()
    ws, (b,) = api.setup_workspace(owner)
    editor = api.user()
    api.add_member(owner.tenant_id, editor, "editor", None)
    assert_problem(http.delete(f"/workspaces/{ws}", headers=editor.hk()), "forbidden", 403)
    jid = http.delete(f"/workspaces/{ws}", headers=owner.hk()).json()["id"]
    assert_problem(http.post(f"/jobs/{jid}/cancel", headers=editor.hk()), "forbidden", 403)
    assert http.get(f"/jobs/{jid}", headers=editor.h).json()["state"] == "queued"     # read stays allowed
    assert http.post(f"/jobs/{jid}/cancel", headers=owner.hk()).json()["state"] == "cancelled"


# ------------------------------------------------------------------ R5 (QA-F5) and QA-O7

def test_r5_sessions_have_bounded_timeouts_below_the_idempotency_lease():
    with db.system() as conn:
        got = {k: conn.execute(text(f"SHOW {k}")).scalar() for k in
               ("statement_timeout", "lock_timeout", "idle_in_transaction_session_timeout", "transaction_timeout")}
    s = settings()
    assert got["statement_timeout"] != "0" and got["lock_timeout"] != "0"
    assert got["idle_in_transaction_session_timeout"] != "0" and got["transaction_timeout"] != "0"
    # QA-O7: no effect transaction can outlive the idempotency in-progress lease that protects it
    assert s.db_transaction_timeout_ms < idem.LEASE_S * 1000
    assert s.db_statement_timeout_ms < idem.LEASE_S * 1000
    assert jobs.job_tx_limits()["idle_ms"] <= s.job_lease_s * 1000 // 2


def test_r5_transaction_timeout_aborts_an_overlong_effect_transaction(monkeypatch):
    """QA-O7 validated live: a transaction that runs longer than db_transaction_timeout_ms is terminated by PostgreSQL
    (here shortened to 1.5 s), so a retry after the 60 s idempotency lease can never race a still-open effect."""
    monkeypatch.setattr(settings(), "db_transaction_timeout_ms", 1500)
    eng = db.engine.__wrapped__()
    try:
        with pytest.raises(Exception) as e:
            with eng.begin() as c:
                c.execute(text("SELECT pg_sleep(0.8)"))
                c.execute(text("SELECT pg_sleep(0.8)"))
                c.execute(text("SELECT 1"))
        assert "timeout" in str(e.value).lower() or "terminat" in str(e.value).lower()
    finally:
        eng.dispose()


def test_r5_replacement_claims_when_worker_froze_holding_the_row_lock(api, owner_engine, monkeypatch):
    u = api.user()
    ws, (b,) = api.setup_workspace(u)
    with db.scoped(u.account_id) as conn:
        jid = str(jobs.create(conn, u.account_id, "test.sleep", tenant_id=u.tenant_id, workspace_id=ws, brand_id=b,
                              payload={"steps": 2, "step_s": 0.05})["id"])
    monkeypatch.setattr(settings(), "job_lease_s", 1)
    real_update = jobs.update
    entered, release = threading.Event(), threading.Event()

    def update(conn, job_id, **fields):
        if threading.current_thread().name == "frozen-tx" and "lease_until" in fields and not release.is_set():
            entered.set()
            release.wait(30)
        return real_update(conn, job_id, **fields)

    monkeypatch.setattr(jobs, "update", update)
    t = threading.Thread(target=jobs.run_once, args=("frozen",), name="frozen-tx", daemon=True)
    t.start()
    try:
        assert entered.wait(10)
        t_frozen = time.monotonic()
        got = None
        while got is None and time.monotonic() - t_frozen < 5:
            got = jobs.run_once("rescuer")
            time.sleep(0.1)
        assert got == jid and time.monotonic() - t_frozen < 3.5
        assert _job(owner_engine, jid)["state"] == "succeeded"
    finally:
        release.set()
        t.join(20)
    after = _job(owner_engine, jid)
    assert after["state"] == "succeeded" and after["attempt"] == 2


def test_r5_legitimate_long_job_keeps_its_lease_across_many_heartbeats(api, owner_engine, monkeypatch):
    """A job running for several leases is not taken over while it heartbeats (each heartbeat is a short tx)."""
    u = api.user()
    ws, (b,) = api.setup_workspace(u)
    monkeypatch.setattr(settings(), "job_lease_s", 1)
    with db.scoped(u.account_id) as conn:
        jid = str(jobs.create(conn, u.account_id, "test.sleep", tenant_id=u.tenant_id, workspace_id=ws, brand_id=b,
                              payload={"steps": 10, "step_s": 0.3})["id"])
    t = threading.Thread(target=jobs.run_once, args=("long",), daemon=True)
    t.start()
    time.sleep(0.3)
    stolen = []
    while t.is_alive():
        r = jobs.run_once("thief")
        if r:
            stolen.append(r)
        time.sleep(0.2)
    j = _job(owner_engine, jid)
    assert not stolen and j["state"] == "succeeded" and j["attempt"] == 1


# ------------------------------------------------------------------ QA-O2

def test_o2_workspace_deletion_keeps_other_deletion_records(api, http, owner_engine):
    u = api.user()
    ws, (b,) = api.setup_workspace(u)
    with db.scoped(u.account_id) as conn:            # an earlier, separately requested deletion that was cancelled
        earlier = jobs.create(conn, u.account_id, "workspace.delete", tenant_id=u.tenant_id, workspace_id=ws,
                              payload={"workspace_id": ws, "tenant_id": u.tenant_id})
        jobs.update(conn, earlier["id"], state="cancelled", finished_at=utcnow())
        brand_job = str(jobs.create(conn, u.account_id, "test.sleep", tenant_id=u.tenant_id, workspace_id=ws,
                                    brand_id=b, run_after=utcnow() + dt.timedelta(days=1))["id"])
    jid = http.delete(f"/workspaces/{ws}", headers=u.hk()).json()["id"]
    jobs.run_until_idle(10)
    assert http.get(f"/jobs/{jid}", headers=u.h).json()["state"] == "succeeded"
    assert http.get(f"/jobs/{earlier['id']}", headers=u.h).json()["state"] == "cancelled"   # still pollable
    assert _job(owner_engine, brand_job) is None                                     # content-bearing jobs removed


# ------------------------------------------------------------------ QA-O5 (populated upgrade 0005 -> 0006)

MIG_DB = "blueberry_f02_mig"


def _mig_url(role):
    from conftest import PG_HOST, PG_PORT
    return f"postgresql+psycopg://{role}:{role}_dev@{PG_HOST}:{PG_PORT}/{MIG_DB}"


def _alembic(rev):
    from alembic import command
    from alembic.config import Config
    cfg = Config(str(SERVER_DIR / "alembic.ini"))
    cfg.set_main_option("script_location", str(SERVER_DIR / "migrations"))
    cfg.attributes["url"] = _mig_url("blueberry_owner")
    command.upgrade(cfg, rev)


def test_o5_0006_rehomes_leftover_rows_and_checks_the_postcondition(database):
    from conftest import PG_ADMIN, _admin_engine
    adm = _admin_engine()
    with adm.connect() as c:
        c.execute(text(f'DROP DATABASE IF EXISTS "{MIG_DB}" WITH (FORCE)'))
        c.execute(text(f'CREATE DATABASE "{MIG_DB}" OWNER blueberry_owner'))
    a2 = create_engine(PG_ADMIN.rsplit("/", 1)[0] + f"/{MIG_DB}", isolation_level="AUTOCOMMIT", future=True)
    with a2.connect() as c:
        c.execute(text("ALTER SCHEMA public OWNER TO blueberry_owner"))
    a2.dispose()
    _alembic("0005")
    eng = create_engine(_mig_url("blueberry_owner"), future=True)
    try:
        A, T, W, D, K = (new_id() for _ in range(5))
        with eng.begin() as c:
            c.execute(text("""INSERT INTO accounts (id, email, password_hash, display_name, locale, status, created_at,
                              password_changed_at) VALUES (:a, :e, 'x', 'A', 'en', 'active', now(), now())"""),
                      {"a": A, "e": f"{A}@t.test"})
            c.execute(text("INSERT INTO tenants (id, kind, name, created_at) VALUES (:t, 'personal', 'p', now())"), {"t": T})
            c.execute(text("INSERT INTO memberships (tenant_id, account_id, role, created_at) VALUES (:t, :a, 'owner', now())"),
                      {"t": T, "a": A})
            c.execute(text("""INSERT INTO workspace_links (workspace_id, tenant_id, name, linked_by, linked_at, state)
                              VALUES (:w, :t, 'w', :a, now(), 'linked')"""), {"w": W, "t": T, "a": A})
            # rows written by 0004-era code AFTER 0005 ran (rolling deploy): one re-homeable, one corrupt (other tenant)
            for jid, tenant in ((D, T), (K, new_id())):
                c.execute(text("""INSERT INTO jobs (id, account_id, kind, state, payload, run_after, created_at, updated_at)
                                  VALUES (:j, :a, 'workspace.delete', 'queued', CAST(:p AS jsonb), now(), now(), now())"""),
                          {"j": jid, "a": A, "p": f'{{"workspace_id": "{W}", "tenant_id": "{tenant}"}}'})
        _alembic("0006")
        with eng.begin() as c:
            row = c.execute(text("SELECT tenant_id, workspace_id, brand_id FROM jobs WHERE id=:j"), {"j": D}).first()
            assert (str(row[0]), str(row[1]), row[2]) == (T, W, None)
            bad = c.execute(text("SELECT tenant_id FROM jobs WHERE id=:j"), {"j": K}).scalar()
            assert bad is None                                   # corrupt pair stays account-level (owner-pollable)
            assert c.execute(text("SELECT version_num FROM alembic_version")).scalar() == "0006"
    finally:
        eng.dispose()
        with adm.connect() as c:
            c.execute(text(f'DROP DATABASE IF EXISTS "{MIG_DB}" WITH (FORCE)'))
        adm.dispose()


def test_o5_safeguard_present_in_0006():
    src = (SERVER_DIR / "migrations" / "versions" / "0006_qa_remediation.py").read_text()
    assert "rolbypassrls" in src and "backfill postcondition violated" in src
