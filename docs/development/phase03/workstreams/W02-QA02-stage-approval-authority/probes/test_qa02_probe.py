"""PH03-W02-QA02 independent server probes (QA-only)."""
from sqlalchemy import text
from helpers import new_id, op_create, op_update
from test_w02_stage_policy import _setup, _push, _ok, _cd, _walk, TO_REVIEW


def test_sq01_resolution_nonedge_refused_by_server(api):
    u, ws, b = _setup(api)
    cid = new_id()
    r = _ok(api, u, ws, b, op_create("content_item", cid, _cd("c", "draft")))
    res = _push(api, u, ws, b, [op_update("content_item", cid, r[0], r[1], _cd("mine", "review"))])[0]
    print("EVIDENCE SQ-01", res["status"], res.get("problem", {}).get("errors"))
    assert res["status"] == "rejected"


def test_sq02_client_approval_record_on_linked_workspace(api, owner_engine):
    u, ws, b = _setup(api)
    cid = new_id()
    r = _ok(api, u, ws, b, op_create("content_item", cid, _cd("c", "draft")))
    r = _walk(api, u, ws, b, cid, r, "c", TO_REVIEW)
    approval = {"target": {"kind": "content_item", "id": cid, "rev": r[0], "sha256": r[1]},
                "approver": {"account_id": u.account_id, "label": "Owner"},
                "granted_at": "2026-12-10T13:30:00Z", "revoked_at": None}
    res = _push(api, u, ws, b, [op_create("approval", new_id(), approval)])[0]
    with owner_engine.begin() as c:
        st = c.execute(text("SELECT data->>'stage' FROM entity_heads WHERE kind='content_item' AND id=:i"), {"i": cid}).scalar()
    print("EVIDENCE SQ-02 owner pushes approval entity on linked ws:", res["status"], res.get("problem"), "content stage:", st)
