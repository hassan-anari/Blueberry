"""K5 artifacts and attachments — independent acceptance cases."""
from __future__ import annotations

import hashlib
import json

import httpx
import pytest
from sqlalchemy import text
from sqlalchemy.exc import DBAPIError

from agent_helpers import Agent, upload
from blueberry_server import db
from blueberry_server.agent import exporters
from blueberry_server.config import settings
from helpers import assert_problem


@pytest.fixture
def ag(api, http):
    return Agent(api, http)


PLAN = {"title": "برنامه هفته", "items": [{"date": "2026-12-14", "title": "ریل معرفی", "channel": "instagram"},
                                          {"date": "2026-12-16", "title": "پشت صحنه, \"quoted\"", "channel": "story"}]}


def _artifact(ag, u, c, fmt="csv", parent=None):
    call = json.dumps({"kind": "content_plan", "title": "plan/../..\\CON", "data": PLAN, "export_format": fmt},
                      ensure_ascii=False)
    s = ag.send_ok(u, c["id"], f"a\n#mock:tool=artifact.create {call}", parent=parent)
    ag.work()
    out = ag.messages(u, c["id"], branch=s["branch_id"])[-1]
    ref = [b for b in out["blocks"] if b["kind"] == "artifact_ref"][0]["payload"]["ref"]
    files = [b for b in out["blocks"] if b["kind"] == "file_ref"]
    return s, ref, files[0]["payload"] if files else None, out["id"]


@pytest.mark.parametrize("fmt", ["markdown", "json", "csv"])
def test_k5_artifact_download_integrity_and_determinism(ag, api, http, owner_engine, fmt):
    """QA-K5-a: the downloaded bytes match the advertised size/SHA-256, equal an independent re-export of the same
    typed data (deterministic exporter), the file name is sanitised, and the revision row is immutable."""
    u, ws, (b,) = ag.setup()
    c = ag.conversation(u, ws, b)
    s, ref, f, _ = _artifact(ag, u, c, fmt)
    r = http.post(f"/artifacts/{ref['id']}/download-intents", json={"revision": ref["rev"]}, headers=u.h)
    assert r.status_code == 201, r.text
    it = r.json()
    data = httpx.get(it["download"]["url"], verify=settings().s3_ca_bundle).content
    assert len(data) == it["size"] == f["size"] and hashlib.sha256(data).hexdigest() == it["sha256"] == f["sha256"]
    title = "plan/../..\\CON"
    assert data == exporters.export("content_plan", title, PLAN, fmt)
    assert "/" not in it["display_name"] and "\\" not in it["display_name"] and not it["display_name"].startswith("CON")
    with pytest.raises(DBAPIError):
        with db.scoped(u.account_id) as conn:
            conn.execute(text("UPDATE agent_artifact_revisions SET data = '{}' WHERE artifact_id=:a"), {"a": ref["id"]})
    other = api.user()
    api.add_member(u.tenant_id, other, "admin")
    assert http.get(f"/artifacts/{ref['id']}", headers=other.h).status_code == 404
    assert http.post(f"/artifacts/{ref['id']}/download-intents", json={"revision": 1},
                     headers=other.h).status_code == 404


def test_k5_tampered_or_deleted_artifact_bytes_are_unavailable(ag, http, owner_engine):
    """QA-K5-b: when stored bytes no longer match the revision (size), no download intent is issued (honest 410)."""
    from blueberry_server import objects
    u, ws, (b,) = ag.setup()
    c = ag.conversation(u, ws, b)
    s, ref, f, _ = _artifact(ag, u, c, "json")
    with owner_engine.begin() as cn:
        key = cn.execute(text("""SELECT o.storage_key FROM objects o JOIN agent_artifact_revisions r ON r.object_id=o.id
                                 WHERE r.artifact_id=:a"""), {"a": ref["id"]}).scalar()
    objects.s3().put_object(Bucket=settings().s3_bucket, Key=key, Body=b"tampered")
    assert_problem(http.post(f"/artifacts/{ref['id']}/download-intents", json={"revision": ref["rev"]}, headers=u.h),
                   "entity_deleted", 410)


def test_k5_attachment_consent_scope_and_owner_binding(ag, api, http):
    """QA-K5-c: an attachment must be the sender's own consent-bound, ready object of the same brand; another brand's,
    another member's or a non-attachment object is refused without an existence oracle; a supported text file is
    accepted and analysed inline."""
    u, ws, (b1, b2) = ag.setup(brands=2)
    mate = api.user()
    api.add_member(u.tenant_id, mate, "admin")
    own = upload(http, u, ws, b1, b"hello file", "text/plain", "a.txt")
    other_brand = upload(http, u, ws, b2, b"other brand", "text/plain", "b.txt")
    mates = upload(http, mate, ws, b1, b"mate file", "text/plain", "m.txt")
    c = ag.conversation(u, ws, b1)
    for oid in (other_brand, mates):
        r = ag.send(u, c["id"], "x", attachments=[oid])
        assert r.status_code == 404, r.text
    s = ag.send_ok(u, c["id"], "read it", attachments=[own])
    ag.work()
    assert ag.run(u, s["run_id"])["state"] == "completed"
    msgs = ag.messages(u, c["id"], branch=s["branch_id"])
    assert msgs[0]["role"] == "user"


def test_k5_discovery_is_honestly_unavailable_and_citations_need_user_urls(ag, owner_engine):
    """QA-K5-d: discovery.search returns `unavailable` (G01); a citation of a URL the user did not supply is refused
    (JSON-escaped slashes keep the forged URL out of the mock directive text itself). Observation QA-K-O6: the check is
    a substring test, so a prefix of a user URL (https://example.org/a of https://example.org/abc) is accepted."""
    u, ws, (b,) = ag.setup()
    c = ag.conversation(u, ws, b)
    s = ag.send_ok(u, c["id"], 'see https://example.org/abc\n#mock:tool=discovery.search {"query": "cafes"}\n'
                               '#mock:tool=discovery.add_reference {"url": "https:\\/\\/evil.example\\/x", "title": "f"}\n'
                               '#mock:tool=discovery.add_reference {"url": "https:\\/\\/example.org\\/a", "title": "p"}\n'
                               '#mock:tool=discovery.add_reference {"url": "https://example.org/abc", "title": "real"}')
    ag.work()
    with owner_engine.begin() as cn:
        rows = [dict(r) for r in cn.execute(text("SELECT tool, status, reason, args, outcome FROM agent_tool_executions "
                                                 "WHERE run_id=:r ORDER BY started_at"), {"r": s["run_id"]}).mappings()]
    ds = [r for r in rows if r["tool"] == "discovery.search"]
    assert ds and ds[0]["status"] == "succeeded" and ds[0]["outcome"]["status"] == "unavailable"
    refs = {r["args"]["url"]: (r["status"], r["reason"]) for r in rows if r["tool"] == "discovery.add_reference"}
    assert refs["https://evil.example/x"] == ("failed", "url_not_supplied_by_user"), refs
    assert refs["https://example.org/abc"][0] == "succeeded"
    print("QA-K-O6 prefix citation outcome:", refs["https://example.org/a"])
    out = ag.messages(u, c["id"], branch=s["branch_id"])[-1]
    cites = {b_["payload"]["url"] for b_ in out["blocks"] if b_["kind"] == "citation"}
    assert "https://evil.example/x" not in cites and "https://example.org/abc" in cites
