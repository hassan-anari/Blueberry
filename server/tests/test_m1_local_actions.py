"""PH04-AB-M1 (M1.3/M1.4/M1.5 server side): Agent contract 1.1.0 candidate — capability-gated local tools, the
`ui.navigate` local action (request, ack, outcome, expiry, uncertainty), complete-identity binding, isolation, and
the CP-K6 revert route. Real HTTP, real PostgreSQL/RLS, the real durable job path and the deterministic MockProvider
(no live provider). Evidence class E1 (server half)."""
from __future__ import annotations

import datetime as dt
import json

import pytest

from agent_helpers import Agent
from blueberry_server import db
from blueberry_server.agent import local_actions, tools
from helpers import assert_problem, assert_schema, content, new_id, op_create

H = "c" * 64


@pytest.fixture
def ag(api, http):
    return Agent(api, http)


def ctx(u, *, state="ready", device=None, route="HOME-01", with_device=True):
    c = {"content": None, "planning_period": None, "surface": {"route_id": route, "selection": []},
         "capabilities": {"catalogue_version": "core-1.0.0", "policy_version": "m1.1",
                          "ops": [{"op": "ui.navigate", "op_version": 1, "state": state, "reason": None}], "digest": H}}
    c["device"] = {"device_id": device or u.device_id} if with_device else None
    return c


NAV = '#mock:tool=ui.navigate {"route_id": "PLAN-01", "params": {}}'


def _blocks(ag, u, cid, branch):
    return [b for m in ag.messages(u, cid, branch=branch) for b in m["blocks"]]


def _local(ag, u, cid, branch):
    bl = [b for b in _blocks(ag, u, cid, branch) if b["kind"] == "local_action"]
    return bl[0]["payload"]["request"] if bl else None


def _request(ag, u, ws, b, **kw):
    c = ag.conversation(u, ws, b)
    s = ag.send_ok(u, c["id"], NAV, context=ctx(u, **kw))
    ag.work()
    return c, s, _local(ag, u, c["id"], s["branch_id"])


def _ack(http, u, req, key=None, **over):
    body = {"digest": req["digest"], "device_id": req["device_id"], **over}
    return http.post(f"/agent/local-actions/{req['action_id']}/ack", json=body, headers=u.hk(key))


def _outcome(http, u, req, state="succeeded", key=None, summary=None, **over):
    body = {"digest": req["digest"], "device_id": req["device_id"], "attempt_no": 1, "state": state, "outputs": [],
            "summary": summary if summary is not None else {"route_id": "PLAN-01", "navigated": state == "succeeded"},
            "error_code": None, **over}
    return http.post(f"/agent/local-actions/{req['action_id']}/outcome", json=body, headers=u.hk(key))


def test_capabilities_advertise_local_ops_and_block_kind(ag, http):
    u, ws, (b,) = ag.setup()
    r = http.get("/agent/capabilities", headers=u.h)
    body = assert_schema("getAgentCapabilities", r, 200)
    assert body["local_ops"] == ["ui.navigate"] and "local_action" in body["block_kinds"]
    caps = http.get("/capabilities").json()
    assert caps["schemas"]["blueberry.agent"] == "1.1.0"


def test_local_tool_offered_only_when_snapshot_ready_with_device():
    names = lambda c: {t["name"] for t in tools.model_schemas("auto", c)}   # noqa: E731
    assert "ui.navigate" not in names(None)
    assert "ui.navigate" not in names({"capabilities": {"ops": [{"op": "ui.navigate", "op_version": 1,
                                                                   "state": "ready"}]}})          # no device
    dev = {"device_id": new_id()}
    for st in ("not_installed", "blocked", "unavailable", "failed", "disabled"):
        c = {"device": dev, "capabilities": {"ops": [{"op": "ui.navigate", "op_version": 1, "state": st}]}}
        assert "ui.navigate" not in names(c), st
    c = {"device": dev, "capabilities": {"ops": [{"op": "ui.navigate", "op_version": 2, "state": "ready"}]}}
    assert "ui.navigate" not in names(c)                                                           # wrong version
    c = {"device": dev, "capabilities": {"ops": [{"op": "ui.navigate", "op_version": 1, "state": "ready"}]}}
    assert "ui.navigate" in names(c) and "ui.navigate" in {t["name"] for t in tools.model_schemas("answer_only", c)}


def test_send_refuses_foreign_or_missing_device_binding(ag, http, api):
    u, ws, (b,) = ag.setup()
    c = ag.conversation(u, ws, b)
    r = ag.send(u, c["id"], "hi", context=ctx(u, device=new_id()))
    assert_problem(r, "validation_failed", 422)
    r = ag.send(u, c["id"], "hi", context=ctx(u, with_device=False))
    assert_problem(r, "validation_failed", 422)


def test_navigate_full_server_path_request_ack_outcome(ag, http):
    u, ws, (b,) = ag.setup()
    c, s, req = _request(ag, u, ws, b)
    assert req is not None and req["op"] == "ui.navigate" and req["device_id"] == u.device_id
    assert req["scope"] == {"workspace_id": ws, "brand_id": b} and req["account_id"] == u.account_id
    assert req["args"] == {"route_id": "PLAN-01", "params": {}} and req["requires_confirmation"] == "confirm"
    assert req["digest"] == local_actions.request_digest(req)
    assert ag.run(u, s["run_id"])["state"] == "completed"           # the run completes; it never waits for the desktop
    got = assert_schema("getLocalAction", http.get(f"/agent/local-actions/{req['action_id']}", headers=u.h), 200)
    assert got["state"] == "requested" and got["acknowledged_at"] is None
    k = new_id()
    a1 = assert_schema("ackLocalAction", _ack(http, u, req, key=k), 200)
    a2 = assert_schema("ackLocalAction", _ack(http, u, req, key=k), 200)                  # idempotent replay
    assert a1 == a2 and a1["state"] == "acknowledged"
    o = assert_schema("reportLocalActionOutcome", _outcome(http, u, req), 200)
    assert o["state"] == "succeeded" and o["outcome"]["summary"] == {"route_id": "PLAN-01", "navigated": True}
    # same report again (new key): idempotent success; contradicting report: 409, kept as evidence, state unchanged
    assert _outcome(http, u, req).status_code == 200
    assert_problem(_outcome(http, u, req, state="failed", error_code="x"), "revision_conflict", 409)
    with db.scoped(u.account_id) as conn:
        row = db.one(conn, "SELECT state, evidence FROM agent_local_actions WHERE id=:i", i=req["action_id"])
    assert row["state"] == "succeeded" and len(row["evidence"]) == 1


def test_capability_not_ready_yields_no_action(ag):
    u, ws, (b,) = ag.setup()
    c, s, req = _request(ag, u, ws, b, state="blocked")
    assert req is None
    # the model's call (forced by the mock) is refused/failed; nothing is recorded
    with db.scoped(u.account_id) as conn:
        assert db.one(conn, "SELECT count(*) AS n FROM agent_local_actions")["n"] == 0


def test_binding_device_digest_account_isolation(ag, http, api):
    u, ws, (b,) = ag.setup()
    c, s, req = _request(ag, u, ws, b)
    # same account, another device/session: refused
    u2 = api.session(u, new_id())
    assert_problem(_ack(http, u2, req, device_id=u2.device_id), "revision_conflict", 409)
    assert_problem(_ack(http, u2, req), "revision_conflict", 409)
    # wrong digest
    assert_problem(_ack(http, u, req, digest="d" * 64), "revision_conflict", 409)
    # another account: 404 for read, ack and outcome (no disclosure)
    other = api.user()
    assert_problem(http.get(f"/agent/local-actions/{req['action_id']}", headers=other.h), "not_found", 404)
    assert_problem(_ack(http, other, req), "not_found", 404)
    assert_problem(_outcome(http, other, req), "not_found", 404)
    # summary keys are restricted per op (no paths / free data)
    assert_problem(_outcome(http, u, req, summary={"path": "C:/x"}), "validation_failed", 422)


def test_missing_ack_is_delivery_uncertain_and_late_outcome_attributable(ag, http, monkeypatch):
    u, ws, (b,) = ag.setup()
    c, s, req = _request(ag, u, ws, b)
    later = local_actions.utcnow() + dt.timedelta(hours=1)
    monkeypatch.setattr(local_actions, "utcnow", lambda: later)            # time passes past expires_at
    got = http.get(f"/agent/local-actions/{req['action_id']}", headers=u.h).json()
    assert got["state"] == "delivery_uncertain"           # silence is not proof of non-delivery or non-execution
    late = assert_schema("reportLocalActionOutcome", _outcome(http, u, req), 200)
    assert late["state"] == "succeeded" and late["acknowledged_at"] is not None


def test_acknowledged_without_outcome_becomes_effect_unknown_then_reconciled(ag, http, monkeypatch):
    u, ws, (b,) = ag.setup()
    c, s, req = _request(ag, u, ws, b)
    assert _ack(http, u, req).status_code == 200
    monkeypatch.setitem(local_actions.DEFAULTS, "grace_s", 0)
    later = local_actions.utcnow() + dt.timedelta(hours=1)
    monkeypatch.setattr(local_actions, "utcnow", lambda: later)
    assert http.get(f"/agent/local-actions/{req['action_id']}", headers=u.h).json()["state"] == "effect_unknown"
    # the desktop reports an undecidable interruption: stays effect_unknown (non-terminal), then a reconciled result
    r = _outcome(http, u, req, state="effect_unknown", summary={"route_id": "PLAN-01"}, error_code="interrupted")
    assert r.status_code == 200 and r.json()["state"] == "effect_unknown"
    r = _outcome(http, u, req, state="failed", summary={"route_id": "PLAN-01", "navigated": False},
                 error_code="not_committed")
    assert r.status_code == 200 and r.json()["state"] == "failed"


def test_request_record_is_immutable_and_terminal_final(ag, http):
    u, ws, (b,) = ag.setup()
    c, s, req = _request(ag, u, ws, b)
    assert _outcome(http, u, req).status_code == 200
    for sql in ("UPDATE agent_local_actions SET state='failed' WHERE id=:i",
                "UPDATE agent_local_actions SET request = request || '{\"op\": \"x.y\"}'::jsonb WHERE id=:i",
                "UPDATE agent_local_actions SET device_id = gen_random_uuid() WHERE id=:i"):
        with pytest.raises(Exception, match="immutable|final"):
            with db.scoped(u.account_id) as conn:
                n = db.exec_(conn, sql, i=req["action_id"])
                assert False, f"update not refused: {n}"


def test_action_limit_per_run(ag, http, monkeypatch):
    monkeypatch.setitem(local_actions.DEFAULTS, "max_actions_per_run", 1)
    u, ws, (b,) = ag.setup()
    c = ag.conversation(u, ws, b)
    s = ag.send_ok(u, c["id"], NAV + "\n" + NAV.replace("PLAN-01", "PLAN-02"), context=ctx(u))
    ag.work()
    reqs = [bl for bl in _blocks(ag, u, c["id"], s["branch_id"]) if bl["kind"] == "local_action"]
    assert len(reqs) == 1


def test_revert_route_cp_k6_round_trip(ag, http, api):
    """M1.5 server half: proposal -> approve (exact digest) -> revision -> revert proposal via route -> approve."""
    u, ws, (b,) = ag.setup()
    cid = new_id()
    r = api.push(u, ws, b, [op_create("content_item", cid, content("Draft A"))])
    assert r.status_code == 200, r.text
    with db.scoped(u.account_id) as conn:
        h = db.one(conn, "SELECT rev, sha256, data FROM entity_heads WHERE id=:i", i=cid)
    data = dict(h["data"], title="Draft B")
    args = {"summary": "Rename", "ops": [{"op": "update", "kind": "content_item", "id": cid, "data": data}]}
    c = ag.conversation(u, ws, b)
    s = ag.send_ok(u, c["id"], "#mock:tool=content.propose_changes " + json.dumps(args))
    ag.work()
    pref = [bl for bl in _blocks(ag, u, c["id"], s["branch_id"]) if bl["kind"] == "proposal_ref"][0]["payload"]
    # wrong digest refused; exact digest applies
    bad = http.post(f"/agent/proposals/{pref['proposal_id']}/decision", headers=u.hk(),
                    json={"digest": "e" * 64, "decision": "approve", "op_indexes": None})
    assert_problem(bad, "revision_conflict", 409)
    ok = http.post(f"/agent/proposals/{pref['proposal_id']}/decision", headers=u.hk(),
                   json={"digest": pref["digest"], "decision": "approve", "op_indexes": None})
    assert ok.status_code == 200 and ok.json()["state"] == "applied"
    with db.scoped(u.account_id) as conn:
        assert db.one(conn, "SELECT data FROM entity_heads WHERE id=:i", i=cid)["data"]["title"] == "Draft B"
    rv = http.post(f"/agent/proposals/{pref['proposal_id']}/revert", headers=u.hk())
    rp = assert_schema("revertProposal", rv, 201)
    assert rp["state"] == "pending" and rp["tool"] == "proposal.revert" and rp["run_id"] == ok.json()["run_id"]
    # reverting a non-applied proposal is refused
    assert_problem(http.post(f"/agent/proposals/{rp['id']}/revert", headers=u.hk()), "revision_conflict", 409)
    ok2 = http.post(f"/agent/proposals/{rp['id']}/decision", headers=u.hk(),
                    json={"digest": rp["digest"], "decision": "approve", "op_indexes": None})
    assert ok2.status_code == 200 and ok2.json()["state"] == "applied"
    with db.scoped(u.account_id) as conn:
        assert db.one(conn, "SELECT data FROM entity_heads WHERE id=:i", i=cid)["data"]["title"] == "Draft A"
    # another account cannot revert (404)
    other = api.user()
    assert_problem(http.post(f"/agent/proposals/{pref['proposal_id']}/revert", headers=other.hk()), "not_found", 404)


# ---------------------------------------------------------------- PH04-AB-M1-R01 R5 (QA-M1-F06): conflicting outcomes
def _row(u, aid):
    with db.scoped(u.account_id) as conn:
        return db.one(conn, "SELECT state, outcome, evidence FROM agent_local_actions WHERE id=:i", i=aid)


def test_r5_loser_after_winner_committed_between_read_and_effect(ag, http, monkeypatch):
    """Deterministic interleaving (the QA QS-06 order): report B enters the outcome path while the record is open, report
    A commits a terminal state before B's transaction runs. B is refused 409 and kept as evidence; A stays."""
    u, ws, (b,) = ag.setup()
    _, _, req = _request(ag, u, ws, b)
    real_run = local_actions.idem.run
    fired = {"n": 0}

    def interleave(account_id, op, key, body, effect, **kw):
        if body.get("state") == "failed" and fired["n"] == 0:
            fired["n"] = 1
            ra = _outcome(http, u, req, state="succeeded")
            assert ra.status_code == 200 and ra.json()["state"] == "succeeded"
        return real_run(account_id, op, key, body, effect, **kw)

    monkeypatch.setattr(local_actions.idem, "run", interleave)
    rb = _outcome(http, u, req, state="failed", error_code="x", summary={"route_id": "PLAN-01", "navigated": False})
    monkeypatch.setattr(local_actions.idem, "run", real_run)
    assert_problem(rb, "revision_conflict", 409)
    r = _row(u, req["action_id"])
    assert r["state"] == "succeeded" and r["outcome"]["state"] == "succeeded"
    assert len(r["evidence"]) == 1 and r["evidence"][0]["report"]["state"] == "failed"


def test_r5_concurrent_contradicting_reports(ag, http):
    """Real concurrency: two contradicting reports race on each of several actions. Exactly one terminal state (the
    first committed), the other answered 409 and kept as evidence — never 200 with the winner's state, never lost."""
    import concurrent.futures as cf
    u, ws, (b,) = ag.setup()
    for _ in range(4):
        _, _, req = _request(ag, u, ws, b)
        bodies = [("succeeded", {}), ("failed", {"error_code": "x", "summary": {"route_id": "PLAN-01", "navigated": False}})]
        with cf.ThreadPoolExecutor(max_workers=2) as pool:
            futs = [pool.submit(_outcome, http, u, req, st, None, kw.get("summary"), **{k: v for k, v in kw.items() if k != "summary"})
                    for st, kw in bodies]
            res = [f.result() for f in futs]
        codes = sorted(r.status_code for r in res)
        assert codes == [200, 409], [(r.status_code, r.text[:120]) for r in res]
        winner = [r for r in res if r.status_code == 200][0].json()["state"]
        loser = "failed" if winner == "succeeded" else "succeeded"
        row = _row(u, req["action_id"])
        assert row["state"] == winner
        assert len(row["evidence"]) == 1 and row["evidence"][0]["report"]["state"] == loser


def test_r5_idempotent_repeats_and_uncertain_delivery(ag, http):
    """Same key replayed (the desktop's resend after an uncertain delivery): the stored answer, nothing recorded twice.
    Identical content with a new key: 200. A contradicting report replayed with its key: the same 409, one evidence
    entry; with a new key: a new received report, kept again."""
    u, ws, (b,) = ag.setup()
    _, _, req = _request(ag, u, ws, b)
    kw, kl = new_id(), new_id()
    r1 = _outcome(http, u, req, key=kw)
    r2 = _outcome(http, u, req, key=kw)                                        # delivery uncertain -> same key again
    assert r1.status_code == r2.status_code == 200 and r1.json() == r2.json()
    assert _outcome(http, u, req).status_code == 200                          # identical content, new key
    bad = {"state": "cancelled", "error_code": "x", "summary": {"route_id": "PLAN-01", "navigated": False}}
    assert_problem(_outcome(http, u, req, bad["state"], kl, bad["summary"], error_code="x"), "revision_conflict", 409)
    assert_problem(_outcome(http, u, req, bad["state"], kl, bad["summary"], error_code="x"), "revision_conflict", 409)
    assert len(_row(u, req["action_id"])["evidence"]) == 1                   # the replay recorded nothing twice
    assert_problem(_outcome(http, u, req, bad["state"], None, bad["summary"], error_code="x"), "revision_conflict", 409)
    r = _row(u, req["action_id"])
    assert r["state"] == "succeeded" and len(r["evidence"]) == 2
    got = http.get(f"/agent/local-actions/{req['action_id']}", headers=u.h).json()   # the read-back a desktop does
    assert got["state"] == "succeeded" and got["outcome"]["state"] == "succeeded"


def test_r5_account_isolation_of_conflicts(ag, http, api):
    """Another account's report (contradicting or not) learns nothing (404) and leaves no evidence."""
    u, ws, (b,) = ag.setup()
    _, _, req = _request(ag, u, ws, b)
    assert _outcome(http, u, req).status_code == 200
    other = api.user()
    for st in ("failed", "succeeded"):
        assert_problem(_outcome(http, other, req, st), "not_found", 404)
    r = _row(u, req["action_id"])
    assert r["state"] == "succeeded" and not (r["evidence"] or [])
