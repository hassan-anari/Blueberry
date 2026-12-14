"""Private objects: upload intents, complete, get, delete, download intents (SPEC §7)."""
from fastapi import APIRouter, Depends, Request

from .. import objects
from ..deps import current_actor, json_body
from ..http import idempotency_key, json_response, uuid_param, validate_request
from ..identity import Actor
from ..problems import ApiError

router = APIRouter()


@router.post("/objects/upload-intents")
def create_upload_intent(request: Request, actor: Actor = Depends(current_actor), body=Depends(json_body)):
    if isinstance(body, dict) and "consent" not in body:
        raise ApiError("consent_required")
    validate_request("createUploadIntent", body)
    return objects.create_intent(actor, body, idempotency_key(request))


@router.post("/objects/{object_id}/complete")
def complete_upload(object_id: str, request: Request, actor: Actor = Depends(current_actor), body=Depends(json_body)):
    uuid_param(object_id)
    validate_request("completeUpload", body)
    return objects.complete(actor, object_id, body, idempotency_key(request))


@router.get("/objects/{object_id}")
def get_object(object_id: str, actor: Actor = Depends(current_actor)):
    return json_response(objects.get(actor, uuid_param(object_id)))


@router.delete("/objects/{object_id}")
def delete_object(object_id: str, request: Request, actor: Actor = Depends(current_actor)):
    return objects.delete(actor, uuid_param(object_id), idempotency_key(request))


@router.post("/objects/{object_id}/download-intents")
def create_download_intent(object_id: str, actor: Actor = Depends(current_actor)):
    return json_response(objects.download_intent(actor, uuid_param(object_id)), status=201)
