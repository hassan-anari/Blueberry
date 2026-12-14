"""GET /agent/capabilities and the Agent rows of GET /capabilities.features: only what is implemented and admitted is
advertised. `enabled` requires at least one admitted model for a plain text request under the active provider profile;
otherwise `blocked` (e.g. the OpenRouter profile while no candidate passed admission, G10 open)."""
from __future__ import annotations

from . import artifacts, attachments, local_actions, quota
from .core import tx
from .providers import gateway
from .providers.base import ModelMessage, ModelRequest

BLOCK_KINDS = ["markdown", "image_ref", "file_ref", "citation", "tool_status", "artifact_ref", "proposal_ref", "error",
               "local_action"]


def state(conn) -> str:
    req = ModelRequest(task="chat", messages=[ModelMessage("user", "capability probe")], max_output_tokens=256)
    ok, _ = gateway.plan(conn, "auto", req)
    return "enabled" if ok else "blocked"


def agent_capabilities(actor) -> dict:
    with tx(actor.account_id) as conn:
        st = state(conn)
        quotas = quota.states(conn, actor.account_id)
    return {"state": st, "modes": ["auto", "answer_only", "plan"], "block_kinds": BLOCK_KINDS,
            "artifact_kinds": list(artifacts.SUPPORTED_KINDS), "attachment_mimes": attachments.advertised_mimes(),
            "quotas": quotas, "paid_fallback": False, "local_ops": sorted(local_actions.LOCAL_OPS)}


def feature_states() -> dict:
    from .. import db
    try:
        with db.system() as conn:
            st = state(conn)
    except Exception:  # noqa: BLE001 - never advertise what cannot be verified
        st = "blocked"
    return {"agent": st, "memory": "enabled", "artifacts": "enabled"}
