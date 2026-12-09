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
from ..problems import ApiError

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


def _still_authorised(authorization: str, workspace_id: str, brand_id: str | None) -> bool:
    try:
        actor = authenticate(authorization)
        with db.scoped(actor.account_id) as conn:
            ws = authz.workspace(conn, actor, workspace_id)
            if brand_id:
                authz.brand_in_workspace(conn, actor, ws, brand_id)
        authz.check(actor, "read", ws["tenant_id"], brand_id, kind="scope_stream")
        return True
    except ApiError:
        return False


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
            if rows and int(rows[0]["seq"]) != cursor + 1:
                return        # the window moved past this subscriber: closing makes it reconnect and get 409
            for r in rows:
                env = envelope(r)
                yield _frame(env)
                cursor = env["seq"]
            now = time.monotonic()
            if now - last_beat >= heartbeat:
                if not await run_in_threadpool(_still_authorised, authorization, workspace_id, brand_id):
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
