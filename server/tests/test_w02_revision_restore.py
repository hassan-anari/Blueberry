"""PH03-W02-I01 Content Domain R-01/R-02 on the server (blueberry_server.revision + alembic 0007), real PostgreSQL under
FORCE RLS as the application role, setup through the real API. Mirrors the native suite tests/storage/
test_storage_revision.c and runs the SAME shared vectors (tests/storage/fixtures/revision_restore_vectors.json).

  SR-RD   exact read by (kind, id, rev, sha256): available / unavailable / purged / tombstone / mismatched; scope
  SR-VEC  shared restore vectors (JCS digest parity with the C generator/native store, result, kept fields, refusals)
  SR-RS   restore: stale base refused with nothing written; new revision + provenance + sync event; no_change;
          unsupported kinds; approvals not involved (server approvals are entities; restore never touches them)
  SR-UN   undo: target_changed_since_apply (also for a create), create -> tombstone, delete not undoable,
          previous_mismatch, nothing_to_undo
  SR-AZ   permissions and isolation: viewer/reviewer refused, editor allowed, brand-restricted member of another brand
          and another tenant see not_found; provenance rows are RLS-scoped and append-only
  SR-CC   two concurrent restores on the same base: exactly one commits
  SR-PG   purge of a tombstoned entity removes its provenance with it (retention escape), evidence semantics unchanged"""
from __future__ import annotations

import concurrent.futures
import json
import pathlib
import threading

import pytest
from sqlalchemy import text

from blueberry_server import db, domain, revision
from blueberry_server.contract import TOMBSTONE_SHA256, sha256_of
from blueberry_server.identity import authenticate
from blueberry_server.problems import ApiError
from blueberry_server.revision import RevisionRefused
from helpers import legacy_writer, new_id, op_create, op_delete, op_update

VECTORS = pathlib.Path(__file__).resolve().parents[2] / "tests" / "storage" / "fixtures" / "revision_restore_vectors.json"


def _actor(u):
    return authenticate(f"Bearer {u.access}")


def _push_ok(api, u, ws, b, ops):
    r = api.push(u, ws, b, ops)
    assert r.status_code == 200, r.text
    res = r.json()["results"]
    assert all(x["status"] == "accepted" for x in res), res
    return res


def _create(api, u, ws, b, kind, data, eid=None):
    with legacy_writer():   # PH03-W02-I02: fixture history of a pre-I02 writer (stage gate under test elsewhere)
        eid = eid or new_id()
        res = _push_ok(api, u, ws, b, [op_create(kind, eid, data)])[0]
        return eid, (res["acked_rev"], res["acked_sha256"])


def _update(api, u, ws, b, kind, eid, base, data):
    with legacy_writer():   # PH03-W02-I02: fixture history of a pre-I02 writer (stage gate under test elsewhere)
        res = _push_ok(api, u, ws, b, [op_update(kind, eid, base[0], base[1], data)])[0]
        return res["acked_rev"], res["acked_sha256"]


def _counts(owner_engine):
    with owner_engine.begin() as c:
        return tuple(c.execute(text(f"SELECT count(*) FROM {t}")).scalar()
                     for t in ("entity_revisions", "revision_provenance", "events"))


def _head(owner_engine, kind, eid):
    with owner_engine.begin() as c:
        return c.execute(text("SELECT rev, sha256, data FROM entity_heads WHERE kind=:k AND id=:i"), {"k": kind, "i": eid}).first()


def _setup(api):
    u = api.user()
    ws, (b,) = api.setup_workspace(u)
    return u, ws, b


def _rewrite_revision(owner_engine, kind, eid, rev, data, sha):
    """Simulates a foreign/corrupt stored row (the append-only trigger is bypassed by the owner role for the test only)."""
    with owner_engine.begin() as c:
        c.execute(text("ALTER TABLE entity_revisions DISABLE TRIGGER entity_revisions_append_only"))
        c.execute(text("UPDATE entity_revisions SET data=CAST(:d AS jsonb), sha256=:s WHERE kind=:k AND id=:i AND rev=:r"),
                  {"d": json.dumps(data), "s": sha, "k": kind, "i": eid, "r": rev})
        c.execute(text("ALTER TABLE entity_revisions ENABLE TRIGGER entity_revisions_append_only"))


# ------------------------------------------------------------------ SR-RD
def test_exact_read_states_and_scope(api, owner_engine):
    u, ws, b = _setup(api)
    a = _actor(u)
    d1 = {"title": "اول", "stage": "draft", "tags": ["x"]}
    cid, r1 = _create(api, u, ws, b, "content_item", d1)
    r2 = _update(api, u, ws, b, "content_item", cid, r1, {"title": "دوم", "stage": "review", "tags": []})
    got = revision.get_revision_exact(a, "content_item", cid, 1, r1[1])
    assert got["state"] == "available" and got["payload"] == "present" and got["data"] == d1
    assert got["is_head"] is False and got["acknowledged"] is True and got["provenance"] is None
    assert revision.get_revision_exact(a, "content_item", cid, 2, r2[1])["is_head"] is True
    # unavailable: another digest at an existing rev, unknown rev
    for rev, sha in ((1, r2[1]), (9, r1[1])):
        with pytest.raises(RevisionRefused) as e:
            revision.get_revision_exact(a, "content_item", cid, rev, sha)
        assert e.value.code == "unavailable"
        assert revision.revision_state(a, "content_item", cid, rev, sha) == "unavailable"
    with pytest.raises(RevisionRefused) as e:
        revision.get_revision_exact(a, "content_item", cid, 1, r1[1].upper())
    assert e.value.code == "invalid_ref"
    # mismatched: the stored payload no longer hashes to its digest -> never returned
    _rewrite_revision(owner_engine, "content_item", cid, 1, {"title": "tampered", "stage": "draft"}, r1[1])
    assert revision.revision_state(a, "content_item", cid, 1, r1[1]) == "mismatched"
    with pytest.raises(RevisionRefused) as e:
        revision.get_revision_exact(a, "content_item", cid, 1, r1[1])
    assert e.value.code == "mismatched"
    with pytest.raises(RevisionRefused) as e:
        revision.restore_entity(a, "content_item", cid, 1, r1[1], 2, r2[1])
    assert e.value.code == "mismatched"
    # tombstone and purged
    _push_ok(api, u, ws, b, [op_delete("content_item", cid, 2, r2[1])])
    t = revision.get_revision_exact(a, "content_item", cid, 3, TOMBSTONE_SHA256)
    assert t["state"] == "tombstone" and t["payload"] == "tombstone" and t["data"] is None
    with db.scoped(u.account_id) as conn:
        assert domain.purge_payloads(conn, "content_item", cid) >= 2
    p = revision.get_revision_exact(a, "content_item", cid, 2, r2[1])
    assert p["state"] == "purged" and p["payload"] == "purged" and p["data"] is None and p["sha256"] == r2[1]
    # another tenant: no existence oracle
    other = api.user()
    with pytest.raises(ApiError) as e:
        revision.get_revision_exact(_actor(other), "content_item", cid, 2, r2[1])
    assert e.value.code == "not_found"


# ------------------------------------------------------------------ SR-VEC
def test_shared_restore_vectors(api, owner_engine):
    vec = json.loads(VECTORS.read_text(encoding="utf-8"))
    u, ws, b = _setup(api)
    a = _actor(u)
    _create(api, u, ws, b, "content_item", {"title": "owner item", "stage": "draft", "tags": []}, eid=vec["content_id"])
    assert len(vec["cases"]) >= 7
    for c in vec["cases"]:
        kind, src, head = c["kind"], c["source"], c["head"]
        assert sha256_of(src) == c["source_sha256"] and sha256_of(head) == c["head_sha256"], c["name"]   # JCS parity
        if c["outcome"] == "immutable_differs":
            eid, r1 = _create(api, u, ws, b, kind, head)
            hb = _update(api, u, ws, b, kind, eid, r1, {**head, "title": head.get("title", "") + " b"})
            _rewrite_revision(owner_engine, kind, eid, 1, src, c["source_sha256"])
            rs = (1, c["source_sha256"])
        else:
            eid, rs = _create(api, u, ws, b, kind, src)
            hb = _update(api, u, ws, b, kind, eid, rs, head)
        before = _counts(owner_engine)
        if c["outcome"] == "restored":
            out = revision.restore_entity(a, kind, eid, rs[0], rs[1], hb[0], hb[1])
            assert out["rev"] == hb[0] + 1 and out["sha256"] == c["result_sha256"], c["name"]
            assert out["kept_fields"] == c["kept_fields"], c["name"]
            assert _head(owner_engine, kind, eid)[2] == c["result"], c["name"]
            after = _counts(owner_engine)
            assert after[0] == before[0] + 1 and after[1] == before[1] + 1 and after[2] > before[2]
        else:
            with pytest.raises(RevisionRefused) as e:
                revision.restore_entity(a, kind, eid, rs[0], rs[1], hb[0], hb[1])
            assert e.value.code == c["outcome"], (c["name"], e.value.code)
            assert _counts(owner_engine) == before


# ------------------------------------------------------------------ SR-RS
def test_restore_stale_base_provenance_and_unsupported(api, owner_engine):
    u, ws, b = _setup(api)
    a = _actor(u)
    cid, r1 = _create(api, u, ws, b, "content_item", {"title": "cut 1", "stage": "draft", "tags": ["a"]})
    r2 = _update(api, u, ws, b, "content_item", cid, r1, {"title": "cut 2", "stage": "review", "tags": []})
    before = _counts(owner_engine)
    for base in ((1, r1[1]), (2, r1[1]), (2, "0" * 64)):
        with pytest.raises(RevisionRefused) as e:
            revision.restore_entity(a, "content_item", cid, 1, r1[1], *base)
        assert e.value.code == "stale_base" and e.value.current["rev"] == 2 and e.value.current["sha256"] == r2[1]
    assert _counts(owner_engine) == before
    out = revision.restore_entity(a, "content_item", cid, 1, r1[1], 2, r2[1])
    assert out["rev"] == 3 and out["kept_fields"] == ["/stage"]
    h = _head(owner_engine, "content_item", cid)
    assert h[0] == 3 and h[2] == {"title": "cut 1", "stage": "review", "tags": ["a"]}
    got = revision.get_revision_exact(a, "content_item", cid, 3, out["sha256"])
    prov = got["provenance"]
    assert prov["action"] == "restore" and prov["source"] == {"rev": 1, "sha256": r1[1]}
    assert prov["base"] == {"rev": 2, "sha256": r2[1]} and prov["actor_account_id"] == u.account_id
    assert prov["actor_device_id"] == u.device_id and prov["kept_fields"] == ["/stage"]
    assert got["origin_op_id"] == prov["origin_op_id"] == out["origin_op_id"]
    with owner_engine.begin() as c:
        assert c.execute(text("SELECT count(*) FROM events WHERE type='sync.changed' AND (data->>'server_seq')::bigint=:q"),
                         {"q": out["server_seq"]}).scalar() >= 1
    # no_change: the head document again
    with pytest.raises(RevisionRefused) as e:
        revision.restore_entity(a, "content_item", cid, 3, out["sha256"], 3, out["sha256"])
    assert e.value.code == "no_change"
    for kind, eid in (("brand", b), ("workspace", ws), ("approval", new_id())):
        with pytest.raises(RevisionRefused) as e:
            revision.restore_entity(a, kind, eid, 1, r1[1], 1, r1[1])
        assert e.value.code == "unsupported_kind"
    # provenance is append-only, also for the owner role
    with pytest.raises(Exception):
        with owner_engine.begin() as c:
            c.execute(text("UPDATE revision_provenance SET kept_fields='[]'"))
    with pytest.raises(Exception):
        with owner_engine.begin() as c:
            c.execute(text("INSERT INTO revision_provenance (kind,id,rev,sha256,tenant_id,workspace_id,brand_id,action,source_rev,"
                           "source_sha256,base_rev,base_sha256,actor_account_id,kept_fields,origin_op_id,created_at) "
                           "VALUES ('content_item',:i,2,:s,:t,:w,:b,'restore',1,:s,1,:r1,:a,'[]',:o,now())"),
                      {"i": cid, "s": r2[1], "t": u.tenant_id, "w": ws, "b": b, "r1": r1[1], "a": u.account_id, "o": new_id()})


# ------------------------------------------------------------------ SR-UN
def test_undo_compare_and_apply(api, owner_engine):
    u, ws, b = _setup(api)
    a = _actor(u)
    cid, r1 = _create(api, u, ws, b, "content_item", {"title": "before agent", "stage": "draft", "tags": []})
    r2 = _update(api, u, ws, b, "content_item", cid, r1, {"title": "agent", "stage": "scripting", "tags": []})
    with pytest.raises(RevisionRefused) as e:
        revision.undo_entity(a, "content_item", cid, 2, r2[1], expect_prev=(1, r2[1]))
    assert e.value.code == "previous_mismatch"
    out = revision.undo_entity(a, "content_item", cid, 2, r2[1], expect_prev=(1, r1[1]))
    assert out["rev"] == 3 and out["kept_fields"] == ["/stage"]
    assert _head(owner_engine, "content_item", cid)[2] == {"title": "before agent", "stage": "scripting", "tags": []}
    assert revision.get_revision_exact(a, "content_item", cid, 3, out["sha256"])["provenance"]["action"] == "undo"
    before = _counts(owner_engine)
    with pytest.raises(RevisionRefused) as e:                              # target moved since the applied result
        revision.undo_entity(a, "content_item", cid, 2, r2[1])
    assert e.value.code == "target_changed_since_apply" and e.value.current["rev"] == 3
    assert _counts(owner_engine) == before
    # only stage-controlled fields changed -> nothing_to_undo
    r4 = _update(api, u, ws, b, "content_item", cid, (3, out["sha256"]), {"title": "before agent", "stage": "editing", "tags": []})
    with pytest.raises(RevisionRefused) as e:
        revision.undo_entity(a, "content_item", cid, 4, r4[1])
    assert e.value.code == "nothing_to_undo"
    # create: undone by a tombstone while untouched; refused after any later edit; a delete is never undone
    doc = {"content_id": cid, "doc_kind": "note", "schema": "blueberry.note.v1", "body": {}}
    did, c1 = _create(api, u, ws, b, "document", doc)
    t = revision.undo_entity(a, "document", did, 1, c1[1])
    assert t["rev"] == 2 and t["sha256"] == TOMBSTONE_SHA256
    prov = revision.get_revision_exact(a, "document", did, 2, TOMBSTONE_SHA256)["provenance"]
    assert prov["action"] == "undo" and prov["source"] is None and prov["base"] == {"rev": 1, "sha256": c1[1]}
    with pytest.raises(RevisionRefused) as e:
        revision.undo_entity(a, "document", did, 2, TOMBSTONE_SHA256)
    assert e.value.code in ("not_undoable",)
    did2, d1 = _create(api, u, ws, b, "document", doc)
    _update(api, u, ws, b, "document", did2, d1, {**doc, "body": {"u": 1}})
    with pytest.raises(RevisionRefused) as e:
        revision.undo_entity(a, "document", did2, 1, d1[1])
    assert e.value.code == "target_changed_since_apply"


# ------------------------------------------------------------------ SR-AZ
def test_permissions_and_isolation(api, owner_engine):
    owner = api.user()
    ws, (b1, b2) = api.setup_workspace(owner, brands=2)
    cid, r1 = _create(api, owner, ws, b1, "content_item", {"title": "t1", "stage": "draft", "tags": []})
    r2 = _update(api, owner, ws, b1, "content_item", cid, r1, {"title": "t2", "stage": "draft", "tags": []})
    roles = {}
    for role, brands in (("viewer", None), ("reviewer", None), ("editor", [b2]), ("editor", None)):
        m = api.user()
        api.add_member(owner.tenant_id, m, role, brands)
        roles[(role, tuple(brands or ()))] = _actor(api.session(m, m.device_id))
    before = _counts(owner_engine)
    for key in (("viewer", ()), ("reviewer", ())):
        a = roles[key]
        assert revision.get_revision_exact(a, "content_item", cid, 1, r1[1])["state"] == "available"   # read allowed
        with pytest.raises(ApiError) as e:
            revision.restore_entity(a, "content_item", cid, 1, r1[1], 2, r2[1])
        assert e.value.code == "forbidden"
        with pytest.raises(ApiError) as e:
            revision.undo_entity(a, "content_item", cid, 2, r2[1])
        assert e.value.code == "forbidden"
    wrong_brand = roles[("editor", (b2,))]
    with pytest.raises(ApiError) as e:
        revision.get_revision_exact(wrong_brand, "content_item", cid, 1, r1[1])
    assert e.value.code == "not_found"
    with pytest.raises(ApiError) as e:
        revision.restore_entity(wrong_brand, "content_item", cid, 1, r1[1], 2, r2[1])
    assert e.value.code == "not_found"
    stranger = _actor(api.user())
    with pytest.raises(ApiError) as e:
        revision.restore_entity(stranger, "content_item", cid, 1, r1[1], 2, r2[1])
    assert e.value.code == "not_found"
    assert _counts(owner_engine) == before
    out = revision.restore_entity(roles[("editor", ())], "content_item", cid, 1, r1[1], 2, r2[1])
    assert out["rev"] == 3
    # provenance rows follow RLS: invisible to another tenant's actor
    with db.scoped(stranger.account_id) as conn:
        assert db.one(conn, "SELECT count(*) AS n FROM revision_provenance")["n"] == 0
    with db.scoped(owner.account_id) as conn:
        assert db.one(conn, "SELECT count(*) AS n FROM revision_provenance WHERE id=:i", i=cid)["n"] == 1


# ------------------------------------------------------------------ SR-CC
def test_concurrent_restores_exactly_one_wins(api, owner_engine):
    u, ws, b = _setup(api)
    a = _actor(u)
    cid, c1 = _create(api, u, ws, b, "content_item", {"title": "base", "stage": "draft", "tags": []})
    bid, r1 = _create(api, u, ws, b, "brief", {"content_id": cid, "topic": "t1"})
    r2 = _update(api, u, ws, b, "brief", bid, r1, {"content_id": cid, "topic": "t2"})
    barrier = threading.Barrier(4)

    def go(_):
        barrier.wait()
        try:
            return revision.restore_entity(a, "brief", bid, 1, r1[1], 2, r2[1])["rev"]
        except RevisionRefused as e:
            return e.code

    with concurrent.futures.ThreadPoolExecutor(4) as ex:
        results = list(ex.map(go, range(4)))
    assert sorted(map(str, results)) == ["3", "stale_base", "stale_base", "stale_base"], results
    with owner_engine.begin() as c:
        assert c.execute(text("SELECT count(*) FROM revision_provenance WHERE id=:i"), {"i": bid}).scalar() == 1
        assert c.execute(text("SELECT max(rev) FROM entity_revisions WHERE id=:i"), {"i": bid}).scalar() == 3


# ------------------------------------------------------------------ SR-PG
def test_purge_takes_provenance_with_it(api, owner_engine):
    u, ws, b = _setup(api)
    a = _actor(u)
    cid, r1 = _create(api, u, ws, b, "content_item", {"title": "p1", "stage": "draft", "tags": []})
    r2 = _update(api, u, ws, b, "content_item", cid, r1, {"title": "p2", "stage": "draft", "tags": []})
    out = revision.restore_entity(a, "content_item", cid, 1, r1[1], 2, r2[1])
    _push_ok(api, u, ws, b, [op_delete("content_item", cid, out["rev"], out["sha256"])])
    with db.scoped(u.account_id) as conn:
        domain.purge_entity(conn, "content_item", cid)
    with owner_engine.begin() as c:
        assert c.execute(text("SELECT count(*) FROM revision_provenance WHERE id=:i"), {"i": cid}).scalar() == 0
        assert c.execute(text("SELECT count(*) FROM purge_markers WHERE id=:i"), {"i": cid}).scalar() == 1
