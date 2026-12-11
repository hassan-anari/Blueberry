"""PH04-K03 author regressions for the independent QA remediation list (PH04-K-QA01 RK-1, RK-3, RK-4).
The independent cases themselves run unmodified (markers removed only) in server/qa_validation_phase04/tests."""
from __future__ import annotations

import uuid

import pytest
from sqlalchemy import text

from agent_helpers import Agent
from blueberry_server import jobs
from blueberry_server.agent import context as ctx_mod, orchestrator, runs as runs_mod
from blueberry_server.agent.providers import mock as mock_mod


@pytest.fixture
def ag(api, http):
    return Agent(api, http)


class Crash(BaseException):
    """A worker death: escapes Worker.execute and jobs.run_once (both catch Exception only)."""


def _job_id(owner_engine, run_id):
    with owner_engine.begin() as conn:
        return str(conn.execute(text("SELECT id FROM jobs WHERE payload->>'run_id'=:r"), {"r": run_id}).scalar())


def _expire(owner_engine, run_id):
    with owner_engine.begin() as conn:
        conn.execute(text("UPDATE jobs SET lease_until = now() - interval '1 minute' WHERE payload->>'run_id'=:r"),
                     {"r": run_id})


def _q(owner_engine, sql, **kw):
    with owner_engine.begin() as conn:
        return [dict(r) for r in conn.execute(text(sql), kw).mappings()]


# ------------------------------------------------------------------ RK-1

def test_rk1_attempt_numbers_are_durable_and_interrupted_usage_is_held(ag, owner_engine, monkeypatch):
    u, ws, (b,) = ag.setup()
    c = ag.conversation(u, ws, b)
    s = ag.send_ok(u, c["id"], "crash\n#mock:text=second time lucky")
    orig = mock_mod.MockProvider.stream
    n = {"calls": 0}

    def stream(self, req, cancelled):
        n["calls"] += 1
        if n["calls"] == 1:
            raise Crash()
        yield from orig(self, req, cancelled)
    monkeypatch.setattr(mock_mod.MockProvider, "stream", stream)
    with pytest.raises(Crash):
        jobs.run_once("victim")
    _expire(owner_engine, s["run_id"])
    jobs.run_until_idle(5, worker="rescuer")
    assert ag.run(u, s["run_id"])["state"] == "completed" and n["calls"] == 2
    att = _q(owner_engine, "SELECT id, attempt_no, state, cost_state FROM agent_provider_attempts WHERE run_id=:r "
                           "ORDER BY attempt_no", r=s["run_id"])
    # attempt 1 ended by the dying dispatch (failed) or by recovery (interrupted); never re-numbered
    assert [a["attempt_no"] for a in att] == [1, 2] and att[0]["state"] in ("failed", "interrupted")
    assert att[1]["state"] == "succeeded"
    assert att[0]["cost_state"] == "unknown"
    res = {r["attempt_id"]: r["state"] for r in _q(owner_engine, "SELECT attempt_id::text, state FROM "
                                                                 "agent_usage_reservations WHERE run_id=:r",
                                                   r=s["run_id"])}
    assert res[str(att[0]["id"])] == "held_unknown"           # never released as zero
    run = _q(owner_engine, "SELECT provider_attempts, dispatch_count FROM agent_runs WHERE id=:r", r=s["run_id"])[0]
    assert run == {"provider_attempts": 2, "dispatch_count": 2}


def test_rk1_attempt_budget_is_per_run_across_dispatches(ag, owner_engine, monkeypatch):
    """provider_attempts_per_run (3) bounds the run, not one process: a dispatch that finds the budget used fails the
    run with a provider error instead of creating attempt 4 or reusing a number."""
    u, ws, (b,) = ag.setup()
    c = ag.conversation(u, ws, b)
    s = ag.send_ok(u, c["id"], "x\n#mock:text=never")
    w = orchestrator.Worker(None, s["run_id"])
    w.account_id = u.account_id
    w._claim()
    with owner_engine.begin() as conn:
        for i in (1, 2, 3):
            conn.execute(text("""INSERT INTO agent_provider_attempts (id, run_id, conversation_id, attempt_no, provider_id,
                                   model, route_id, config_version, state, started_at, finished_at, account_id,
                                   tenant_id, workspace_id, brand_id)
                                 SELECT :i, id, conversation_id, :n, 'mock', 'mock-primary', 'auto:x', 'v', 'interrupted',
                                   now(), now(), account_id, tenant_id, workspace_id, brand_id FROM agent_runs
                                 WHERE id=:r"""), {"i": str(uuid.uuid4()), "n": i, "r": s["run_id"]})
    w2 = orchestrator.Worker(None, s["run_id"])
    w2.account_id = u.account_id
    w2.execute()
    run = ag.run(u, s["run_id"])
    assert run["state"] == "failed" and run["error"]["code"] == "provider_error"
    assert _q(owner_engine, "SELECT max(attempt_no) AS m FROM agent_provider_attempts WHERE run_id=:r",
              r=s["run_id"])[0]["m"] == 3


# ------------------------------------------------------------------ RK-3

def test_rk3_job_center_cancel_of_queued_job_cancels_run_and_frees_branch(ag, http, owner_engine):
    u, ws, (b,) = ag.setup()
    c = ag.conversation(u, ws, b)
    s = ag.send_ok(u, c["id"], "x\n#mock:text=never")
    jid = _job_id(owner_engine, s["run_id"])
    r = http.post(f"/jobs/{jid}/cancel", headers=u.hk())
    assert r.status_code == 202 and r.json()["state"] == "cancelled"
    assert ag.run(u, s["run_id"])["state"] == "cancelled"
    ag.work()
    assert ag.run(u, s["run_id"])["state"] == "cancelled"
    evs = ag.events(u, s["run_id"])
    assert [e["type"] for e in evs][-1] == "run.cancelled"
    ag.send_ok(u, c["id"], "again\n#mock:text=ok")                         # branch no longer generating


def test_rk3_job_cancel_when_no_worker_holds_it_fences_the_stale_dispatch(ag, http, owner_engine):
    """The run is running (a dispatch claimed it) but its job is queued again (no lease): a Job Center cancel closes the
    run at once with the partial output kept, and the stale dispatch can no longer publish."""
    u, ws, (b,) = ag.setup()
    c = ag.conversation(u, ws, b)
    s = ag.send_ok(u, c["id"], "x\n#mock:chars=500")
    stale = orchestrator.Worker(None, s["run_id"])
    stale.account_id = u.account_id
    stale._claim()
    stale.buffer = "partial "
    stale._flush(force=True)
    jid = _job_id(owner_engine, s["run_id"])
    assert http.post(f"/jobs/{jid}/cancel", headers=u.hk()).json()["state"] == "cancelled"
    run = ag.run(u, s["run_id"])
    assert run["state"] == "cancelled" and run["partial"] is True
    out = ag.messages(u, c["id"], branch=s["branch_id"])[-1]
    assert out["blocks"][0]["payload"]["text"] == "partial "
    stale.buffer = "late"
    with pytest.raises((runs_mod.Fenced, orchestrator.Stop)):
        stale._flush(force=True)
    assert ag.messages(u, c["id"], branch=s["branch_id"])[-1]["blocks"][0]["payload"]["text"] == "partial "


def test_rk3_job_center_cancel_while_running_records_job_cancelled(ag, http, owner_engine, monkeypatch):
    u, ws, (b,) = ag.setup()
    c = ag.conversation(u, ws, b)
    s = ag.send_ok(u, c["id"], "x\n#mock:chars=400\n#mock:chunk=10")
    jid = _job_id(owner_engine, s["run_id"])
    orig = mock_mod.MockProvider.stream
    fired = {"done": False}

    def stream(self, req, cancelled):
        for i, ev in enumerate(orig(self, req, cancelled)):
            if i == 5 and not fired["done"]:
                fired["done"] = True
                assert http.post(f"/jobs/{jid}/cancel", headers=u.hk()).json()["state"] == "cancel_requested"
            yield ev
    monkeypatch.setattr(mock_mod.MockProvider, "stream", stream)
    ag.work()
    run = ag.run(u, s["run_id"])
    assert run["state"] == "cancelled"
    job = http.get(f"/jobs/{jid}", headers=u.h).json()
    assert job["state"] == "cancelled"
    types = [e["type"] for e in ag.events(u, s["run_id"])]
    assert types.count("run.cancelled") == 1 and "run.completed" not in types


# ------------------------------------------------------------------ RK-4

def test_rk4_priority_order_and_hard_budget(ag, http, monkeypatch, owner_engine):
    orig = ctx_mod.provider_limits
    monkeypatch.setattr(ctx_mod, "provider_limits", lambda: {**orig(), "context_budget_tokens": 800})
    u, ws, (b,) = ag.setup()
    r = http.post(f"/brands/{b}/memories", json={"client_request_id": str(uuid.uuid4()), "category": "voice",
                                                 "value": {"text": "colour teal"}, "status": "approved"},
                  headers=u.hk())
    fid = r.json()["id"]
    c = ag.conversation(u, ws, b)
    parent = None
    ids = []
    for i in range(6):
        s = ag.send_ok(u, c["id"], f"h{i} " + "کلمه " * 180 + f"\n#mock:text=a{i}", parent=parent)
        ag.work()
        parent = ag.messages(u, c["id"], branch=s["branch_id"])[-1]["id"]
        ids.append(s["message_id"])
    s = ag.send_ok(u, c["id"], "colour?", parent=parent)
    ag.work()
    refs = _q(owner_engine, "SELECT context_refs FROM agent_runs WHERE id=:r", r=s["run_id"])[0]["context_refs"]
    assert any(x["kind"] == "memory_fact" and x["id"] == fid for x in refs["refs"])
    assert "APPROVED_FACTS" not in refs["dropped"] and "HISTORY_MESSAGE" in refs["dropped"]
    kept = [x["id"] for x in refs["refs"] if x["kind"] == "message"][1:]
    # only the newest history survives, contiguously (no older message kept after a newer one was dropped)
    assert ids[0] not in kept and (not kept or ids[-1] in kept)
    with ctx_mod_tx(u) as conn:
        run = conn.execute(text("SELECT * FROM agent_runs WHERE id=:r"), {"r": s["run_id"]}).mappings().one()
        conv = conn.execute(text("SELECT * FROM agent_conversations WHERE id=:c"), {"c": c["id"]}).mappings().one()
        built = ctx_mod.build(conn, run, conv)
    total = sum(ctx_mod.estimate_tokens(m.content) for m in built.messages)
    assert total <= 800 + 16, total                                   # hard bound (sections joined as sent)
    assert "colour teal" in built.messages[0].content


def ctx_mod_tx(u):
    from blueberry_server.agent.core import tx
    return tx(u.account_id)


def test_rk1_killed_dispatch_attempt_is_interrupted_and_reservation_held(ag, owner_engine, monkeypatch):
    """A process kill leaves the attempt `started` (no accounting ran): recovery marks it interrupted, holds its
    reservation as unknown usage and records the restarted provider work as attempt 2."""
    u, ws, (b,) = ag.setup()
    c = ag.conversation(u, ws, b)
    s = ag.send_ok(u, c["id"], "crash\n#mock:text=after kill")
    orig_stream, orig_end = mock_mod.MockProvider.stream, orchestrator.Worker._end_attempt
    n = {"calls": 0}

    def stream(self, req, cancelled):
        n["calls"] += 1
        if n["calls"] == 1:
            raise Crash()
        yield from orig_stream(self, req, cancelled)

    def end(self, *a, **kw):
        if n["calls"] == 1:
            raise Crash()                    # killed before any accounting
        return orig_end(self, *a, **kw)
    monkeypatch.setattr(mock_mod.MockProvider, "stream", stream)
    monkeypatch.setattr(orchestrator.Worker, "_end_attempt", end)
    with pytest.raises(Crash):
        jobs.run_once("victim")
    assert _q(owner_engine, "SELECT state FROM agent_provider_attempts WHERE run_id=:r", r=s["run_id"]) == \
        [{"state": "started"}]
    _expire(owner_engine, s["run_id"])
    jobs.run_until_idle(5, worker="rescuer")
    assert ag.run(u, s["run_id"])["state"] == "completed"
    att = _q(owner_engine, """SELECT a.attempt_no, a.state, r.state AS res FROM agent_provider_attempts a
                              JOIN agent_usage_reservations r ON r.attempt_id = a.id WHERE a.run_id=:r
                              ORDER BY a.attempt_no""", r=s["run_id"])
    assert [(a["attempt_no"], a["state"], a["res"]) for a in att] == [(1, "interrupted", "held_unknown"),
                                                                      (2, "succeeded", "settled")]
