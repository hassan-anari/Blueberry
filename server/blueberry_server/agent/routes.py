"""Phase 04 Agent operations of contracts/v1 OpenAPI (22 operations, previously 503 placeholders).

Bodies are validated with the strict writer schemas (validate_request) before any effect; path ids must be canonical
UUIDs; effectful POST/DELETE require Idempotency-Key; mutations of existing resources require If-Match."""
import asyncio
import json
import time

from fastapi import APIRouter, Depends, Query, Request
from fastapi.responses import StreamingResponse
from starlette.concurrency import run_in_threadpool

from .. import db
from ..config import limit, settings
from ..deps import current_actor, json_body
from ..http import empty, etag, idempotency_key, if_match, json_response, page_limit, uuid_param, validate_request
from ..identity import Actor, authenticate
from ..problems import ApiError, ts, utcnow
from . import artifacts, capabilities, local_actions, memory, proposals, runs, store
from .core import tx

router = APIRouter()


@router.get("/agent/capabilities")
def get_agent_capabilities(actor: Actor = Depends(current_actor)):
    return json_response(capabilities.agent_capabilities(actor))


# ------------------------------------------------------------------ conversations
@router.get("/conversations")
def list_conversations(brand_id: str, q: str | None = None, archived: bool | None = None, cursor: str | None = None,
                       limit_: int | None = Query(None, alias="limit"), actor: Actor = Depends(current_actor)):
    uuid_param(brand_id)
    if q is not None and len(q) > 200:
        raise ApiError("invalid_request", "q too long")
    return json_response(store.list_conversations(actor, brand_id, q, archived, cursor, page_limit(limit_)))


@router.post("/conversations")
def create_conversation(request: Request, actor: Actor = Depends(current_actor), body=Depends(json_body)):
    validate_request("createConversation", body)
    return store.create_conversation(actor, body, idempotency_key(request))


@router.get("/conversations/{conversation_id}")
def get_conversation(conversation_id: str, actor: Actor = Depends(current_actor)):
    body, headers = store.get_conversation(actor, uuid_param(conversation_id))
    return json_response(body, headers=headers)


@router.patch("/conversations/{conversation_id}")
def patch_conversation(conversation_id: str, request: Request, actor: Actor = Depends(current_actor),
                       body=Depends(json_body)):
    uuid_param(conversation_id)
    validate_request("patchConversation", body)
    out, headers = store.patch_conversation(actor, conversation_id, body, if_match(request))
    return json_response(out, headers=headers)


@router.delete("/conversations/{conversation_id}")
def delete_conversation(conversation_id: str, request: Request, actor: Actor = Depends(current_actor)):
    uuid_param(conversation_id)
    return store.delete_conversation(actor, conversation_id, if_match(request), idempotency_key(request))


@router.get("/conversations/{conversation_id}/messages")
def list_messages(conversation_id: str, branch_id: str | None = None, cursor: str | None = None,
                  limit_: int | None = Query(None, alias="limit"), actor: Actor = Depends(current_actor)):
    uuid_param(conversation_id)
    if branch_id:
        uuid_param(branch_id)
    return json_response(store.list_messages(actor, conversation_id, branch_id, cursor, page_limit(limit_)))


@router.post("/conversations/{conversation_id}/messages")
def send_message(conversation_id: str, request: Request, actor: Actor = Depends(current_actor), body=Depends(json_body)):
    uuid_param(conversation_id)
    validate_request("sendMessage", body)
    return store.send_message(actor, conversation_id, body, idempotency_key(request))


@router.post("/conversations/{conversation_id}/messages/{message_id}/edit")
def edit_message(conversation_id: str, message_id: str, request: Request, actor: Actor = Depends(current_actor),
                 body=Depends(json_body)):
    uuid_param(conversation_id), uuid_param(message_id)
    validate_request("editMessage", body)
    return store.edit_message(actor, conversation_id, message_id, body, idempotency_key(request))


@router.post("/conversations/{conversation_id}/messages/{message_id}/regenerate")
def regenerate_message(conversation_id: str, message_id: str, request: Request, actor: Actor = Depends(current_actor),
                       body=Depends(json_body)):
    uuid_param(conversation_id), uuid_param(message_id)
    validate_request("regenerateMessage", body)
    return store.regenerate_message(actor, conversation_id, message_id, body, idempotency_key(request))


# ------------------------------------------------------------------ runs
@router.get("/agent/runs/{run_id}")
def get_run(run_id: str, actor: Actor = Depends(current_actor)):
    return json_response(runs.get(actor, uuid_param(run_id)))


@router.post("/agent/runs/{run_id}/cancel")
def cancel_run(run_id: str, request: Request, actor: Actor = Depends(current_actor)):
    return runs.cancel(actor, uuid_param(run_id), idempotency_key(request))


@router.post("/agent/runs/{run_id}/retry")
def retry_run(run_id: str, request: Request, actor: Actor = Depends(current_actor)):
    return runs.retry(actor, uuid_param(run_id), idempotency_key(request))


def _open_run_stream(actor: Actor, run_id: str, last_event_id: int | None) -> tuple[int, int]:
    with tx(actor.account_id) as conn:
        row = runs.load(conn, actor, run_id)
        first = db.one(conn, "SELECT min(seq) AS s FROM agent_run_events WHERE run_id=:r", r=run_id)["s"]
    last = int(row["last_event_seq"])
    first = int(first) if first is not None else last + 1
    if last_event_id is not None:
        if last_event_id > last or last_event_id + 1 < first:
            raise ApiError("snapshot_required")
        return last_event_id, last
    return last, last


def _fetch(account_id: str, run_id: str, after: int, n: int = 200):
    # state first: a terminal state read here implies its terminal event is visible to the next statement
    with tx(account_id) as conn:
        st = db.one(conn, "SELECT state FROM agent_runs WHERE id=:r", r=run_id)
        rows = db.all_(conn, "SELECT * FROM agent_run_events WHERE run_id=:r AND seq > :a ORDER BY seq LIMIT :n",
                       r=run_id, a=after, n=n)
    return rows, (st["state"] if st else None), n


def _lapsed(authorization: str, run_id: str) -> str | None:
    try:
        actor = authenticate(authorization)
    except ApiError as e:
        return "logout" if e.code == "session_revoked" else "permission_changed"
    try:
        with tx(actor.account_id) as conn:
            runs.load(conn, actor, run_id)
        return None
    except ApiError:
        return "permission_changed"


def _frame(env: dict) -> bytes:
    data = json.dumps(env, ensure_ascii=False, separators=(",", ":"))
    return f"id: {env['seq']}\nevent: {env['type']}\ndata: {data}\n\n".encode("utf-8")


def _env(run_id: str, r) -> dict:
    env = {"schema_version": 1, "stream": f"run:{run_id}", "seq": int(r["seq"]), "type": r["type"],
           "created_at": ts(r["created_at"]), "data": r["data"]}
    if r["must_understand"]:
        env["must_understand"] = True
    return env


@router.get("/agent/runs/{run_id}/events")
async def run_events(run_id: str, request: Request, actor: Actor = Depends(current_actor)):
    """run:<id> over SSE: authenticated, owner-only, replay from Last-Event-ID inside the retained window (else 409
    snapshot_required -> GET run + resubscribe), authorisation rechecked at every heartbeat. The stream ends after
    the terminal event has been delivered. Disconnecting never cancels the run."""
    uuid_param(run_id)
    lei = request.headers.get("last-event-id")
    if lei is not None and (not lei.isdigit() or len(lei) > 16):
        raise ApiError("invalid_request", "malformed Last-Event-ID")
    start, watermark = await run_in_threadpool(_open_run_stream, actor, run_id, int(lei) if lei is not None else None)
    authorization = request.headers.get("authorization")
    heartbeat = limit("sse.heartbeat_interval_s")
    lifetime = limit("sse.stream_max_lifetime_s")
    poll = settings().sse_poll_interval_ms / 1000

    async def gen():
        cursor = start
        began = last_beat = time.monotonic()
        yield b": open\n\n"
        while True:
            if await request.is_disconnected():
                return
            rows, state, n = await run_in_threadpool(_fetch, actor.account_id, run_id, cursor)
            if state is None:
                yield _frame({"schema_version": 1, "stream": f"run:{run_id}", "seq": cursor + 1, "type": "stream.reset",
                              "created_at": ts(utcnow()), "data": {"reason": "permission_changed",
                                                                   "snapshot_seq": cursor}})
                return
            for r in rows:
                if int(r["seq"]) != cursor + 1:
                    yield _frame({"schema_version": 1, "stream": f"run:{run_id}", "seq": cursor + 1,
                                  "type": "stream.reset", "created_at": ts(utcnow()),
                                  "data": {"reason": "replay_expired", "snapshot_seq": cursor}})
                    return
                env = _env(run_id, r)
                yield _frame(env)
                cursor = env["seq"]
            if state in ("completed", "failed", "cancelled", "unknown") and len(rows) < n:
                return                     # everything up to the terminal event has been delivered
            now = time.monotonic()
            if now - last_beat >= heartbeat:
                reason = await run_in_threadpool(_lapsed, authorization, run_id)
                if reason is not None:
                    yield _frame({"schema_version": 1, "stream": f"run:{run_id}", "seq": cursor + 1,
                                  "type": "stream.reset", "created_at": ts(utcnow()),
                                  "data": {"reason": reason, "snapshot_seq": cursor}})
                    return
                yield b": heartbeat\n\n"
                last_beat = now
            if now - began >= lifetime:
                return
            if not rows:
                await asyncio.sleep(poll)

    headers = {"Cache-Control": "no-store", "X-Accel-Buffering": "no"}
    if lei is None:
        headers["Blueberry-Event-Seq"] = str(watermark)
    return StreamingResponse(gen(), media_type="text/event-stream", headers=headers)


# ------------------------------------------------------------------ proposals
@router.get("/agent/proposals/{proposal_id}")
def get_proposal(proposal_id: str, actor: Actor = Depends(current_actor)):
    return json_response(proposals.get(actor, uuid_param(proposal_id)))


@router.post("/agent/proposals/{proposal_id}/decision")
def decide_proposal(proposal_id: str, request: Request, actor: Actor = Depends(current_actor), body=Depends(json_body)):
    uuid_param(proposal_id)
    validate_request("decideProposal", body)
    return proposals.decide(actor, proposal_id, body, idempotency_key(request))


@router.post("/agent/proposals/{proposal_id}/revert")
def revert_proposal(proposal_id: str, request: Request, actor: Actor = Depends(current_actor)):
    uuid_param(proposal_id)
    return proposals.revert_route(actor, proposal_id, idempotency_key(request))


# ------------------------------------------------------------------ local actions (Agent 1.1.0 candidate, PH04-AB-M1)
@router.get("/agent/local-actions/{action_id}")
def get_local_action(action_id: str, actor: Actor = Depends(current_actor)):
    return json_response(local_actions.get(actor, uuid_param(action_id)))


@router.post("/agent/local-actions/{action_id}/ack")
def ack_local_action(action_id: str, request: Request, actor: Actor = Depends(current_actor), body=Depends(json_body)):
    uuid_param(action_id)
    validate_request("ackLocalAction", body)
    return local_actions.ack(actor, action_id, body, idempotency_key(request))


@router.post("/agent/local-actions/{action_id}/outcome")
def report_local_action_outcome(action_id: str, request: Request, actor: Actor = Depends(current_actor),
                                body=Depends(json_body)):
    uuid_param(action_id)
    validate_request("reportLocalActionOutcome", body)
    return local_actions.outcome(actor, action_id, body, idempotency_key(request))


# ------------------------------------------------------------------ memory
@router.get("/brands/{brand_id}/memories")
def list_memories(brand_id: str, status: str | None = None, cursor: str | None = None,
                  limit_: int | None = Query(None, alias="limit"), actor: Actor = Depends(current_actor)):
    uuid_param(brand_id)
    if status is not None and status not in ("proposed", "approved", "disabled", "deleted"):
        raise ApiError("invalid_request", "unknown status")
    return json_response(memory.list_facts(actor, brand_id, status, cursor, page_limit(limit_)))


@router.post("/brands/{brand_id}/memories")
def create_memory(brand_id: str, request: Request, actor: Actor = Depends(current_actor), body=Depends(json_body)):
    uuid_param(brand_id)
    validate_request("createMemory", body)
    return memory.create_fact(actor, brand_id, body, idempotency_key(request))


@router.patch("/brands/{brand_id}/memories/{memory_id}")
def patch_memory(brand_id: str, memory_id: str, request: Request, actor: Actor = Depends(current_actor),
                 body=Depends(json_body)):
    uuid_param(brand_id), uuid_param(memory_id)
    validate_request("patchMemory", body)
    out, headers = memory.patch_fact(actor, brand_id, memory_id, body, if_match(request))
    return json_response(out, headers=headers)


@router.delete("/brands/{brand_id}/memories/{memory_id}")
def delete_memory(brand_id: str, memory_id: str, request: Request, actor: Actor = Depends(current_actor)):
    uuid_param(brand_id), uuid_param(memory_id)
    memory.delete_fact(actor, brand_id, memory_id, if_match(request))
    return empty(204)


# ------------------------------------------------------------------ artifacts
@router.get("/artifacts/{artifact_id}")
def get_artifact(artifact_id: str, revision: int | None = None, actor: Actor = Depends(current_actor)):
    uuid_param(artifact_id)
    if revision is not None and revision < 1:
        raise ApiError("invalid_request", "revision out of range")
    return json_response(artifacts.get(actor, artifact_id, revision))


@router.post("/artifacts/{artifact_id}/download-intents")
def create_artifact_download_intent(artifact_id: str, actor: Actor = Depends(current_actor), body=Depends(json_body)):
    uuid_param(artifact_id)
    validate_request("createArtifactDownloadIntent", body)
    return json_response(artifacts.download_intent(actor, artifact_id, body["revision"]), status=201)


_ = etag
