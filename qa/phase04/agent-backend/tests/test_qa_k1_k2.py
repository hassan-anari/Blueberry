"""K1 conversations/persistence and K2 durable execution — independent acceptance cases."""
from __future__ import annotations

import threading
import time

import pytest
from sqlalchemy import text
from sqlalchemy.exc import DBAPIError

from agent_helpers import Agent
from blueberry_server import db, jobs
from blueberry_server.agent import orchestrator
from blueberry_server.agent.providers import mock as mock_mod
from conftest import ALIGNED
from helpers import assert_problem, new_id
from qa_common import Crash, expire_job_lease, job_of, output_text, run_row


@pytest.fixture
def ag(api, http):
    return Agent(api, http)


# ------------------------------------------------------------------ K1
def test_k1_owner_isolation_against_same_tenant_admin(ag, api, http, owner_engine):
    """QA-K1-a: an admin of the same tenant and brand (full role) still cannot see, stream, cancel, retry or decide on
    another member's conversation; the API answers 404 (no existence oracle) and RLS returns no rows."""
    u, ws, (b,) = ag.setup()
    adm = api.user()
    api.add_member(u.tenant_id, adm, "admin")
    c = ag.conversation(u, ws, b)
    s = ag.send_ok(u, c["id"], "سلام\n#mock:chars=40")
    ag.work()
    assert ag.run(u, s["run_id"])["state"] == "completed"
    for method, path in [("GET", f"/conversations/{c['id']}"), ("GET", f"/conversations/{c['id']}/messages"),
                         ("GET", f"/agent/runs/{s['run_id']}"), ("GET", f"/agent/runs/{s['run_id']}/events"),
                         ("POST", f"/agent/runs/{s['run_id']}/cancel"), ("POST", f"/agent/runs/{s['run_id']}/retry")]:
        r = http.request(method, path, headers=adm.hk())
        assert r.status_code == 404, (method, path, r.status_code, r.text)
    r = http.post(f"/conversations/{c['id']}/messages", json={"client_message_id": new_id(), "parent_message_id": None,
                  "text": "x", "attachments": [], "mode": "auto", "generate": True}, headers=adm.hk())
    assert r.status_code == 404, r.text
    r = http.get("/conversations", params={"brand_id": b}, headers=adm.h)
    assert r.status_code == 200 and r.json()["items"] == []
    with db.scoped(adm.account_id) as conn:
        for t in ("agent_conversations", "agent_messages", "agent_blocks", "agent_runs", "agent_run_events"):
            n = conn.execute(text(f"SELECT count(*) FROM {t}")).scalar()
            assert n == 0, t
    # a forged child row pointing at the owner's conversation is refused by RLS WITH CHECK / composite FKs
    with pytest.raises(DBAPIError):
        with db.scoped(adm.account_id) as conn:
            conn.execute(text("""INSERT INTO agent_messages (id, conversation_id, branch_id, account_id, tenant_id,
                    workspace_id, brand_id, role, status, depth, created_at, updated_at)
                    SELECT gen_random_uuid(), :c, :br, :a, :t, :w, :b, 'user', 'completed', 1, now(), now()"""),
                         {"c": c["id"], "br": s["branch_id"], "a": adm.account_id, "t": u.tenant_id, "w": ws, "b": b})


def test_k1_brand_restriction_hides_own_conversation(ag, api, http):
    """QA-K1-b: losing access to a brand removes access to one's own conversation in it (scope beats ownership)."""
    owner, ws, (b1, b2) = ag.setup(brands=2)
    ed = api.user()
    api.add_member(owner.tenant_id, ed, "editor", [b1])
    c = ag.conversation(ed, ws, b1)
    assert http.get(f"/conversations/{c['id']}", headers=ed.h).status_code == 200
    with api.owner.begin() as conn:
        conn.execute(text("UPDATE memberships SET brand_ids = CAST(:b AS uuid[]) WHERE account_id=:a AND tenant_id=:t"),
                     {"b": [b2], "a": ed.account_id, "t": owner.tenant_id})
    assert http.get(f"/conversations/{c['id']}", headers=ed.h).status_code == 404


def test_k1_completed_blocks_and_events_immutable_for_app_role(ag, owner_engine):
    """QA-K1-c: the application role (FORCE RLS, owner scope) cannot rewrite a complete block or a run event."""
    u, ws, (b,) = ag.setup()
    c = ag.conversation(u, ws, b)
    s = ag.send_ok(u, c["id"], "متن\n#mock:text=final answer")
    ag.work()
    with pytest.raises(DBAPIError, match="immutable"):
        with db.scoped(u.account_id) as conn:
            conn.execute(text("UPDATE agent_blocks SET payload = '{\"text\":\"tampered\",\"direction\":\"auto\"}' "
                              "WHERE state = 'complete' AND kind = 'markdown'"))
    with pytest.raises(DBAPIError, match="immutable"):
        with db.scoped(u.account_id) as conn:
            conn.execute(text("UPDATE agent_run_events SET data = '{}' WHERE run_id = :r"), {"r": s["run_id"]})
    with pytest.raises(DBAPIError, match="immutable"):
        with db.scoped(u.account_id) as conn:
            conn.execute(text("DELETE FROM agent_run_events WHERE run_id = :r"), {"r": s["run_id"]})
    assert output_text(ag, u, c["id"], s["branch_id"]) == "final answer"


def test_k1_message_order_and_branch_prefix(ag, http):
    """QA-K1-d: edit forks a branch sharing the prefix; the old branch keeps its messages in order."""
    u, ws, (b,) = ag.setup()
    c = ag.conversation(u, ws, b)
    s1 = ag.send_ok(u, c["id"], "one\n#mock:text=A1")
    ag.work()
    m1 = ag.messages(u, c["id"], branch=s1["branch_id"])
    s2 = ag.send_ok(u, c["id"], "two\n#mock:text=A2", parent=m1[-1]["id"])
    ag.work()
    old = ag.messages(u, c["id"], branch=s2["branch_id"])
    assert [m["role"] for m in old] == ["user", "assistant", "user", "assistant"]
    r = http.post(f"/conversations/{c['id']}/messages/{old[2]['id']}/edit",
                  json={"client_message_id": new_id(), "text": "two-edited\n#mock:text=A2b", "attachments": [],
                        "generate": True}, headers=u.hk())
    assert r.status_code == 202, r.text
    e = r.json()
    ag.work()
    assert e["branch_id"] != s2["branch_id"]
    new = ag.messages(u, c["id"], branch=e["branch_id"])
    assert [m["id"] for m in new[:2]] == [m["id"] for m in old[:2]]            # shared prefix, nothing copied
    assert output_text(ag, u, c["id"], e["branch_id"]) == "A2b"
    assert output_text(ag, u, c["id"], s2["branch_id"]) == "A2"                # old branch intact
    assert [m["id"] for m in ag.messages(u, c["id"], branch=s2["branch_id"])] == [m["id"] for m in old]


# ------------------------------------------------------------------ K2
def test_k2_two_live_workers_publish_one_terminal_result(ag, owner_engine):
    """QA-K2-a: two workers execute the same run concurrently (duplicate delivery after a lease takeover); only the
    current lease holder can publish: exactly one terminal event, gap-free seq, no interleaved text."""
    u, ws, (b,) = ag.setup()
    c = ag.conversation(u, ws, b)
    s = ag.send_ok(u, c["id"], "dup\n#mock:chars=600\n#mock:chunk=9\n#mock:slow_ms=4")
    a = orchestrator.Worker(None, s["run_id"])
    a.account_id = u.account_id
    assert a._claim() is not None
    errors = []

    def run_a():
        try:
            a._run()
        except BaseException as e:  # noqa: BLE001
            errors.append(type(e).__name__)

    ta = threading.Thread(target=run_a)
    ta.start()
    time.sleep(0.4)                                    # A is streaming
    bw = orchestrator.Worker(None, s["run_id"])
    bw.account_id = u.account_id
    claimed = bw._claim()                              # takeover: rotates the token; A had visible output
    ta.join(30)
    if claimed is not None:
        bw._run()
    run = ag.run(u, s["run_id"])
    evs = ag.events(u, s["run_id"])
    assert [e["seq"] for e in evs] == list(range(1, len(evs) + 1))
    terminal = [e for e in evs if e["type"] in ("run.completed", "run.failed", "run.cancelled")]
    assert len(terminal) == 1, [e["type"] for e in evs]
    assert evs[-1] is terminal[0]
    assert run["state"] in ("failed", "completed")
    # every delta after the takeover belongs to the winner: the stored text equals the reassembled delta stream
    blocks = {}
    for e in evs:
        if e["type"] == "message.delta":
            buf = blocks.setdefault(e["data"]["block_id"], b"")
            assert e["data"]["byte_offset"] == len(buf)
            blocks[e["data"]["block_id"]] = buf + e["data"]["text"].encode()
    stored = output_text(ag, u, c["id"], s["branch_id"])
    assert stored == "".join(v.decode() for v in blocks.values())


def _crash_in(monkeypatch, target, attr, *, times: int):
    """Makes `target.attr` die like a killed worker process for the first `times` calls, then behave normally."""
    orig = getattr(target, attr)
    calls = {"n": 0}

    def wrapper(*a, **kw):
        calls["n"] += 1
        if calls["n"] <= times:
            raise Crash(f"worker died in {attr}")
        return orig(*a, **kw)

    monkeypatch.setattr(target, attr, wrapper)
    return calls


@pytest.mark.xfail(strict=True, reason="QA-K-F1: the restarted dispatch re-uses attempt_no 1 -> UNIQUE (run_id, "
                                       "attempt_no) IntegrityError -> run failed internal_error, provider not retried")
def test_k2_restart_after_crash_while_waiting_for_provider_completes(ag, owner_engine, monkeypatch):
    """QA-K2-b (finding QA-K-F1): a worker dies while the provider call is open and before any visible output. The
    documented recovery is "nothing visible -> provider work restarts from the beginning". Expected: the next dispatch
    completes the run with exactly one answer."""
    u, ws, (b,) = ag.setup()
    c = ag.conversation(u, ws, b)
    s = ag.send_ok(u, c["id"], "crash\n#mock:text=recovered answer")
    calls = _crash_in(monkeypatch, mock_mod.MockProvider, "stream", times=1)
    with pytest.raises(Crash):
        jobs.run_once("qa-victim")
    att = run_row(owner_engine, s["run_id"])
    assert att["state"] == "running" and att["provider_attempts"] == 1        # the attempt row was committed
    expire_job_lease(owner_engine, s["run_id"])
    jobs.run_until_idle(5, worker="qa-rescuer")
    run = ag.run(u, s["run_id"])
    assert calls["n"] == 2, "the provider work was not restarted"
    assert run["state"] == "completed", (run["state"], run["error"])
    assert output_text(ag, u, c["id"], s["branch_id"]) == "recovered answer"


@pytest.mark.xfail(ALIGNED, strict=True, reason="QA-K-F2: with 0006 bounded takeovers the exhausted agent.run job is "
                                                 "reaped `failed` while the run stays `running` (branch blocked)")
def test_k2_repeated_worker_crash_ends_run_terminal(ag, http, owner_engine, monkeypatch):
    """QA-K2-c (finding QA-K-F2 on the aligned tree): a worker that dies on every dispatch before any provider attempt
    must not leave the run generating forever: after the job's attempts are used up, the run is terminal, a cancel is
    answered, and the branch accepts a new message."""
    from blueberry_server.agent import context
    u, ws, (b,) = ag.setup()
    c = ag.conversation(u, ws, b)
    s = ag.send_ok(u, c["id"], "crash loop\n#mock:chars=10")
    calls = _crash_in(monkeypatch, context, "build", times=100)
    for _ in range(6):
        try:
            jobs.run_once("qa-victim")
        except Crash:
            pass
        expire_job_lease(owner_engine, s["run_id"])
    jobs.run_until_idle(5, worker="qa-rescuer")        # reaper / next claim
    run = run_row(owner_engine, s["run_id"])
    job = job_of(owner_engine, s["run_id"])
    assert calls["n"] >= 3
    assert run["state"] in ("failed", "unknown", "cancelled"), (run["state"], run["dispatch_count"], job)
    m = ag.messages(u, c["id"], branch=s["branch_id"])
    r = ag.send(u, c["id"], "next\n#mock:text=ok", parent=m[0]["id"] if m[0]["role"] == "user" else None)
    assert r.status_code == 202, r.text


def test_k2_crash_during_side_effect_free_tool_is_reported_unknown(ag, http, owner_engine, monkeypatch):
    """QA-K2-c (records actual behaviour, observation QA-K-O3): a worker that dies inside a read-only tool
    (side_effect none) leaves a `started` record; recovery classifies the run `unknown` and retry is refused, although
    IMPLEMENTATION.md says only an external `started` effect is uncertain."""
    from blueberry_server.agent import tools
    u, ws, (b,) = ag.setup()
    c = ag.conversation(u, ws, b)
    s = ag.send_ok(u, c["id"], 'tool\n#mock:tool=brand.get_profile {}')
    spec = tools.REGISTRY["brand.get_profile"]

    def die(w, conn, a):
        raise Crash("worker died in a read-only tool")

    monkeypatch.setitem(tools.REGISTRY, "brand.get_profile", spec.__class__(**{**spec.__dict__, "handler": die}))
    with pytest.raises(Crash):
        jobs.run_once("qa-victim")
    monkeypatch.setitem(tools.REGISTRY, "brand.get_profile", spec)
    expire_job_lease(owner_engine, s["run_id"])
    jobs.run_until_idle(5, worker="qa-rescuer")
    run = ag.run(u, s["run_id"])
    assert run["state"] == "unknown"
    assert_problem(http.post(f"/agent/runs/{s['run_id']}/retry", headers=u.hk()), "revision_conflict", 409)


def test_k2_sse_replay_windows_and_reassembly(ag, http):
    """QA-K2-d: replay from any Last-Event-ID yields exactly the suffix; beyond the head -> 409 snapshot_required;
    malformed -> 400; deltas reassemble byte-exactly (multi-byte Persian) into the committed block."""
    u, ws, (b,) = ag.setup()
    c = ag.conversation(u, ws, b)
    s = ag.send_ok(u, c["id"], "sse\n#mock:chars=9000\n#mock:chunk=13")
    ag.work()
    full = ag.events(u, s["run_id"], 0)
    n = len(full)
    assert [e["seq"] for e in full] == list(range(1, n + 1))
    assert full[-1]["type"] == "run.completed" and sum(e["type"].startswith("run.") and e["type"] != "run.status"
                                                       and e["type"] != "run.started" for e in full) == 1
    for k in (1, n // 2, n - 1, n):
        part = ag.events(u, s["run_id"], k)
        assert [e["seq"] for e in part] == list(range(k + 1, n + 1))
    assert_problem(http.get(f"/agent/runs/{s['run_id']}/events", headers={**u.h, "Last-Event-ID": str(n + 1)}),
                   "snapshot_required", 409)
    assert http.get(f"/agent/runs/{s['run_id']}/events", headers={**u.h, "Last-Event-ID": "-1"}).status_code == 400
    buf = b""
    for e in full:
        if e["type"] == "message.delta":
            assert e["data"]["byte_offset"] == len(buf)
            buf += e["data"]["text"].encode()
    assert buf.decode() == output_text(ag, u, c["id"], s["branch_id"])
    assert len(buf.decode()) == 9000


def test_k2_cancel_running_keeps_partial_and_is_idempotent(ag, http):
    """QA-K2-e: cancel while streaming -> cancelled with the partial text kept; repeated cancel is harmless; a later
    retry is a new linked run on a new branch and the cancelled branch is unchanged."""
    u, ws, (b,) = ag.setup()
    c = ag.conversation(u, ws, b)
    s = ag.send_ok(u, c["id"], "cancel\n#mock:chars=3000\n#mock:chunk=5\n#mock:slow_ms=5")
    t = threading.Thread(target=ag.work)
    t.start()
    for _ in range(200):
        if ag.run(u, s["run_id"])["last_event_seq"] > 8:
            break
        time.sleep(0.02)
    r1 = http.post(f"/agent/runs/{s['run_id']}/cancel", headers=u.hk())
    assert r1.status_code == 202, r1.text
    t.join(60)
    r2 = http.post(f"/agent/runs/{s['run_id']}/cancel", headers=u.hk())
    assert r2.status_code == 202 and r2.json()["state"] == "cancelled"
    run = ag.run(u, s["run_id"])
    assert run["state"] == "cancelled" and run["partial"] is True
    kept = output_text(ag, u, c["id"], s["branch_id"])
    assert 0 < len(kept) < 3000
    rr = http.post(f"/agent/runs/{s['run_id']}/retry", headers=u.hk())
    assert rr.status_code == 202, rr.text
    new = rr.json()
    assert new["attempt_of"] == s["run_id"] and new["branch_id"] != s["branch_id"]
    ag.work()
    assert output_text(ag, u, c["id"], s["branch_id"]) == kept
    assert ag.run(u, new["id"])["state"] == "completed"


def _agent_job_via_api(http, u, run_id):
    """The run's account-level `agent.run` job as the desktop Job Center (OV-03) sees it through GET /jobs."""
    r = http.get("/jobs", headers=u.h)
    assert r.status_code == 200, r.text
    items = [j for j in r.json()["items"] if j["kind"] == "agent.run"]
    assert items, r.json()
    return items[0]


@pytest.mark.xfail(strict=True, reason="QA-K-F4: cancelling the agent.run job through the Phase 03 job API strands the "
                                       "run (queued: job cancelled, run stays queued; running: worker exits on the job "
                                       "Cancelled signal, job recorded succeeded, run stays running)")
@pytest.mark.parametrize("phase", ["queued", "running"])
def test_k2_job_center_cancel_does_not_strand_the_run(ag, http, owner_engine, phase):
    """QA-K2-f: the `agent.run` job is listed by GET /jobs and cancellable by POST /jobs/{id}/cancel (Phase 03 Job
    Center). Cancelling it must end the run (cancelled, partial kept) rather than leave it generating forever."""
    u, ws, (b,) = ag.setup()
    c = ag.conversation(u, ws, b)
    s = ag.send_ok(u, c["id"], "job\n#mock:chars=9000\n#mock:chunk=5\n#mock:slow_ms=5")   # > 5 s: a heartbeat
    job = _agent_job_via_api(http, u, s["run_id"])
    t = None
    if phase == "running":
        t = threading.Thread(target=ag.work)
        t.start()
        for _ in range(200):
            if ag.run(u, s["run_id"])["last_event_seq"] > 6:
                break
            time.sleep(0.02)
    r = http.post(f"/jobs/{job['id']}/cancel", headers=u.hk())
    assert r.status_code == 202, r.text
    if t:
        t.join(60)
    ag.work()
    time.sleep(0.2)
    ag.work()
    run = ag.run(u, s["run_id"])
    print("QA-K2-f", phase, run["state"], job_of(owner_engine, s["run_id"]))
    assert run["state"] in ("cancelled", "failed"), run["state"]
