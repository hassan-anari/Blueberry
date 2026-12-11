"""K2: durable runs, orchestration, run event stream (SSE), cancellation, retry, restart recovery, fencing."""
from __future__ import annotations

import concurrent.futures
import os
import signal
import subprocess
import sys
import threading
import time

import pytest
from sqlalchemy import text

from agent_helpers import Agent, send_body
from blueberry_server import db, jobs
from blueberry_server.agent import orchestrator, runs as runs_mod
from helpers import assert_problem, assert_schema, new_id


@pytest.fixture
def ag(api, http):
    return Agent(api, http)


def _setup(ag):
    u, ws, (b,) = ag.setup()
    c = ag.conversation(u, ws, b)
    return u, ws, b, c


def _text_from_deltas(events, block_id):
    buf = b""
    for e in events:
        if e["type"] == "message.delta" and e["data"]["block_id"] == block_id:
            assert e["data"]["byte_offset"] == len(buf), "delta offset gap"
            buf += e["data"]["text"].encode("utf-8")
    return buf.decode("utf-8")


def test_run_completes_with_gap_free_stream_and_atomic_final(ag, http):
    u, ws, b, c = _setup(ag)
    s = ag.send_ok(u, c["id"], "سلام! یک برنامه کوتاه بده\n#mock:chars=900\n#mock:chunk=3")
    assert s["status"] == "queued" and s["run_id"]
    run = ag.run(u, s["run_id"])
    assert run["state"] == "queued" and run["last_event_seq"] == 1
    ag.work()
    run = ag.run(u, s["run_id"])
    assert run["state"] == "completed" and run["partial"] is False and run["output_message_id"]
    assert run["model_route"]["route_id"].endswith("mock/mock-primary")
    assert run["usage"]["cost_state"] == "zero" and run["usage"]["measured"] is True
    evs = ag.events(u, s["run_id"])
    assert [e["seq"] for e in evs] == list(range(1, run["last_event_seq"] + 1))
    types = [e["type"] for e in evs]
    assert types[0] == "run.status" and "run.started" in types and types[-1] == "run.completed"
    assert types.index("block.started") < types.index("message.delta") < types.index("block.completed")
    assert types.index("message.snapshot") < types.index("run.completed")
    msgs = ag.messages(u, c["id"])
    out = msgs[-1]
    assert out["role"] == "assistant" and out["status"] == "completed" and out["run_id"] == s["run_id"]
    blk = out["blocks"][0]
    assert blk["state"] == "complete" and len(blk["payload"]["text"]) == 900
    assert _text_from_deltas(evs, blk["block_id"]) == blk["payload"]["text"]           # UTF-8 offsets exact
    snap = [e for e in evs if e["type"] == "message.snapshot"][-1]["data"]["message"]
    assert snap == out
    # a terminal event's run snapshot is the authoritative state at that seq
    assert evs[-1]["data"]["run"]["state"] == "completed" and evs[-1]["data"]["run"]["last_event_seq"] == evs[-1]["seq"]


def test_replay_from_last_event_id_and_snapshot_required(ag, http):
    u, ws, b, c = _setup(ag)
    s = ag.send_ok(u, c["id"], "hi\n#mock:chars=100")
    ag.work()
    allev = ag.events(u, s["run_id"])
    tail = ag.events(u, s["run_id"], last_event_id=5)
    assert tail == allev[5:]                                    # exact replay, no duplicates
    last = allev[-1]["seq"]
    assert ag.events(u, s["run_id"], last_event_id=last) == []
    r = http.get(f"/agent/runs/{s['run_id']}/events", headers={**u.h, "Last-Event-ID": str(last + 5)})
    assert_problem(r, "snapshot_required", 409)
    assert_problem(http.get(f"/agent/runs/{s['run_id']}/events", headers={**u.h, "Last-Event-ID": "x1"}),
                   "invalid_request", 400)
    assert http.get(f"/agent/runs/{s['run_id']}/events").status_code == 401


def test_one_generating_run_per_branch_under_concurrency(ag, http):
    u, ws, b, c = _setup(ag)
    first = ag.send_ok(u, c["id"], "x", generate=False)

    def go(_):
        return http.post(f"/conversations/{c['id']}/messages",
                         json=send_body("concurrent", parent=first["message_id"]), headers=u.hk()).status_code
    with concurrent.futures.ThreadPoolExecutor(6) as ex:
        codes = list(ex.map(go, range(6)))
    # every request either won the branch head or forked/conflicted; never two generating runs on one branch
    with db.scoped(u.account_id) as conn:
        dup = db.one(conn, """SELECT branch_id, count(*) AS n FROM agent_runs WHERE state IN
                 ('queued','running','waiting_approval','cancel_requested') GROUP BY branch_id ORDER BY n DESC LIMIT 1""")
    assert dup["n"] == 1
    assert 202 in codes and all(c_ in (202, 409) for c_ in codes)
    # appending to the active branch while its run is queued -> 409 active_run
    assert_problem(ag.send(u, c["id"], "while generating"), "active_run", 409)


def test_cancel_queued_running_and_after_commit(ag, http):
    u, ws, b, c = _setup(ag)
    s = ag.send_ok(u, c["id"], "q")
    r = http.post(f"/agent/runs/{s['run_id']}/cancel", headers=u.hk())
    assert r.status_code == 202 and assert_schema("cancelRun", r, 202)["state"] == "cancelled"
    assert ag.work() >= 1                                       # the job runs and finds nothing to do
    assert ag.run(u, s["run_id"])["state"] == "cancelled"
    assert http.post(f"/agent/runs/{s['run_id']}/cancel", headers=u.hk()).json()["state"] == "cancelled"

    # running: a slow stream observes the durable cancel at its next boundary; partial text is kept
    s2 = ag.send_ok(u, c["id"], "slow\n#mock:chars=600\n#mock:chunk=5\n#mock:slow_ms=20")
    t = threading.Thread(target=ag.work)
    t.start()
    for _ in range(200):
        if ag.run(u, s2["run_id"])["last_event_seq"] > 8:
            break
        time.sleep(0.05)
    r = http.post(f"/agent/runs/{s2['run_id']}/cancel", headers=u.hk())
    assert r.status_code == 202 and r.json()["state"] in ("cancel_requested", "cancelled")
    t.join(30)
    run = ag.run(u, s2["run_id"])
    assert run["state"] == "cancelled" and run["partial"] is True
    out = ag.messages(u, c["id"], branch=s2["branch_id"])[-1]
    assert out["status"] == "cancelled" and out["blocks"][0]["state"] == "partial"
    assert 0 < len(out["blocks"][0]["payload"]["text"]) < 600
    evs = ag.events(u, s2["run_id"])
    assert evs[-1]["type"] == "run.cancelled"

    # after commit: completed runs are not cancellable, nothing is undone
    s3 = ag.send_ok(u, c["id"], "done\n#mock:chars=10")
    ag.work()
    assert_problem(http.post(f"/agent/runs/{s3['run_id']}/cancel", headers=u.hk()), "revision_conflict", 409)
    assert ag.run(u, s3["run_id"])["state"] == "completed"


def test_disconnect_does_not_cancel(ag, http):
    u, ws, b, c = _setup(ag)
    s = ag.send_ok(u, c["id"], "x\n#mock:chars=300\n#mock:slow_ms=5")
    with http.stream("GET", f"/agent/runs/{s['run_id']}/events", headers=u.h) as r:
        assert r.status_code == 200
        assert r.headers["blueberry-event-seq"] == "1"
    ag.work()
    assert ag.run(u, s["run_id"])["state"] == "completed"


def test_provider_fallback_before_output_and_failures(ag, http):
    u, ws, b, c = _setup(ag)
    s = ag.send_ok(u, c["id"], "fb\n#mock:error=unavailable@mock-primary\n#mock:chars=50")
    ag.work()
    run = ag.run(u, s["run_id"])
    assert run["state"] == "completed" and run["model_route"]["route_id"].endswith("mock/mock-secondary")
    with db.scoped(u.account_id) as conn:
        att = db.all_(conn, "SELECT model, state, error_class FROM agent_provider_attempts WHERE run_id=:r ORDER BY "
                            "attempt_no", r=s["run_id"])
    assert [(a["model"], a["state"], a["error_class"]) for a in att] == [
        ("mock-primary", "failed", "unavailable"), ("mock-secondary", "succeeded", None)]

    s2 = ag.send_ok(u, c["id"], "all fail\n#mock:error=rate_limited\n#mock:retry_after=30")
    ag.work()
    run = ag.run(u, s2["run_id"])
    assert run["state"] == "failed" and run["error"]["code"] == "rate_limited" and run["error"]["retry_after_s"] == 30
    out = ag.messages(u, c["id"], branch=s2["branch_id"])[-1]
    assert out["status"] == "failed" and out["blocks"][-1]["kind"] == "error"
    assert "Traceback" not in str(out) and "mock-primary" not in run["error"].get("detail", "")


def test_failure_after_visible_output_keeps_partial_and_never_falls_back(ag, http):
    u, ws, b, c = _setup(ag)
    s = ag.send_ok(u, c["id"], "partial\n#mock:chars=400\n#mock:error_after=120:unavailable")
    ag.work()
    run = ag.run(u, s["run_id"])
    assert run["state"] == "failed" and run["partial"] is True and run["error"]["code"] == "provider_error"
    out = ag.messages(u, c["id"], branch=s["branch_id"])[-1]
    assert out["status"] == "partial"
    assert out["blocks"][0]["kind"] == "markdown" and out["blocks"][0]["state"] == "partial"
    assert len(out["blocks"][0]["payload"]["text"]) >= 120 and out["blocks"][-1]["kind"] == "error"
    with db.scoped(u.account_id) as conn:
        n = db.one(conn, "SELECT count(*) AS n FROM agent_provider_attempts WHERE run_id=:r", r=s["run_id"])["n"]
    assert n == 1                                                                  # no second provider mixed in


def test_retry_and_regenerate_create_new_branches(ag, http):
    u, ws, b, c = _setup(ag)
    s = ag.send_ok(u, c["id"], "boom\n#mock:error=content_policy")
    ag.work()
    assert ag.run(u, s["run_id"])["state"] == "failed"
    r = http.post(f"/agent/runs/{s['run_id']}/retry", headers=u.hk())
    assert r.status_code == 202, r.text
    nr = assert_schema("retryRun", r, 202)
    assert nr["attempt_of"] == s["run_id"] and nr["branch_id"] != s["branch_id"] and nr["state"] == "queued"
    assert nr["input_message_id"] == s["message_id"]
    ag.work()
    assert ag.run(u, nr["id"])["state"] == "failed"     # same directive -> deterministic mock fails again
    s2 = ag.send_ok(u, c["id"], "answer me\n#mock:chars=40")
    ag.work()
    out = ag.messages(u, c["id"])[-1]
    r = http.post(f"/conversations/{c['id']}/messages/{out['id']}/regenerate", json={"client_request_id": new_id()},
                  headers=u.hk())
    assert r.status_code == 202, r.text
    g = assert_schema("regenerateMessage", r, 202)
    ag.work()
    new_path = ag.messages(u, c["id"], branch=g["branch_id"])
    old_path = ag.messages(u, c["id"], branch=s2["branch_id"])
    assert new_path[-1]["id"] != out["id"] and new_path[-1]["parent_message_id"] == out["parent_message_id"]
    assert old_path[-1]["id"] == out["id"]                                         # earlier answer preserved
    assert_problem(http.post(f"/agent/runs/{s2['run_id']}/retry", headers=u.hk()), "revision_conflict", 409)


def test_stale_worker_is_fenced_and_duplicate_delivery_is_harmless(ag, http, owner_engine):
    u, ws, b, c = _setup(ag)
    s = ag.send_ok(u, c["id"], "fence\n#mock:chars=50")
    a = orchestrator.Worker(None, s["run_id"])
    a.account_id = u.account_id
    assert a._claim() is not None
    bw = orchestrator.Worker(None, s["run_id"])
    bw.account_id = u.account_id
    assert bw._claim() is not None                                                  # rotates the lease token
    a.buffer = "stale text"
    with pytest.raises(runs_mod.Fenced):
        a._flush(force=True)
    bw._run()
    assert ag.run(u, s["run_id"])["state"] == "completed"
    out = ag.messages(u, c["id"])[-1]
    assert "stale text" not in out["blocks"][0]["payload"]["text"]
    # a duplicate wake-up of a finished run changes nothing
    seq = ag.run(u, s["run_id"])["last_event_seq"]
    orchestrator.Worker(None, s["run_id"]).execute()
    assert ag.run(u, s["run_id"])["last_event_seq"] == seq


def _abandon_running(owner_engine, run_id, *, text_done: bool, tool_side_effect: str | None):
    """Leaves a run exactly as a worker that died mid-run would: running, lease expired, optional partial text and an
    optional tool execution left 'started'."""
    with owner_engine.begin() as conn:
        conn.execute(text("UPDATE jobs SET lease_until = now() - interval '1 minute', state='running' "
                          "WHERE payload->>'run_id' = :r"), {"r": run_id})


def test_restart_recovery_partial_output_and_uncertain_effect(ag, http, owner_engine):
    u, ws, b, c = _setup(ag)
    # (1) worker died after streaming visible output: the run is failed (interrupted), the partial text is kept
    s = ag.send_ok(u, c["id"], "recover\n#mock:chars=300")
    w = orchestrator.Worker(None, s["run_id"])
    w.account_id = u.account_id
    w._claim()
    w.buffer = "نیمه‌کاره "
    w._flush(force=True)
    _abandon_running(owner_engine, s["run_id"], text_done=True, tool_side_effect=None)
    ag.work()
    run = ag.run(u, s["run_id"])
    assert run["state"] == "failed" and run["partial"] is True
    out = ag.messages(u, c["id"], branch=s["branch_id"])[-1]
    assert out["status"] == "partial" and out["blocks"][0]["payload"]["text"] == "نیمه‌کاره "
    # (2) worker died before anything visible: the provider work restarts from scratch and completes
    s2 = ag.send_ok(u, c["id"], "fresh\n#mock:chars=20")
    w = orchestrator.Worker(None, s2["run_id"])
    w.account_id = u.account_id
    w._claim()
    _abandon_running(owner_engine, s2["run_id"], text_done=False, tool_side_effect=None)
    ag.work()
    assert ag.run(u, s2["run_id"])["state"] == "completed"
    # (3) an external effect left 'started': outcome unknown, never repeated
    s3 = ag.send_ok(u, c["id"], "effect\n#mock:chars=20")
    w = orchestrator.Worker(None, s3["run_id"])
    w.account_id = u.account_id
    w._claim()
    with owner_engine.begin() as conn:
        conn.execute(text("""INSERT INTO agent_tool_executions (id, run_id, conversation_id, tool, idempotency_key, args,
                 args_sha256, side_effect, status, started_at, account_id, tenant_id, workspace_id, brand_id)
                 SELECT gen_random_uuid(), r.id, r.conversation_id, 'instagram.publish', 'k', '{}', repeat('0',64),
                        'external', 'started', now(), r.account_id, r.tenant_id, r.workspace_id, r.brand_id
                   FROM agent_runs r WHERE r.id=:r"""), {"r": s3["run_id"]})
    _abandon_running(owner_engine, s3["run_id"], text_done=False, tool_side_effect="external")
    ag.work()
    run = ag.run(u, s3["run_id"])
    assert run["state"] == "unknown"
    assert_problem(http.post(f"/agent/runs/{s3['run_id']}/retry", headers=u.hk()), "revision_conflict", 409)


@pytest.mark.worker
def test_worker_process_killed_mid_stream(ag, http, owner_engine):
    """A real worker process is SIGKILLed while streaming; a replacement takes the lease over and the run ends failed
    with the partial output preserved (no blind continuation, no duplicated text)."""
    u, ws, b, c = _setup(ag)
    s = ag.send_ok(u, c["id"], "kill\n#mock:chars=2000\n#mock:chunk=5\n#mock:slow_ms=10")
    env = {**os.environ, "BLUEBERRY_JOB_LEASE_S": "2", "BLUEBERRY_WORKER_ID": "victim"}
    p = subprocess.Popen([sys.executable, "-m", "blueberry_server.cli", "worker"], env=env,
                         cwd=os.path.dirname(os.path.dirname(__file__)), stdout=subprocess.DEVNULL,
                         stderr=subprocess.DEVNULL)
    try:
        for _ in range(400):
            if ag.run(u, s["run_id"])["last_event_seq"] > 6:
                break
            time.sleep(0.05)
        p.send_signal(signal.SIGKILL)
        p.wait(10)
    finally:
        if p.poll() is None:
            p.kill()
    before = ag.messages(u, c["id"], branch=s["branch_id"])[-1]["blocks"][0]["payload"]["text"]
    time.sleep(2.5)
    jobs.run_until_idle(5, worker="rescuer")
    run = ag.run(u, s["run_id"])
    assert run["state"] == "failed" and run["partial"] is True
    out = ag.messages(u, c["id"], branch=s["branch_id"])[-1]
    assert out["blocks"][0]["payload"]["text"] == before and out["status"] == "partial"
    evs = ag.events(u, s["run_id"])
    assert [e["seq"] for e in evs] == list(range(1, len(evs) + 1))


def test_crash_loop_is_bounded(ag, http, owner_engine):
    u, ws, b, c = _setup(ag)
    s = ag.send_ok(u, c["id"], "loop\n#mock:chars=10")
    with owner_engine.begin() as conn:
        conn.execute(text("UPDATE agent_runs SET dispatch_count=:n WHERE id=:r"),
                     {"n": orchestrator.MAX_DISPATCHES, "r": s["run_id"]})
    ag.work()
    assert ag.run(u, s["run_id"])["state"] == "failed"


def test_cancel_before_tool_prevents_the_action(ag, http):
    """Cancellation requested while the model turn streams: the requested tool call is never executed."""
    u, ws, b, c = _setup(ag)
    s = ag.send_ok(u, c["id"], 'x\n#mock:tool=memory.propose_fact {"category":"voice","text":"never"}')
    w = orchestrator.Worker(None, s["run_id"])
    w.account_id = u.account_id
    w._claim()
    http.post(f"/agent/runs/{s['run_id']}/cancel", headers=u.hk())
    try:
        w._run()
    except orchestrator.Stop:
        w._finish("cancelled", None)
    run = ag.run(u, s["run_id"])
    assert run["state"] == "cancelled"
    with db.scoped(u.account_id) as conn:
        assert db.one(conn, "SELECT count(*) AS n FROM agent_tool_executions WHERE run_id=:r", r=s["run_id"])["n"] == 0
        assert db.one(conn, "SELECT count(*) AS n FROM agent_memory_facts")["n"] == 0
