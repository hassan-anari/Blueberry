"""Deletion/purge interplay of the Agent data with the accepted Phase 03 lifecycle (P-1/P-2 privacy obligations)."""
from __future__ import annotations

import json
import threading
import time

import pytest
from sqlalchemy import text

from agent_helpers import Agent, upload
from blueberry_server import config, jobs
from blueberry_server.config import settings
from helpers import content

AGENT_TABLES = ("agent_conversations", "agent_branches", "agent_messages", "agent_blocks", "agent_message_attachments",
                "agent_runs", "agent_run_events", "agent_steps", "agent_tool_executions", "agent_provider_attempts",
                "agent_memory_facts", "agent_memory_revisions", "agent_summaries", "agent_proposals",
                "agent_artifacts", "agent_artifact_revisions")


@pytest.fixture
def ag(api, http):
    return Agent(api, http)


def _populate(ag, http, u, ws, b):
    """A conversation with a completed run, a pending proposal, a proposed fact, an artifact file and an attachment."""
    oid = upload(http, u, ws, b, "پیوست".encode(), "text/plain", "p.txt")
    r = http.post(f"/brands/{b}/memories", json={"client_request_id": "00000000-0000-4000-8000-%012d" % 1,
                  "category": "tone", "value": {"text": "approved fact"}, "status": "approved"}, headers=u.hk())
    assert r.status_code == 201, r.text
    c = ag.conversation(u, ws, b)
    art = json.dumps({"kind": "script", "title": "s", "data": {"title": "s", "scenes": []}, "export_format": "json"})
    prop = json.dumps({"summary": "p", "ops": [{"op": "create", "kind": "content_item", "data": content("x")}]})
    fact = json.dumps({"category": "tone", "text": "inferred"})
    s = ag.send_ok(u, c["id"], f"all\n#mock:tool=artifact.create {art}\n#mock:tool=content.propose_changes {prop}\n"
                               f"#mock:tool=memory.propose_fact {fact}", attachments=[oid])
    ag.work()
    assert ag.run(u, s["run_id"])["state"] == "completed"
    return c, s


def _keys(prefix):
    from blueberry_server import objects
    out = objects.s3().list_objects_v2(Bucket=settings().s3_bucket, Prefix=prefix)
    return [o["Key"] for o in out.get("Contents", [])]


def test_k6_workspace_deletion_purges_agent_rows_and_bytes(ag, api, http, owner_engine, monkeypatch):
    """QA-K6-a: deleting a workspace removes every Agent row of that workspace and every stored byte under its prefix;
    another workspace of the same account keeps its Agent data; a late wake-up of a purged run is harmless."""
    u, ws, (b,) = ag.setup()
    ws2, (b2,) = api.setup_workspace(u)
    c, s = _populate(ag, http, u, ws, b)
    c2, s2 = _populate(ag, http, u, ws2, b2)
    assert _keys(f"t/{u.tenant_id}/w/{ws}/")
    r = http.delete(f"/workspaces/{ws}", headers=u.hk())
    assert r.status_code == 202, r.text
    jobs.run_until_idle(20)
    try:
        from blueberry_server import lifecycle
        lifecycle.sweep()
    except Exception:  # noqa: BLE001 - the candidate tree has no purge queue; the aligned tree runs the final pass
        pass
    with owner_engine.begin() as cn:
        for t in AGENT_TABLES:
            assert cn.execute(text(f"SELECT count(*) FROM {t} WHERE workspace_id=:w"), {"w": ws}).scalar() == 0, t
            if t not in ("agent_message_attachments", "agent_summaries", "agent_memory_revisions"):
                assert cn.execute(text(f"SELECT count(*) FROM {t} WHERE workspace_id=:w"), {"w": ws2}).scalar() > 0, t
    assert _keys(f"t/{u.tenant_id}/w/{ws}/") == []
    assert _keys(f"t/{u.tenant_id}/w/{ws2}/")
    from blueberry_server.agent import orchestrator
    orchestrator.Worker(None, s["run_id"]).execute()          # a delayed duplicate wake-up of a purged run
    assert http.get(f"/conversations/{c2['id']}", headers=u.h).status_code == 200


def test_k6_account_purge_with_agent_data_and_generating_run(ag, api, http, owner_engine, monkeypatch):
    """QA-K6-b: account deletion succeeds with Agent history present (append-only events, immutable blocks and
    revisions) and while a run is still queued; nothing of the account remains."""
    u, ws, (b,) = ag.setup()
    c, s = _populate(ag, http, u, ws, b)
    m = ag.messages(u, c["id"], branch=s["branch_id"])
    q = ag.send_ok(u, c["id"], "still queued\n#mock:text=x", parent=m[-1]["id"])
    lim = dict(config.limits())
    lim["retention.account_deletion_grace_days"] = 0
    monkeypatch.setattr(config, "limits", lambda: lim)
    r = http.post("/account/deletion", json={"password": u.password}, headers=u.hk())
    assert r.status_code == 202, r.text
    time.sleep(0.05)
    jobs.run_until_idle(30)
    with owner_engine.begin() as cn:
        assert cn.execute(text("SELECT count(*) FROM accounts WHERE id=:a"), {"a": u.account_id}).scalar() == 0
        for t in AGENT_TABLES:
            assert cn.execute(text(f"SELECT count(*) FROM {t} WHERE tenant_id=:t"), {"t": u.tenant_id}).scalar() == 0, t
        assert cn.execute(text("SELECT count(*) FROM agent_usage_reservations WHERE account_id=:a"),
                          {"a": u.account_id}).scalar() == 0
    assert _keys(f"t/{u.tenant_id}/") == []
    assert q["run_id"]


def test_k6_conversation_delete_during_stream_fences_worker_and_cleans_derived(ag, http, owner_engine):
    """QA-K6-c: deleting a conversation while its run streams stops the worker (fenced), expires its pending proposals
    (no later approval), redacts model-proposed facts sourced from it, and removes its artifact bytes."""
    u, ws, (b,) = ag.setup()
    c, s = _populate(ag, http, u, ws, b)
    with owner_engine.begin() as cn:
        pid, digest = cn.execute(text("SELECT id, digest FROM agent_proposals WHERE conversation_id=:c"),
                                 {"c": c["id"]}).one()
        fid = cn.execute(text("SELECT id FROM agent_memory_facts WHERE source_conversation_id=:c"),
                         {"c": c["id"]}).scalar()
        akey = cn.execute(text("""SELECT o.storage_key FROM objects o JOIN agent_artifact_revisions r ON
                                  r.object_id=o.id JOIN agent_artifacts a ON a.id=r.artifact_id
                                  WHERE a.conversation_id=:c"""), {"c": c["id"]}).scalar()
    m = ag.messages(u, c["id"], branch=s["branch_id"])
    live = ag.send_ok(u, c["id"], "long\n#mock:chars=5000\n#mock:chunk=5\n#mock:slow_ms=5", parent=m[-1]["id"])
    t = threading.Thread(target=ag.work)
    t.start()
    for _ in range(200):
        if ag.run(u, live["run_id"])["last_event_seq"] > 6:
            break
        time.sleep(0.02)
    rev = http.get(f"/conversations/{c['id']}", headers=u.h).json()["revision"]
    r = http.delete(f"/conversations/{c['id']}", headers={**u.hk(), "If-Match": f'"rev-{rev}"'})
    assert r.status_code == 202, r.text
    t.join(60)
    assert not t.is_alive()
    assert http.get(f"/conversations/{c['id']}", headers=u.h).status_code in (404, 410)
    d = http.post(f"/agent/proposals/{pid}/decision", json={"digest": digest, "decision": "approve",
                                                            "op_indexes": None}, headers=u.hk())
    assert d.status_code in (404, 409, 410), d.text
    with owner_engine.begin() as cn:
        assert cn.execute(text("SELECT count(*) FROM entity_heads WHERE kind='content_item' AND brand_id=:b"),
                          {"b": b}).scalar() == 0
        st, val = cn.execute(text("SELECT status, value_text FROM agent_memory_facts WHERE id=:f"), {"f": fid}).one()
        assert st == "deleted" and "inferred" not in (val or "")
        for tname in ("agent_messages", "agent_runs", "agent_run_events", "agent_blocks"):
            assert cn.execute(text(f"SELECT count(*) FROM {tname} WHERE conversation_id=:c"),
                              {"c": c["id"]}).scalar() == 0, tname
    assert _keys(akey) == []
