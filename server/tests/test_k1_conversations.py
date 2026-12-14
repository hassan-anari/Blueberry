"""K1: persistent owner-bound conversations, branches, messages, typed blocks (real PostgreSQL + RLS)."""
from __future__ import annotations

import pytest
from sqlalchemy import text

from agent_helpers import Agent, conv_body, send_body
from helpers import assert_problem, assert_schema, new_id


@pytest.fixture
def ag(api, http):
    return Agent(api, http)


def test_create_get_list_rename_archive(ag, http):
    u, ws, (b,) = ag.setup()
    c = ag.conversation(u, ws, b)
    assert c["title"] == "گفت‌وگوی جدید" and c["owner_account_id"] == u.account_id and c["revision"] == 1
    assert c["scope"] == {"workspace_id": ws, "brand_id": b}
    r = http.get(f"/conversations/{c['id']}", headers=u.h)
    assert r.headers["etag"] == '"rev-1"'
    assert_schema("getConversation", r, 200)
    # rename needs If-Match
    assert_problem(http.patch(f"/conversations/{c['id']}", json={"title": "x"}, headers=u.h), "precondition_required", 428)
    r = http.patch(f"/conversations/{c['id']}", json={"title": "برنامه هفتگی"}, headers={**u.h, "If-Match": '"rev-1"'})
    assert r.status_code == 200, r.text
    c2 = assert_schema("patchConversation", r, 200)
    assert c2["title"] == "برنامه هفتگی" and c2["revision"] == 2
    assert_problem(http.patch(f"/conversations/{c['id']}", json={"archived": True}, headers={**u.h, "If-Match": '"rev-1"'}),
                   "revision_conflict", 409)
    r = http.patch(f"/conversations/{c['id']}", json={"archived": True}, headers={**u.h, "If-Match": '"rev-2"'})
    assert r.json()["archived_at"] is not None
    lst = http.get("/conversations", params={"brand_id": b}, headers=u.h).json()
    assert lst["items"] == []
    lst = assert_schema("listConversations", http.get("/conversations", params={"brand_id": b, "archived": True},
                                                      headers=u.h), 200)
    assert [x["id"] for x in lst["items"]] == [c["id"]]
    # search over normalised Persian title (Arabic kaf/yeh variants match)
    r = http.get("/conversations", params={"brand_id": b, "archived": True, "q": "برنامه هفتگي"}, headers=u.h)
    assert [x["id"] for x in r.json()["items"]] == [c["id"]]


def test_idempotent_create_and_validation(ag, http):
    u, ws, (b,) = ag.setup()
    body = conv_body(ws, b)
    h = u.hk("same-key")
    r1 = http.post("/conversations", json=body, headers=h)
    r2 = http.post("/conversations", json=body, headers=h)
    assert r1.status_code == r2.status_code == 201 and r1.json() == r2.json()
    assert_problem(http.post("/conversations", json={**body, "title": "other"}, headers=h), "idempotency_key_reused", 409)
    assert_problem(http.post("/conversations", json={"scope": body["scope"]}, headers=u.hk()), "validation_failed", 422)
    assert_problem(http.post("/conversations", json=body, headers=u.h), "invalid_request", 400)   # no Idempotency-Key


def test_stored_messages_history_cursor_and_title(ag, http):
    u, ws, (b,) = ag.setup()
    c = ag.conversation(u, ws, b)
    first = ag.send_ok(u, c["id"], "  ## ایده‌های ریل برای کافه   \nجزئیات بیشتر", generate=False)
    assert first["status"] == "stored" and first["run_id"] is None
    ids = [first["message_id"]]
    for i in range(6):
        ids.append(ag.send_ok(u, c["id"], f"پیام {i} with English", generate=False)["message_id"])
    conv = http.get(f"/conversations/{c['id']}", headers=u.h).json()
    assert conv["title"] == "ایده‌های ریل برای کافه"                 # deterministic local title, no model call
    msgs = ag.messages(u, c["id"], limit=2)                               # cursor pagination, oldest first
    assert [m["id"] for m in msgs] == ids
    assert all(m["status"] == "completed" and m["blocks"][0]["kind"] == "markdown" for m in msgs)
    assert msgs[1]["parent_message_id"] == ids[0] and msgs[0]["parent_message_id"] is None
    # a cursor is bound to its query
    r = http.get(f"/conversations/{c['id']}/messages", params={"limit": 2}, headers=u.h).json()
    other = ag.conversation(u, ws, b)
    assert_problem(http.get(f"/conversations/{other['id']}/messages", params={"cursor": r["page"]["next_cursor"]},
                            headers=u.h), "invalid_request", 400)
    # client_message_id is single use per conversation
    body = send_body("again", generate=False)
    assert http.post(f"/conversations/{c['id']}/messages", json=body, headers=u.hk()).status_code == 202
    assert_problem(http.post(f"/conversations/{c['id']}/messages", json=body, headers=u.hk()), "idempotency_key_reused", 409)


def test_edit_creates_branch_and_preserves_history(ag, http):
    u, ws, (b,) = ag.setup()
    c = ag.conversation(u, ws, b)
    m1 = ag.send_ok(u, c["id"], "one", generate=False)
    m2 = ag.send_ok(u, c["id"], "two", generate=False)
    m3 = ag.send_ok(u, c["id"], "three", generate=False)
    r = http.post(f"/conversations/{c['id']}/messages/{m2['message_id']}/edit",
                  json={"client_message_id": new_id(), "text": "two (edited)", "attachments": [], "generate": False},
                  headers=u.hk())
    assert r.status_code == 202, r.text
    e = assert_schema("editMessage", r, 202)
    assert e["branch_id"] != m1["branch_id"]
    conv = http.get(f"/conversations/{c['id']}", headers=u.h).json()
    assert conv["active_branch_id"] == e["branch_id"]
    new_path = [m["blocks"][0]["payload"]["text"] for m in ag.messages(u, c["id"])]
    assert new_path == ["one", "two (edited)"]
    old_path = [m["id"] for m in ag.messages(u, c["id"], branch=m1["branch_id"])]
    assert old_path == [m1["message_id"], m2["message_id"], m3["message_id"]]          # history preserved
    # selecting the old branch again
    r = http.patch(f"/conversations/{c['id']}", json={"active_branch_id": m1["branch_id"]},
                   headers={**u.h, "If-Match": f'"rev-{conv["revision"]}"'})
    assert r.status_code == 200 and r.json()["active_branch_id"] == m1["branch_id"]
    # sending from a non-head message forks a new branch, the old one keeps its head
    f = ag.send_ok(u, c["id"], "fork", parent=m1["message_id"], generate=False)
    assert f["branch_id"] not in (m1["branch_id"], e["branch_id"])
    assert [m["id"] for m in ag.messages(u, c["id"], branch=m1["branch_id"])][-1] == m3["message_id"]


def test_complete_blocks_are_immutable_and_scope_immutable(ag, owner_engine):
    u, ws, (b,) = ag.setup()
    c = ag.conversation(u, ws, b)
    m = ag.send_ok(u, c["id"], "x", generate=False)
    with pytest.raises(Exception, match="immutable"):
        with owner_engine.begin() as conn:
            conn.execute(text("UPDATE agent_blocks SET payload='{\"text\":\"y\"}' WHERE message_id=:m"),
                         {"m": m["message_id"]})
    with pytest.raises(Exception, match="immutable"):
        with owner_engine.begin() as conn:
            conn.execute(text("UPDATE agent_conversations SET account_id=gen_random_uuid() WHERE id=:c"), {"c": c["id"]})


def test_delete_tombstones_and_removes_content(ag, http, owner_engine):
    u, ws, (b,) = ag.setup()
    c = ag.conversation(u, ws, b)
    m = ag.send_ok(u, c["id"], "secret text", generate=False)
    assert_problem(http.delete(f"/conversations/{c['id']}", headers=u.hk()), "precondition_required", 428)
    rev = http.get(f"/conversations/{c['id']}", headers=u.h).json()["revision"]
    r = http.delete(f"/conversations/{c['id']}", headers={**u.hk(), "If-Match": f'"rev-{rev}"'})
    assert r.status_code == 202, r.text
    assert assert_schema("deleteConversation", r, 202)["deleted_at"] is not None
    assert_problem(http.get(f"/conversations/{c['id']}", headers=u.h), "entity_deleted", 410)
    assert_problem(http.get(f"/conversations/{c['id']}/messages", headers=u.h), "entity_deleted", 410)
    assert http.get("/conversations", params={"brand_id": b, "q": "secret"}, headers=u.h).json()["items"] == []
    with owner_engine.begin() as conn:
        assert conn.execute(text("SELECT count(*) FROM agent_messages WHERE id=:m"), {"m": m["message_id"]}).scalar() == 0
        assert conn.execute(text("SELECT count(*) FROM agent_blocks WHERE conversation_id=:c"), {"c": c["id"]}).scalar() == 0


def test_isolation_other_owner_other_brand_other_tenant(ag, api, http):
    owner, ws, (b1, b2) = ag.setup(brands=2)
    c = ag.conversation(owner, ws, b1)
    m = ag.send_ok(owner, c["id"], "private", generate=False)
    # same tenant, unrestricted admin of the brand: conversations stay owner-only (404, no oracle)
    admin = api.add_member(owner.tenant_id, api.user(), "admin")
    stranger = api.user()                                                     # other tenant
    restricted = api.add_member(owner.tenant_id, api.user(), "editor", [b2])  # other brand, same workspace
    unknown = new_id()
    for who in (admin, stranger, restricted):
        for path in (f"/conversations/{c['id']}", f"/conversations/{c['id']}/messages"):
            body = assert_problem(http.get(path, headers=who.h), "not_found", 404)
            ref = assert_problem(http.get(path.replace(c["id"], unknown), headers=who.h), "not_found", 404)
            assert {k: v for k, v in body.items() if k != "trace_id"} == {k: v for k, v in ref.items() if k != "trace_id"}
        assert_problem(http.post(f"/conversations/{c['id']}/messages", json=send_body("x", generate=False),
                                 headers=who.hk()), "not_found", 404)
        assert_problem(http.patch(f"/conversations/{c['id']}", json={"title": "x"},
                                  headers={**who.h, "If-Match": '"rev-1"'}), "not_found", 404)
        assert_problem(http.delete(f"/conversations/{c['id']}", headers={**who.hk(), "If-Match": '"rev-1"'}),
                       "not_found", 404)
    # listing and search never show another owner's conversations
    assert http.get("/conversations", params={"brand_id": b1, "q": "private"}, headers=admin.h).json()["items"] == []
    assert_problem(http.get("/conversations", params={"brand_id": b1}, headers=stranger.h), "not_found", 404)
    assert_problem(http.get("/conversations", params={"brand_id": b1}, headers=restricted.h), "not_found", 404)
    # a restricted member cannot open a conversation in a brand outside its restriction
    assert_problem(http.post("/conversations", json=conv_body(ws, b1), headers=restricted.hk()), "not_found", 404)
    # a viewer cannot use the agent in a visible brand (403 after scope)
    viewer = api.add_member(owner.tenant_id, api.user(), "viewer")
    assert_problem(http.post("/conversations", json=conv_body(ws, b1), headers=viewer.hk()), "forbidden", 403)
    assert m


def test_rls_hides_other_owner_rows_even_without_app_checks(ag, api, owner_engine):
    from blueberry_server import db
    owner, ws, (b,) = ag.setup()
    c = ag.conversation(owner, ws, b)
    ag.send_ok(owner, c["id"], "rls", generate=False)
    admin = api.add_member(owner.tenant_id, api.user(), "admin")
    with db.scoped(admin.account_id) as conn:
        for t in ("agent_conversations", "agent_messages", "agent_blocks", "agent_branches"):
            assert db.one(conn, f"SELECT count(*) AS n FROM {t}")["n"] == 0
    with db.scoped(owner.account_id) as conn:
        assert db.one(conn, "SELECT count(*) AS n FROM agent_messages")["n"] == 1
        with pytest.raises(Exception):
            # cannot forge a row owned by someone else (WITH CHECK)
            db.exec_(conn, """INSERT INTO agent_conversations (id, account_id, tenant_id, workspace_id, brand_id,
                         client_request_id, title, title_source, active_branch_id, created_at, updated_at)
                         VALUES (gen_random_uuid(), :a, :t, :w, :b, gen_random_uuid(), 't', 'user', gen_random_uuid(),
                         now(), now())""", a=admin.account_id, t=owner.tenant_id, w=ws, b=b)
