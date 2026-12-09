"""PH03-E02 — identity, idempotency under concurrency, exact ACK, outbox atomicity and RLS (independent cases).

Targeted adversarial cases the author's suite does not already state: reuse detection bound to the session family
only, device-binding precedence, concurrent identical sync ops and HTTP requests, ACK of a retried op after the entity
moved on, outbox/job atomicity on rollback, relay failure durability, RLS of the application role with no actor and
with a forged actor setting, and SECURITY DEFINER helpers that must not widen access."""
from __future__ import annotations

import concurrent.futures
import threading

import httpx
import pytest
from sqlalchemy import exc as sa_exc
from sqlalchemy import text

from blueberry_server import db, jobs, relay
from blueberry_server.contract import sha256_of
from helpers import assert_problem, content, new_id, op_create, op_update

jobs.load_handlers()


# ------------------------------------------------------------------ identity

def test_refresh_reuse_revokes_only_that_session_family(api, http):
    u = api.user()
    other = api.session(u, new_id())                              # second device, same account
    r = http.post("/auth/refresh", json={"refresh_token": u.refresh, "device_id": u.device_id})
    assert r.status_code == 200
    # replaying the rotated token from ANOTHER device id is still reuse (checked before device binding)
    assert_problem(http.post("/auth/refresh", json={"refresh_token": u.refresh, "device_id": other.device_id}),
                   "session_revoked", 401)
    assert_problem(http.get("/me", headers={"Authorization": "Bearer " + r.json()["access_token"]}),
                   "session_revoked", 401)
    assert http.get("/me", headers=other.h).status_code == 200               # other device unaffected
    assert http.post("/auth/refresh", json={"refresh_token": other.refresh, "device_id": other.device_id}).status_code == 200


def test_unknown_malformed_and_foreign_tokens_are_uniform(api, http):
    u, v = api.user(), api.user()
    bad = [None, "Basic abc", "Bearer x", "Bearer bbrt_" + "x" * 40, "Bearer bbat_" + "x" * 200, "Bearer bbat_unknown"]
    for h in bad:
        r = http.get("/me", headers={"Authorization": h} if h else {})
        assert_problem(r, "unauthenticated", 401)
    # a refresh token presented as an access token, and v's refresh token presented with u's device: never cross over
    assert_problem(http.get("/me", headers={"Authorization": "Bearer " + u.refresh}), "unauthenticated", 401)
    assert_problem(http.post("/auth/refresh", json={"refresh_token": v.refresh, "device_id": u.device_id}),
                   "session_revoked", 401)
    assert http.get("/me", headers=u.h).status_code == 200


def test_session_revocation_is_immediate_for_every_entry_point(api, http):
    u = api.user()
    ws, (b,) = api.setup_workspace(u)
    other = api.session(u, new_id())
    assert http.delete(f"/auth/sessions/{other.session_id}", headers=u.h).status_code == 204
    for method, path, kw in [("GET", "/me", {}), ("GET", f"/workspaces/{ws}/entities", {}),
                             ("GET", "/events", {"params": {"workspace_id": ws}}),
                             ("POST", "/account/export", {"headers_extra": True})]:
        h = dict(other.hk() if kw.pop("headers_extra", False) else other.h)
        assert_problem(http.request(method, path, headers=h, **kw), "session_revoked", 401)


# ------------------------------------------------------------------ idempotency under concurrency

def test_concurrent_identical_sync_op_applies_once(api, base_url, owner_engine):
    u = api.user()
    ws, (b,) = api.setup_workspace(u)
    eid = new_id()
    op = op_create("content_item", eid, content("race"))
    body = {"device_id": u.device_id, "workspace_id": ws, "brand_id": b, "ops": [dict(op, seq=1)]}
    barrier = threading.Barrier(8)

    def go(_):
        with httpx.Client(base_url=base_url + "/api/v1", timeout=30) as c:
            barrier.wait()
            return c.post("/sync/push", json=body, headers=u.hk()).json()["results"][0]

    with concurrent.futures.ThreadPoolExecutor(8) as ex:
        res = list(ex.map(go, range(8)))
    accepted = [r for r in res if r["status"] == "accepted"]
    assert accepted and all(r["status"] in ("accepted", "retry") for r in res), res
    assert len({(r["acked_rev"], r["acked_sha256"]) for r in accepted}) == 1
    assert sum(1 for r in accepted if not r.get("duplicate")) == 1                 # exactly one original apply
    with owner_engine.begin() as c:
        assert c.execute(text("SELECT count(*) FROM entity_revisions WHERE id=:i"), {"i": eid}).scalar() == 1
        assert c.execute(text("SELECT count(*) FROM events WHERE type='sync.changed' AND stream=:s "
                              "AND (data->>'server_seq')::bigint = (SELECT server_seq FROM entity_heads WHERE id=:i)"),
                         {"s": f"scope:{ws}:{b}", "i": eid}).scalar() == 1


def test_concurrent_identical_http_request_creates_one_job(api, base_url, owner_engine):
    u = api.user()
    key = f"k-{new_id()}"
    barrier = threading.Barrier(8)

    def go(_):
        with httpx.Client(base_url=base_url + "/api/v1", timeout=30) as c:
            barrier.wait()
            r = c.post("/account/export", headers=u.hk(key))
            return r.status_code, (r.json().get("id") if r.status_code == 202 else r.json()["code"])

    with concurrent.futures.ThreadPoolExecutor(8) as ex:
        res = list(ex.map(go, range(8)))
    ok = {v for s, v in res if s == 202}
    assert len(ok) == 1 and all(s == 202 or v == "idempotency_in_progress" for s, v in res), res
    with owner_engine.begin() as c:
        assert c.execute(text("SELECT count(*) FROM jobs WHERE account_id=:a AND kind='account.export'"),
                         {"a": u.account_id}).scalar() == 1


def test_idempotency_key_scoped_per_endpoint_and_account(api, http):
    u, v = api.user(), api.user()
    key = f"k-{new_id()}"
    a = http.post("/account/export", headers=u.hk(key))
    b = http.post("/account/export", headers=v.hk(key))                      # another account, same key: independent
    assert a.status_code == b.status_code == 202 and a.json()["id"] != b.json()["id"]
    again = http.post("/account/export", headers=u.hk(key))
    assert again.status_code == 202 and again.json()["id"] == a.json()["id"]   # stored response replayed


def test_retried_op_after_entity_moved_on_acks_the_original_revision(api, http):
    u = api.user()
    ws, (b,) = api.setup_workspace(u)
    eid = new_id()
    d1, d2 = content("v1"), content("v2")
    op1 = op_create("content_item", eid, d1)
    r1 = api.push(u, ws, b, [dict(op1)]).json()["results"][0]
    assert r1["status"] == "accepted" and r1["acked_rev"] == 1
    r2 = api.push(u, ws, b, [op_update("content_item", eid, 1, sha256_of(d1), d2)]).json()["results"][0]
    assert r2["acked_rev"] == 2
    rr = api.push(u, ws, b, [dict(op1)]).json()["results"][0]                  # lost-ACK retry of op1
    assert rr["status"] == "accepted" and rr.get("duplicate") is True
    assert (rr["acked_rev"], rr["acked_sha256"]) == (1, sha256_of(d1))         # exact original ACK, not the head
    q = {"device_id": u.device_id, "workspace_id": ws,
         "ops": [{"op_id": op1["op_id"], "idempotency_key": op1["idempotency_key"], "entity": "content_item",
                  "entity_id": eid, "entity_rev": 1, "sha256": sha256_of(d1), "op": "create"}]}
    rec = http.post("/sync/reconcile", json=q, headers=u.h)
    assert rec.status_code == 200, rec.text
    st = rec.json()["results"][0]
    assert st["state"] == "applied" and st["acked_rev"] == 1


# ------------------------------------------------------------------ outbox and relay

def test_job_and_outbox_roll_back_together(api, owner_engine):
    u = api.user()
    with pytest.raises(RuntimeError):
        with db.scoped(u.account_id) as conn:
            jid = str(jobs.create(conn, u.account_id, "test.sleep")["id"])
            raise RuntimeError("request failed after creating the job")
    with owner_engine.begin() as c:
        assert c.execute(text("SELECT count(*) FROM jobs WHERE id=:i"), {"i": jid}).scalar() == 0
        assert c.execute(text("SELECT count(*) FROM outbox WHERE payload->>'job_id' = :i"), {"i": jid}).scalar() == 0


def test_relay_failure_keeps_rows_for_redelivery(api, owner_engine):
    u = api.user()
    with db.scoped(u.account_id) as conn:
        jid = str(jobs.create(conn, u.account_id, "test.sleep")["id"])

    def broken(_):
        raise ConnectionError("broker down")

    sent = []
    relay.relay_once(publish_wake=broken, dispatch_job=broken)
    with owner_engine.begin() as c:
        row = c.execute(text("SELECT * FROM outbox WHERE payload->>'job_id' = :i"), {"i": jid}).mappings().first()
    assert row["published_at"] is None and row["attempts"] == 1
    relay.relay_once(publish_wake=lambda p: None, dispatch_job=sent.append)
    assert {"job_id": jid} in sent
    with owner_engine.begin() as c:
        assert c.execute(text("SELECT published_at FROM outbox WHERE id=:i"), {"i": row["id"]}).scalar() is not None


# ------------------------------------------------------------------ RLS of the application role

def test_app_role_without_actor_sees_no_scoped_rows(api, owner_engine):
    u = api.user()
    ws, (b,) = api.setup_workspace(u)
    api.push(u, ws, b, [op_create("content_item", new_id(), content("secret"))])
    with db.system() as conn:
        for t in ("workspace_links", "brands", "entity_heads", "entity_revisions", "events", "stream_heads", "jobs",
                  "objects", "idempotency_records", "tenants", "deletion_requests"):
            assert db.one(conn, f"SELECT count(*) AS n FROM {t}")["n"] == 0, t
    with owner_engine.begin() as c:
        flags = c.execute(text("""SELECT relname, relrowsecurity, relforcerowsecurity FROM pg_class
                                  WHERE relname IN ('workspace_links','brands','entity_heads','entity_revisions','events',
                                  'stream_heads','jobs','objects','upload_consents','purge_markers','derived_index',
                                  'idempotency_records','tenants','deletion_requests')""")).all()
        assert all(r[1] and r[2] for r in flags), flags
        app = c.execute(text("SELECT rolsuper, rolbypassrls FROM pg_roles WHERE rolname='blueberry_app'")).one()
        assert tuple(app) == (False, False)


def test_app_role_actor_setting_of_a_non_member_reveals_nothing(api):
    u, v = api.user(), api.user()
    ws, (b,) = api.setup_workspace(u)
    with db.scoped(v.account_id) as conn:
        assert db.one(conn, "SELECT count(*) AS n FROM entity_heads WHERE workspace_id=:w", w=ws)["n"] == 0
        assert db.one(conn, "SELECT bb_visible(:t, NULL) AS x", t=u.tenant_id)["x"] is False
        with pytest.raises(sa_exc.DBAPIError):           # bb_append_event refuses a scope outside the caller
            db.exec_(conn, "SELECT bb_append_event(:t, :w, NULL, 'sync.changed', '{}'::jsonb, false, now())",
                     t=u.tenant_id, w=ws)
    with pytest.raises(sa_exc.DBAPIError):               # memberships are not writable by the application role
        with db.scoped(v.account_id) as conn:
            db.exec_(conn, "INSERT INTO memberships (tenant_id, account_id, role, created_at) VALUES (:t, :a, 'owner', now())",
                     t=u.tenant_id, a=v.account_id)
    with pytest.raises(sa_exc.DBAPIError):               # purge helper refuses without a due deletion request
        with db.scoped(v.account_id) as conn:
            db.exec_(conn, "SELECT bb_purge_account(:a)", a=u.account_id)


def test_brand_restricted_member_cannot_reach_other_brand_through_any_table(api, owner_engine):
    owner = api.user()
    ws, (b1, b2) = api.setup_workspace(owner, brands=2)
    e2 = new_id()
    api.push(owner, ws, b2, [op_create("content_item", e2, content("brand two only"))])
    rm = api.user()
    api.add_member(owner.tenant_id, rm, "admin", [b1])
    with db.scoped(rm.account_id) as conn:
        assert db.one(conn, "SELECT count(*) AS n FROM entity_heads WHERE brand_id=:b", b=b2)["n"] == 0
        assert db.one(conn, "SELECT count(*) AS n FROM entity_revisions WHERE brand_id=:b", b=b2)["n"] == 0
        assert db.one(conn, "SELECT count(*) AS n FROM events WHERE event_brand_id=:b", b=b2)["n"] == 0
        assert db.one(conn, "SELECT count(*) AS n FROM stream_heads WHERE brand_id=:b", b=b2)["n"] == 0
        assert db.one(conn, "SELECT count(*) AS n FROM derived_index WHERE brand_id=:b", b=b2)["n"] == 0
        assert db.exec_(conn, "DELETE FROM entity_heads WHERE id=:i", i=e2).rowcount == 0
