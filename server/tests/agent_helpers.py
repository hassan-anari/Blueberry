"""Phase 04 Agent test helpers: real HTTP against the live app, real PostgreSQL/RLS, the real durable job path
(jobs.run_once claims `agent.run` exactly like a worker process), the deterministic MockProvider."""
from __future__ import annotations

import json
import uuid

from blueberry_server import jobs
from blueberry_server.agent import orchestrator  # noqa: F401  (registers the agent.run handler)
from blueberry_server.contract import reader
from helpers import assert_schema, new_id


def conv_body(ws: str, brand: str, title: str | None = None) -> dict:
    b = {"client_request_id": new_id(), "scope": {"workspace_id": ws, "brand_id": brand}}
    if title is not None:
        b["title"] = title
    return b


def send_body(text: str, parent: str | None = None, generate: bool = True, mode: str = "auto",
              attachments: list | None = None, context: dict | None = None) -> dict:
    b = {"client_message_id": new_id(), "parent_message_id": parent, "text": text, "attachments": attachments or [],
         "mode": mode, "generate": generate}
    if context is not None:
        b["context"] = context
    return b


class Agent:
    def __init__(self, api, http):
        self.api, self.http = api, http

    def setup(self, user=None, brands: int = 1):
        u = user or self.api.user()
        ws, bids = self.api.setup_workspace(u, brands)
        return u, ws, bids

    def conversation(self, u, ws, brand, title=None) -> dict:
        r = self.http.post("/conversations", json=conv_body(ws, brand, title), headers=u.hk())
        assert r.status_code == 201, r.text
        return assert_schema("createConversation", r, 201)

    def send(self, u, cid, text, **kw):
        r = self.http.post(f"/conversations/{cid}/messages", json=send_body(text, **kw), headers=u.hk())
        return r

    def send_ok(self, u, cid, text, **kw) -> dict:
        r = self.send(u, cid, text, **kw)
        assert r.status_code == 202, r.text
        return assert_schema("sendMessage", r, 202)

    def work(self, n: int = 20) -> int:
        return jobs.run_until_idle(n)

    def run(self, u, rid) -> dict:
        r = self.http.get(f"/agent/runs/{rid}", headers=u.h)
        assert r.status_code == 200, r.text
        return assert_schema("getRun", r, 200)

    def messages(self, u, cid, branch=None, limit=None) -> list[dict]:
        params = {}
        if branch:
            params["branch_id"] = branch
        if limit:
            params["limit"] = limit
        items, cursor = [], None
        while True:
            if cursor:
                params["cursor"] = cursor
            r = self.http.get(f"/conversations/{cid}/messages", params=params, headers=u.h)
            assert r.status_code == 200, r.text
            body = assert_schema("listMessages", r, 200)
            items += body["items"]
            cursor = body["page"]["next_cursor"]
            if not cursor:
                return items

    def events(self, u, rid, last_event_id: int | None = 0, timeout: float = 20.0) -> list[dict]:
        """Reads run:<rid> until the server ends the stream (after the terminal event)."""
        h = dict(u.h)
        if last_event_id is not None:
            h["Last-Event-ID"] = str(last_event_id)
        out = []
        with self.http.stream("GET", f"/agent/runs/{rid}/events", headers=h, timeout=timeout) as r:
            assert r.status_code == 200, r.read()
            for frame in parse_sse(r.iter_lines()):
                out.append(frame)
        return out


def parse_sse(lines):
    cur = {}
    for line in lines:
        if line == "":
            if "data" in cur:
                env = json.loads(cur["data"])
                assert str(env["seq"]) == cur.get("id"), (env, cur)
                assert env["type"] == cur.get("event")
                v = reader().ref_validator("events.v1.json#/$defs/Envelope")
                errs = list(v.iter_errors(env))
                assert not errs, [e.message for e in errs[:3]]
                yield env
            cur = {}
            continue
        if line.startswith(":"):
            continue
        k, _, v = line.partition(":")
        cur[k] = v[1:] if v.startswith(" ") else v


def writer_valid(target: str, value) -> None:
    from blueberry_server.contract import writer
    errs = list(writer().ref_validator(target).iter_errors(value))
    assert not errs, [e.message for e in errs[:3]]


def uid() -> str:
    return str(uuid.uuid4())


def upload(http, u, ws, b, data: bytes, mime: str, name: str, purpose: str = "attachment") -> str:
    """Real consent-bound upload through the Phase 03 object API (intent -> signed PUT -> verified complete)."""
    import hashlib
    import httpx
    from blueberry_server.config import settings
    sha = hashlib.sha256(data).hexdigest()
    body = {"scope": {"workspace_id": ws, "brand_id": b}, "purpose": purpose, "display_name": name, "mime": mime,
            "size": len(data), "sha256": sha,
            "consent": {"consent_id": new_id(), "asset_sha256": sha, "purpose": purpose,
                        "granted_at": "2026-12-09T00:00:00Z"}}
    r = http.post("/objects/upload-intents", json=body, headers=u.hk())
    assert r.status_code == 201, r.text
    it = r.json()
    put = httpx.put(it["upload"]["url"], content=data, headers=it["upload"]["headers"], verify=settings().s3_ca_bundle)
    assert put.status_code == 200, put.text
    oid = it["object"]["id"]
    r = http.post(f"/objects/{oid}/complete", json={"sha256": sha, "size": len(data)}, headers=u.hk())
    assert r.status_code == 200 and r.json()["state"] == "ready", r.text
    return oid
