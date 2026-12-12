"""GET /events: scope streams scope:<ws> and scope:<ws>:<brand> over SSE (SPEC §5.3-5.5).

Authorisation is checked on connect and on replay, and rechecked at every heartbeat (session, membership and brand
scope); a stream whose authority lapsed is closed. Replay is bounded by the retained window; outside it, or when the
client is ahead, the answer is 409 snapshot_required."""
import asyncio
import json
import time

from fastapi import APIRouter, Depends, Request
from fastapi.responses import StreamingResponse
from starlette.concurrency import run_in_threadpool

from .. import authz, db
from ..config import limit, settings
from ..deps import current_actor
from ..events import envelope, stream_id
from ..http import uuid_param
from ..identity import Actor, authenticate
from ..problems import ApiError, ts, utcnow

router = APIRouter()


def _open(actor: Actor, workspace_id: str, brand_id: str | None, last_event_id: int | None):
    with db.scoped(actor.account_id) as conn:
        ws = authz.workspace(conn, actor, workspace_id)
        if brand_id:
            authz.brand_in_workspace(conn, actor, ws, brand_id)
        authz.check(actor, "read", ws["tenant_id"], brand_id, kind="scope_stream")
        sid = stream_id(workspace_id, brand_id)
        db.exec_(conn, """INSERT INTO stream_heads (stream, tenant_id, workspace_id, brand_id) VALUES (:s, :t, :w, :b)
                          ON CONFLICT (stream) DO NOTHING""", s=sid, t=ws["tenant_id"], w=workspace_id, b=brand_id)
        head = db.one(conn, "SELECT last_seq, first_retained_seq FROM stream_heads WHERE stream=:s", s=sid)
    last, first = int(head["last_seq"]), int(head["first_retained_seq"])
    if last_event_id is not None:
        if last_event_id > last or last_event_id + 1 < first:
            raise ApiError("snapshot_required")
        return sid, last_event_id
    return sid, last


def _fetch(account_id: str, sid: str, after: int, n: int = 200):
    with db.scoped(account_id) as conn:
        rows = db.all_(conn, "SELECT * FROM events WHERE stream=:s AND seq > :a ORDER BY seq LIMIT :n", s=sid, a=after, n=n)
        head = db.one(conn, "SELECT first_retained_seq FROM stream_heads WHERE stream=:s", s=sid)
    return rows, (int(head["first_retained_seq"]) if head else None)


def _lapsed(authorization: str, workspace_id: str, brand_id: str | None) -> str | None:
    """None while the subscription is still authorised, else the stream.reset reason."""
    try:
        actor = authenticate(authorization)
    except ApiError as e:
        return "logout" if e.code == "session_revoked" else "permission_changed"
    try:
        with db.scoped(actor.account_id) as conn:
            ws = authz.workspace(conn, actor, workspace_id)
            if brand_id:
                authz.brand_in_workspace(conn, actor, ws, brand_id)
        authz.check(actor, "read", ws["tenant_id"], brand_id, kind="scope_stream")
        return None
    except ApiError:
        return "permission_changed"


def _reset_frame(sid: str, cursor: int, reason: str) -> bytes:
    """Terminal stream.reset for THIS connection (SPEC §5.4; OpenAPI scopeEvents: loss of access ends the stream with
    stream.reset). It is not persisted: it takes the next position (cursor+1) only on this connection, the client
    applies it (last advances) and runs §5.3 without Last-Event-ID, so it is never redelivered and cannot loop. The
    connection is then closed; a lapsed subscriber's resubscribe is refused (401/403/404)."""
    return _frame({"schema_version": 1, "stream": sid, "seq": cursor + 1, "type": "stream.reset",
                   "created_at": ts(utcnow()), "data": {"reason": reason, "snapshot_seq": cursor}})


def _frame(env: dict) -> bytes:
    data = json.dumps(env, ensure_ascii=False, separators=(",", ":"))
    return f"id: {env['seq']}\nevent: {env['type']}\ndata: {data}\n\n".encode("utf-8")


@router.get("/events")
async def scope_events(request: Request, workspace_id: str, brand_id: str | None = None,
                       actor: Actor = Depends(current_actor)):
    uuid_param(workspace_id)
    if brand_id is not None:
        uuid_param(brand_id)
    lei = request.headers.get("last-event-id")
    if lei is not None and (not lei.isdigit() or len(lei) > 16):
        raise ApiError("invalid_request", "malformed Last-Event-ID")
    sid, start = await run_in_threadpool(_open, actor, workspace_id, brand_id, int(lei) if lei is not None else None)
    authorization = request.headers.get("authorization")
    heartbeat = limit("sse.heartbeat_interval_s")
    lifetime = limit("sse.stream_max_lifetime_s")
    poll = settings().sse_poll_interval_ms / 1000

    async def gen():
        cursor = start
        started = last_beat = time.monotonic()
        yield b": open\n\n"
        while True:
            if await request.is_disconnected():
                return
            rows, first = await run_in_threadpool(_fetch, actor.account_id, sid, cursor)
            if (rows and int(rows[0]["seq"]) != cursor + 1) or (not rows and first is not None and first > cursor + 1):
                # the retained window moved past this subscriber: reset (replay_expired), then close
                yield _reset_frame(sid, cursor, "replay_expired")
                return
            for r in rows:
                env = envelope(r)
                yield _frame(env)
                cursor = env["seq"]
            now = time.monotonic()
            if now - last_beat >= heartbeat:
                reason = await run_in_threadpool(_lapsed, authorization, workspace_id, brand_id)
                if reason is not None:
                    yield _reset_frame(sid, cursor, reason)
                    return
                yield b": heartbeat\n\n"
                last_beat = now
            if now - started >= lifetime:
                return
            if not rows:
                await asyncio.sleep(poll)

    headers = {"Cache-Control": "no-store", "X-Accel-Buffering": "no"}
    if lei is None:
        headers["Blueberry-Event-Seq"] = str(start)
    return StreamingResponse(gen(), media_type="text/event-stream", headers=headers)
