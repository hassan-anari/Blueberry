"""Provider-independent adapter contract (BB-AGT-001, BB-AGT-004).

Domain code depends only on these types. Each vendor adapter maps them to its
own wire format (chat completions, messages, generateContent, ...).
"""
from __future__ import annotations

from dataclasses import dataclass, field
from enum import Enum
from typing import Any, Optional, Protocol


class Capability(str, Enum):
    TEXT = "text"
    JSON_SCHEMA = "json_schema"      # constrained/structured output
    TOOLS = "tools"                  # native function calling
    VISION = "vision"                # image input
    LONG_CONTEXT = "long_context"    # >=128k tokens


@dataclass
class ImageInput:
    ref: str              # asset id; bytes are attached only after explicit user consent
    media_type: str
    data_b64: Optional[str] = None
    consent_id: Optional[str] = None


@dataclass
class ModelRequest:
    task: str                         # logical task name used for routing and mock scripting
    system: str
    user: str
    json_schema: Optional[dict] = None
    tools: list[dict] = field(default_factory=list)
    images: list[ImageInput] = field(default_factory=list)
    max_output_tokens: int = 2000
    temperature: float = 0.4
    workspace_id: str = ""
    idempotency_key: Optional[str] = None


@dataclass
class ToolCall:
    name: str
    arguments: dict[str, Any]


@dataclass
class Usage:
    input_tokens: int
    output_tokens: int
    cached_input_tokens: int = 0
    measured: bool = False   # True only when the provider reported real counts


@dataclass
class ModelResponse:
    provider: str
    model: str
    text: str
    tool_calls: list[ToolCall]
    usage: Usage
    latency_ms: float
    is_mock: bool


class ProviderError(RuntimeError):
    def __init__(self, msg: str, retryable: bool = False, kind: str = "error"):
        super().__init__(msg)
        self.retryable = retryable
        self.kind = kind  # timeout | rate_limit | auth | refused | invalid_request | error


class ProviderAdapter(Protocol):
    name: str
    model: str
    capabilities: frozenset[Capability]
    price_in_per_mtok: float
    price_out_per_mtok: float

    def complete(self, req: ModelRequest) -> ModelResponse: ...
