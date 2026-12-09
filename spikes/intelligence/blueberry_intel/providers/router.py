"""Capability- and budget-aware model routing with ordered fallback (BB-AGT-004/014)."""
from __future__ import annotations

from dataclasses import dataclass, field
from typing import Optional

from .base import Capability, ModelRequest, ModelResponse, ProviderAdapter, ProviderError


class BudgetExceeded(RuntimeError):
    pass


@dataclass
class RouteRule:
    task_prefix: str
    required: frozenset[Capability]
    preferred: list[str]  # adapter names in preference order


@dataclass
class WorkspaceBudget:
    limit_usd: float
    spent_usd: float = 0.0


class ModelRouter:
    def __init__(self, adapters: list[ProviderAdapter], rules: list[RouteRule],
                 default_required: frozenset[Capability] = frozenset({Capability.TEXT})):
        self.adapters = {a.name: a for a in adapters}
        self.rules = rules
        self.default_required = default_required
        self.budgets: dict[str, WorkspaceBudget] = {}
        self.ledger: list[dict] = []

    def set_budget(self, workspace_id: str, limit_usd: float) -> None:
        self.budgets[workspace_id] = WorkspaceBudget(limit_usd)

    def candidates(self, req: ModelRequest) -> list[ProviderAdapter]:
        rule = next((r for r in self.rules if req.task.startswith(r.task_prefix)), None)
        required = set(rule.required if rule else self.default_required)
        if req.images:
            required.add(Capability.VISION)
        if req.json_schema:
            required.add(Capability.JSON_SCHEMA)
        order = rule.preferred if rule else list(self.adapters)
        out = [self.adapters[n] for n in order if n in self.adapters and required <= self.adapters[n].capabilities]
        if not out:
            raise ProviderError(f"no adapter satisfies {sorted(c.value for c in required)}", kind="invalid_request")
        return out

    @staticmethod
    def cost(a: ProviderAdapter, resp: ModelResponse) -> float:
        return (resp.usage.input_tokens * a.price_in_per_mtok + resp.usage.output_tokens * a.price_out_per_mtok) / 1e6

    def worst_case_cost(self, a: ProviderAdapter, req: ModelRequest) -> float:
        from ..persian import estimate_tokens
        return (estimate_tokens(req.system + req.user) * a.price_in_per_mtok
                + req.max_output_tokens * a.price_out_per_mtok) / 1e6

    def complete(self, req: ModelRequest) -> tuple[ModelResponse, float]:
        budget: Optional[WorkspaceBudget] = self.budgets.get(req.workspace_id)
        errors: list[str] = []
        for a in self.candidates(req):
            if budget and budget.spent_usd + self.worst_case_cost(a, req) > budget.limit_usd:
                errors.append(f"{a.name}: budget")
                continue
            try:
                resp = a.complete(req)
            except ProviderError as e:
                errors.append(f"{a.name}: {e.kind}")
                self.ledger.append({"task": req.task, "adapter": a.name, "outcome": e.kind})
                if e.retryable or e.kind in {"timeout", "rate_limit", "error"}:
                    continue  # fall through to next adapter
                raise
            c = self.cost(a, resp)
            if budget:
                budget.spent_usd += c
            self.ledger.append({"task": req.task, "adapter": a.name, "outcome": "ok", "cost_usd": c,
                                "measured": resp.usage.measured, "mock": resp.is_mock})
            return resp, c
        if errors and all(e.endswith("budget") for e in errors):
            raise BudgetExceeded("workspace AI budget exhausted; degrade to manual tools")
        raise ProviderError("all adapters failed: " + "; ".join(errors), kind="unavailable")
