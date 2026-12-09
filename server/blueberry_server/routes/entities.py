"""Entity heads and revisions (direct online access; same semantics as one sync op)."""
from fastapi import APIRouter, Depends, Query, Request

from .. import domain
from ..contract import ENTITY_KINDS
from ..deps import current_actor, json_body
from ..http import (IF_MATCH_RE, empty, etag, idempotency_key, if_match, json_response, page_limit, uuid_param,
                    validate_request)
from ..identity import Actor
from ..problems import ApiError

router = APIRouter()


def _kind(kind: str) -> str:
    if kind not in ENTITY_KINDS:
        raise ApiError("invalid_request", "unknown entity kind")
    return kind


@router.get("/workspaces/{workspace_id}/entities")
def list_entities(workspace_id: str, kind: str | None = None, brand_id: str | None = None,
                  include_deleted: bool = False, cursor: str | None = None, limit: int | None = Query(None),
                  actor: Actor = Depends(current_actor)):
    uuid_param(workspace_id)
    if kind is not None:
        _kind(kind)
    if brand_id is not None:
        uuid_param(brand_id)
    page, watermark = domain.list_entities(actor, workspace_id, kind, brand_id, include_deleted, cursor,
                                           page_limit(limit))
    return json_response(page, headers={"Blueberry-Sync-Seq": str(watermark)})


@router.get("/entities/{kind}/{entity_id}")
def get_entity(kind: str, entity_id: str, request: Request, actor: Actor = Depends(current_actor)):
    ent = domain.get_entity(actor, _kind(kind), uuid_param(entity_id))
    tag = etag(ent["rev"])
    inm = request.headers.get("if-none-match")
    if inm is not None and inm == tag:
        return empty(304, {"ETag": tag})
    return json_response(ent, headers={"ETag": tag})


@router.put("/entities/{kind}/{entity_id}")
def put_entity(kind: str, entity_id: str, request: Request, actor: Actor = Depends(current_actor),
               body=Depends(json_body)):
    _kind(kind)
    uuid_param(entity_id)
    validate_request("putEntity", body)
    inm = request.headers.get("if-none-match")
    if inm is not None and inm != "*" and not IF_MATCH_RE.match(inm):
        raise ApiError("invalid_request", "malformed If-None-Match")
    if inm is not None and inm != "*":
        raise ApiError("invalid_request", "If-None-Match on PUT must be *")
    return domain.put_entity(actor, kind, entity_id, body, if_match(request), inm, idempotency_key(request))


@router.delete("/entities/{kind}/{entity_id}")
def delete_entity(kind: str, entity_id: str, request: Request, actor: Actor = Depends(current_actor)):
    return domain.delete_entity(actor, _kind(kind), uuid_param(entity_id), if_match(request), idempotency_key(request))


@router.get("/entities/{kind}/{entity_id}/revisions")
def list_revisions(kind: str, entity_id: str, cursor: str | None = None, limit: int | None = Query(None),
                   actor: Actor = Depends(current_actor)):
    return json_response(domain.list_revisions(actor, _kind(kind), uuid_param(entity_id), cursor, page_limit(limit)))


@router.get("/entities/{kind}/{entity_id}/revisions/{rev}")
def get_revision(kind: str, entity_id: str, rev: int, actor: Actor = Depends(current_actor)):
    if rev < 1 or rev > 9007199254740991:
        raise ApiError("invalid_request", "rev out of range")
    return json_response(domain.get_revision(actor, _kind(kind), uuid_param(entity_id), rev))
