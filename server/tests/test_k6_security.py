"""K6: security regressions across the Agent surface (RLS posture, SSE authorisation, deletion cascades, no secrets
or hidden reasoning in outputs)."""
from __future__ import annotations

import pytest
from sqlalchemy import text

from agent_helpers import Agent
from blueberry_server import db, jobs
from helpers import assert_problem

AGENT_OWNER_TABLES = ["agent_conversations", "agent_branches", "agent_messages", "agent_blocks",
                      "agent_message_attachments", "agent_runs", "agent_run_events", "agent_steps",
                      "agent_tool_executions", "agent_provider_attempts", "agent_summaries", "agent_proposals",
                      "agent_artifacts", "agent_artifact_revisions", "agent_quota_counters",
                      "agent_usage_reservations", "agent_local_actions"]   # + ag06 (PH04-AB-M1)
AGENT_BRAND_TABLES = ["agent_memory_facts", "agent_memory_revisions"]


@pytest.fixture
def ag(api, http):
    return Agent(api, http)


def test_every_agent_table_has_forced_rls(owner_engine):
    with owner_engine.begin() as c:
        rows = dict(c.execute(text("""SELECT relname, relrowsecurity AND relforcerowsecurity FROM pg_class
                                      WHERE relname LIKE 'agent\\_%' AND relkind = 'r'""")).all())
    assert set(rows) == set(AGENT_OWNER_TABLES + AGENT_BRAND_TABLES + ["agent_provider_controls"])
    assert all(v for k, v in rows.items() if k != "agent_provider_controls"), rows
    with owner_engine.begin() as c:
        priv = c.execute(text("SELECT has_table_privilege('blueberry_app', 'agent_provider_controls', 'INSERT'), "
                              "has_table_privilege('blueberry_app', 'agent_provider_controls', 'UPDATE')")).first()
    assert priv == (False, False)


def test_no_actor_and_foreign_actor_see_nothing(ag, api):
    u, ws, (b,) = ag.setup()
    c = ag.conversation(u, ws, b)
    ag.send_ok(u, c["id"], "x\n#mock:chars=10")
    ag.work()
    other = api.user()
    for actor in ("", other.account_id):
        with (db.system() if actor == "" else db.scoped(actor)) as conn:
            for t in AGENT_OWNER_TABLES + AGENT_BRAND_TABLES:
                assert db.one(conn, f"SELECT count(*) AS n FROM {t}")["n"] == 0, t


def test_run_stream_authorisation(ag, api, http):
    u, ws, (b,) = ag.setup()
    c = ag.conversation(u, ws, b)
    s = ag.send_ok(u, c["id"], "x\n#mock:chars=10")
    admin = api.add_member(u.tenant_id, api.user(), "admin")
    for who in (admin, api.user()):
        assert_problem(http.get(f"/agent/runs/{s['run_id']}/events", headers=who.h), "not_found", 404)
        assert_problem(http.get(f"/agent/runs/{s['run_id']}", headers=who.h), "not_found", 404)
        assert_problem(http.post(f"/agent/runs/{s['run_id']}/cancel", headers=who.hk()), "not_found", 404)
    # a revoked session cannot subscribe
    assert http.post("/auth/logout", headers=u.h).status_code in (200, 204)
    assert http.get(f"/agent/runs/{s['run_id']}/events", headers=u.h).status_code == 401


def test_live_stream_ends_with_reset_when_access_is_lost(ag, api, http, monkeypatch):
    from blueberry_server import config
    u, ws, (b,) = ag.setup()
    c = ag.conversation(u, ws, b)
    s = ag.send_ok(u, c["id"], "x")                       # queued: no worker runs, the stream stays open
    monkeypatch.setitem(config.limits(), "sse.heartbeat_interval_s", 1)
    frames = []
    import threading
    import time

    def revoke():
        time.sleep(0.5)
        http.post("/auth/logout", headers=u.h)
    t = threading.Thread(target=revoke)
    t.start()
    from agent_helpers import parse_sse
    with http.stream("GET", f"/agent/runs/{s['run_id']}/events", headers={**u.h, "Last-Event-ID": "0"},
                     timeout=20) as r:
        for f in parse_sse(r.iter_lines()):
            frames.append(f)
    t.join()
    assert frames[0]["seq"] == 1 and frames[-1]["type"] == "stream.reset"
    assert frames[-1]["data"]["reason"] in ("logout", "permission_changed")
    # the run itself is untouched by the disconnect
    with db.scoped(u.account_id) as conn:
        assert db.one(conn, "SELECT state FROM agent_runs WHERE id=:r", r=s["run_id"])["state"] == "queued"


def test_workspace_deletion_removes_agent_data(ag, api, http, owner_engine, s3):
    from agent_helpers import upload
    u, ws, (b,) = ag.setup()
    c = ag.conversation(u, ws, b)
    ag.send_ok(u, c["id"], 'x\n#mock:tool=artifact.create {"kind":"script","title":"t","data":{"sections":[]},'
                           '"export_format":"json"}')
    ag.work()
    http.post(f"/brands/{b}/memories", json={"client_request_id": __import__("uuid").uuid4().__str__(),
                                             "category": "voice", "value": {"text": "x"}, "status": "approved"},
              headers=u.hk())
    upload(http, u, ws, b, b"\x89PNG\r\n\x1a\n" + b"0" * 10, "image/png", "a.png")
    head = http.get(f"/entities/workspace/{ws}", headers=u.h).json()
    r = http.delete(f"/workspaces/{ws}", headers={**u.hk(), "If-Match": f'"rev-{head["rev"]}"'})
    assert r.status_code == 202, r.text
    jobs.load_handlers()
    jobs.run_until_idle(20)
    with owner_engine.begin() as conn:
        for t in AGENT_OWNER_TABLES + AGENT_BRAND_TABLES:
            if t in ("agent_quota_counters", "agent_usage_reservations"):
                continue                                         # account-level counters, not workspace data
            n = conn.execute(text(f"SELECT count(*) FROM {t} WHERE workspace_id=:w"), {"w": ws}).scalar()
            assert n == 0, t


def test_outputs_carry_no_secrets_or_hidden_reasoning(ag, http):
    u, ws, (b,) = ag.setup()
    c = ag.conversation(u, ws, b)
    s = ag.send_ok(u, c["id"], "fail\n#mock:error=unknown")
    ag.work()
    evs = ag.events(u, s["run_id"])
    blob = str(evs) + str(ag.messages(u, c["id"]))
    for needle in ("Traceback", "sk-", "Bearer ", "reasoning", "chain_of_thought", "POLICY (agent-policy"):
        assert needle not in blob, needle
