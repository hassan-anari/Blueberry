"""PH03-W02-I02 server side of the canonical stage policy (D-01/D-02), approval protection (D-03, OD-PL-04), authority
(P-01) and one live brief per content item (Issue #79). Real PostgreSQL under FORCE RLS as the application role, setup
through the real API; the policy runs inside domain.apply_op (push, PUT/DELETE, restore/undo).

  SP-VEC   shared vectors (tests/storage/fixtures/content_stage_vectors.json, also run by the native suite): every gate
           and create row equals blueberry_server.stage_policy; the file is fresh against the policy file
  SP-PUSH  pushed ops: create only as draft; user edges accepted; non-edges, server-only events and review -> approved
           (linked approval unavailable) rejected with nothing written; draft + planned in one push (the native atomic
           create) accepted; PUT is enforced the same way
  SP-APR   approved (pre-I02 data): an edit that keeps "approved" is refused, the demotion revision is accepted; children
           of approved/scheduled content refused; scheduled content refused except archive; restore demotes
  SP-AZ    viewer/reviewer data writes refused before content outcomes; an approval entity needs `approve`
  SP-BU    second live brief refused; concurrent first briefs -> exactly one; pre-existing duplicates kept, editable,
           listed; recovery by deleting one"""
from __future__ import annotations

import concurrent.futures
import hashlib
import json
import pathlib
import threading

from sqlalchemy import text

from blueberry_server import revision, stage_policy
from blueberry_server.contract import sha256_of
from blueberry_server.identity import authenticate
from blueberry_server.problems import ApiError
from helpers import legacy_writer, new_id, op_create, op_delete, op_update

ROOT = pathlib.Path(__file__).resolve().parents[2]
VECTORS = ROOT / "tests" / "storage" / "fixtures" / "content_stage_vectors.json"
POLICY = ROOT / "contracts" / "v1" / "policy" / "state-machines.v1.json"


def _setup(api):
    u = api.user()
    ws, (b,) = api.setup_workspace(u)
    return u, ws, b


def _push(api, u, ws, b, ops):
    r = api.push(u, ws, b, ops)
    assert r.status_code == 200, r.text
    return r.json()["results"]


def _ok(api, u, ws, b, op):
    res = _push(api, u, ws, b, [op])[0]
    assert res["status"] == "accepted", res
    return res["acked_rev"], res["acked_sha256"]


def _rejected(res, code, pointer="/data/stage"):
    assert res["status"] == "rejected", res
    p = res["problem"]
    if code in ("forbidden",):
        assert p["code"] == code, p
        return
    assert p["code"] == "validation_failed" and {"pointer": pointer, "code": code} in p["errors"], p


def _counts(owner_engine):
    with owner_engine.begin() as c:
        return tuple(c.execute(text(f"SELECT count(*) FROM {t}")).scalar() for t in ("entity_revisions", "events"))


def _cd(title, stage, **kw):
    return {"title": title, "stage": stage, "tags": [], **kw}


def _walk(api, u, ws, b, cid, ref, title, stages):
    for s in stages:
        ref = _ok(api, u, ws, b, op_update("content_item", cid, ref[0], ref[1], _cd(title, s)))
    return ref


TO_REVIEW = ["scripting", "pre_production", "filming", "editing", "review"]


# ------------------------------------------------------------------ SP-VEC
def test_shared_stage_vectors_parity():
    v = json.loads(VECTORS.read_text("utf-8"))
    assert hashlib.sha256(POLICY.read_bytes()).hexdigest() == v["policy_sha256"], "regenerate content_stage_vectors.json"
    bad = [r for r in v["gate"] if stage_policy.gate(r[0], r[1], r[2], bool(r[3])) != r[4]]
    assert len(v["gate"]) >= 1690 and bad == []
    assert all(stage_policy.create_gate(s) == want for s, want in v["create"])
    assert all(stage_policy.edge_event(f, t) == on for f, t, on in v["edges"]) and len(v["edges"]) == 35


# ------------------------------------------------------------------ SP-PUSH
def test_pushed_transitions(api, owner_engine):
    u, ws, b = _setup(api)
    before = _counts(owner_engine)
    _rejected(_push(api, u, ws, b, [op_create("content_item", new_id(), _cd("p", "planned"))])[0], "not_initial")
    assert _counts(owner_engine) == before
    cid = new_id()
    r1 = _ok(api, u, ws, b, op_create("content_item", cid, _cd("one", "draft")))
    before = _counts(owner_engine)
    for to, code in (("filming", "not_an_edge"), ("approved", "not_an_edge"), ("published", "not_an_edge")):
        _rejected(_push(api, u, ws, b, [op_update("content_item", cid, r1[0], r1[1], _cd("one", to))])[0], code)
    assert _counts(owner_engine) == before                       # an invalid transition writes nothing
    r = _walk(api, u, ws, b, cid, r1, "one", TO_REVIEW)
    before = _counts(owner_engine)
    _rejected(_push(api, u, ws, b, [op_update("content_item", cid, r[0], r[1], _cd("one", "approved"))])[0],
              "linked_approval_unavailable")
    assert _counts(owner_engine) == before
    r = _ok(api, u, ws, b, op_update("content_item", cid, r[0], r[1], _cd("one edited", "review")))   # other fields
    r = _ok(api, u, ws, b, op_update("content_item", cid, r[0], r[1], _cd("one edited", "archived")))
    _rejected(_push(api, u, ws, b, [op_update("content_item", cid, r[0], r[1], _cd("one edited", "review"))])[0], "not_an_edge")
    _ok(api, u, ws, b, op_update("content_item", cid, r[0], r[1], _cd("one edited", "draft")))          # user_restore
    # the native atomic "draft then planned" arrives as create + update in one push: accepted
    c2 = new_id()
    d0 = _cd("plan", "draft")
    res = _push(api, u, ws, b, [op_create("content_item", c2, d0)])
    assert res[0]["status"] == "accepted"
    _ok(api, u, ws, b, op_update("content_item", c2, 1, res[0]["acked_sha256"], _cd("plan", "planned")))
    # PUT /entities is the same writer
    c3 = new_id()
    d3 = _cd("put", "planned")
    body = {"workspace_id": ws, "brand_id": b, "data": d3, "base_sha256": None, "sha256": sha256_of(d3)}
    resp = api.http.put(f"/entities/content_item/{c3}", json=body, headers={**u.hk(), "If-None-Match": "*"})
    assert resp.status_code in (409, 422), resp.text
    assert "not_initial" in resp.text


# ------------------------------------------------------------------ SP-APR
def test_approved_and_scheduled_protection(api, owner_engine):
    u, ws, b = _setup(api)
    a = authenticate(f"Bearer {u.access}")
    cid = new_id()
    r = _ok(api, u, ws, b, op_create("content_item", cid, _cd("cut v0", "draft")))
    r = _walk(api, u, ws, b, cid, r, "cut", TO_REVIEW)
    with legacy_writer():                                         # pre-I02 data: an approved head
        r_appr = _ok(api, u, ws, b, op_update("content_item", cid, r[0], r[1], _cd("cut", "approved")))
    before = _counts(owner_engine)
    _rejected(_push(api, u, ws, b, [op_update("content_item", cid, r_appr[0], r_appr[1], _cd("cut v2", "approved"))])[0],
              "approved_content_protected")
    _rejected(_push(api, u, ws, b, [op_create("brief", new_id(), {"content_id": cid, "topic": "t"})])[0],
              "approved_content_protected", "/data/content_id")
    _rejected(_push(api, u, ws, b, [op_update("content_item", cid, r_appr[0], r_appr[1], _cd("cut", "scheduled"))])[0],
              "event_not_client")
    assert _counts(owner_engine) == before
    # restore onto the approved head demotes in the same revision (QA F-02 resolved on the server too)
    rs = revision.restore_entity(a, "content_item", cid, 1, _rev_sha(owner_engine, cid, 1), r_appr[0], r_appr[1])
    head = _head(owner_engine, cid)
    assert head["data"]["stage"] == "review" and rs["rev"] == r_appr[0] + 1
    # the native demotion revision (approved -> review together with an edit) is accepted
    with legacy_writer():
        r2 = _ok(api, u, ws, b, op_update("content_item", cid, rs["rev"], rs["sha256"], _cd("cut", "approved")))
    r3 = _ok(api, u, ws, b, op_update("content_item", cid, r2[0], r2[1], _cd("cut v3", "review")))
    _ok(api, u, ws, b, op_create("brief", new_id(), {"content_id": cid, "topic": "after demotion"}))
    # scheduled (server-only state, legacy fixture): every change refused, archive allowed
    with legacy_writer():
        rs_ = _ok(api, u, ws, b, op_update("content_item", cid, r3[0], r3[1], _cd("cut v3", "scheduled")))
    before = _counts(owner_engine)
    _rejected(_push(api, u, ws, b, [op_update("content_item", cid, rs_[0], rs_[1], _cd("x", "scheduled"))])[0], "publication_active")
    _rejected(_push(api, u, ws, b, [op_delete("content_item", cid, rs_[0], rs_[1])])[0], "publication_active")
    try:
        revision.restore_entity(a, "content_item", cid, 1, _rev_sha(owner_engine, cid, 1), rs_[0], rs_[1])
        raise AssertionError("restore onto scheduled content must be refused")
    except ApiError as e:
        assert e.code == "validation_failed"
    assert _counts(owner_engine) == before
    _ok(api, u, ws, b, op_update("content_item", cid, rs_[0], rs_[1], _cd("cut v3", "archived")))


def _rev_sha(owner_engine, cid, rev):
    with owner_engine.begin() as c:
        return c.execute(text("SELECT sha256 FROM entity_revisions WHERE kind='content_item' AND id=:i AND rev=:r"),
                         {"i": cid, "r": rev}).scalar()


def _head(owner_engine, eid, kind="content_item"):
    with owner_engine.begin() as c:
        return c.execute(text("SELECT rev, sha256, data, deleted_at FROM entity_heads WHERE kind=:k AND id=:i"),
                         {"k": kind, "i": eid}).mappings().first()


# ------------------------------------------------------------------ SP-AZ
def test_authority_on_server_writes(api, owner_engine):
    owner, ws, b = _setup(api)
    cid = new_id()
    r = _ok(api, owner, ws, b, op_create("content_item", cid, _cd("t", "draft")))
    members = {}
    for role in ("viewer", "reviewer", "editor"):
        m = api.user()
        api.add_member(owner.tenant_id, m, role)
        members[role] = api.session(m, m.device_id)
    before = _counts(owner_engine)
    for role in ("viewer", "reviewer"):
        m = members[role]
        # a stale base and an invalid edge still answer `forbidden` (authorisation before every content outcome)
        for op in (op_update("content_item", cid, r[0], r[1], _cd("x", "draft")),
                   op_update("content_item", cid, r[0] + 5, r[1], _cd("x", "filming")),
                   op_create("content_item", new_id(), _cd("x", "planned"))):
            _rejected(_push(api, m, ws, b, [op])[0], "forbidden")
    assert _counts(owner_engine) == before
    approval = {"target": {"kind": "content_item", "id": cid, "rev": r[0], "sha256": r[1]},
                "approver": {"account_id": members["editor"].account_id, "label": "Editor"},
                "granted_at": "2026-12-10T10:00:00.000Z", "revoked_at": None}
    _rejected(_push(api, members["editor"], ws, b, [op_create("approval", new_id(), approval)])[0], "forbidden")
    _ok(api, members["editor"], ws, b, op_update("content_item", cid, r[0], r[1], _cd("by editor", "draft")))
    assert _counts(owner_engine) != before


# ------------------------------------------------------------------ SP-BU
def test_brief_uniqueness(api, owner_engine):
    u, ws, b = _setup(api)
    cid = new_id()
    _ok(api, u, ws, b, op_create("content_item", cid, _cd("b", "draft")))
    b1 = new_id()
    rb1 = _ok(api, u, ws, b, op_create("brief", b1, {"content_id": cid, "topic": "first"}))
    before = _counts(owner_engine)
    _rejected(_push(api, u, ws, b, [op_create("brief", new_id(), {"content_id": cid, "topic": "second"})])[0],
              "brief_exists", "/data/content_id")
    assert _counts(owner_engine) == before
    # pre-existing duplicate (pre-I02 data): kept, still editable, never discarded; a third is still refused
    dup = new_id()
    with legacy_writer():
        rd = _ok(api, u, ws, b, op_create("brief", dup, {"content_id": cid, "topic": "other device"}))
    rd = _ok(api, u, ws, b, op_update("brief", dup, rd[0], rd[1], {"content_id": cid, "topic": "other device, edited"}))
    _rejected(_push(api, u, ws, b, [op_create("brief", new_id(), {"content_id": cid, "topic": "third"})])[0],
              "brief_exists", "/data/content_id")
    with owner_engine.begin() as c:
        live = c.execute(text("""SELECT count(*) FROM entity_heads WHERE kind='brief' AND deleted_at IS NULL
                                 AND data->>'content_id'=:c"""), {"c": cid}).scalar()
    assert live == 2
    # recovery: the user keeps one; the other's history stays
    _ok(api, u, ws, b, op_delete("brief", dup, rd[0], rd[1]))
    assert _head(owner_engine, dup, "brief")["deleted_at"] is not None
    _ok(api, u, ws, b, op_delete("brief", b1, rb1[0], rb1[1]))
    _ok(api, u, ws, b, op_create("brief", new_id(), {"content_id": cid, "topic": "fresh"}))


def test_brief_uniqueness_concurrent(api, owner_engine):
    u, ws, b = _setup(api)
    for round_ in range(4):
        cid = new_id()
        _ok(api, u, ws, b, op_create("content_item", cid, _cd(f"race {round_}", "draft")))
        devices = [api.session(u, new_id()) for _ in range(3)]
        start = threading.Barrier(len(devices))

        def go(d):
            start.wait()
            return _push(api, d, ws, b, [op_create("brief", new_id(), {"content_id": cid, "topic": d.device_id})])[0]

        with concurrent.futures.ThreadPoolExecutor(len(devices)) as ex:
            results = list(ex.map(go, devices))
        assert sum(r["status"] == "accepted" for r in results) == 1, results
        for r in results:
            if r["status"] != "accepted":
                _rejected(r, "brief_exists", "/data/content_id")
        with owner_engine.begin() as c:
            assert c.execute(text("""SELECT count(*) FROM entity_heads WHERE kind='brief' AND deleted_at IS NULL
                                     AND data->>'content_id'=:c"""), {"c": cid}).scalar() == 1
