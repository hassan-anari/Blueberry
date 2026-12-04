"""Signed webhook receiver for Instagram (Meta) webhooks.

* GET verification handshake: hub.mode=subscribe, hub.verify_token, hub.challenge.
* POST: validate X-Hub-Signature-256 = "sha256=" + HMAC_SHA256(app_secret, raw_body)
  over the RAW bytes, constant-time compare, before parsing.
* Persist-then-ack: every event is stored with a dedupe key, then processed
  asynchronously. Meta retries deliveries that are not acknowledged with 200,
  so duplicates are expected and must be idempotent.
"""

import hashlib
import hmac
import json
import sqlite3
from dataclasses import dataclass
from typing import Any, Iterable

MAX_BODY_BYTES = 1_000_000


class SignatureError(ValueError):
    pass


def verify_handshake(params: dict[str, str], expected_token: str) -> str | None:
    if params.get("hub.mode") == "subscribe" and expected_token and \
            hmac.compare_digest(params.get("hub.verify_token", ""), expected_token):
        return params.get("hub.challenge", "")
    return None


def sign(app_secret: str, raw: bytes) -> str:
    return "sha256=" + hmac.new(app_secret.encode(), raw, hashlib.sha256).hexdigest()


def verify_signature(app_secret: str, raw: bytes, header: str | None) -> None:
    if len(raw) > MAX_BODY_BYTES:
        raise SignatureError("body too large")
    if not header or not header.startswith("sha256="):
        raise SignatureError("missing signature")
    if not hmac.compare_digest(sign(app_secret, raw), header.strip()):
        raise SignatureError("bad signature")


@dataclass(frozen=True)
class NormalizedEvent:
    kind: str              # comment | live_comment | message | postback | echo | reaction | read | mention | other
    account_id: str        # the business IG account (entry.id)
    dedupe_key: str
    occurred_at: float     # seconds
    actor_id: str | None   # commenter / sender IGSID
    object_id: str | None  # comment id / message mid
    media_id: str | None
    text: str | None
    payload: str | None    # postback / quick-reply payload
    raw: dict[str, Any]


def _canon(obj: Any) -> str:
    return hashlib.sha256(json.dumps(obj, sort_keys=True, separators=(",", ":")).encode()).hexdigest()


def normalize(body: dict[str, Any]) -> list[NormalizedEvent]:
    out: list[NormalizedEvent] = []
    if body.get("object") != "instagram":
        return out
    for entry in body.get("entry", []):
        acct = str(entry.get("id", ""))
        etime = float(entry.get("time", 0))
        etime = etime / 1000 if etime > 1e11 else etime
        for ch in entry.get("changes", []):
            field, v = ch.get("field"), ch.get("value") or {}
            if field in ("comments", "live_comments"):
                cid = str(v.get("id"))
                out.append(NormalizedEvent(
                    "comment" if field == "comments" else "live_comment", acct,
                    f"{field}:{cid}", etime, str((v.get("from") or {}).get("id") or "") or None,
                    cid, str((v.get("media") or {}).get("id") or "") or None, v.get("text"), None, ch))
            elif field == "mentions":
                out.append(NormalizedEvent("mention", acct, f"mentions:{v.get('comment_id') or v.get('media_id')}",
                                           etime, None, v.get("comment_id"), v.get("media_id"), None, None, ch))
            else:
                out.append(NormalizedEvent("other", acct, f"{field}:{_canon(v)}", etime, None, None, None,
                                           None, None, ch))
        for m in entry.get("messaging", []):
            ts = float(m.get("timestamp", 0)) / 1000
            sender = str((m.get("sender") or {}).get("id") or "")
            if "message" in m:
                msg = m["message"]
                mid = msg.get("mid")
                kind = "echo" if msg.get("is_echo") else "message"
                qr = (msg.get("quick_reply") or {}).get("payload")
                out.append(NormalizedEvent(kind, acct, f"message:{mid}" if mid else f"message:{_canon(m)}",
                                           ts, sender, mid, None, msg.get("text"), qr, m))
            elif "postback" in m:
                pb = m["postback"]
                key = pb.get("mid") or _canon(m)
                out.append(NormalizedEvent("postback", acct, f"postback:{key}", ts, sender, pb.get("mid"), None,
                                           pb.get("title"), pb.get("payload"), m))
            elif "reaction" in m:
                out.append(NormalizedEvent("reaction", acct, f"reaction:{_canon(m)}", ts, sender,
                                           (m["reaction"] or {}).get("mid"), None, None, None, m))
            elif "read" in m:
                out.append(NormalizedEvent("read", acct, f"read:{_canon(m)}", ts, sender, None, None, None, None, m))
            else:
                out.append(NormalizedEvent("other", acct, f"messaging:{_canon(m)}", ts, sender, None, None,
                                           None, None, m))
    return out


class WebhookInbox:
    """Durable event inbox with idempotent insert (dedupe key unique)."""

    def __init__(self, conn: sqlite3.Connection) -> None:
        self.db = conn
        self.db.execute("""CREATE TABLE IF NOT EXISTS webhook_event(
            dedupe_key TEXT PRIMARY KEY, account_id TEXT, kind TEXT, occurred_at REAL,
            body TEXT, state TEXT NOT NULL DEFAULT 'PENDING', attempts INTEGER NOT NULL DEFAULT 0,
            last_error TEXT)""")

    def ingest(self, events: Iterable[NormalizedEvent]) -> tuple[int, int]:
        new = dup = 0
        for e in events:
            cur = self.db.execute("""INSERT OR IGNORE INTO webhook_event(dedupe_key, account_id, kind,
                occurred_at, body) VALUES(?,?,?,?,?)""",
                                  (e.dedupe_key, e.account_id, e.kind, e.occurred_at, json.dumps(e.raw)))
            if cur.rowcount:
                new += 1
            else:
                dup += 1
        self.db.commit()
        return new, dup

    def pending(self, limit: int = 100) -> list[tuple[str, str]]:
        return self.db.execute("SELECT dedupe_key, kind FROM webhook_event WHERE state='PENDING' "
                               "ORDER BY occurred_at LIMIT ?", (limit,)).fetchall()

    def mark(self, key: str, state: str, error: str | None = None, max_attempts: int = 5) -> None:
        if state == "RETRY":
            self.db.execute("UPDATE webhook_event SET attempts=attempts+1, last_error=?, "
                            "state=CASE WHEN attempts+1>=? THEN 'DEAD' ELSE 'PENDING' END WHERE dedupe_key=?",
                            (error, max_attempts, key))
        else:
            self.db.execute("UPDATE webhook_event SET state=?, last_error=? WHERE dedupe_key=?",
                            (state, error, key))
        self.db.commit()


def create_app(app_secret: str, verify_token: str, inbox: WebhookInbox):  # pragma: no cover - thin
    """FastAPI app factory (optional dependency)."""
    from fastapi import FastAPI, HTTPException, Request
    from fastapi.responses import PlainTextResponse

    app = FastAPI(title="bb-instagram-webhook-spike")

    @app.get("/webhooks/instagram")
    async def handshake(request: Request):
        ch = verify_handshake(dict(request.query_params), verify_token)
        if ch is None:
            raise HTTPException(403)
        return PlainTextResponse(ch)

    @app.post("/webhooks/instagram")
    async def receive(request: Request):
        raw = await request.body()
        try:
            verify_signature(app_secret, raw, request.headers.get("x-hub-signature-256"))
        except SignatureError:
            raise HTTPException(401)
        try:
            body = json.loads(raw)
        except ValueError:
            raise HTTPException(400)
        new, dup = inbox.ingest(normalize(body))
        return {"accepted": new, "duplicates": dup}

    return app
