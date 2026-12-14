"""/auth/* and /me (SPEC §3)."""
from fastapi import APIRouter, Depends, Request

from .. import identity, idem
from ..deps import current_actor, json_body
from ..http import empty, idempotency_key, json_response, uuid_param, validate_request
from ..identity import Actor
from ..problems import ApiError
from ..security import hash_password, normalize_password

router = APIRouter()


@router.post("/auth/register")
def register(request: Request, body=Depends(json_body)):
    if isinstance(body, dict) and "invite_code" not in body:
        raise ApiError("invite_required")
    validate_request("register", body)
    key = idempotency_key(request)
    pw = normalize_password(body["password"])
    owner = identity.registration_scope_account(body["email"])
    request_doc = {k: v for k, v in body.items() if k != "password"}
    return idem.run(owner, "POST /auth/register", key, request_doc, identity.register_effect(body, hash_password(pw)))


@router.post("/auth/verify-email")
def verify_email(body=Depends(json_body)):
    validate_request("verifyEmail", body)
    identity.verify_email(body["token"])
    return empty(204)


@router.post("/auth/login")
def login(body=Depends(json_body)):
    validate_request("login", body)
    return json_response(identity.login(body))


@router.post("/auth/refresh")
def refresh(body=Depends(json_body)):
    validate_request("refresh", body)
    return json_response(identity.refresh(body))


@router.post("/auth/logout")
def logout(actor: Actor = Depends(current_actor)):
    identity.logout(actor)
    return empty(204)


@router.post("/auth/recovery/start")
def recovery_start(body=Depends(json_body)):
    validate_request("startRecovery", body)
    identity.recovery_start(body["email"])
    return empty(202)


@router.post("/auth/recovery/complete")
def recovery_complete(body=Depends(json_body)):
    validate_request("completeRecovery", body)
    identity.recovery_complete(body["token"], body["new_password"])
    return empty(204)


@router.post("/auth/password")
def change_password(actor: Actor = Depends(current_actor), body=Depends(json_body)):
    validate_request("changePassword", body)
    identity.change_password(actor, body)
    return empty(204)


@router.get("/auth/sessions")
def list_sessions(actor: Actor = Depends(current_actor)):
    return json_response(identity.list_sessions(actor))


@router.delete("/auth/sessions/{session_id}")
def revoke_session(session_id: str, actor: Actor = Depends(current_actor)):
    identity.revoke_session(actor, uuid_param(session_id))
    return empty(204)


@router.get("/me")
def get_me(actor: Actor = Depends(current_actor)):
    return json_response(identity.me(actor))
