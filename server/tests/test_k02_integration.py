"""PH04-K02 integration regressions: Phase 03 R3 (bounded takeovers + exhaustion reaper) meets Phase 04 agent.run.

Before the integration an expired agent.run lease was reclaimable without bound, so a replacement dispatch always
reached the orchestrator's restart recovery. With R3 a job whose last allowed attempt lost its lease is finalised by
the reaper without running the handler again; the agent run must still reach a terminal state (else the branch keeps a
"generating" run forever and no further message can be sent on it)."""
from __future__ import annotations

import pytest
from sqlalchemy import text

from agent_helpers import Agent
from blueberry_server import jobs
from blueberry_server.agent import orchestrator, runs as runs_mod


@pytest.fixture
def ag(api, http):
    return Agent(api, http)


def _exhaust(owner_engine, run_id):
    """The run's job as left by a worker that died on its last allowed attempt: running, lease expired."""
    with owner_engine.begin() as conn:
        conn.execute(text("UPDATE jobs SET state='running', attempt=max_attempts, lease_owner='dead:1', "
                          "lease_until = now() - interval '1 minute' WHERE payload->>'run_id' = :r"), {"r": run_id})


def _job(owner_engine, run_id):
    with owner_engine.begin() as conn:
        return conn.execute(text("SELECT state, attempt, max_attempts FROM jobs WHERE payload->>'run_id' = :r"),
                            {"r": run_id}).mappings().one()


def _dispatch(u, run_id):
    w = orchestrator.Worker(None, run_id)
    w.account_id = u.account_id
    assert w._claim() is not None
    return w


def test_exhausted_agent_job_closes_the_run_with_partial_output_and_fences_the_zombie(ag, owner_engine):
    u, ws, (b,) = ag.setup()
    c = ag.conversation(u, ws, b)
    s = ag.send_ok(u, c["id"], "exhaust\n#mock:chars=300")
    zombie = _dispatch(u, s["run_id"])
    zombie.buffer = "نیمه‌کاره "
    zombie._flush(force=True)
    _exhaust(owner_engine, s["run_id"])

    ag.work()

    job = _job(owner_engine, s["run_id"])
    assert job["state"] == "failed" and job["attempt"] == job["max_attempts"]       # R3 unchanged
    run = ag.run(u, s["run_id"])
    assert run["state"] == "failed" and run["partial"] is True
    out = ag.messages(u, c["id"], branch=s["branch_id"])[-1]
    assert out["status"] == "partial" and out["blocks"][0]["payload"]["text"] == "نیمه‌کاره "
    # the dead dispatch is fenced: it can no longer append output
    zombie.buffer = "late"
    with pytest.raises((runs_mod.Fenced, orchestrator.Stop)):
        zombie._flush(force=True)
    assert ag.messages(u, c["id"], branch=s["branch_id"])[-1]["blocks"][0]["payload"]["text"] == "نیمه‌کاره "
    # the branch is usable again
    s2 = ag.send_ok(u, c["id"], "next\n#mock:chars=10", parent=out["id"])
    assert s2["branch_id"] == s["branch_id"]
    ag.work()
    assert ag.run(u, s2["run_id"])["state"] == "completed"


def test_exhausted_agent_job_without_output_fails_and_uncertain_effect_is_unknown(ag, owner_engine):
    u, ws, (b,) = ag.setup()
    c = ag.conversation(u, ws, b)
    s = ag.send_ok(u, c["id"], "none\n#mock:chars=30")
    _dispatch(u, s["run_id"])
    _exhaust(owner_engine, s["run_id"])
    ag.work()
    run = ag.run(u, s["run_id"])
    assert run["state"] == "failed" and run["partial"] is False      # never continued, never completed

    s3 = ag.send_ok(u, c["id"], "effect\n#mock:chars=20")
    _dispatch(u, s3["run_id"])
    with owner_engine.begin() as conn:
        conn.execute(text("""INSERT INTO agent_tool_executions (id, run_id, conversation_id, tool, idempotency_key, args,
                 args_sha256, side_effect, status, started_at, account_id, tenant_id, workspace_id, brand_id)
                 SELECT gen_random_uuid(), r.id, r.conversation_id, 'instagram.publish', 'k', '{}', repeat('0',64),
                        'external', 'started', now(), r.account_id, r.tenant_id, r.workspace_id, r.brand_id
                   FROM agent_runs r WHERE r.id=:r"""), {"r": s3["run_id"]})
    _exhaust(owner_engine, s3["run_id"])
    ag.work()
    assert ag.run(u, s3["run_id"])["state"] == "unknown"
    with owner_engine.begin() as conn:
        assert conn.execute(text("SELECT status FROM agent_tool_executions WHERE run_id=:r"),
                            {"r": s3["run_id"]}).scalar() == "unknown"


def test_exhausted_agent_job_with_cancel_request_ends_cancelled(ag, http, owner_engine):
    u, ws, (b,) = ag.setup()
    c = ag.conversation(u, ws, b)
    s = ag.send_ok(u, c["id"], "cancel\n#mock:chars=30")
    _dispatch(u, s["run_id"])
    r = http.post(f"/agent/runs/{s['run_id']}/cancel", headers=u.hk())
    assert r.status_code in (200, 202), r.text
    _exhaust(owner_engine, s["run_id"])
    ag.work()
    assert ag.run(u, s["run_id"])["state"] == "cancelled"


def test_agent_run_registers_an_exhaustion_hook_and_keeps_default_effect_class():
    jobs.load_handlers()
    assert "agent.run" in jobs.EXHAUSTION_HOOKS
    assert "agent.run" not in jobs.UNCERTAIN_EFFECTS           # run-level unknown is decided by the orchestrator
    assert {"workspace.delete", "account.purge"} <= jobs.UNCERTAIN_EFFECTS
