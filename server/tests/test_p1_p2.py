"""Owner-approved contract proposals (2026-12-09), against real PostgreSQL/RLS, the live API and the real S3 store.

P-1  POST /account/export/{job_id}/download-intents: owner-only, succeeded and retained exports only, short-lived
     presigned URL on the private bucket, expiry/deletion/revocation, no cross-account existence oracle.
P-2  Job scope levels account / workspace / brand (Job.scope_level, Job.workspace_id; Job.scope unchanged for 1.0
     readers): authorization, isolation, polling, event routing, cancellation and deletion per level."""
from __future__ import annotations

import hashlib
import time

import httpx
import pytest
from sqlalchemy import exc as sa_exc
from sqlalchemy import text

from blueberry_server import config, db, jobs, lifecycle
from blueberry_server.config import settings
from blueberry_server.problems import utcnow
from helpers import assert_problem, assert_schema, content, new_id, op_create

jobs.load_handlers()


def _export(api, http, u, run=True):
    jid = http.post("/account/export", headers=u.hk()).json()["id"]
    if run:
        jobs.run_until_idle(10)
    return jid


def _get(url):
    return httpx.get(url, verify=settings().s3_ca_bundle or False, timeout=10)


# ------------------------------------------------------------------ P-1

def test_p1_download_intent_for_own_finished_export(api, http, s3):
    u = api.user()
    ws, (b,) = api.setup_workspace(u)
    api.push(u, ws, b, [op_create("content_item", new_id(), content("export me"))])
    jid = _export(api, http, u)
    job = http.get(f"/jobs/{jid}", headers=u.h).json()
    assert job["state"] == "succeeded" and job["scope_level"] == "account"
    r = http.post(f"/account/export/{jid}/download-intents", headers=u.h)
    assert r.status_code == 201, r.text
    intent = assert_schema("createAccountExportDownloadIntent", r, 201)
    assert intent["job_id"] == jid and intent["sha256"] == job["result_ref"]["sha256"]
    assert intent["download"]["url"].startswith(settings().s3_public_origin + "/")
    got = _get(intent["download"]["url"])
    assert got.status_code == 200
    assert hashlib.sha256(got.content).hexdigest() == intent["sha256"] and len(got.content) == intent["size"]
    assert got.headers["content-disposition"].startswith("attachment")
    assert u.account_id in got.text
    # the object itself stays private
    key = lifecycle.export_key(u.account_id, jid)   # R1: the committed attempt key
    assert _get(f"{settings().s3_public_origin}/{settings().s3_bucket}/{key}").status_code in (401, 403)


def test_p1_not_ready_failed_and_cancelled(api, http):
    u = api.user()
    queued = _export(api, http, u, run=False)
    r = http.post(f"/account/export/{queued}/download-intents", headers=u.h)
    assert_problem(r, "object_not_ready", 409)
    assert "retry-after" in r.headers
    assert http.post(f"/jobs/{queued}/cancel", headers=u.hk()).json()["state"] == "cancelled"
    assert_problem(http.post(f"/account/export/{queued}/download-intents", headers=u.h), "not_found", 404)


def test_p1_no_cross_account_access_or_existence_oracle(api, http):
    u, v = api.user(), api.user()
    jid = _export(api, http, u)
    unknown = assert_problem(http.post(f"/account/export/{new_id()}/download-intents", headers=v.h), "not_found", 404)
    foreign = assert_problem(http.post(f"/account/export/{jid}/download-intents", headers=v.h), "not_found", 404)
    strip = lambda p: {k: p[k] for k in p if k not in ("trace_id",)}
    assert strip(unknown) == strip(foreign)                               # indistinguishable
    # other job kinds of the owner are not exports either
    ws, (b,) = api.setup_workspace(u)
    with db.scoped(u.account_id) as conn:
        brand_job = str(jobs.create(conn, u.account_id, "test.sleep", tenant_id=u.tenant_id, workspace_id=ws, brand_id=b)["id"])
    assert_problem(http.post(f"/account/export/{brand_job}/download-intents", headers=u.h), "not_found", 404)
    assert http.post(f"/account/export/{jid}/download-intents").status_code == 401       # unauthenticated
    assert_problem(http.post("/account/export/not-a-uuid/download-intents", headers=u.h), "invalid_request", 400)


def test_p1_url_expiry_retention_and_revocation(api, http, s3, owner_engine, monkeypatch):
    from blueberry_server.lifecycle import sweep
    u = api.user()
    jid = _export(api, http, u)
    lim = dict(config.limits())
    lim["objects.download_url_ttl_s"] = 1
    monkeypatch.setattr(config, "limits", lambda: lim)
    intent = http.post(f"/account/export/{jid}/download-intents", headers=u.h).json()
    time.sleep(2.2)
    assert _get(intent["download"]["url"]).status_code in (400, 401, 403)           # short-lived URL expired
    lim["objects.download_url_ttl_s"] = 300
    fresh = http.post(f"/account/export/{jid}/download-intents", headers=u.h).json()
    assert _get(fresh["download"]["url"]).status_code == 200

    # retention.account_export_days: once past, 410 and the sweep deletes the file (the job record stays)
    days = config.limit("retention.account_export_days")
    with owner_engine.begin() as c:
        c.execute(text("UPDATE jobs SET finished_at = finished_at - make_interval(days => :d) WHERE id=:i"),
                  {"d": days, "i": jid})
    assert_problem(http.post(f"/account/export/{jid}/download-intents", headers=u.h), "entity_deleted", 410)
    stats = sweep()
    assert stats["exports"] == 1
    assert _get(fresh["download"]["url"]).status_code in (403, 404)                  # issued URL stops working
    u = api.session(u, u.device_id)                                                  # (sweep expired nothing here)
    assert http.get(f"/jobs/{jid}", headers=u.h).json()["state"] == "succeeded"
    # a file removed out of band is reported the same way
    jid2 = _export(api, http, u)
    s3.s3().delete_object(Bucket=settings().s3_bucket, Key=lifecycle.export_key(u.account_id, jid2))
    assert_problem(http.post(f"/account/export/{jid2}/download-intents", headers=u.h), "entity_deleted", 410)
    # revocation: a logged-out session cannot mint URLs
    assert http.post("/auth/logout", headers=u.h).status_code == 204
    assert http.post(f"/account/export/{jid2}/download-intents", headers=u.h).status_code == 401


# ------------------------------------------------------------------ P-2

def _team(api):
    owner = api.user()
    ws, (b1, b2) = api.setup_workspace(owner, brands=2)
    restricted = api.user()
    api.add_member(owner.tenant_id, restricted, "editor", [b1])
    return owner, ws, b1, b2, restricted


def test_p2_scope_levels_on_the_wire(api, http):
    owner, ws, b1, b2, _ = _team(api)
    acct = http.post("/account/export", headers=owner.hk())
    a = assert_schema("exportAccount", acct, 202)
    assert (a["scope"], a["scope_level"], a["workspace_id"]) == (None, "account", None)
    with db.scoped(owner.account_id) as conn:
        bj = jobs.job_json(jobs.create(conn, owner.account_id, "test.sleep", tenant_id=owner.tenant_id, workspace_id=ws, brand_id=b1))
    assert bj["scope"] == {"workspace_id": ws, "brand_id": b1} and bj["scope_level"] == "brand" and bj["workspace_id"] == ws
    r = http.delete(f"/workspaces/{ws}", headers=owner.hk())
    w = assert_schema("deleteServerWorkspace", r, 202)
    assert (w["scope"], w["scope_level"], w["workspace_id"]) == (None, "workspace", ws)   # no artificial brand
    # listing: workspace listing carries workspace + brand jobs; the account listing only account jobs
    lw = http.get("/jobs", params={"workspace_id": ws}, headers=owner.h)
    items = assert_schema("listJobs", lw, 200)["items"]
    assert {j["id"] for j in items} == {bj["id"], w["id"]}
    la = http.get("/jobs", headers=owner.h).json()["items"]
    assert [j["id"] for j in la] == [a["id"]]
    lb2 = http.get("/jobs", params={"workspace_id": ws, "brand_id": b2}, headers=owner.h).json()["items"]
    assert {j["id"] for j in lb2} == {w["id"]}                                    # workspace jobs on every brand view


def test_p2_workspace_job_event_routing_and_deletion(api, http, owner_engine):
    owner, ws, b1, b2, _ = _team(api)
    r = http.delete(f"/workspaces/{ws}", headers=owner.hk())
    jid = r.json()["id"]
    with owner_engine.begin() as c:
        streams = {s for (s,) in c.execute(text("""SELECT stream FROM events WHERE type='job.updated'
                                                   AND data->'job'->>'id' = :j"""), {"j": jid}).all()}
    assert streams == {f"scope:{ws}", f"scope:{ws}:{b1}", f"scope:{ws}:{b2}"}
    assert jobs.run_until_idle(10) >= 1
    g = assert_schema("getJob", http.get(f"/jobs/{jid}", headers=owner.h), 200)
    assert g["state"] == "succeeded" and g["scope_level"] == "workspace"
    with owner_engine.begin() as c:
        assert c.execute(text("SELECT count(*) FROM stream_heads WHERE workspace_id=:w"), {"w": ws}).scalar() == 0
        assert c.execute(text("SELECT count(*) FROM events WHERE stream LIKE :s"), {"s": f"scope:{ws}%"}).scalar() == 0
        assert c.execute(text("SELECT count(*) FROM jobs WHERE workspace_id=:w"), {"w": ws}).scalar() == 1   # only itself
    listed = http.get("/jobs", params={"workspace_id": ws}, headers=owner.h).json()["items"]
    assert [j["id"] for j in listed] == [jid]                                      # still pollable after deletion


def test_p2_authorization_and_isolation_per_level(api, http):
    owner, ws, b1, b2, restricted = _team(api)
    outsider = api.user()
    with db.scoped(owner.account_id) as conn:
        j_b2 = str(jobs.create(conn, owner.account_id, "test.sleep", tenant_id=owner.tenant_id, workspace_id=ws, brand_id=b2)["id"])
        j_ws = str(jobs.create(conn, owner.account_id, "test.sleep", tenant_id=owner.tenant_id, workspace_id=ws)["id"])
    j_acct = http.post("/account/export", headers=owner.hk()).json()["id"]
    # restricted member (brand b1 only): reads the workspace job, not the other brand's, never the owner's account job
    assert http.get(f"/jobs/{j_ws}", headers=restricted.h).status_code == 200
    assert_problem(http.get(f"/jobs/{j_b2}", headers=restricted.h), "not_found", 404)
    assert_problem(http.get(f"/jobs/{j_acct}", headers=restricted.h), "not_found", 404)
    seen = {j["id"] for j in http.get("/jobs", params={"workspace_id": ws, "brand_id": b1}, headers=restricted.h).json()["items"]}
    assert seen == {j_ws}
    # ...but may not act on the whole workspace
    assert_problem(http.post(f"/jobs/{j_ws}/cancel", headers=restricted.hk()), "forbidden", 403)
    # outsiders get 404 for every level
    for j in (j_ws, j_b2, j_acct):
        assert_problem(http.get(f"/jobs/{j}", headers=outsider.h), "not_found", 404)
        assert_problem(http.post(f"/jobs/{j}/cancel", headers=outsider.hk()), "not_found", 404)
    # the unrestricted owner cancels each level
    for j in (j_ws, j_b2, j_acct):
        assert http.post(f"/jobs/{j}/cancel", headers=owner.hk()).json()["state"] == "cancelled"


def test_p2_cancel_queued_workspace_deletion_keeps_workspace(api, http, owner_engine):
    owner, ws, b1, _, _ = _team(api)
    jid = http.delete(f"/workspaces/{ws}", headers=owner.hk()).json()["id"]
    assert http.post(f"/jobs/{jid}/cancel", headers=owner.hk()).json()["state"] == "cancelled"
    jobs.run_until_idle(5)
    assert http.get(f"/workspaces/{ws}/entities", headers=owner.h).status_code == 200
    with owner_engine.begin() as c:
        assert c.execute(text("SELECT state FROM workspace_links WHERE workspace_id=:w"), {"w": ws}).scalar() == "linked"


def test_p2_database_enforces_levels_and_immutability(api, owner_engine):
    owner, ws, b1, _, _ = _team(api)
    now = utcnow()
    with pytest.raises(sa_exc.IntegrityError):                      # a brand without a workspace is not a level
        with owner_engine.begin() as c:
            c.execute(text("""INSERT INTO jobs (id, account_id, tenant_id, workspace_id, brand_id, kind, state, payload,
                                                run_after, created_at, updated_at)
                              VALUES (:i, :a, :t, NULL, :b, 'x', 'queued', '{}', :n, :n, :n)"""),
                      {"i": new_id(), "a": owner.account_id, "t": owner.tenant_id, "b": b1, "n": now})
    with pytest.raises(sa_exc.IntegrityError):                      # a workspace of another tenant is refused (FK)
        with owner_engine.begin() as c:
            c.execute(text("""INSERT INTO jobs (id, account_id, tenant_id, workspace_id, kind, state, payload,
                                                run_after, created_at, updated_at)
                              VALUES (:i, :a, :t, :w, 'x', 'queued', '{}', :n, :n, :n)"""),
                      {"i": new_id(), "a": owner.account_id, "t": api.user().tenant_id, "w": ws, "n": now})
    with db.scoped(owner.account_id) as conn:
        jid = str(jobs.create(conn, owner.account_id, "test.sleep", tenant_id=owner.tenant_id, workspace_id=ws)["id"])
    with pytest.raises(sa_exc.DBAPIError):                          # scope is immutable
        with owner_engine.begin() as c:
            c.execute(text("UPDATE jobs SET brand_id=:b WHERE id=:i"), {"b": b1, "i": jid})
