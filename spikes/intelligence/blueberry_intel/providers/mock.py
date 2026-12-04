"""Deterministic scripted provider for CI.

Responses are fixtures. They exercise contracts, validation and safety paths; they
are NOT evidence of model quality (see PERSIAN_EVALUATION_REPORT.md).
"""
from __future__ import annotations

import json
from collections import defaultdict, deque
from typing import Any, Callable, Union

from ..persian import estimate_tokens
from .base import Capability, ModelRequest, ModelResponse, ProviderError, ToolCall, Usage

Scripted = Union[str, dict, ProviderError, Callable[[ModelRequest], Any]]


class ScriptedMockProvider:
    def __init__(self, name: str = "mock", model: str = "mock-1",
                 capabilities: frozenset[Capability] = frozenset(Capability),
                 price_in_per_mtok: float = 0.0, price_out_per_mtok: float = 0.0):
        self.name, self.model, self.capabilities = name, model, capabilities
        self.price_in_per_mtok, self.price_out_per_mtok = price_in_per_mtok, price_out_per_mtok
        self._scripts: dict[str, deque] = defaultdict(deque)
        self.calls: list[ModelRequest] = []

    def script(self, task: str, *responses: Scripted) -> "ScriptedMockProvider":
        self._scripts[task].extend(responses)
        return self

    def complete(self, req: ModelRequest) -> ModelResponse:
        self.calls.append(req)
        q = self._scripts.get(req.task)
        if not q:
            raise ProviderError(f"mock has no scripted response for task {req.task!r}", kind="invalid_request")
        r = q.popleft()
        if callable(r) and not isinstance(r, ProviderError):
            r = r(req)
        if isinstance(r, ProviderError):
            raise r
        tool_calls: list[ToolCall] = []
        if isinstance(r, dict) and "__tool_calls__" in r:
            tool_calls = [ToolCall(c["name"], c["arguments"]) for c in r["__tool_calls__"]]
            text = ""
        else:
            text = r if isinstance(r, str) else json.dumps(r, ensure_ascii=False)
        usage = Usage(estimate_tokens(req.system + req.user), estimate_tokens(text or json.dumps(
            [c.arguments for c in tool_calls], ensure_ascii=False)), measured=False)
        return ModelResponse(self.name, self.model, text, tool_calls, usage, 0.0, True)
