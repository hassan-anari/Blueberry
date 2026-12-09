"""K5: typed artifacts (immutable revisions, deterministic exporters, private storage, download intents), consent-bound
attachments, capability boundaries (discovery unavailable, honest capabilities)."""
from __future__ import annotations

import hashlib
import json

import httpx
import pytest

from agent_helpers import Agent, upload
from blueberry_server import db
from blueberry_server.agent import exporters
from blueberry_server.config import settings
from helpers import assert_problem, assert_schema, new_id

PNG = b"\x89PNG\r\n\x1a\n" + b"\x00" * 64


@pytest.fixture
def ag(api, http):
    return Agent(api, http)


PLAN = {"entries": [{"date": "2026-12-12", "title": "=HYPERLINK(\"x\")", "pillar": "آموزش", "format": "reel",
                     "objective": "awareness"},
                    {"date": "2026-12-14", "title": "پشت صحنه | کافه", "pillar": "برند", "format": "reel",
                     "objective": "engagement"}]}


def _artifact(ag, u, cid, fmt="csv", kind="content_plan", data=PLAN, title="برنامه هفته"):
    arg = json.dumps({"kind": kind, "title": title, "data": data, "export_format": fmt}, ensure_ascii=False)
    s = ag.send_ok(u, cid, f"make a plan\n#mock:tool=artifact.create {arg}")
    ag.work()
    out = ag.messages(u, cid, branch=s["branch_id"])[-1]
    refs = [b for b in out["blocks"] if b["kind"] == "artifact_ref"]
    files = [b for b in out["blocks"] if b["kind"] == "file_ref"]
    return s, refs, files


def test_artifact_revision_export_and_download(ag, http, s3):
    u, ws, (b,) = ag.setup()
    c = ag.conversation(u, ws, b)
    s, refs, files = _artifact(ag, u, c["id"])
    assert len(refs) == 1 and len(files) == 1
    aid = refs[0]["payload"]["ref"]["id"]
    assert refs[0]["payload"]["ref"]["rev"] == 1 and refs[0]["payload"]["artifact_kind"] == "content_plan"
    evs = ag.events(u, s["run_id"])
    assert any(e["type"] == "artifact.ready" and e["data"]["artifact"]["id"] == aid for e in evs)
    a = assert_schema("getArtifact", http.get(f"/artifacts/{aid}", headers=u.h), 200)
    assert a["status"] == "ready" and a["data"] == PLAN and a["generator"]["name"] == "blueberry.exporters"
    assert http.get(f"/artifacts/{aid}", params={"revision": 1}, headers=u.h).json() == a
    assert_problem(http.get(f"/artifacts/{aid}", params={"revision": 2}, headers=u.h), "not_found", 404)
    expected = exporters.export("content_plan", "برنامه هفته", PLAN, "csv")
    assert a["file"]["sha256"] == hashlib.sha256(expected).hexdigest() and a["file"]["mime"] == "text/csv"
    r = http.post(f"/artifacts/{aid}/download-intents", json={"revision": 1}, headers=u.h)
    dl = assert_schema("createArtifactDownloadIntent", r, 201)
    got = httpx.get(dl["download"]["url"], verify=settings().s3_ca_bundle)
    assert got.status_code == 200 and got.content == expected and hashlib.sha256(got.content).hexdigest() == dl["sha256"]
    text_ = got.content.decode("utf-8-sig")
    assert "'=HYPERLINK" in text_                                   # spreadsheet formula injection neutralised
    assert_problem(http.post(f"/artifacts/{aid}/download-intents", json={"revision": 2}, headers=u.h), "not_found", 404)
    assert_problem(http.post(f"/artifacts/{aid}/download-intents", json={}, headers=u.h), "validation_failed", 422)


@pytest.mark.parametrize("fmt,mime", [("markdown", "text/markdown"), ("json", "application/json")])
def test_exporters_are_deterministic(fmt, mime):
    a = exporters.export("content_plan", "t", PLAN, fmt)
    assert a == exporters.export("content_plan", "t", json.loads(json.dumps(PLAN)), fmt)
    assert exporters.FORMATS[fmt][0] == mime
    if fmt == "markdown":
        assert b"\\|" in a                                              # table cell escaping
    with pytest.raises(ValueError):
        exporters.export("content_plan", "t", PLAN, "pdf")


def test_artifact_isolation_tamper_and_deletion(ag, api, http, s3):
    u, ws, (b,) = ag.setup()
    c = ag.conversation(u, ws, b)
    _, refs, _ = _artifact(ag, u, c["id"], fmt="json")
    aid = refs[0]["payload"]["ref"]["id"]
    admin = api.add_member(u.tenant_id, api.user(), "admin")
    for who in (admin, api.user()):
        assert_problem(http.get(f"/artifacts/{aid}", headers=who.h), "not_found", 404)
        assert_problem(http.post(f"/artifacts/{aid}/download-intents", json={"revision": 1}, headers=who.h),
                       "not_found", 404)
    # stored bytes replaced out of band with a different length: no intent is issued for them
    with db.scoped(u.account_id) as conn:
        key = db.one(conn, """SELECT o.storage_key FROM agent_artifact_revisions r JOIN objects o ON o.id=r.object_id
                              WHERE r.artifact_id=:a""", a=aid)["storage_key"]
    s3.s3().put_object(Bucket=settings().s3_bucket, Key=key, Body=b"tampered")
    assert_problem(http.post(f"/artifacts/{aid}/download-intents", json={"revision": 1}, headers=u.h),
                   "entity_deleted", 410)
    # deleting the conversation tombstones its artifacts and removes their bytes
    rev = http.get(f"/conversations/{c['id']}", headers=u.h).json()["revision"]
    assert http.delete(f"/conversations/{c['id']}", headers={**u.hk(), "If-Match": f'"rev-{rev}"'}).status_code == 202
    assert_problem(http.get(f"/artifacts/{aid}", headers=u.h), "entity_deleted", 410)
    assert_problem(http.post(f"/artifacts/{aid}/download-intents", json={"revision": 1}, headers=u.h),
                   "entity_deleted", 410)
    assert s3._head(key) is None


def test_artifact_without_file_and_unsupported_kind(ag, http):
    u, ws, (b,) = ag.setup()
    c = ag.conversation(u, ws, b)
    _, refs, files = _artifact(ag, u, c["id"], fmt=None, kind="script",
                               data={"sections": [{"section": "hook", "text": "سلام"}]})
    assert refs and not files
    aid = refs[0]["payload"]["ref"]["id"]
    assert http.get(f"/artifacts/{aid}", headers=u.h).json()["file"] is None
    assert_problem(http.post(f"/artifacts/{aid}/download-intents", json={"revision": 1}, headers=u.h),
                   "revision_conflict", 409)
    # analytics_summary (Phase 08) and location_assessment are not offered: the tool input refuses them
    _, refs, _ = _artifact(ag, u, c["id"], fmt=None, kind="analytics_summary", data={"x": 1})
    assert refs == []


def test_attachment_consent_scope_readiness_and_preservation(ag, api, http, s3):
    u, ws, (b1, b2) = ag.setup(brands=2)
    c = ag.conversation(u, ws, b1)
    img = upload(http, u, ws, b1, PNG, "image/png", "photo.png")
    s = ag.send_ok(u, c["id"], "what is in this photo?", attachments=[img])
    ag.work()
    msgs = ag.messages(u, c["id"])
    user_msg = [m for m in msgs if m["id"] == s["message_id"]][0]
    assert user_msg["attachments"] == [img]
    assert "images: 1" in msgs[-1]["blocks"][0]["payload"]["text"]           # vision-capable mock received it
    # other brand's object, other owner's object, non-attachment purpose, unknown id -> refused
    other_brand = upload(http, u, ws, b2, PNG, "image/png", "p.png")
    assert_problem(ag.send(u, c["id"], "x", attachments=[other_brand], generate=False), "not_found", 404)
    member = api.add_member(u.tenant_id, api.user(), "admin")
    theirs = upload(http, member, ws, b1, PNG, "image/png", "m.png")
    assert_problem(ag.send(u, c["id"], "x", attachments=[theirs], generate=False), "not_found", 404)
    assert_problem(ag.send(u, c["id"], "x", attachments=[new_id()], generate=False), "not_found", 404)
    backup = upload(http, u, ws, b1, b"bytes" * 10, "application/octet-stream", "b.bin", purpose="asset_backup")
    assert_problem(ag.send(u, c["id"], "x", attachments=[backup], generate=False), "consent_required", 422)
    # not ready (intent only)
    sha = hashlib.sha256(PNG).hexdigest()
    r = http.post("/objects/upload-intents", json={"scope": {"workspace_id": ws, "brand_id": b1}, "purpose": "attachment",
                  "display_name": "x.png", "mime": "image/png", "size": len(PNG), "sha256": sha,
                  "consent": {"consent_id": new_id(), "asset_sha256": sha, "purpose": "attachment",
                              "granted_at": "2026-12-09T00:00:00Z"}}, headers=u.hk())
    pending = r.json()["object"]["id"]
    assert_problem(ag.send(u, c["id"], "x", attachments=[pending], generate=False), "object_not_ready", 409)
    # a reference-only format (PDF) is stored but never sent to the provider
    pdf = upload(http, u, ws, b1, b"%PDF-1.7\n" + b"0" * 100, "application/pdf", "brief.pdf")
    s2 = ag.send_ok(u, c["id"], "here is a pdf", attachments=[pdf])
    ag.work()
    assert "images: 0" in ag.messages(u, c["id"], branch=s2["branch_id"])[-1]["blocks"][0]["payload"]["text"]
    with db.scoped(u.account_id) as conn:
        refs = db.one(conn, "SELECT context_refs FROM agent_runs WHERE id=:r", r=s2["run_id"])["context_refs"]["refs"]
    assert not any(r_.get("id") == pdf for r_ in refs)
    # deleting the object later: the message keeps the reference (no silent replacement)
    assert http.delete(f"/objects/{img}", headers=u.hk()).status_code == 204
    again = [m for m in ag.messages(u, c["id"], branch=s["branch_id"]) if m["id"] == s["message_id"]][0]
    assert again["attachments"] == [img]


def test_vision_requires_capable_model_no_silent_downgrade(ag, http, owner_engine, s3):
    from sqlalchemy import text
    u, ws, (b,) = ag.setup()
    c = ag.conversation(u, ws, b)
    img = upload(http, u, ws, b, PNG, "image/png", "photo.png")
    try:
        with owner_engine.begin() as conn:
            conn.execute(text("""INSERT INTO agent_provider_controls (target, enabled, reason, changed_by, changed_at)
                                 VALUES ('mock/mock-primary', false, 'test', 'op', now())"""))
        s = ag.send_ok(u, c["id"], "describe", attachments=[img])
        ag.work()
        run = ag.run(u, s["run_id"])
        assert run["state"] == "failed" and run["error"]["code"] == "capability_unavailable"
        assert "capability_unsupported" in run["error"]["detail"]
    finally:
        with owner_engine.begin() as conn:
            conn.execute(text("DELETE FROM agent_provider_controls"))


def test_discovery_is_honestly_unavailable_and_references_are_user_supplied(ag, http):
    u, ws, (b,) = ag.setup()
    c = ag.conversation(u, ws, b)
    s = ag.send_ok(u, c["id"], 'trends?\n#mock:tool=discovery.search {"query":"کافه"}')
    ag.work()
    with db.scoped(u.account_id) as conn:
        out = db.one(conn, "SELECT status, outcome FROM agent_tool_executions WHERE run_id=:r", r=s["run_id"])
    assert out["status"] == "succeeded" and out["outcome"]["status"] == "unavailable"
    msgs = ag.messages(u, c["id"], branch=s["branch_id"])[-1]
    assert not any(bl["kind"] == "citation" for bl in msgs["blocks"])                   # nothing fabricated
    arg = json.dumps({"url": "https://example.com/reel/123", "title": "user reference"})
    s2 = ag.send_ok(u, c["id"], f"see https://example.com/reel/123\n#mock:tool=discovery.add_reference {arg}")
    ag.work()
    blocks = ag.messages(u, c["id"], branch=s2["branch_id"])[-1]["blocks"]
    cit = [bl for bl in blocks if bl["kind"] == "citation"]
    assert len(cit) == 1 and cit[0]["payload"]["provenance"] == "discovery_source"
    # JSON-escaped slashes keep the literal URL out of the user's text (only the model "knows" it)
    arg = json.dumps({"url": "https://invented.example/x", "title": "made up"}).replace("/", "\\/")
    s3_ = ag.send_ok(u, c["id"], f"no url here\n#mock:tool=discovery.add_reference {arg}")
    ag.work()
    blocks = ag.messages(u, c["id"], branch=s3_["branch_id"])[-1]["blocks"]
    assert not any(bl["kind"] == "citation" for bl in blocks)


def test_capabilities_advertise_only_what_exists(ag, http):
    u, ws, (b,) = ag.setup()
    caps = assert_schema("getAgentCapabilities", http.get("/agent/capabilities", headers=u.h), 200)
    assert caps["state"] == "enabled" and caps["paid_fallback"] is False
    assert set(caps["block_kinds"]) == {"markdown", "image_ref", "file_ref", "citation", "tool_status", "artifact_ref",
                                        "proposal_ref", "error", "local_action"}    # + 1.1.0 candidate (PH04-AB-M1)
    assert "analytics_summary" not in caps["artifact_kinds"] and "location_assessment" not in caps["artifact_kinds"]
    assert "application/pdf" in caps["attachment_mimes"]
    top = assert_schema("getCapabilities", http.get("/capabilities"), 200)
    assert top["features"]["agent"] == "enabled" and top["features"]["instagram"] == "not_implemented"
    assert top["features"]["insights"] == "not_implemented"
