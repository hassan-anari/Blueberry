"""PH03-E02 — independent acceptance of the owner-approved P-1 (export download intents) and P-2 (job scope levels).

Complements, without repeating, server/tests/test_p1_p2.py: URL lifetime value, retention boundaries, intra-tenant
(non-owner) access, signature tampering, purge-time behaviour of issued URLs, honest revocation semantics, and for P-2
the brand-restricted member's view over HTTP, SSE and RLS, role-level cancellation, version deduplication across
stream identities, and absence of cross-brand data in workspace-level jobs."""
from __future__ import annotations

import datetime as dt
import hashlib
import os
import time
import urllib.parse

import httpx
import pytest
from sqlalchemy import exc as sa_exc
from sqlalchemy import text

from blueberry_server import config, db, jobs, lifecycle
from blueberry_server.config import settings
from blueberry_server.problems import utcnow
from helpers import assert_problem, assert_schema, content, new_id, op_create

jobs.load_handlers()
CA = os.environ.get("BLUEBERRY_S3_CA_BUNDLE") or True
JOB_KEYS_1_1 = {"id", "kind", "scope", "scope_level", "workspace_id", "state", "progress", "stage", "attempt",
                "created_at", "updated_at", "finished_at", "result_ref", "error", "version"}


def _get(url):
    return httpx.get(url, verify=CA, timeout=15)


def _export(http, u):
    jid = http.post("/account/export", headers=u.hk()).json()["id"]
    jobs.run_until_idle(10)
    return jid


def _shift_finished(owner_engine, jid, delta: dt.timedelta):
    with owner_engine.begin() as c:
        c.execute(text("UPDATE jobs SET finished_at = :f WHERE id=:i"), {"f": utcnow() - delta, "i": jid})


def _intent(http, u, jid):
    return http.post(f"/account/export/{jid}/download-intents", headers=u.h)


# ================================================================== P-1

def test_p1_url_lifetime_is_the_contract_value_and_url_is_unauthenticated_get(api, http, s3):
    u = api.user()
    jid = _export(http, u)
    t0 = utcnow()
    r = _intent(http, u, jid)
    it = assert_schema("createAccountExportDownloadIntent", r, 201)
    q = urllib.parse.parse_qs(urllib.parse.urlparse(it["download"]["url"]).query)
    assert config.limit("objects.download_url_ttl_s") == 300
    assert q["X-Amz-Expires"] == ["300"]
    signed = dt.datetime.strptime(q["X-Amz-Date"][0], "%Y%m%dT%H%M%SZ").replace(tzinfo=dt.timezone.utc)
    assert abs((signed - t0).total_seconds()) < 5
    exp = dt.datetime.fromisoformat(it["download"]["expires_at"].replace("Z", "+00:00"))
    assert 295 <= (exp - t0).total_seconds() <= 305
    assert it["download"]["method"] == "GET" and "authorization" not in {k.lower() for k in it["download"]["headers"]}
    assert "X-Amz-Credential" in it["download"]["url"] and settings().s3_secret_key not in it["download"]["url"]
    got = httpx.get(it["download"]["url"], headers=it["download"]["headers"], verify=CA)   # no bearer to storage
    assert got.status_code == 200 and got.headers["content-type"].startswith("application/json")
    assert hashlib.sha256(got.content).hexdigest() == it["sha256"] and len(got.content) == it["size"]
    assert it["mime"] == "application/json" and it["display_name"].endswith(".json")


def test_p1_signature_cannot_be_retargeted_to_another_export(api, http, s3):
    u, v = api.user(), api.user()
    ju, jv = _export(http, u), _export(http, v)
    url = _intent(http, u, ju).json()["download"]["url"]
    # VALIDATION COPY (PH03-F02, R1): exports are stored under per-attempt keys, so both keys are taken from the
    # committed references instead of the old fixed layout. Original:
    #   url.replace(f"accounts/{u.account_id}/exports/{ju}.json", f"accounts/{v.account_id}/exports/{jv}.json")
    from blueberry_server import lifecycle
    forged = url.replace(lifecycle.export_key(u.account_id, ju), lifecycle.export_key(v.account_id, jv))
    assert forged != url
    assert _get(forged).status_code in (400, 403)
    # and the bucket refuses unsigned listing of the export prefix
    lst = _get(f"{settings().s3_public_origin}/{settings().s3_bucket}?list-type=2&prefix=accounts/")
    assert lst.status_code in (401, 403)


def test_p1_same_tenant_admin_cannot_download_the_owners_export(api, http, s3):
    """Tenant membership grants no access to another member's account-level export (owner-only, no oracle)."""
    owner = api.user()
    ws, (b,) = api.setup_workspace(owner)
    admin = api.user()
    api.add_member(owner.tenant_id, admin, "admin", None)          # unrestricted, highest non-owner role
    jid = _export(http, owner)
    a = assert_problem(_intent(http, admin, jid), "not_found", 404)
    unk = assert_problem(_intent(http, admin, new_id()), "not_found", 404)
    assert {k: v for k, v in a.items() if k != "trace_id"} == {k: v for k, v in unk.items() if k != "trace_id"}
    assert_problem(http.get(f"/jobs/{jid}", headers=admin.h), "not_found", 404)
    assert jid not in {j["id"] for j in http.get("/jobs", headers=admin.h).json()["items"]}


@pytest.mark.parametrize("state,code,status", [("running", "object_not_ready", 409),
                                                ("cancel_requested", "object_not_ready", 409),
                                                ("failed", "not_found", 404),
                                                ("cancelled", "not_found", 404)])
def test_p1_state_matrix(api, http, owner_engine, state, code, status):
    u = api.user()
    jid = http.post("/account/export", headers=u.hk()).json()["id"]
    with owner_engine.begin() as c:
        c.execute(text("UPDATE jobs SET state=:s, finished_at = CASE WHEN :s IN ('failed','cancelled') THEN now() END "
                       "WHERE id=:i"), {"s": state, "i": jid})
    r = _intent(http, u, jid)
    assert_problem(r, code, status)
    if status == 409:
        assert int(r.headers["retry-after"]) >= 1


def test_p1_seven_day_retention_boundary_and_sweep(api, http, owner_engine, s3):
    u = api.user()
    jid = _export(http, u)
    days = config.limit("retention.account_export_days")
    assert days == 7
    _shift_finished(owner_engine, jid, dt.timedelta(days=7) - dt.timedelta(minutes=2))
    assert _intent(http, u, jid).status_code == 201                          # just inside the window
    assert lifecycle.sweep()["exports"] == 0                                  # sweep keeps it
    _shift_finished(owner_engine, jid, dt.timedelta(days=7, seconds=1))
    assert_problem(_intent(http, u, jid), "entity_deleted", 410)              # just outside
    key = lifecycle.export_key(u.account_id, jid)
    assert s3.s3().head_object(Bucket=settings().s3_bucket, Key=key)          # 410 is time-based, before the sweep
    assert lifecycle.sweep()["exports"] == 1
    with pytest.raises(Exception):
        s3.s3().head_object(Bucket=settings().s3_bucket, Key=key)
    assert http.get(f"/jobs/{jid}", headers=u.h).json()["state"] == "succeeded"   # the job record stays


def test_p1_revocation_semantics_are_as_documented(api, http, owner_engine, s3, monkeypatch):
    """Logout / session revocation stops NEW intents (401) but does NOT revoke an already issued presigned URL, which
    stays valid until its 300 s expiry. Account purge deletes the object, which ends every issued URL."""
    u = api.user()
    jid = _export(http, u)
    url = _intent(http, u, jid).json()["download"]["url"]
    assert http.post("/auth/logout", headers=u.h).status_code == 204
    assert _intent(http, u, jid).status_code == 401
    assert _get(url).status_code == 200            # documented limitation: no immediate revocation of issued URLs

    u = api.session(u, new_id())
    url2 = _intent(http, u, jid).json()["download"]["url"]
    lim = dict(config.limits())
    lim["retention.account_deletion_grace_days"] = 0
    monkeypatch.setattr(config, "limits", lambda: lim)
    r = http.post("/account/deletion", json={"password": u.password}, headers=u.hk())
    assert r.status_code == 202
    assert _intent(http, u, jid).status_code == 201          # export stays available during the grace period
    time.sleep(0.05)
    jobs.run_until_idle(20)
    assert _get(url).status_code in (403, 404) and _get(url2).status_code in (403, 404)
    assert http.post(f"/account/export/{jid}/download-intents", headers=u.h).status_code == 401


def test_p1_each_intent_is_audited_without_url_material(api, http, owner_engine, s3):
    u = api.user()
    jid = _export(http, u)
    for _ in range(2):
        assert _intent(http, u, jid).status_code == 201
    with owner_engine.begin() as c:
        rows = c.execute(text("SELECT * FROM audit_log WHERE account_id=:a AND action='account.export_download_intent'"),
                         {"a": u.account_id}).mappings().all()
    assert len(rows) == 2
    assert all("X-Amz" not in str(dict(r)) for r in rows)


# ================================================================== P-2

def _team(api, http):
    owner = api.user()
    ws, (b1, b2) = api.setup_workspace(owner, brands=2)
    restricted = api.user()
    api.add_member(owner.tenant_id, restricted, "editor", [b1])
    return owner, ws, b1, b2, restricted


def _sleep_job(u, ws, b=None, payload=None):
    with db.scoped(u.account_id) as conn:
        return str(jobs.create(conn, u.account_id, "test.sleep", tenant_id=u.tenant_id, workspace_id=ws, brand_id=b,
                               payload=payload or {})["id"])


def test_p2_restricted_member_view_over_http(api, http):
    owner, ws, b1, b2, rm = _team(api, http)
    j_ws, j_b1, j_b2 = _sleep_job(owner, ws), _sleep_job(owner, ws, b1), _sleep_job(owner, ws, b2)
    seen = {j["id"] for j in http.get("/jobs", params={"workspace_id": ws}, headers=rm.h).json()["items"]}
    assert seen == {j_ws, j_b1}                                               # never the other brand's job
    assert_problem(http.get("/jobs", params={"workspace_id": ws, "brand_id": b2}, headers=rm.h), "not_found", 404)
    assert_problem(http.get(f"/jobs/{j_b2}", headers=rm.h), "not_found", 404)
    assert http.get(f"/jobs/{j_b1}", headers=rm.h).status_code == 200
    # the 1.1 job body carries no payload and no result of another brand
    body = http.get(f"/jobs/{j_ws}", headers=rm.h).json()
    assert set(body) == JOB_KEYS_1_1 and body["result_ref"] is None
    # an outsider gets the same 404 for a real workspace as for an unknown one
    out = api.user()
    a = assert_problem(http.get("/jobs", params={"workspace_id": ws}, headers=out.h), "not_found", 404)
    b = assert_problem(http.get("/jobs", params={"workspace_id": new_id()}, headers=out.h), "not_found", 404)
    assert {k: v for k, v in a.items() if k != "trace_id"} == {k: v for k, v in b.items() if k != "trace_id"}


def test_p2_restricted_member_view_under_rls(api, http, owner_engine):
    """Database defence in depth, as the application role with the restricted member as actor."""
    owner, ws, b1, b2, rm = _team(api, http)
    j_ws, j_b2 = _sleep_job(owner, ws), _sleep_job(owner, ws, b2)
    acct = http.post("/account/export", headers=owner.hk()).json()["id"]
    with db.scoped(rm.account_id) as conn:
        visible = {str(r["id"]) for r in db.all_(conn, "SELECT id FROM jobs")}
        assert j_ws in visible and j_b2 not in visible and acct not in visible
        assert db.exec_(conn, "UPDATE jobs SET stage='x' WHERE id=:i", i=j_b2).rowcount == 0
    with pytest.raises(sa_exc.DBAPIError):               # RLS WITH CHECK: cannot create a job in another brand
        with db.scoped(rm.account_id) as conn:
            jobs.create(conn, rm.account_id, "test.sleep", tenant_id=owner.tenant_id, workspace_id=ws, brand_id=b2)
    with pytest.raises(sa_exc.DBAPIError):               # scope immutability holds for the application role too
        with db.scoped(owner.account_id) as conn:
            db.exec_(conn, "UPDATE jobs SET brand_id=:b WHERE id=:i", b=b1, i=j_ws)
    with pytest.raises(sa_exc.DBAPIError):               # account-level jobs cannot be adopted into a tenant
        with db.scoped(owner.account_id) as conn:
            db.exec_(conn, "UPDATE jobs SET tenant_id=:t, workspace_id=:w WHERE id=:i", t=owner.tenant_id, w=ws, i=acct)


def test_p2_events_route_by_level_and_versions_deduplicate(api, http, owner_engine):
    owner, ws, b1, b2, rm = _team(api, http)
    j_ws, j_b2 = _sleep_job(owner, ws), _sleep_job(owner, ws, b2)
    with db.scoped(owner.account_id) as conn:
        for j in (j_ws, j_b2):
            jobs.update(conn, j, stage="s1")
            jobs.update(conn, j, stage="s2")
    with owner_engine.begin() as c:
        rows = c.execute(text("""SELECT stream, seq, data->'job'->>'id' AS j, (data->'job'->>'version')::int AS v
                                 FROM events WHERE type='job.updated' ORDER BY stream, seq""")).mappings().all()
    by = {}
    for r in rows:
        by.setdefault(r["j"], {}).setdefault(r["stream"], []).append(r["v"])
    assert set(by[j_ws]) == {f"scope:{ws}", f"scope:{ws}:{b1}", f"scope:{ws}:{b2}"}
    assert set(by[j_b2]) == {f"scope:{ws}", f"scope:{ws}:{b2}"}               # never on b1's stream
    for j in (j_ws, j_b2):
        seqs = list(by[j].values())
        assert all(s == [1, 2, 3] for s in seqs), by[j]      # same versions on every identity, strictly increasing
    # the restricted member's brand stream carries the workspace job, not the other brand's job (RLS on events)
    with db.scoped(rm.account_id) as conn:
        mine = {r["j"] for r in db.all_(conn, "SELECT data->'job'->>'id' AS j FROM events WHERE type='job.updated'")}
    assert mine == {j_ws}
    assert http.get("/events", params={"workspace_id": ws}, headers=rm.h).status_code == 403


def test_p2_cancel_authorization_by_role_and_level(api, http):
    owner, ws, b1, b2, rm = _team(api, http)
    viewer, reviewer = api.user(), api.user()
    api.add_member(owner.tenant_id, viewer, "viewer", None)
    api.add_member(owner.tenant_id, reviewer, "reviewer", None)
    j_ws, j_b1 = _sleep_job(owner, ws), _sleep_job(owner, ws, b1)
    for who in (viewer, reviewer):
        assert http.get(f"/jobs/{j_ws}", headers=who.h).status_code == 200
        assert_problem(http.post(f"/jobs/{j_ws}/cancel", headers=who.hk()), "forbidden", 403)
        assert_problem(http.post(f"/jobs/{j_b1}/cancel", headers=who.hk()), "forbidden", 403)
    assert_problem(http.post(f"/jobs/{j_ws}/cancel", headers=rm.hk()), "forbidden", 403)     # restricted: never
    assert http.post(f"/jobs/{j_b1}/cancel", headers=rm.hk()).json()["state"] == "cancelled"  # own brand: write ok


# VALIDATION COPY: strict-xfail marker for QA-F4 removed (defect fixed in PH03-F02); assertion unchanged
def test_p2_workspace_delete_cancel_requires_the_requesting_permissions(api, http):
    owner, ws, b1, b2, _ = _team(api, http)
    editor = api.user()
    api.add_member(owner.tenant_id, editor, "editor", None)                  # unrestricted, has delete, no link
    assert_problem(http.delete(f"/workspaces/{ws}", headers=editor.hk()), "forbidden", 403)
    jid = http.delete(f"/workspaces/{ws}", headers=owner.hk()).json()["id"]
    assert_problem(http.post(f"/jobs/{jid}/cancel", headers=editor.hk()), "forbidden", 403)


def test_p2_workspace_job_after_deletion_for_every_member(api, http, owner_engine):
    owner, ws, b1, b2, rm = _team(api, http)
    jid = http.delete(f"/workspaces/{ws}", headers=owner.hk()).json()["id"]
    jobs.run_until_idle(10)
    for who in (owner, rm):
        g = assert_schema("getJob", http.get(f"/jobs/{jid}", headers=who.h), 200)
        assert (g["state"], g["scope_level"], g["workspace_id"], g["scope"]) == ("succeeded", "workspace", ws, None)
        assert [j["id"] for j in http.get("/jobs", params={"workspace_id": ws}, headers=who.h).json()["items"]] == [jid]
    assert_problem(http.post(f"/jobs/{jid}/cancel", headers=owner.hk()), "revision_conflict", 409)
    with owner_engine.begin() as c:
        n = c.execute(text("SELECT count(*) FROM events WHERE data->'job'->>'id' = :j"), {"j": jid}).scalar()
    assert n == 0                                       # no events once the workspace (and its streams) is gone


def test_p2_brand_filtered_listing_after_workspace_deletion(api, http):
    """Observation QA-O1 (Low): after the purge the brand registry is gone, so `GET /jobs?workspace_id=&brand_id=`
    answers 404 although the finished workspace job stays pollable by id and by the unfiltered workspace listing."""
    owner, ws, b1, b2, rm = _team(api, http)
    jid = http.delete(f"/workspaces/{ws}", headers=owner.hk()).json()["id"]
    jobs.run_until_idle(10)
    r = http.get("/jobs", params={"workspace_id": ws, "brand_id": b1}, headers=rm.h)
    assert r.status_code == 404                                   # recorded behaviour (desktop: poll by id)
    assert http.get(f"/jobs/{jid}", headers=rm.h).status_code == 200
