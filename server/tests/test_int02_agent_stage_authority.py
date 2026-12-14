"""PH04-AB-INT02 (IP-8): combined authority of the Content Domain (PR #103) and the Agent (PR #67).

Agent proposals change domain data only through `domain.apply_op`, the one writer, so the W02 stage policy
(`_check_stage_policy`) applies to them exactly as it applies to sync, PUT/DELETE and restore/undo.

The negative control: an Agent proposal that moves content from `review` to `approved` is unauthorized. A linked
workspace has no server-authoritative approval yet (OD-PL-04), so the edge is refused as
`linked_approval_unavailable`. The control checks four things:
- The decision is refused as `validation_failed` (422) with the domain's own pointer and code. It is never reported as
  "stale".
- Nothing is applied: same revision, same stage, no revision row and no provenance.
- The proposal stays pending and can still be rejected.
- The refusal comes from the domain rule at `apply_op`. With that one rule switched off (`legacy_writer`, test
  instrument only), the same proposal applies. A permitted stage edge (`review` to `editing`) applies normally.
"""
from __future__ import annotations

import json

import pytest

from agent_helpers import Agent
from helpers import assert_problem, content, legacy_writer, new_id, op_create


@pytest.fixture
def ag(api, http):
    return Agent(api, http)


def _propose(ag, u, cid, ops_json, summary="تغییر مرحله"):
    arg = json.dumps({"summary": summary, "ops": ops_json}, ensure_ascii=False)
    s = ag.send_ok(u, cid, f"change it\n#mock:tool=content.propose_changes {arg}")
    ag.work()
    out = ag.messages(u, cid, branch=s["branch_id"])[-1]
    refs = [bl for bl in out["blocks"] if bl["kind"] == "proposal_ref"]
    assert len(refs) == 1, out
    return refs[0]["payload"]["proposal_id"]


def _content_in_review(api, u, ws, b, title="ریل در بازبینی"):
    eid = new_id()
    with legacy_writer():   # fixture history only: content already in review (the gate under test is not involved)
        r = api.push(u, ws, b, [op_create("content_item", eid, content(title, stage="review"))])
    assert r.json()["results"][0]["status"] == "accepted", r.text
    return eid


def _decide(http, u, pid, decision="approve"):
    p = http.get(f"/agent/proposals/{pid}", headers=u.h).json()
    return http.post(f"/agent/proposals/{pid}/decision", json={"digest": p["digest"], "decision": decision,
                                                               "op_indexes": None}, headers=u.hk())


def test_int02_unauthorized_stage_controlled_agent_proposal_is_refused(ag, api, http):
    u, ws, (b,) = ag.setup()
    eid = _content_in_review(api, u, ws, b)
    c = ag.conversation(u, ws, b)
    pid = _propose(ag, u, c["id"], [{"op": "update", "kind": "content_item", "id": eid,
                                     "data": {"title": "ریل در بازبینی", "stage": "approved", "tags": []}}])
    assert http.get(f"/agent/proposals/{pid}", headers=u.h).json()["state"] == "pending"

    r = _decide(http, u, pid)
    assert_problem(r, "validation_failed", 422)
    assert {"pointer": "/data/stage", "code": "linked_approval_unavailable"} in r.json()["errors"], r.text
    # nothing applied: same head, no new revision
    ent = http.get(f"/entities/content_item/{eid}", headers=u.h).json()
    assert ent["rev"] == 1 and ent["data"]["stage"] == "review"
    # the proposal did not go stale (no target changed); it can still be decided, and rejected
    assert http.get(f"/agent/proposals/{pid}", headers=u.h).json()["state"] == "pending"
    again = _decide(http, u, pid)                      # deterministic: the same domain refusal, still nothing applied
    assert_problem(again, "validation_failed", 422)
    assert http.get(f"/entities/content_item/{eid}", headers=u.h).json()["rev"] == 1
    rej = _decide(http, u, pid, "reject")
    assert rej.status_code == 200 and rej.json()["state"] == "rejected"
    assert http.get(f"/entities/content_item/{eid}", headers=u.h).json()["rev"] == 1


def test_int02_permitted_stage_edge_applies_through_apply_op(ag, api, http):
    u, ws, (b,) = ag.setup()
    eid = _content_in_review(api, u, ws, b)
    c = ag.conversation(u, ws, b)
    pid = _propose(ag, u, c["id"], [{"op": "update", "kind": "content_item", "id": eid,
                                     "data": {"title": "ریل در بازبینی", "stage": "editing", "tags": []}}])
    r = _decide(http, u, pid)
    assert r.status_code == 200 and r.json()["state"] == "applied", r.text
    ent = http.get(f"/entities/content_item/{eid}", headers=u.h).json()
    assert ent["rev"] == 2 and ent["data"]["stage"] == "editing"


def test_int02_refusal_comes_from_the_domain_stage_rule(ag, api, http):
    """Control: with only `_check_stage_policy` switched off (test instrument), the same proposal applies, so the
    refusal above is the domain's stage rule at apply_op, not anything Agent-specific."""
    u, ws, (b,) = ag.setup()
    eid = _content_in_review(api, u, ws, b)
    c = ag.conversation(u, ws, b)
    pid = _propose(ag, u, c["id"], [{"op": "update", "kind": "content_item", "id": eid,
                                     "data": {"title": "ریل در بازبینی", "stage": "approved", "tags": []}}])
    with legacy_writer():
        r = _decide(http, u, pid)
    assert r.status_code == 200 and r.json()["state"] == "applied", r.text
    assert http.get(f"/entities/content_item/{eid}", headers=u.h).json()["data"]["stage"] == "approved"
