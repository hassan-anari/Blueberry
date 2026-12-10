"""F3: revisions, direct entity REST, exact ACK, idempotency, conflicts, concurrency, bounded pull with snapshot
resume, revision evidence, reconciliation after idempotency expiry, durable outbox and derived-data invalidation."""
import concurrent.futures
import uuid

import httpx
from sqlalchemy import text

from blueberry_server import db, domain
from blueberry_server.contract import TOMBSTONE_SHA256, sha256_of
from helpers import assert_problem, assert_schema, content, new_id, op_create, op_delete, op_update


def _setup(api):
    u = api.user()
    ws, (b,) = api.setup_workspace(u)
    return u, ws, b


def test_rest_create_read_update_delete(api, http):
    u, ws, b = _setup(api)
    cid = new_id()
    data = content("REST item")
    body = {"workspace_id": ws, "brand_id": b, "data": data, "base_sha256": None, "sha256": sha256_of(data)}
    r = http.put(f"/entities/content_item/{cid}", json=body, headers={**u.hk(), "If-None-Match": "*"})
    ent = assert_schema("putEntity", r, 201)
    assert r.headers["etag"] == '"rev-1"' and ent["rev"] == 1 and ent["parent_rev"] is None
    assert_problem(http.put(f"/entities/content_item/{cid}", json=body, headers=u.hk()), "precondition_required", 428)
    g = http.get(f"/entities/content_item/{cid}", headers=u.h)
    assert assert_schema("getEntity", g)["sha256"] == sha256_of(data)
    assert http.get(f"/entities/content_item/{cid}", headers={**u.h, "If-None-Match": '"rev-1"'}).status_code == 304
    d2 = content("REST item v2")
    up = {"workspace_id": ws, "brand_id": b, "data": d2, "base_sha256": ent["sha256"], "sha256": sha256_of(d2)}
    r = http.put(f"/entities/content_item/{cid}", json=up, headers={**u.hk(), "If-Match": '"rev-1"'})
    assert assert_schema("putEntity", r, 200)["rev"] == 2
    stale = http.put(f"/entities/content_item/{cid}", json=up, headers={**u.hk(), "If-Match": '"rev-1"'})
    p = assert_problem(stale, "revision_conflict", 409)
    assert p["current"]["rev"] == 2
    # immutable scope: moving to another brand is not an update of this entity
    assert_problem(http.delete(f"/entities/content_item/{cid}", headers=u.hk()), "precondition_required", 428)
    d = http.delete(f"/entities/content_item/{cid}", headers={**u.hk(), "If-Match": '"rev-2"'})
    tomb = assert_schema("deleteEntity", d, 200)
    assert tomb["rev"] == 3 and tomb["data"] is None and tomb["deleted_at"] and tomb["sha256"] == TOMBSTONE_SHA256
    assert_problem(http.get(f"/entities/content_item/{cid}", headers=u.h), "entity_deleted", 410)
    revs = assert_schema("listRevisions", http.get(f"/entities/content_item/{cid}/revisions", headers=u.h))
    assert [x["rev"] for x in revs["items"]] == [1, 2, 3]
    r1 = assert_schema("getRevision", http.get(f"/entities/content_item/{cid}/revisions/1", headers=u.h))
    assert r1["data"] == data
    # no resurrection: create with a used id conflicts
    again = http.put(f"/entities/content_item/{cid}", json=body, headers={**u.hk(), "If-None-Match": "*"})
    assert again.status_code == 409


def test_rest_is_idempotent_per_key(api, http):
    u, ws, b = _setup(api)
    cid = new_id()
    data = content()
    body = {"workspace_id": ws, "brand_id": b, "data": data, "base_sha256": None, "sha256": sha256_of(data)}
    h = {**u.hk("put-1"), "If-None-Match": "*"}
    r1 = http.put(f"/entities/content_item/{cid}", json=body, headers=h)
    r2 = http.put(f"/entities/content_item/{cid}", json=body, headers=h)
    assert r1.status_code == r2.status_code == 201 and r1.json() == r2.json() and r2.headers["etag"] == '"rev-1"'
    other = dict(body, data=content("different"))
    other["sha256"] = sha256_of(other["data"])
    assert_problem(http.put(f"/entities/content_item/{cid}", json=other, headers=h), "idempotency_key_reused", 409)


def test_push_validation(api, http):
    u, ws, b = _setup(api)
    cid = new_id()
    op = op_create("content_item", cid, content())
    op["sha256"] = "0" * 64
    r = api.push(u, ws, b, [op]).json()["results"][0]
    assert r["status"] == "rejected" and r["problem"]["errors"][0]["code"] == "hash_mismatch"
    bad = op_create("content_item", new_id(), {"title": "x", "stage": "not_a_stage"})
    assert api.push(u, ws, b, [bad]).json()["results"][0]["problem"]["code"] == "validation_failed"
    # ops must be in ascending seq
    o1, o2 = op_create("content_item", new_id(), content()), op_create("content_item", new_id(), content())
    o1["seq"], o2["seq"] = 2, 1
    assert_problem(api.push(u, ws, b, [o1, o2]), "validation_failed", 422)
    # device binding: a push must come from the session's device
    assert_problem(api.push(u, ws, b, [op_create("content_item", new_id(), content())], device=new_id()),
                   "validation_failed", 422)
    # immutable field change rejected
    doc = new_id()
    api.push(u, ws, b, [op_create("content_item", cid, content())])
    dd = {"content_id": cid, "doc_kind": "script", "schema": "blueberry.script.v1", "body": {}}
    api.push(u, ws, b, [op_create("document", doc, dd)])
    d2 = dict(dd, doc_kind="caption")
    r = api.push(u, ws, b, [op_update("document", doc, 1, sha256_of(dd), d2)]).json()["results"][0]
    assert r["problem"]["errors"][0]["code"] == "immutable"


def test_push_batch_key_replays_identical_response(api):
    u, ws, b = _setup(api)
    ops = [op_create("content_item", new_id(), content())]
    r1 = api.push(u, ws, b, ops, key="batch-1").json()
    r2 = api.push(u, ws, b, ops, key="batch-1").json()
    assert r1 == r2 and r1["results"][0]["duplicate"] is False
    r3 = api.push(u, ws, b, ops, key="batch-2").json()
    assert r3["results"][0]["duplicate"] is True and r3["results"][0]["acked_rev"] == 1


def test_concurrent_updates_one_wins_no_lww(api, base_url):
    u, ws, b = _setup(api)
    cid = new_id()
    d0 = content("base")
    api.push(u, ws, b, [op_create("content_item", cid, d0)])
    devices = [api.session(u, new_id()) for _ in range(4)]

    def go(i):
        s = devices[i]
        d = content(f"title {i}")
        op = op_update("content_item", cid, 1, sha256_of(d0), d)
        with httpx.Client(base_url=base_url + "/api/v1") as c:
            r = c.post("/sync/push", json={"device_id": s.device_id, "workspace_id": ws, "brand_id": b,
                                           "ops": [dict(op, seq=1)]}, headers=s.hk())
        return r.json()["results"][0]

    with concurrent.futures.ThreadPoolExecutor(4) as ex:
        res = list(ex.map(go, range(4)))
    statuses = sorted(r["status"] for r in res)
    assert statuses.count("accepted") == 1, res
    assert all(r["status"] in ("conflict", "retry") for r in res if r["status"] != "accepted"), res
    for r in res:
        if r["status"] == "conflict":
            assert r["reason"] == "stale_base" and r["server_head"]["rev"] == 2
            assert r["merge"]["possible"] is False          # same field: never merged


def test_changes_pagination_and_snapshot_resume(api, http):
    u, ws, b = _setup(api)
    ids = [new_id() for _ in range(7)]
    api.push(u, ws, b, [op_create("content_item", i, content(f"n{n}")) for n, i in enumerate(ids)])
    got, cursor = [], None
    while True:
        params = {"workspace_id": ws, "limit": 3}
        if cursor:
            params["cursor"] = cursor
        body = assert_schema("syncChanges", http.get("/sync/changes", params=params, headers=u.h))
        got += [e["id"] for e in body["changes"]]
        cursor = body["next_cursor"]
        assert len(body["changes"]) <= 3
        if not body["has_more"]:
            break
    assert set(ids) <= set(got) and len(got) == len(set(got))
    # snapshot: list heads with the watermark, then resume /sync/changes from it and see only later writes
    r = http.get(f"/workspaces/{ws}/entities", params={"limit": 200}, headers=u.h)
    page = assert_schema("listEntities", r)
    wm = int(r.headers["blueberry-sync-seq"])
    assert len(page["items"]) == 9
    later = new_id()
    api.push(u, ws, b, [op_create("content_item", later, content("later"))])
    resume = http.get("/sync/changes", params={"workspace_id": ws, "cursor": domain.sync_cursor_for(ws, None, wm)},
                      headers=u.h).json()
    assert [e["id"] for e in resume["changes"]] == [later]
    # a cursor bound to another query is refused; a tampered cursor is refused
    assert_problem(http.get("/sync/changes", params={"workspace_id": ws, "brand_id": b, "cursor": cursor}, headers=u.h),
                   "invalid_request", 400)
    assert_problem(http.get("/sync/changes", params={"workspace_id": ws, "cursor": cursor[:-2] + "AA"}, headers=u.h),
                   "invalid_request", 400)


def test_snapshot_required_after_purge_floor(api, http, owner_engine):
    u, ws, b = _setup(api)
    with owner_engine.begin() as c:
        c.execute(text("UPDATE workspace_links SET purge_floor_seq = 2 WHERE workspace_id=:w"), {"w": ws})
    old = domain.sync_cursor_for(ws, None, 1)
    assert_problem(http.get("/sync/changes", params={"workspace_id": ws, "cursor": old}, headers=u.h),
                   "snapshot_required", 409)


def test_evidence_survives_payload_purge_and_reconcile_after_expiry(api, http, owner_engine):
    u, ws, b = _setup(api)
    cid = new_id()
    d1 = content("v1")
    c_op = op_create("content_item", cid, d1)
    api.push(u, ws, b, [c_op])
    del_op = op_delete("content_item", cid, 1, sha256_of(d1))
    api.push(u, ws, b, [del_op])
    with owner_engine.begin() as c:
        c.execute(text("DELETE FROM idempotency_records"))
    with db.scoped(u.account_id) as conn:
        domain.purge_payloads(conn, "content_item", cid)
        ev = db.all_(conn, "SELECT * FROM entity_revisions WHERE id=:i ORDER BY rev", i=cid)
    assert [r["payload_purged"] for r in ev] == [True, True] and all(r["data"] is None for r in ev)
    assert domain.evidence_json(ev[0])["sha256"] == sha256_of(d1)
    q = lambda op: {k: op[k] for k in ("idempotency_key", "op_id", "entity", "entity_id", "entity_rev", "op", "sha256")}
    rec = http.post("/sync/reconcile", json={"workspace_id": ws, "device_id": u.device_id,
                                             "ops": [q(c_op), q(del_op)]}, headers=u.h)
    states = [x for x in assert_schema("syncReconcile", rec)["results"]]
    assert [s["state"] for s in states] == ["applied", "applied"]
    assert states[0]["evidence"] == "revision_history" and states[0]["server_head"]["deleted"] is True
    with db.scoped(u.account_id) as conn:
        domain.purge_entity(conn, "content_item", cid)
    rec = http.post("/sync/reconcile", json={"workspace_id": ws, "device_id": u.device_id, "ops": [q(c_op)]}, headers=u.h)
    one = rec.json()["results"][0]
    assert one["state"] == "indeterminate" and one["server_head"]["deleted"] is True
    # a purged id can never be re-created (no resurrection, no re-keying)
    r = api.push(u, ws, b, [op_create("content_item", cid, d1, key="again")]).json()["results"][0]
    assert r["problem"]["code"] == "id_collision"


def test_atomic_outbox_events_and_derived_index(api, owner_engine):
    u, ws, b = _setup(api)
    cid = new_id()
    d1 = content("searchable title")
    api.push(u, ws, b, [op_create("content_item", cid, d1)])
    with owner_engine.begin() as c:
        idx = c.execute(text("SELECT content FROM derived_index WHERE subject_id=:i"), {"i": cid}).all()
        outbox = c.execute(text("SELECT count(*) FROM outbox WHERE topic='stream.wake'")).scalar()
        streams = dict(c.execute(text("SELECT stream, last_seq FROM stream_heads WHERE workspace_id=:w"), {"w": ws}).all())
    assert idx == [("searchable title",)]
    assert outbox >= 3
    assert streams[f"scope:{ws}"] == 3 and streams[f"scope:{ws}:{b}"] == 2   # ws create precedes the brand stream
    api.push(u, ws, b, [op_delete("content_item", cid, 1, sha256_of(d1))])
    with owner_engine.begin() as c:
        assert c.execute(text("SELECT count(*) FROM derived_index WHERE subject_id=:i"), {"i": cid}).scalar() == 0


def test_failed_op_leaves_no_partial_state(api, owner_engine):
    u, ws, b = _setup(api)
    with owner_engine.begin() as c:
        before = c.execute(text("SELECT last_seq FROM workspace_links WHERE workspace_id=:w"), {"w": ws}).scalar()
        ev_before = c.execute(text("SELECT count(*) FROM events")).scalar()
    bad = op_create("content_item", new_id(), {"title": "", "stage": "draft"})
    assert api.push(u, ws, b, [bad]).json()["results"][0]["status"] == "rejected"
    with owner_engine.begin() as c:
        assert c.execute(text("SELECT last_seq FROM workspace_links WHERE workspace_id=:w"), {"w": ws}).scalar() == before
        assert c.execute(text("SELECT count(*) FROM events")).scalar() == ev_before
        assert c.execute(text("SELECT count(*) FROM idempotency_records WHERE key=:k"), {"k": bad["idempotency_key"]}).scalar() == 0
