"""POST /sync/push, GET /sync/changes, POST /sync/reconcile (SPEC §4)."""
from fastapi import APIRouter, Depends, Query, Request

from .. import db, domain, idem
from ..config import limit
from ..deps import current_actor
from ..http import idempotency_key, json_response, page_limit, read_json, uuid_param, validate_request
from ..identity import Actor
from ..problems import utcnow

router = APIRouter()


@router.post("/sync/push")
async def sync_push(request: Request, actor: Actor = Depends(current_actor)):
    body = await read_json(request, limit("sync.push_max_bytes"))
    validate_request("syncPush", body)
    key = idempotency_key(request)
    from starlette.concurrency import run_in_threadpool
    return await run_in_threadpool(_push, actor, body, key)


def _push(actor: Actor, body: dict, key: str):
    # The request-level key covers the batch; every op is additionally deduplicated by its own key. The batch result
    # is stored after the ops ran (each op commits on its own), so a replay returns the identical response.
    replay = idem.claim(actor.account_id, "POST /sync/push", key, domain.sha256_of(body))
    if replay is not None:
        return idem._response(*replay)
    try:
        out = domain.push(actor, body)
    except BaseException:
        idem.release(actor.account_id, "POST /sync/push", key)
        raise
    with db.scoped(actor.account_id) as conn:
        idem.finish(conn, actor.account_id, "POST /sync/push", key, 200, out)
    return json_response(out)


@router.get("/sync/changes")
def sync_changes(workspace_id: str, brand_id: str | None = None, cursor: str | None = None,
                 limit: int | None = Query(None), actor: Actor = Depends(current_actor)):
    uuid_param(workspace_id)
    if brand_id is not None:
        uuid_param(brand_id)
    return json_response(domain.changes(actor, workspace_id, brand_id, cursor, page_limit(limit)))


@router.post("/sync/reconcile")
async def sync_reconcile(request: Request, actor: Actor = Depends(current_actor)):
    body = await read_json(request)
    validate_request("syncReconcile", body)
    from starlette.concurrency import run_in_threadpool
    return json_response(await run_in_threadpool(domain.reconcile, actor, body))
