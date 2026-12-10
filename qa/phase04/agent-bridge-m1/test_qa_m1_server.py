"""PH04-AB-M1-QA01 (owner: E-QA) — bounded independent server cases for M1 local actions at the exact reviewed source.

Copied into server/tests/ by the QA workflow at run time only (reuses the suite's conftest: real HTTP against the app,
real PostgreSQL with RLS, the real durable job path, the deterministic MockProvider; no live provider). The reviewed
tree is not modified. Cases complement server/tests/test_m1_local_actions.py (see qa/phase04/agent-bridge-m1/REVIEW.md):
  QS-01 a report naming a non-terminal / unknown state is refused
  QS-02 outcome from the same account but another device/session is refused (409) and not recorded
  QS-03 delivery_uncertain -> late acknowledgement is accepted and attributed (never "not delivered")
  QS-04 expired_unexecuted accepted only after delivery_uncertain (Amendment B table)     [observation]
  QS-05 same Idempotency-Key with a different body is refused (no silent replay of another report)
  QS-06 two contradicting terminal reports racing: exactly one terminal state; the loser is refused 409 and kept as
        evidence (Amendment B "contradicting report recorded as conflict evidence, never applied")
  QS-07 digest of another action is refused on ack and outcome
  QS-08 summary value types are enforced per op (navigated must be a boolean)
  QS-09 cross-account: another account's report never changes the record and learns nothing (404)
  QS-10 a contradicting report after terminal is kept as evidence and the state is unchanged (also with a new device
        key reuse) — repeat of the author's case with failed->succeeded order
"""
from __future__ import annotations

import datetime as dt

import pytest

from agent_helpers import Agent
from blueberry_server import db
from blueberry_server.agent import local_actions
from helpers import assert_problem, new_id

H = "c" * 64
NAV = '#mock:tool=ui.navigate {"route_id": "HOME-01", "params": {}}'


@pytest.fixture
def ag(api, http):
    return Agent(api, http)


def ctx(u, device=None):
    return {"content": None, "planning_period": None, "surface": {"route_id": "AGENT-01", "selection": []},
            "capabilities": {"catalogue_version": "core-1.0.0", "policy_version": "m1.1",
                             "ops": [{"op": "ui.navigate", "op_version": 1, "state": "ready", "reason": None}], "digest": H},
            "device": {"device_id": device or u.device_id}}


def request(ag, u, ws, b):
    c = ag.conversation(u, ws, b)
    s = ag.send_ok(u, c["id"], NAV, context=ctx(u))
    ag.work()
    for m in ag.messages(u, c["id"], branch=s["branch_id"]):
        for bl in m["blocks"]:
            if bl["kind"] == "local_action":
                return bl["payload"]["request"]
    raise AssertionError("no local_action block")


def ack(http, u, req, key=None, **over):
    body = {"digest": req["digest"], "device_id": req["device_id"], **over}
    return http.post(f"/agent/local-actions/{req['action_id']}/ack", json=body, headers=u.hk(key))


def outcome(http, u, req, state="succeeded", key=None, summary=None, **over):
    body = {"digest": req["digest"], "device_id": req["device_id"], "attempt_no": 1, "state": state, "outputs": [],
            "summary": summary if summary is not None else {"route_id": "HOME-01", "navigated": state == "succeeded"},
            "error_code": None if state == "succeeded" else "qa", **over}
    return http.post(f"/agent/local-actions/{req['action_id']}/outcome", json=body, headers=u.hk(key))


def row(u, aid):
    with db.scoped(u.account_id) as conn:
        return db.one(conn, "SELECT state, outcome, evidence, acknowledged_at FROM agent_local_actions WHERE id=:i", i=aid)


def test_qs01_non_terminal_or_unknown_state_refused(ag, http):
    u, ws, (b,) = ag.setup()
    req = request(ag, u, ws, b)
    for st in ("requested", "acknowledged", "delivery_uncertain", "running", "done", ""):
        r = outcome(http, u, req, state=st)
        assert r.status_code in (409, 422), (st, r.status_code, r.text)
    assert row(u, req["action_id"])["state"] == "requested"


def test_qs02_outcome_from_other_device_refused(ag, http, api):
    u, ws, (b,) = ag.setup()
    req = request(ag, u, ws, b)
    u2 = api.session(u, new_id())
    assert_problem(outcome(http, u2, req), "revision_conflict", 409)
    assert_problem(outcome(http, u2, req, device_id=u2.device_id), "revision_conflict", 409)
    r = row(u, req["action_id"])
    assert r["state"] == "requested" and r["outcome"] is None


def test_qs03_late_ack_after_delivery_uncertain(ag, http, monkeypatch):
    u, ws, (b,) = ag.setup()
    req = request(ag, u, ws, b)
    later = local_actions.utcnow() + dt.timedelta(hours=1)
    monkeypatch.setattr(local_actions, "utcnow", lambda: later)
    assert http.get(f"/agent/local-actions/{req['action_id']}", headers=u.h).json()["state"] == "delivery_uncertain"
    r = ack(http, u, req)
    assert r.status_code == 200 and r.json()["state"] == "acknowledged" and r.json()["acknowledged_at"]


@pytest.mark.xfail(strict=True, reason="QA-M1-F09: the outcome schema refuses expired_unexecuted (422) although Amendment B "
                   "lists delivery_uncertain -> terminal:expired_unexecuted; the desktop reports timed_out instead")
def test_qs04_expired_unexecuted_ordering(ag, http, monkeypatch, record_property):
    """Amendment B: terminal:expired_unexecuted only from delivery_uncertain with a desktop report proving the gate
    refused it. Observation: what the server does with expired_unexecuted reported while still `requested`."""
    u, ws, (b,) = ag.setup()
    req = request(ag, u, ws, b)
    r = outcome(http, u, req, state="expired_unexecuted", summary={"route_id": "HOME-01", "navigated": False})
    record_property("qa_qs04_requested_expired_unexecuted", f"{r.status_code} {r.json().get('state') if r.headers.get('content-type','').startswith('application/json') else ''}")
    print(f"QA INFO QS-04 expired_unexecuted reported while requested -> HTTP {r.status_code} {r.text[:200]}")
    req2 = request(ag, u, ws, b)
    later = local_actions.utcnow() + dt.timedelta(hours=1)
    monkeypatch.setattr(local_actions, "utcnow", lambda: later)
    assert http.get(f"/agent/local-actions/{req2['action_id']}", headers=u.h).json()["state"] == "delivery_uncertain"
    r2 = outcome(http, u, req2, state="expired_unexecuted", summary={"route_id": "HOME-01", "navigated": False})
    assert r2.status_code == 200 and r2.json()["state"] == "expired_unexecuted"


def test_qs05_same_idempotency_key_other_body_refused(ag, http):
    u, ws, (b,) = ag.setup()
    req = request(ag, u, ws, b)
    k = new_id()
    assert outcome(http, u, req, state="cancelled", key=k, summary={"route_id": "HOME-01", "navigated": False}).status_code == 200
    r = outcome(http, u, req, state="succeeded", key=k)
    assert r.status_code in (409, 422), r.text
    assert row(u, req["action_id"])["state"] == "cancelled"


@pytest.mark.xfail(strict=True, reason="QA-M1-F08: a contradicting report that passes the open-record check before the "
                   "winner commits is answered 200 with the winner's state and is NOT kept as evidence")
def test_qs06_racing_contradicting_reports_one_terminal_loser_kept(ag, http, monkeypatch):
    """Deterministic interleaving: report B passes the 'contradicting?' check while the record is still open, then
    report A commits a terminal state before B's effect transaction runs."""
    u, ws, (b,) = ag.setup()
    req = request(ag, u, ws, b)
    real_run = local_actions.idem.run
    fired = {"n": 0}

    def interleave(account_id, op, key, body, effect):
        if body.get("state") == "failed" and fired["n"] == 0:
            fired["n"] = 1
            ra = outcome(http, u, req, state="succeeded")          # A wins in between
            assert ra.status_code == 200 and ra.json()["state"] == "succeeded"
        return real_run(account_id, op, key, body, effect)

    monkeypatch.setattr(local_actions.idem, "run", interleave)
    rb = outcome(http, u, req, state="failed", summary={"route_id": "HOME-01", "navigated": False})
    monkeypatch.setattr(local_actions.idem, "run", real_run)
    r = row(u, req["action_id"])
    ev = r["evidence"] or []
    print(f"QA INFO QS-06 loser answered HTTP {rb.status_code} state={rb.json().get('state') if rb.status_code == 200 else '-'}; "
          f"record {r['state']}; evidence entries {len(ev)}")
    assert r["state"] == "succeeded"                                  # exactly one terminal state, the first committed
    assert rb.status_code == 409, f"contradicting loser answered {rb.status_code} {rb.text[:200]}"
    assert len(ev) == 1 and ev[0]["report"]["state"] == "failed"


def test_qs07_digest_of_other_action_refused(ag, http):
    u, ws, (b,) = ag.setup()
    r1, r2 = request(ag, u, ws, b), request(ag, u, ws, b)
    assert_problem(ack(http, u, r1, digest=r2["digest"]), "revision_conflict", 409)
    assert_problem(outcome(http, u, r1, digest=r2["digest"]), "revision_conflict", 409)
    assert row(u, r1["action_id"])["state"] == "requested"


def test_qs08_summary_types_enforced(ag, http):
    u, ws, (b,) = ag.setup()
    req = request(ag, u, ws, b)
    for bad in ({"route_id": "HOME-01", "navigated": "true"}, {"route_id": 1, "navigated": True},
                {"route_id": "HOME-01", "navigated": True, "file": "x"}):
        assert outcome(http, u, req, summary=bad).status_code == 422, bad
    assert row(u, req["action_id"])["state"] == "requested"


def test_qs09_other_account_learns_nothing_changes_nothing(ag, http, api):
    u, ws, (b,) = ag.setup()
    req = request(ag, u, ws, b)
    other = api.user()
    for r in (ack(http, other, req), outcome(http, other, req),
              http.get(f"/agent/local-actions/{req['action_id']}", headers=other.h),
              http.get(f"/agent/local-actions/{new_id()}", headers=other.h)):
        assert_problem(r, "not_found", 404)
    assert row(u, req["action_id"])["state"] == "requested"


def test_qs10_contradiction_after_terminal_kept_failed_first(ag, http):
    u, ws, (b,) = ag.setup()
    req = request(ag, u, ws, b)
    assert outcome(http, u, req, state="failed", summary={"route_id": "HOME-01", "navigated": False}).status_code == 200
    assert_problem(outcome(http, u, req, state="succeeded"), "revision_conflict", 409)
    assert_problem(outcome(http, u, req, state="succeeded"), "revision_conflict", 409)
    r = row(u, req["action_id"])
    assert r["state"] == "failed" and len(r["evidence"]) == 2
