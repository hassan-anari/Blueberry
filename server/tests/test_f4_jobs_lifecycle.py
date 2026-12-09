"""F4: durable jobs and data lifecycle against real services.

* Worker processes are real OS processes (`python -m blueberry_server.cli worker`, Celery worker) killed with SIGKILL
  or frozen with SIGSTOP; leases expire on the PostgreSQL clock path used in production (bb_claim_job).
* Celery consumption goes through the durable outbox relay and the real Redis broker.
* Exports and purges act on the real S3-compatible store; account and workspace deletion run their durable jobs.
* Retention uses the accepted limits (contracts/v1/policy/limits.v1.json). The only overrides are the test-only ones
  the harness documents: a short worker lease for the restart cases and `retention.account_deletion_grace_days = 0`
  to make a purge due without waiting 14 days. The sweep is run with an explicit `now` past the retention horizon."""
from __future__ import annotations

import datetime as dt
import hashlib
import json
import os
import signal
import subprocess
import sys
import time

import httpx
import pytest
from sqlalchemy import text

from blueberry_server import config, db, jobs, lifecycle
from blueberry_server.contract import sha256_of
from blueberry_server.problems import utcnow
from conftest import SERVER_DIR
from helpers import assert_problem, assert_schema, content, new_id, op_create, op_delete

jobs.load_handlers()

LEASE_S = 2


def _env(**extra) -> dict:
    env = dict(os.environ)
    env["PYTHONPATH"] = str(SERVER_DIR) + os.pathsep + env.get("PYTHONPATH", "")
    env.update({k: str(v) for k, v in extra.items()})
    return env


class Proc:
    def __init__(self, args, **env):
        self.log = open(f"/tmp/bb-test-{args[2] if len(args) > 2 else 'proc'}-{os.getpid()}-{time.monotonic_ns()}.log", "w+")
        self.p = subprocess.Popen([sys.executable, *args], cwd=str(SERVER_DIR), env=_env(**env), stdout=self.log,
                                  stderr=subprocess.STDOUT)

    def signal(self, sig):
        self.p.send_signal(sig)

    def stop(self):
        if self.p.poll() is None:
            self.p.kill()
        self.p.wait(10)
        self.log.seek(0)
        return self.log.read()


def worker(name: str) -> Proc:
    return Proc(["-m", "blueberry_server.cli", "worker"], BLUEBERRY_JOB_LEASE_S=LEASE_S, BLUEBERRY_WORKER_ID=name)


def job_row(owner_engine, jid):
    with owner_engine.begin() as c:
        return c.execute(text("SELECT * FROM jobs WHERE id=:i"), {"i": str(jid)}).mappings().first()


def wait_for(pred, timeout=20.0, step=0.05, what="condition"):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        v = pred()
        if v:
            return v
        time.sleep(step)
    raise AssertionError(f"timed out waiting for {what}")


def job_events(owner_engine, stream, jid):
    with owner_engine.begin() as c:
        return [r[0]["job"] for r in c.execute(text("""SELECT data FROM events WHERE stream=:s AND type='job.updated'
                                                         AND data->'job'->>'id' = :j ORDER BY seq"""),
                                                {"s": stream, "j": str(jid)}).all()]


def scoped_sleep_job(u, ws, b, steps=8, step_s=0.4):
    with db.scoped(u.account_id) as conn:
        return jobs.create(conn, u.account_id, "test.sleep", tenant_id=u.tenant_id, workspace_id=ws, brand_id=b,
                           payload={"steps": steps, "step_s": step_s})


def _world(api):
    u = api.user()
    ws, (b,) = api.setup_workspace(u)
    return u, ws, b


# ------------------------------------------------------------------ worker restart, lease expiry, duplicates

def test_killed_worker_is_recovered_by_replacement(api, owner_engine):
    u, ws, b = _world(api)
    job = scoped_sleep_job(u, ws, b)
    w1 = worker("w1")
    try:
        wait_for(lambda: (job_row(owner_engine, job["id"])["stage"] or "") >= "step-1", what="w1 progress")
        w1.signal(signal.SIGKILL)                                   # dies mid-run, without any cleanup
        w1.p.wait(10)
    finally:
        w1.stop()
    dead = job_row(owner_engine, job["id"])
    assert dead["state"] == "running" and dead["lease_owner"].startswith("w1") and dead["attempt"] == 1
    # before the lease expires nobody else may take the job
    assert jobs.run_once("early") is None
    wait_for(lambda: job_row(owner_engine, job["id"])["lease_until"] < utcnow(), timeout=LEASE_S + 3, what="lease expiry")
    assert jobs.run_once("w2") == str(job["id"])                    # replacement claims the expired lease
    done = job_row(owner_engine, job["id"])
    assert done["state"] == "succeeded" and done["attempt"] == 2 and done["lease_owner"] is None
    for stream in (f"scope:{ws}", f"scope:{ws}:{b}"):
        evs = job_events(owner_engine, stream, job["id"])
        versions = [e["version"] for e in evs]
        assert versions == sorted(set(versions)), versions          # strictly monotonic, no duplicates
        assert [e["state"] for e in evs].count("succeeded") == 1    # one committed completion
        assert evs[-1]["attempt"] == 2 and evs[-1]["version"] == done["version"]


@pytest.mark.parametrize("hold_in_tx", [False, True], ids=["frozen-outside-tx", "frozen-holding-row-lock"])
def test_frozen_worker_cannot_commit_after_losing_its_lease(api, owner_engine, tmp_path, hold_in_tx):
    """Deterministic (PH03-F02 R5): the worker announces a known point (marker file) and is SIGSTOPped exactly there,
    either outside any transaction or inside a job transaction holding the job's row lock. In the second case the
    lease-derived idle-in-transaction timeout ends the frozen session, so the replacement can claim once the lease
    has expired. The resumed zombie commits nothing."""
    u, ws, b = _world(api)
    marker = tmp_path / "frozen"
    with db.scoped(u.account_id) as conn:
        job = jobs.create(conn, u.account_id, "test.sleep", tenant_id=u.tenant_id, workspace_id=ws, brand_id=b,
                          payload={"steps": 4, "step_s": 0.1, "marker": str(marker), "hold_step": 1, "hold_s": 3,
                                   "hold_in_tx": hold_in_tx})
    w1 = worker("zombie")
    try:
        wait_for(marker.exists, what="the worker reaching its freeze point")
        w1.signal(signal.SIGSTOP)
        assert marker.read_text() == ("in-tx" if hold_in_tx else "outside-tx")
        frozen_at = time.monotonic()
        wait_for(lambda: job_row(owner_engine, job["id"])["lease_until"] < utcnow(), timeout=LEASE_S + 3, what="lease expiry")
        # bounded: lease (2 s) + idle-in-transaction limit (lease/2) + polling slack
        got = wait_for(lambda: jobs.run_once("rescuer"), timeout=LEASE_S + 4, step=0.1, what="replacement claim")
        assert got == str(job["id"]) and time.monotonic() - frozen_at < 2 * LEASE_S + 4
        done = job_row(owner_engine, job["id"])
        assert done["state"] == "succeeded" and done["attempt"] == 2
        w1.signal(signal.SIGCONT)                                   # the zombie resumes its old attempt
        time.sleep(2.0)
        assert w1.p.poll() is None                                  # it survives, but...
        after = job_row(owner_engine, job["id"])
        assert (after["state"], after["version"], after["attempt"]) == ("succeeded", done["version"], 2)
        evs = job_events(owner_engine, f"scope:{ws}", job["id"])
        assert [e["state"] for e in evs].count("succeeded") == 1    # ...commits nothing
        versions = [e["version"] for e in evs]
        assert versions == sorted(set(versions))
    finally:
        w1.signal(signal.SIGCONT)
        w1.stop()


def test_retry_with_backoff_then_attempt_increment(api, owner_engine):
    """A handler failure re-queues with backoff and attempt+1; max_attempts ends in failed with a sanitised error."""
    u = api.user()
    with db.scoped(u.account_id) as conn:
        row = jobs.create(conn, u.account_id, "test.no_such_handler", max_attempts=2)
    assert jobs.run_once("r") == str(row["id"])
    r1 = job_row(owner_engine, row["id"])
    assert r1["state"] == "queued" and r1["attempt"] == 2 and r1["run_after"] > utcnow()
    with owner_engine.begin() as c:
        c.execute(text("UPDATE jobs SET run_after = now() WHERE id=:i"), {"i": str(row["id"])})
    assert jobs.run_once("r") == str(row["id"])
    r2 = job_row(owner_engine, row["id"])
    assert r2["state"] == "failed" and r2["error"]["code"] == "internal_error"
    assert "Traceback" not in json.dumps(r2["error"]) and "no handler" not in json.dumps(r2["error"])


# ------------------------------------------------------------------ cancellation

def test_cancel_queued_and_running_jobs(api, http, owner_engine):
    u, ws, b = _world(api)
    queued = scoped_sleep_job(u, ws, b)
    r = http.post(f"/jobs/{queued['id']}/cancel", headers=u.hk())
    assert r.status_code == 202 and assert_schema("cancelJob", r, 202)["state"] == "cancelled"
    assert jobs.run_until_idle(5) == 0                              # a cancelled job is never run
    assert job_row(owner_engine, queued["id"])["attempt"] == 1
    again = http.post(f"/jobs/{queued['id']}/cancel", headers=u.hk())
    assert_problem(again, "revision_conflict", 409)

    running = scoped_sleep_job(u, ws, b, steps=40, step_s=0.2)
    w = worker("cancel")
    try:
        wait_for(lambda: job_row(owner_engine, running["id"])["state"] == "running", what="claim")
        key = u.hk()
        r = http.post(f"/jobs/{running['id']}/cancel", headers=key)
        assert r.status_code == 202 and r.json()["state"] == "cancel_requested"
        assert http.post(f"/jobs/{running['id']}/cancel", headers=key).json() == r.json()   # idempotent replay
        t0 = time.monotonic()
        wait_for(lambda: job_row(owner_engine, running["id"])["state"] == "cancelled", timeout=10, what="cancel ack")
        assert (time.monotonic() - t0) * 1000 <= config.limit("jobs.cancel_ack_ms") + 1000
        g = http.get(f"/jobs/{running['id']}", headers=u.h)
        assert assert_schema("getJob", g, 200)["state"] == "cancelled" and "retry-after" not in g.headers
    finally:
        w.stop()
    # other tenants cannot see or cancel the job (no existence oracle)
    v = api.user()
    assert_problem(http.post(f"/jobs/{running['id']}/cancel", headers=v.hk()), "not_found", 404)
    assert_problem(http.get(f"/jobs/{running['id']}", headers=v.h), "not_found", 404)


# ------------------------------------------------------------------ Celery via the durable relay; export storage

def test_celery_worker_consumes_relayed_job_and_export_is_private(api, http, owner_engine, s3):
    from blueberry_server import relay
    from blueberry_server.config import settings
    u, ws, b = _world(api)
    api.push(u, ws, b, [op_create("content_item", new_id(), content("exported"))])
    celery = Proc(["-m", "celery", "-A", "blueberry_server.celery_app", "worker", "--pool=solo", "-Q", "blueberry",
                   "--without-gossip", "--without-mingle", "-l", "INFO"], BLUEBERRY_WORKER_ID="celery-test")
    try:
        r = http.post("/account/export", headers=u.hk())
        assert r.status_code == 202 and "retry-after" in r.headers
        jid = assert_schema("exportAccount", r, 202)["id"]
        with owner_engine.begin() as c:
            pending = c.execute(text("SELECT count(*) FROM outbox WHERE topic='job.dispatch' AND published_at IS NULL "
                                     "AND payload->>'job_id' = :j"), {"j": jid}).scalar()
        assert pending == 1                                          # dispatch committed with the job
        time.sleep(3)                                                # the Celery worker is up but has no message yet
        assert job_row(owner_engine, jid)["state"] == "queued"
        assert relay.relay_once() >= 1                               # real Redis broker, real Celery send_task
        wait_for(lambda: job_row(owner_engine, jid)["state"] == "succeeded", timeout=40, what="celery run")
        with owner_engine.begin() as c:
            assert c.execute(text("SELECT published_at IS NOT NULL FROM outbox WHERE payload->>'job_id' = :j"),
                             {"j": jid}).scalar()
    finally:
        log = celery.stop()
    assert "blueberry.run_jobs" in log, log[-2000:]
    job = assert_schema("getJob", http.get(f"/jobs/{jid}", headers=u.h), 200)
    assert job["scope"] is None and job["result_ref"]["kind"] == "account_export"
    key = lifecycle.export_key(u.account_id, jid)   # R1: the committed attempt key
    body = s3.s3().get_object(Bucket=settings().s3_bucket, Key=key)["Body"].read()
    assert hashlib.sha256(body).hexdigest() == job["result_ref"]["sha256"]
    doc = json.loads(body)
    assert doc["account"]["id"] == u.account_id and any(e.get("id") for e in doc["entities"])
    assert "password_hash" not in body.decode()
    # private: an unsigned request to the public origin is refused
    plain = httpx.get(f"{settings().s3_public_origin}/{settings().s3_bucket}/{key}", verify=settings().s3_ca_bundle or False)
    assert plain.status_code in (401, 403)


# ------------------------------------------------------------------ account deletion

def test_account_deletion_revokes_cancels_and_purges(api, http, owner_engine, s3, monkeypatch):
    from blueberry_server.config import settings
    u, ws, b = _world(api)
    api.push(u, ws, b, [op_create("content_item", new_id(), content("doomed"))])
    other = api.session(u, new_id())                                  # second device
    exp = http.post("/account/export", headers=u.hk()).json()["id"]
    jobs.run_until_idle(10)
    assert job_row(owner_engine, exp)["state"] == "succeeded"

    assert_problem(http.post("/account/deletion", json={"password": "wrong password!!"}, headers=u.hk()),
                   "credentials_invalid")
    r = http.post("/account/deletion", json={"password": u.password}, headers=u.hk())
    assert r.status_code == 202, r.text
    d1 = assert_schema("requestAccountDeletion", r, 202)
    assert d1["state"] == "scheduled"
    assert http.get("/me", headers=other.h).status_code == 401       # other sessions revoked at once
    assert http.get("/me", headers=u.h).status_code == 200           # the requesting session stays for cancel/export
    assert http.post("/account/export", headers=u.hk()).status_code == 202   # export stays available in grace
    with owner_engine.begin() as c:
        pj = c.execute(text("SELECT job_id FROM deletion_requests WHERE id=:i"), {"i": d1["id"]}).scalar()
    assert job_row(owner_engine, pj)["run_after"] > utcnow() + dt.timedelta(days=13)   # accepted 14-day grace

    c1 = http.delete(f"/account/deletion/{d1['id']}", headers=u.h)
    assert c1.status_code == 200 and c1.json()["state"] == "cancelled"
    assert job_row(owner_engine, pj)["state"] == "cancelled"
    with owner_engine.begin() as c:
        assert c.execute(text("SELECT status FROM accounts WHERE id=:a"), {"a": u.account_id}).scalar() == "active"

    # test-only override: grace 0 days makes the purge due immediately
    lim = dict(config.limits())
    lim["retention.account_deletion_grace_days"] = 0
    monkeypatch.setattr(config, "limits", lambda: lim)
    d2 = http.post("/account/deletion", json={"password": u.password}, headers=u.hk()).json()
    assert d2["id"] != d1["id"]
    time.sleep(0.05)
    jobs.run_until_idle(20)
    with owner_engine.begin() as c:
        assert c.execute(text("SELECT count(*) FROM accounts WHERE id=:a"), {"a": u.account_id}).scalar() == 0
        assert c.execute(text("SELECT count(*) FROM tenants WHERE id=:t"), {"t": u.tenant_id}).scalar() == 0
        for t in ("entity_heads", "entity_revisions", "events", "jobs", "derived_index", "brands"):
            assert c.execute(text(f"SELECT count(*) FROM {t} WHERE tenant_id=:t"), {"t": u.tenant_id}).scalar() == 0, t
        for t in ("sessions", "idempotency_records", "deletion_requests"):
            assert c.execute(text(f"SELECT count(*) FROM {t} WHERE account_id=:a"), {"a": u.account_id}).scalar() == 0, t
        assert c.execute(text("SELECT count(*) FROM deletion_log WHERE subject='account' AND subject_id_sha256=:h"),
                         {"h": hashlib.sha256(u.account_id.encode()).hexdigest()}).scalar() == 1
    left = s3.s3().list_objects_v2(Bucket=settings().s3_bucket, Prefix=f"accounts/{u.account_id}/")
    assert left.get("KeyCount", 0) == 0
    assert http.get("/me", headers=u.h).status_code == 401
    r = http.post("/auth/login", json={"email": u.email, "password": u.password,
                                       "device": {"device_id": new_id(), "name": "PC", "platform": "windows",
                                                  "os_version": "10", "app_version": "0.3.0"}})
    assert r.status_code == 401


# ------------------------------------------------------------------ workspace deletion and isolation

def test_workspace_deletion_purges_only_that_scope(api, http, owner_engine):
    u = api.user()
    ws1, (b1,) = api.setup_workspace(u)
    ws2, (b2,) = api.setup_workspace(u)
    c1, c2 = new_id(), new_id()
    api.push(u, ws1, b1, [op_create("content_item", c1, content("gone soon"))])
    api.push(u, ws2, b2, [op_create("content_item", c2, content("stays"))])
    v = api.user()
    wsv, (bv,) = api.setup_workspace(v)
    cv = new_id()
    api.push(v, wsv, bv, [op_create("content_item", cv, content("other tenant"))])

    assert_problem(http.delete(f"/workspaces/{ws1}", headers=v.hk()), "not_found", 404)   # no oracle across tenants
    r = http.delete(f"/workspaces/{ws1}", headers=u.hk())
    assert r.status_code == 202, r.text
    jid = assert_schema("deleteServerWorkspace", r, 202)["id"]
    assert jobs.run_until_idle(10) >= 1
    g = http.get(f"/jobs/{jid}", headers=u.h)
    assert assert_schema("getJob", g, 200)["state"] == "succeeded"
    assert_problem(http.get(f"/jobs/{jid}", headers=v.h), "not_found", 404)
    with owner_engine.begin() as c:
        cnt = lambda t, w: c.execute(text(f"SELECT count(*) FROM {t} WHERE workspace_id=:w"), {"w": w}).scalar()
        for t in ("entity_heads", "entity_revisions", "derived_index", "brands", "stream_heads", "objects"):
            assert cnt(t, ws1) == 0, t
            assert cnt(t, ws2) > 0 or t in ("objects",), t
            assert cnt(t, wsv) > 0 or t in ("objects",), t
        assert c.execute(text("SELECT count(*) FROM events WHERE stream LIKE :s"), {"s": f"scope:{ws1}%"}).scalar() == 0
        assert c.execute(text("SELECT state FROM workspace_links WHERE workspace_id=:w"), {"w": ws1}).scalar() == "deleted"
        assert c.execute(text("SELECT count(*) FROM deletion_log WHERE subject='workspace' AND subject_id_sha256=:h"),
                         {"h": hashlib.sha256(ws1.encode()).hexdigest()}).scalar() == 1
    assert_problem(http.get(f"/workspaces/{ws1}/entities", headers=u.h), "not_found", 404)
    assert http.get(f"/workspaces/{ws2}/entities", headers=u.h).status_code == 200
    # the id stays bound to its tenant: another tenant cannot adopt it
    _, r = api.link(v, ws1)
    assert_problem(r, "id_collision", 409)


# ------------------------------------------------------------------ retention sweep, idempotency expiry, tombstones

def test_sweep_expires_idempotency_and_purges_tombstone_payloads(api, http, owner_engine):
    from blueberry_server.lifecycle import sweep
    u, ws, b = _world(api)
    gone, live = new_id(), new_id()
    d_gone, d_live = content("to be deleted"), content("alive")
    c_op = op_create("content_item", gone, d_gone)
    api.push(u, ws, b, [c_op, op_create("content_item", live, d_live)])
    del_op = op_delete("content_item", gone, 1, sha256_of(d_gone))
    api.push(u, ws, b, [del_op])
    with owner_engine.begin() as c:   # derived data of the deleted entity is invalidated in the delete transaction
        assert c.execute(text("SELECT count(*) FROM derived_index WHERE subject_id=:i"), {"i": gone}).scalar() == 0
        assert c.execute(text("SELECT count(*) FROM derived_index WHERE subject_id=:i"), {"i": live}).scalar() == 1

    key = u.hk()
    j1 = http.post("/account/export", headers=key).json()["id"]
    assert http.post("/account/export", headers=key).json()["id"] == j1          # replay inside the window

    # nothing is due yet
    s0 = sweep()
    assert s0["payloads"] == 0
    assert http.post("/account/export", headers=key).json()["id"] == j1

    later = utcnow() + dt.timedelta(days=max(config.limit("idempotency.retention_days"),
                                             config.limit("retention.tombstone_payload_days")) + 1)
    s1 = sweep(now=later)
    assert s1["idempotency"] >= 1 and s1["payloads"] == 2
    assert sweep(now=later)["payloads"] == 0                                         # idempotent
    u = api.session(u, u.device_id)          # the sweep at `later` also expired the access token; sign in again
    key = {**u.h, "Idempotency-Key": key["Idempotency-Key"]}
    with db.scoped(u.account_id) as conn:
        revs = db.all_(conn, "SELECT * FROM entity_revisions WHERE id=:i ORDER BY rev", i=gone)
        live_revs = db.all_(conn, "SELECT * FROM entity_revisions WHERE id=:i", i=live)
    assert [(r["rev"], r["payload_purged"], r["data"]) for r in revs] == [(1, True, None), (2, True, None)]
    assert revs[0]["sha256"] == sha256_of(d_gone) and revs[1]["deleted"]          # revision evidence preserved
    assert live_revs[0]["data"] == d_live and not live_revs[0]["payload_purged"]   # live data untouched
    q = lambda op: {k: op[k] for k in ("idempotency_key", "op_id", "entity", "entity_id", "entity_rev", "op", "sha256")}
    rec = http.post("/sync/reconcile", json={"workspace_id": ws, "device_id": u.device_id, "ops": [q(c_op), q(del_op)]},
                    headers=u.h)
    assert rec.status_code == 200, rec.text
    res = assert_schema("syncReconcile", rec)["results"]
    assert [x["state"] for x in res] == ["applied", "applied"] and res[0]["evidence"] == "revision_history"
    # the expired idempotency key is free again: a new request creates a new job
    assert http.post("/account/export", headers=key).json()["id"] != j1
