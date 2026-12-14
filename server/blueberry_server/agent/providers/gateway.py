"""Provider gateway: ordered, admitted candidates for a route mode, adapters, runtime kill switch.

Reused from the Phase 01C ModelRouter (capability filter, ordered preference, budget pre-check) with the product
changes: admission is fail-closed (config.admit), the kill switch is a durable server-wide control re-read before
every call, and fallback to the next candidate is decided by the orchestrator, which allows it only before any
visible output or effect."""
from __future__ import annotations

from ... import db
from .base import ModelRequest
from .config import Candidate, admit, candidates
from .mock import MockProvider


def killed(conn) -> set[str]:
    return {r["target"] for r in db.all_(conn, "SELECT target FROM agent_provider_controls WHERE enabled = false")}


def is_killed(conn, c: Candidate) -> bool:
    k = killed(conn)
    return c.provider_id in k or c.route_key in k


def plan(conn, route_mode: str, req: ModelRequest) -> tuple[list[Candidate], dict[str, str]]:
    """Admitted candidates in configured order, and the redacted rejection reason of every other candidate."""
    k = killed(conn)
    ok, rejected = [], {}
    for c in candidates(route_mode):
        pricing = None
        if c.kind == "openrouter":
            reason = admit(c, req, killed=k, live_pricing={"prompt": "0", "completion": "0", "request": "0",
                                                          "image": "0", "web_search": "0",
                                                          "internal_reasoning": "0"})
            if reason is None:
                # static checks passed; now the live metadata must prove zero price for this exact model
                from .openrouter import live_pricing
                pricing = live_pricing(c.model)
                reason = admit(c, req, killed=k, live_pricing=pricing)
        else:
            reason = admit(c, req, killed=k)
        if reason is None:
            ok.append(c)
        else:
            rejected[c.route_key] = reason
    return ok, rejected


def adapter(c: Candidate):
    if c.kind == "mock":
        return MockProvider(c.provider_id, c.model)
    if c.kind == "openrouter":
        from .openrouter import OpenRouterAdapter
        return OpenRouterAdapter(c.model, float(c.spec.get("timeout_s", 90)))
    raise ValueError(c.kind)
