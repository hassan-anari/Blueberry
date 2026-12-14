"""PH04-AB-M1-R01 R3 (QA-M1-F04): the Agent action / proposal number domain.

Cross-language: tests/fixtures/agent_bridge/number_domain.json is checked here against the live server modules
(agent.numbers decision + contract.canonical digest) and in tests/ui/agent/test_bridge.c against the desktop strict
canonicaliser (bb_ag_jcs_sha256_agent). Server paths: a model tool call carrying an unsafe integer is refused
(`unsafe_number`) before any record or digest exists; the safe boundary value is admitted; existing golden digest
vectors are unchanged (test_m1_bridge_golden)."""
from __future__ import annotations

import json
import os

import pytest

from agent_helpers import Agent
from blueberry_server import db
from blueberry_server.agent import numbers
from blueberry_server.contract import sha256_of

FIX = os.path.join(os.path.dirname(__file__), "..", "..", "tests", "fixtures", "agent_bridge", "number_domain.json")


def test_fixture_matches_server_decision_and_canonical_digest():
    vec = json.load(open(FIX, encoding="utf-8"))["vectors"]
    assert len(vec) >= 60
    for v in vec:
        doc = json.loads(v["json"])
        admitted = numbers.unsafe_number(doc) is None
        assert admitted == v["admitted"], v["name"]
        if admitted:
            assert sha256_of(doc) == v["digest"], v["name"]
        else:
            assert v["digest"] is None


@pytest.mark.parametrize("value,ok", [(0, True), (2 ** 53 - 1, True), (-(2 ** 53 - 1), True), (2 ** 53, False),
                                      (-(2 ** 53), False), (10 ** 30, False), (1.5, True), (1e21, True),
                                      (float("inf"), False), (True, True), (None, True)])
def test_boundaries(value, ok):
    assert (numbers.unsafe_number({"a": [{"b": value}]}) is None) == ok
    if not ok:
        assert numbers.unsafe_number({"a": [{"b": value}]}) == "/a/0/b"


@pytest.fixture
def ag(api, http):
    return Agent(api, http)


H = "c" * 64


def _ctx(u):
    return {"content": None, "planning_period": None, "surface": {"route_id": "AGENT-01", "selection": []},
            "capabilities": {"catalogue_version": "core-1.0.0", "policy_version": "m1.1",
                             "ops": [{"op": "ui.navigate", "op_version": 1, "state": "ready", "reason": None}], "digest": H},
            "device": {"device_id": u.device_id}}


def _tool_reason(u, run_id, tool):
    with db.scoped(u.account_id) as conn:
        r = db.one(conn, "SELECT status, reason FROM agent_tool_executions WHERE run_id=:r AND tool=:t ORDER BY started_at DESC "
                         "LIMIT 1", r=run_id, t=tool)
    return r


def _blocks(ag, u, cid, branch):
    return [b for m in ag.messages(u, cid, branch=branch) for b in m["blocks"]]


@pytest.mark.parametrize("rev,expect", [(2 ** 53, "unsafe_number"), (2 ** 53 - 1, "target_not_found")])
def test_local_action_args_unsafe_integer_refused_before_any_record(ag, rev, expect):
    u, ws, (b,) = ag.setup()
    c = ag.conversation(u, ws, b)
    nav = '#mock:tool=ui.navigate {"route_id": "HOME-01", "params": {"id": "11111111-1111-4111-8111-111111111111", "rev": %d}}' % rev
    s = ag.send_ok(u, c["id"], nav, context=_ctx(u))
    ag.work()
    assert not [x for x in _blocks(ag, u, c["id"], s["branch_id"]) if x["kind"] == "local_action"]
    r = _tool_reason(u, s["run_id"], "ui.navigate")
    assert r is not None and r["reason"] == expect, r
    with db.scoped(u.account_id) as conn:
        assert db.one(conn, "SELECT count(*) AS n FROM agent_local_actions WHERE run_id=:r", r=s["run_id"])["n"] == 0


def test_proposal_data_unsafe_integer_refused(ag):
    u, ws, (b,) = ag.setup()
    c = ag.conversation(u, ws, b)
    txt = ('#mock:tool=content.propose_changes {"summary": "n", "ops": [{"op": "create", "kind": "content_item", '
           '"data": {"title": "x", "stage": "draft", "n": %d}}]}' % (2 ** 53))
    s = ag.send_ok(u, c["id"], txt)
    ag.work()
    assert not [x for x in _blocks(ag, u, c["id"], s["branch_id"]) if x["kind"] == "proposal_ref"]
    r = _tool_reason(u, s["run_id"], "content.propose_changes")
    assert r is not None and r["reason"] == "unsafe_number", r
