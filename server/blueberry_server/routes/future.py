"""Future-phase operations: they exist in the frozen contract but are not implemented yet; after authentication they
answer 503 capability_unavailable and never a fabricated success.

Phase 04 (PH04-K01) implemented all 22 Agent/Chat/Memory/Artifact operations that were listed here in Phase 03
(blueberry_server/agent/routes.py); they are kept as PHASE04_OPERATIONS for the coverage matrix and the acceptance
sweep, and FUTURE_OPERATIONS is now empty."""
from fastapi import APIRouter, Depends

from ..deps import current_actor
from ..identity import Actor
from ..problems import ApiError

router = APIRouter()

PHASE04_OPERATIONS = [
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
    # PH04-AB-M1, Agent contract 1.1.0 candidate (C2, CP-K6)
    ("POST", "/agent/proposals/{proposal_id}/revert", "revertProposal"),
    ("GET", "/agent/local-actions/{action_id}", "getLocalAction"),
    ("POST", "/agent/local-actions/{action_id}/ack", "ackLocalAction"),
    ("POST", "/agent/local-actions/{action_id}/outcome", "reportLocalActionOutcome"),
]


FUTURE_OPERATIONS: list[tuple[str, str, str]] = []


def _unavailable(actor: Actor = Depends(current_actor)):
    raise ApiError("capability_unavailable", "not implemented in this phase")


for _method, _path, _op in FUTURE_OPERATIONS:
    router.add_api_route(_path, _unavailable, methods=[_method], name=_op, include_in_schema=False)
