"""Single orchestrator: model proposes tool calls -> validate -> authorize ->
approval gate -> execute -> validate output -> audit (ARCHITECTURE.md §5).
"""
from __future__ import annotations

import json
from dataclasses import dataclass, field
from typing import Any, Optional

from pydantic import ValidationError

from .context import UntrustedItem, assemble_context
from .models import Principal
from .providers.base import ModelRequest, ToolCall
from .providers.router import ModelRouter
from .store import (ApprovalGateway, AuditLog, AuthorizationError, ContentRepo, IsolationError,
                    MemoryStore, require_role)
from .tools.impl import OutputValidationError, ToolContext, build_registry
from .tools.registry import Sensitivity, ToolRegistry

MAX_TOOL_CALLS_PER_TURN = 6


@dataclass
class ToolOutcome:
    tool: str
    status: str  # ok | invalid_input | unauthorized | needs_approval | invalid_output | tool_error | rejected
    output: Optional[dict] = None
    error: Optional[str] = None
    approval_id: Optional[str] = None


@dataclass
class TurnResult:
    outcomes: list[ToolOutcome] = field(default_factory=list)
    usage: list[dict] = field(default_factory=list)
    provenance: list[str] = field(default_factory=list)


class Agent:
    def __init__(self, router: ModelRouter, memory: MemoryStore, content: ContentRepo,
                 audit: AuditLog, approvals: ApprovalGateway, registry: Optional[ToolRegistry] = None):
        self.router, self.memory, self.content = router, memory, content
        self.audit, self.approvals = audit, approvals
        self.registry = registry or build_registry()

    # -------------------------------------------------------------- direct tool execution
    def execute(self, p: Principal, brand_id: str, call: ToolCall, *, approval_id: Optional[str] = None,
                untrusted: Optional[list[UntrustedItem]] = None, ctx: Optional[ToolContext] = None) -> ToolOutcome:
        try:
            spec = self.registry.get(call.name)
        except KeyError:
            self.audit.append(p, "tool.rejected", {"tool": call.name, "reason": "unknown_tool"})
            return ToolOutcome(call.name, "rejected", error="unknown tool")
        # 1. validate input (no side effects yet)
        try:
            args = spec.input_model.model_validate(call.arguments)
        except ValidationError as e:
            self.audit.append(p, "tool.invalid_input", {"tool": call.name, "errors": len(e.errors())})
            return ToolOutcome(call.name, "invalid_input", error=e.errors()[0]["msg"])
        # 2. authorize: role + brand belongs to this workspace
        try:
            require_role(p, spec.min_role)
            self.memory.get_profile(p, brand_id)
        except (AuthorizationError, IsolationError) as e:
            self.audit.append(p, "tool.unauthorized", {"tool": call.name, "reason": str(e)})
            return ToolOutcome(call.name, "unauthorized", error=str(e))
        ctx = ctx or ToolContext(p, brand_id, self.memory, self.content, self.router, list(untrusted or []))
        # 3. approval gate for sensitive operations (bound to exact args digest, single use)
        if spec.sensitivity == Sensitivity.SENSITIVE or (spec.needs_approval and spec.needs_approval(ctx, args)):
            canonical = args.model_dump(mode="json")
            if not self.approvals.consume(p, approval_id, call.name, canonical):
                req = self.approvals.request(p, call.name, canonical, f"{call.name} for brand {brand_id}")
                return ToolOutcome(call.name, "needs_approval", approval_id=req.approval_id)
        # 4. execute
        try:
            out = spec.handler(ctx, args)
        except OutputValidationError as e:
            self.audit.append(p, "tool.invalid_output", {"tool": call.name, "error": str(e)[:200]})
            return ToolOutcome(call.name, "invalid_output", error=str(e))
        except (IsolationError, PermissionError) as e:
            self.audit.append(p, "tool.unauthorized", {"tool": call.name, "reason": str(e)})
            return ToolOutcome(call.name, "unauthorized", error=str(e))
        except Exception as e:  # provider outage, budget, bug -> no partial mutation claimed
            self.audit.append(p, "tool.error", {"tool": call.name, "error": type(e).__name__})
            return ToolOutcome(call.name, "tool_error", error=f"{type(e).__name__}: {e}")
        # 5. validate output type
        out = spec.output_model.model_validate(out.model_dump())
        self.audit.append(p, "tool.ok", {"tool": call.name, "provenance": sorted(set(ctx.provenance))[:50],
                                         "usage": ctx.usage[-3:]})
        return ToolOutcome(call.name, "ok", output=out.model_dump(mode="json"))

    # -------------------------------------------------------------- model-driven turn
    def turn(self, p: Principal, brand_id: str, user_request: str,
             untrusted: Optional[list[UntrustedItem]] = None) -> TurnResult:
        res = TurnResult()
        pack = assemble_context(p, brand_id, self.memory, self.content, user_request, untrusted)
        res.provenance = pack.provenance()
        req = ModelRequest(task="agent.route", system=pack.blocks[0].text, user=pack.render(),
                           tools=self.registry.schemas(), workspace_id=p.workspace_id)
        resp, cost = self.router.complete(req)
        res.usage.append({"task": "agent.route", "in": resp.usage.input_tokens, "out": resp.usage.output_tokens,
                          "mock": resp.is_mock, "cost_usd": cost})
        calls = resp.tool_calls[:MAX_TOOL_CALLS_PER_TURN]
        if len(resp.tool_calls) > MAX_TOOL_CALLS_PER_TURN:
            self.audit.append(p, "agent.truncated_calls", {"requested": len(resp.tool_calls)})
        ctx = ToolContext(p, brand_id, self.memory, self.content, self.router, list(untrusted or []))
        for c in calls:
            spec = self.registry._tools.get(c.name)
            if spec is not None and not spec.model_callable:
                self.audit.append(p, "tool.rejected", {"tool": c.name, "reason": "not_model_callable"})
                res.outcomes.append(ToolOutcome(c.name, "rejected", error="tool requires a direct user action"))
                continue
            # A model may not choose the brand or tenant; they come from the session.
            if any(k in c.arguments for k in ("tenant_id", "workspace_id", "brand_id")):
                self.audit.append(p, "tool.rejected", {"tool": c.name, "reason": "scope_override_attempt"})
                res.outcomes.append(ToolOutcome(c.name, "rejected", error="scope fields are not model-controllable"))
                continue
            res.outcomes.append(self.execute(p, brand_id, c, ctx=ctx))
        res.usage.extend(ctx.usage)
        return res
