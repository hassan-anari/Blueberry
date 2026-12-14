"""F2: tenant, workspace and brand isolation — API answers (404 without existence oracle, 403 for role) and the
database's own defence (RLS under the application role, composite foreign keys, immutable scope)."""
import pytest
from sqlalchemy import text
from sqlalchemy.exc import DBAPIError, IntegrityError

from blueberry_server import db
from blueberry_server.contract import sha256_of
from helpers import assert_problem, assert_schema, content, new_id, op_create, op_update


@pytest.fixture
def world(api, http):
    """Tenant A (owner a) with brands b1, b2 and a content item in each; tenant B (owner b); an editor of tenant A
    restricted to b1; a viewer of tenant A."""
    a, b, ed, vw = api.user(), api.user(), api.user(), api.user()
    ws, (b1, b2) = api.setup_workspace(a, brands=2)
    c1, c2 = new_id(), new_id()
    assert api.push(a, ws, b1, [op_create("content_item", c1, content("b1 item"))]).json()["results"][0]["status"] == "accepted"
    assert api.push(a, ws, b2, [op_create("content_item", c2, content("b2 item"))]).json()["results"][0]["status"] == "accepted"
    api.add_member(a.tenant_id, ed, "editor", [b1])
    api.add_member(a.tenant_id, vw, "viewer", None)
    wsb, _ = api.setup_workspace(b)
    return dict(a=a, b=b, ed=ed, vw=vw, ws=ws, b1=b1, b2=b2, c1=c1, c2=c2, wsb=wsb)


def test_cross_tenant_is_not_found_everywhere(world, http):
    w = world
    b = w["b"]
    for path in (f"/entities/content_item/{w['c1']}", f"/entities/content_item/{w['c1']}/revisions",
                 f"/entities/workspace/{w['ws']}"):
        assert_problem(http.get(path, headers=b.h), "not_found", 404)
    assert_problem(http.get("/sync/changes", params={"workspace_id": w["ws"]}, headers=b.h), "not_found", 404)
    assert_problem(http.get(f"/workspaces/{w['ws']}/entities", headers=b.h), "not_found", 404)
    assert_problem(http.get("/events", params={"workspace_id": w["ws"]}, headers=b.h), "not_found", 404)
    assert_problem(http.get("/jobs", params={"workspace_id": w["ws"]}, headers=b.h), "not_found", 404)
    assert_problem(http.get(f"/tenants/{w['a'].tenant_id}/members", headers=b.h), "not_found", 404)
    # an unknown id answers exactly the same (no existence oracle)
    assert_problem(http.get(f"/entities/content_item/{new_id()}", headers=b.h), "not_found", 404)
    ws_ids = {x["workspace_id"] for x in http.get("/workspaces", headers=b.h).json()["items"]}
    assert w["ws"] not in ws_ids and w["wsb"] in ws_ids


def test_cross_tenant_push_rejected_and_link_collides(world, api):
    w = world
    r = api.push(w["b"], w["ws"], w["b1"], [op_create("content_item", new_id(), content())]).json()["results"][0]
    assert r["status"] == "rejected" and r["problem"]["code"] == "not_found"
    _, r = api.link(w["b"], ws=w["ws"])
    assert_problem(r, "id_collision", 409)
    # creating with an id that exists in another tenant is an id_collision, never an adoption
    r = api.push(w["b"], w["wsb"], None, [op_create("brand", w["b1"], {"name": "x", "locale": "en", "archived_at": None})])
    assert r.json()["results"][0]["problem"]["code"] == "id_collision"


def test_same_workspace_cross_brand_restricted_member(world, http, api):
    w = world
    ed = w["ed"]
    assert http.get(f"/entities/content_item/{w['c1']}", headers=ed.h).status_code == 200
    assert_problem(http.get(f"/entities/content_item/{w['c2']}", headers=ed.h), "not_found", 404)
    # workspace-wide stream would carry other brands' events: forbidden; own brand stream: not found for b2
    assert_problem(http.get("/events", params={"workspace_id": w["ws"]}, headers=ed.h), "forbidden", 403)
    assert_problem(http.get("/events", params={"workspace_id": w["ws"], "brand_id": w["b2"]}, headers=ed.h), "not_found", 404)
    ch = assert_schema("syncChanges", http.get("/sync/changes", params={"workspace_id": w["ws"]}, headers=ed.h))
    brands = {e["brand_id"] for e in ch["changes"]}
    assert w["b2"] not in brands and w["b1"] in brands
    lst = http.get(f"/workspaces/{w['ws']}/entities", headers=ed.h).json()["items"]
    assert w["c2"] not in {e["id"] for e in lst}
    # writing into b2 is rejected as not_found; referencing b2's item from b1 is an unresolved dependency
    r = api.push(ed, w["ws"], w["b2"], [op_create("content_item", new_id(), content())]).json()["results"][0]
    assert r["problem"]["code"] == "not_found"
    brief = {"content_id": w["c2"], "topic": "t"}
    r = api.push(ed, w["ws"], w["b1"], [op_create("brief", new_id(), brief)]).json()["results"][0]
    assert r["status"] == "blocked" and r["reason"] == "dependency_missing"


def test_owner_cross_brand_reference_is_blocked(world, api):
    w = world
    r = api.push(w["a"], w["ws"], w["b1"], [op_create("brief", new_id(), {"content_id": w["c2"], "topic": "t"})])
    res = r.json()["results"][0]
    assert res["status"] == "blocked" and res["reason"] == "dependency_missing"
    ok = api.push(w["a"], w["ws"], w["b1"], [op_create("brief", new_id(), {"content_id": w["c1"], "topic": "t"})])
    assert ok.json()["results"][0]["status"] == "accepted"


def test_viewer_is_forbidden_to_write(world, api, http):
    w = world
    r = api.push(w["vw"], w["ws"], w["b1"], [op_create("content_item", new_id(), content())]).json()["results"][0]
    assert r["problem"]["code"] == "forbidden"
    assert http.get(f"/entities/content_item/{w['c1']}", headers=w["vw"].h).status_code == 200


def test_rls_hides_rows_even_without_application_checks(world):
    w = world
    with db.scoped(w["b"].account_id) as conn:
        assert db.one(conn, "SELECT count(*) AS n FROM entity_heads WHERE workspace_id=:w", w=w["ws"])["n"] == 0
        assert db.one(conn, "SELECT count(*) AS n FROM events WHERE stream LIKE :s", s=f"scope:{w['ws']}%")["n"] == 0
        assert db.exec_(conn, "UPDATE entity_heads SET updated_at=now() WHERE workspace_id=:w", w=w["ws"]).rowcount == 0
    with db.scoped(w["ed"].account_id) as conn:
        brands = {str(r["brand_id"]) for r in db.all_(conn, "SELECT brand_id FROM entity_heads WHERE brand_id IS NOT NULL")}
        assert brands == {w["b1"]}
        # events of brand b2 are invisible to the b1-restricted editor, even on the workspace-wide stream rows
        assert db.one(conn, "SELECT count(*) AS n FROM events WHERE event_brand_id=:b", b=w["b2"])["n"] == 0
    with db.scoped(w["a"].account_id) as conn:
        assert db.one(conn, "SELECT count(*) AS n FROM entity_heads WHERE workspace_id=:w", w=w["ws"])["n"] >= 5


def test_rls_blocks_cross_tenant_insert(world):
    w = world
    with pytest.raises(DBAPIError):
        with db.scoped(w["b"].account_id) as conn:
            db.exec_(conn, """INSERT INTO entity_heads (kind, id, tenant_id, workspace_id, brand_id, rev, sha256, created_at,
                                  updated_at, data, server_seq) VALUES ('content_item', :i, :t, :w, :b, 1, :s, now(), now(),
                                  '{}'::jsonb, 1)""", i=new_id(), t=w["a"].tenant_id, w=w["ws"], b=w["b1"], s="0" * 64)


def test_composite_fk_pins_brand_to_workspace(world, owner_engine):
    """Even the owner role (BYPASSRLS) cannot attach a row to a brand of another workspace or tenant."""
    w = world
    with pytest.raises(IntegrityError):
        with owner_engine.begin() as c:
            c.execute(text("""INSERT INTO entity_heads (kind, id, tenant_id, workspace_id, brand_id, rev, sha256, created_at,
                              updated_at, data, server_seq) VALUES ('content_item', :i, :t, :w, :b, 1, :s, now(), now(),
                              '{}'::jsonb, 1)"""),
                      {"i": new_id(), "t": w["b"].tenant_id, "w": w["wsb"], "b": w["b1"], "s": "0" * 64})


def test_scope_and_revisions_immutable(world, owner_engine):
    w = world
    with pytest.raises(DBAPIError):
        with owner_engine.begin() as c:
            c.execute(text("UPDATE entity_heads SET brand_id=:b WHERE id=:i"), {"b": w["b2"], "i": w["c1"]})
    with pytest.raises(DBAPIError):
        with owner_engine.begin() as c:
            c.execute(text("UPDATE entity_revisions SET sha256=:s WHERE id=:i"), {"s": "1" * 64, "i": w["c1"]})
    with pytest.raises(DBAPIError):
        with owner_engine.begin() as c:
            c.execute(text("DELETE FROM entity_revisions WHERE id=:i"), {"i": w["c1"]})


def test_members_listing(world, http):
    w = world
    body = assert_schema("listMembers", http.get(f"/tenants/{w['a'].tenant_id}/members", headers=w["a"].h))
    roles = {m["account_id"]: m for m in body["items"]}
    assert roles[w["ed"].account_id]["brand_ids"] == [w["b1"]]
    assert roles[w["vw"].account_id]["role"] == "viewer"


def test_workspace_link_idempotent_and_rules(api, http):
    u = api.user()
    ws, r = api.link(u)
    assert r.status_code == 201
    link = assert_schema("linkWorkspace", r, 201)
    assert link["state"] == "linked" and link["tenant_id"] == u.tenant_id
    data = {"name": "Personal"}
    r2 = http.put(f"/workspaces/{ws}/link", json={"tenant_id": u.tenant_id, "data": data, "sha256": sha256_of(data)},
                  headers=u.hk())
    assert r2.status_code == 200
    bad = http.put(f"/workspaces/{new_id()}/link", json={"tenant_id": u.tenant_id, "data": data, "sha256": "0" * 64},
                   headers=u.hk())
    assert_problem(bad, "validation_failed", 422)
    other = http.put(f"/workspaces/{new_id()}/link", json={"tenant_id": new_id(), "data": data, "sha256": sha256_of(data)},
                     headers=u.hk())
    assert_problem(other, "not_found", 404)
    assert_problem(http.put(f"/workspaces/{new_id()}/link", json={"tenant_id": u.tenant_id, "data": data,
                                                                   "sha256": sha256_of(data)}, headers=u.h),
                   "invalid_request", 400)
