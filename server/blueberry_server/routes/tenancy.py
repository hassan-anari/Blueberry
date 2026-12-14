"""Tenants, memberships and workspace links."""
from fastapi import APIRouter, Depends, Query, Request

from .. import domain, jobs
from ..deps import current_actor, json_body
from ..http import idempotency_key, if_match, json_response, page_limit, uuid_param, validate_request
from ..identity import Actor

router = APIRouter()


@router.get("/tenants/{tenant_id}/members")
def list_members(tenant_id: str, cursor: str | None = None, limit: int | None = Query(None),
                 actor: Actor = Depends(current_actor)):
    return json_response(domain.list_members(actor, uuid_param(tenant_id), cursor, page_limit(limit)))


@router.get("/workspaces")
def list_workspaces(cursor: str | None = None, limit: int | None = Query(None), actor: Actor = Depends(current_actor)):
    return json_response(domain.list_workspaces(actor, cursor, page_limit(limit)))


@router.put("/workspaces/{workspace_id}/link")
def link_workspace(workspace_id: str, request: Request, actor: Actor = Depends(current_actor), body=Depends(json_body)):
    uuid_param(workspace_id)
    validate_request("linkWorkspace", body)
    return domain.link_workspace(actor, workspace_id, body, idempotency_key(request))


@router.delete("/workspaces/{workspace_id}")
def delete_workspace(workspace_id: str, request: Request, actor: Actor = Depends(current_actor)):
    uuid_param(workspace_id)
    return jobs.request_workspace_deletion(actor, workspace_id, if_match(request), idempotency_key(request))
