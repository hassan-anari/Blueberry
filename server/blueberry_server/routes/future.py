"""Future-phase operations (Phase 04 Agent/Chat/Memory/Artifacts). They exist in the frozen contract but are not
implemented in Phase 03: after authentication they answer 503 capability_unavailable and never a fabricated success.
/capabilities advertises them as not_implemented."""
from fastapi import APIRouter, Depends

from ..deps import current_actor
from ..identity import Actor
from ..problems import ApiError

router = APIRouter()

FUTURE_OPERATIONS = [
    ("GET", "/agent/capabilities", "getAgentCapabilities"),
    ("GET", "/conversations", "listConversations"),
    ("POST", "/conversations", "createConversation"),
    ("GET", "/conversations/{conversation_id}", "getConversation"),
    ("PATCH", "/conversations/{conversation_id}", "patchConversation"),
    ("DELETE", "/conversations/{conversation_id}", "deleteConversation"),
    ("GET", "/conversations/{conversation_id}/messages", "listMessages"),
    ("POST", "/conversations/{conversation_id}/messages", "sendMessage"),
    ("POST", "/conversations/{conversation_id}/messages/{message_id}/edit", "editMessage"),
    ("POST", "/conversations/{conversation_id}/messages/{message_id}/regenerate", "regenerateMessage"),
    ("GET", "/agent/runs/{run_id}", "getRun"),
    ("GET", "/agent/runs/{run_id}/events", "runEvents"),
    ("POST", "/agent/runs/{run_id}/cancel", "cancelRun"),
    ("POST", "/agent/runs/{run_id}/retry", "retryRun"),
    ("GET", "/agent/proposals/{proposal_id}", "getProposal"),
    ("POST", "/agent/proposals/{proposal_id}/decision", "decideProposal"),
    ("GET", "/brands/{brand_id}/memories", "listMemories"),
    ("POST", "/brands/{brand_id}/memories", "createMemory"),
    ("PATCH", "/brands/{brand_id}/memories/{memory_id}", "patchMemory"),
    ("DELETE", "/brands/{brand_id}/memories/{memory_id}", "deleteMemory"),
    ("GET", "/artifacts/{artifact_id}", "getArtifact"),
    ("POST", "/artifacts/{artifact_id}/download-intents", "createArtifactDownloadIntent"),
]


def _unavailable(actor: Actor = Depends(current_actor)):
    raise ApiError("capability_unavailable", "not implemented in this phase (Phase 04)")


for _method, _path, _op in FUTURE_OPERATIONS:
    router.add_api_route(_path, _unavailable, methods=[_method], name=_op, include_in_schema=False)
