"""PH03-E02 — worker fencing, durable deletion and private storage (independent adversarial cases).

All against real PostgreSQL (FORCE RLS, app role NOBYPASSRLS), the real S3-compatible store over TLS and the live API.
Interleavings are made deterministic by pausing a worker thread inside a real S3 call (a GC pause / network stall
stand-in); nothing in the reviewed implementation is replaced, only observed.

Cases that expose a defect in the candidate are marked `xfail(strict=True)` with the finding id from REVIEW.md: they
assert the CORRECT behaviour, fail today, and turn into an XPASS failure (so the marker must be removed) once fixed."""
from __future__ import annotations

import datetime as dt
import hashlib
import os
import threading
import time

import httpx
import pytest
from sqlalchemy import text

from blueberry_server import config, db, jobs, lifecycle, objects
from blueberry_server.config import settings
from blueberry_server.problems import utcnow
from helpers import NOW, new_id

jobs.load_handlers()
pytestmark = pytest.mark.usefixtures("s3")
CA = os.environ.get("BLUEBERRY_S3_CA_BUNDLE") or True
PDF = b"%PDF-1.7\n" + os.urandom(4096)


def _job(owner_engine, jid):
    with owner_engine.begin() as c:
        return c.execute(text("SELECT * FROM jobs WHERE id=:i"), {"i": jid}).mappings().first()


def _exists(key: str) -> bool:
    return objects._head(key) is not None


def _intent(http, u, ws, b, body=PDF):
    sha = hashlib.sha256(body).hexdigest()
    req = {"scope": {"workspace_id": ws, "brand_id": b}, "purpose": "attachment", "display_name": "brief.pdf",
           "mime": "application/pdf", "size": len(body), "sha256": sha,
           "consent": {"consent_id": new_id(), "granted_at": NOW, "purpose": "attachment", "asset_sha256": sha}}
    r = http.post("/objects/upload-intents", json=req, headers=u.hk())
    assert r.status_code == 201, r.text
    return r.json(), sha


def _put(intent, body=PDF):
    up = intent["upload"]
    return httpx.put(up["url"], content=body, headers=up["headers"], verify=CA, timeout=20)


class _GatedS3:
    """Pass-through S3 client whose put_object blocks for one named thread until released."""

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


# ------------------------------------------------------------------ QA-F1: stale export worker

@pytest.mark.xfail(strict=True, reason="QA-F1: a stale export worker overwrites the stored export after the "
                                       "replacement recorded result_ref.sha256 (no fencing of the storage write)")
def test_stale_export_worker_cannot_replace_the_recorded_export(api, http, owner_engine, monkeypatch):
    u = api.user()
    real = objects.s3()
    gate = _GatedS3(real, "stale-W1")
    monkeypatch.setattr(objects, "s3", lambda: gate)
    monkeypatch.setattr(settings(), "job_lease_s", 1)
    jid = http.post("/account/export", headers=u.hk()).json()["id"]

    t = threading.Thread(target=jobs.run_once, args=("W1",), name="stale-W1", daemon=True)
    t.start()
    assert gate.entered.wait(20), "W1 never reached the storage write"
    time.sleep(1.6)                                    # W1 stalls past its lease (GC pause / network stall)
    assert jobs.run_once("W2") == jid                  # replacement takes over and finishes
    j = _job(owner_engine, jid)
    assert j["state"] == "succeeded" and j["attempt"] == 2 and j["lease_owner"] is None
    recorded = j["result_ref"]["sha256"]
    gate.release.set()                                 # the stale worker resumes
    t.join(20)
    assert _job(owner_engine, jid)["result_ref"]["sha256"] == recorded       # the DB row is fenced ...

    monkeypatch.setattr(objects, "s3", lambda: real)
    intent = http.post(f"/account/export/{jid}/download-intents", headers=u.h).json()
    got = httpx.get(intent["download"]["url"], verify=CA, timeout=20)
    assert got.status_code == 200
    # ... but the bytes the client downloads must still be the bytes the job recorded
    assert len(got.content) == intent["size"]
    assert hashlib.sha256(got.content).hexdigest() == intent["sha256"] == recorded


# ------------------------------------------------------------------ QA-F2: uploads into a deleted scope

@pytest.mark.xfail(strict=True, reason="QA-F2: a still-valid upload URL issued before workspace deletion stores "
                                       "bytes after the purge; no row references them and no sweep removes them")
def test_upload_url_issued_before_workspace_deletion_leaves_no_bytes(api, http, owner_engine):
    u = api.user()
    ws, (b,) = api.setup_workspace(u)
    intent, _ = _intent(http, u, ws, b)                 # desktop starts an upload (URL valid 900 s)
    key = None
    with owner_engine.begin() as c:
        key = c.execute(text("SELECT storage_key FROM objects WHERE id=:i"), {"i": intent["object"]["id"]}).scalar()
    jid = http.delete(f"/workspaces/{ws}", headers=u.hk()).json()["id"]   # another device deletes the server copy
    jobs.run_until_idle(10)
    assert _job(owner_engine, jid)["state"] == "succeeded"
    with owner_engine.begin() as c:
        assert c.execute(text("SELECT count(*) FROM objects WHERE workspace_id=:w"), {"w": ws}).scalar() == 0
    put = _put(intent)                                  # the in-flight upload completes afterwards
    lifecycle.sweep(utcnow() + dt.timedelta(days=60))   # every retention window has passed
    assert put.status_code != 200 or not _exists(key), \
        f"orphaned private bytes of a deleted workspace remain at {key} (PUT {put.status_code})"


@pytest.mark.xfail(strict=True, reason="QA-F2: account purge deletes only keys of existing rows and accounts/<id>/; "
                                       "bytes PUT afterwards through a live intent under t/<tenant>/ are never purged")
def test_upload_url_issued_before_account_purge_leaves_no_bytes(api, http, owner_engine, monkeypatch):
    u = api.user()
    ws, (b,) = api.setup_workspace(u)
    lim = dict(config.limits())
    lim["retention.account_deletion_grace_days"] = 0                      # test-only: purge due at once
    monkeypatch.setattr(config, "limits", lambda: lim)
    intent, _ = _intent(http, u, ws, b)
    with owner_engine.begin() as c:
        key = c.execute(text("SELECT storage_key FROM objects WHERE id=:i"), {"i": intent["object"]["id"]}).scalar()
    assert http.post("/account/deletion", json={"password": u.password}, headers=u.hk()).status_code == 202
    time.sleep(0.05)
    jobs.run_until_idle(20)
    with owner_engine.begin() as c:
        assert c.execute(text("SELECT count(*) FROM accounts WHERE id=:a"), {"a": u.account_id}).scalar() == 0
    put = _put(intent)
    lifecycle.sweep(utcnow() + dt.timedelta(days=60))
    assert put.status_code != 200 or not _exists(key), \
        f"orphaned private bytes of a purged account remain at {key} (PUT {put.status_code})"


def test_account_purge_removes_every_stored_byte_it_knows_about(api, http, owner_engine, monkeypatch):
    """Positive control for QA-F2: objects that exist as rows at purge time (ready, pending with bytes, rejected) and
    the export file are all removed from the store; only bytes written AFTER the purge escape (above)."""
    u = api.user()
    ws, (b,) = api.setup_workspace(u)
    keys = []
    ready, sha = _intent(http, u, ws, b)
    assert _put(ready).status_code == 200
    assert http.post(f"/objects/{ready['object']['id']}/complete", json={"sha256": sha, "size": len(PDF)},
                     headers=u.hk()).json()["state"] == "ready"
    pending, _ = _intent(http, u, ws, b)
    assert _put(pending).status_code == 200                                 # bytes stored, never completed
    exp = http.post("/account/export", headers=u.hk()).json()["id"]
    jobs.run_until_idle(10)
    with owner_engine.begin() as c:
        keys = [k for (k,) in c.execute(text("SELECT storage_key FROM objects WHERE tenant_id=:t"), {"t": u.tenant_id})]
    keys.append(lifecycle.export_key(u.account_id, exp))
    assert all(_exists(k) for k in keys)
    lim = dict(config.limits())
    lim["retention.account_deletion_grace_days"] = 0
    monkeypatch.setattr(config, "limits", lambda: lim)
    assert http.post("/account/deletion", json={"password": u.password}, headers=u.hk()).status_code == 202
    time.sleep(0.05)
    jobs.run_until_idle(20)
    assert [k for k in keys if _exists(k)] == []


# ------------------------------------------------------------------ QA-F3: bounded retries across lease takeovers

@pytest.mark.xfail(strict=True, reason="QA-F3: lease-expiry takeovers increment attempt without bound; a job that "
                                       "kills its worker every time is reclaimed forever (max_attempts ignored)")
def test_lease_takeovers_respect_max_attempts(api, owner_engine):
    u = api.user()
    ws, (b,) = api.setup_workspace(u)
    with db.scoped(u.account_id) as conn:
        jid = str(jobs.create(conn, u.account_id, "test.sleep", tenant_id=u.tenant_id, workspace_id=ws, brand_id=b,
                              payload={"steps": 1}, max_attempts=3)["id"])
    t0 = utcnow()
    claims = 0
    with owner_engine.begin() as c:
        for i in range(8):                       # 8 workers each claim and die (no heartbeat, lease 1 s)
            got = c.execute(text("SELECT job_id FROM bb_claim_job(:w, 1, :n)"),
                            {"w": f"crashy-{i}", "n": t0 + dt.timedelta(seconds=2 * i)}).first()
            claims += got is not None
    j = _job(owner_engine, jid)
    assert claims <= 3 and j["attempt"] <= 3, f"claimed {claims} times, attempt={j['attempt']}, state={j['state']}"


# ------------------------------------------------------------------ positive: fencing of DB effects

def test_stale_worker_cannot_finish_or_fail_a_job_it_lost(api, owner_engine, monkeypatch):
    """A worker that lost its lease neither marks success nor records a failure/backoff (DB effects are fenced by
    lease_owner under FOR UPDATE)."""
    u = api.user()
    ws, (b,) = api.setup_workspace(u)
    with db.scoped(u.account_id) as conn:
        jid = str(jobs.create(conn, u.account_id, "test.boom", tenant_id=u.tenant_id, workspace_id=ws, brand_id=b)["id"])
    gate = threading.Event()
    entered = threading.Event()

    def boom(ctx, job):
        if threading.current_thread().name == "stale":
            entered.set()
            gate.wait(20)
            raise RuntimeError("late failure of a stale worker")
        return {"kind": "x", "id": ctx.job_id, "rev": 1, "sha256": "0" * 64}

    monkeypatch.setitem(jobs.HANDLERS, "test.boom", boom)
    monkeypatch.setattr(settings(), "job_lease_s", 1)
    t = threading.Thread(target=jobs.run_once, args=("S",), name="stale", daemon=True)
    t.start()
    assert entered.wait(10)
    time.sleep(1.5)
    assert jobs.run_once("F") == jid
    before = _job(owner_engine, jid)
    assert before["state"] == "succeeded"
    gate.set()
    t.join(10)
    after = _job(owner_engine, jid)
    assert (after["state"], after["version"], after["attempt"], after["error"]) == \
           (before["state"], before["version"], before["attempt"], before["error"])


# ------------------------------------------------------------------ QA-F5: worker frozen inside a transaction

@pytest.mark.xfail(strict=True, reason="QA-F5: a worker frozen inside its heartbeat transaction keeps the job row "
                                       "locked; bb_claim_job skips locked rows (SKIP LOCKED) and no idle-in-transaction "
                                       "timeout exists, so lease expiry never lets a replacement take over")
def test_replacement_takes_over_when_stale_worker_froze_inside_a_transaction(api, owner_engine, monkeypatch):
    u = api.user()
    ws, (b,) = api.setup_workspace(u)
    with db.scoped(u.account_id) as conn:
        jid = str(jobs.create(conn, u.account_id, "test.sleep", tenant_id=u.tenant_id, workspace_id=ws, brand_id=b,
                              payload={"steps": 2, "step_s": 0.05})["id"])
    monkeypatch.setattr(settings(), "job_lease_s", 1)
    real_update = jobs.update
    entered, release = threading.Event(), threading.Event()

    def update(conn, job_id, **fields):
        if threading.current_thread().name == "frozen" and "lease_until" in fields and not release.is_set():
            entered.set()                       # SIGSTOP equivalent: inside the heartbeat tx, row lock held
            release.wait(30)
        return real_update(conn, job_id, **fields)

    monkeypatch.setattr(jobs, "update", update)
    t = threading.Thread(target=jobs.run_once, args=("frozen",), name="frozen", daemon=True)
    t.start()
    try:
        assert entered.wait(10)
        time.sleep(1.5)                         # lease expired
        deadline, got = time.monotonic() + 8, None
        while time.monotonic() < deadline and got is None:
            got = jobs.run_once("rescuer")
            time.sleep(0.2)
        assert got == jid, "no replacement could claim the job after its lease expired"
    finally:
        release.set()
        t.join(20)
