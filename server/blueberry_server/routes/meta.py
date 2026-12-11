"""GET /capabilities: contract and schema versions, feature states, effective limits, storage origins."""
from fastapi import APIRouter

from ..config import limits, settings
from ..contract import schema_versions
from ..http import json_response


def agent_features() -> dict:
    # Phase 04: advertised only as far as implemented and admitted (agent/capabilities.py)
    from ..agent.capabilities import feature_states
    return feature_states()

router = APIRouter()

# Feature states (Capabilities.features). Phase 03 implements identity, sync, jobs, events and uploads; Agent,
# Instagram, billing and analytics are future phases and are advertised as not implemented.
FEATURES = {
    "registration": "enabled",
    "sync": "enabled",
    "events": "enabled",
    "jobs": "enabled",
    "uploads": "enabled",
    "account_export": "enabled",
    "account_deletion": "enabled",
    "team_roles": "disabled",
    "agent": "not_implemented",
    "memory": "not_implemented",
    "artifacts": "not_implemented",
    "instagram": "not_implemented",
    "insights": "not_implemented",
    "billing": "not_implemented",
}


def capabilities() -> dict:
    return {"api_version": "1.0.0", "min_client_contract": "1.0.0", "schemas": schema_versions(),
            "features": {**FEATURES, **agent_features()}, "limits": dict(limits()),
            "storage_origins": [settings().s3_public_origin.rstrip("/")], "registration": "invite_only"}


@router.get("/capabilities")
def get_capabilities():
    return json_response(capabilities())
