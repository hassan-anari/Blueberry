"""Account export and deletion (SPEC §7)."""
from fastapi import APIRouter, Depends, Request

from .. import lifecycle
from ..deps import current_actor, json_body
from ..http import idempotency_key, json_response, uuid_param, validate_request
from ..identity import Actor

router = APIRouter()


@router.post("/account/export")
def export_account(request: Request, actor: Actor = Depends(current_actor)):
    return lifecycle.request_export(actor, idempotency_key(request))


@router.post("/account/export/{job_id}/download-intents")
def create_account_export_download_intent(job_id: str, actor: Actor = Depends(current_actor)):
    return json_response(lifecycle.export_download_intent(actor, uuid_param(job_id)), status=201)


@router.post("/account/deletion")
def request_account_deletion(request: Request, actor: Actor = Depends(current_actor), body=Depends(json_body)):
    validate_request("requestAccountDeletion", body)
    return lifecycle.request_deletion(actor, body["password"], idempotency_key(request))


@router.delete("/account/deletion/{deletion_id}")
def cancel_account_deletion(deletion_id: str, actor: Actor = Depends(current_actor)):
    return json_response(lifecycle.cancel_deletion(actor, uuid_param(deletion_id)))
