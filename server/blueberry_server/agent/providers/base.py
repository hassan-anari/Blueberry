"""Provider-independent model interface (reused and extended from the Phase 01C prototype, PR #3 @ 520adf1,
spikes/intelligence/blueberry_intel/providers/base.py: Capability, ModelRequest/Response, ProviderError).

Changes for the product: requests carry a data class and consent facts for admission; providers stream normalised
events (text deltas, tool calls, usage, finish) instead of returning one response; usage distinguishes measured from
estimated and unknown cost from zero; errors are classified into the contract's ProviderErrorClass and never carry an
upstream payload."""
from __future__ import annotations

import enum
from dataclasses import dataclass, field
from typing import Any, Callable, Iterator, Protocol


class Capability(str, enum.Enum):
    TEXT = "text"
    JSON_SCHEMA = "json_schema"
    TOOLS = "tools"
    VISION = "vision"
    LONG_CONTEXT = "long_context"
    STREAMING = "streaming"


@dataclass
class ImageInput:
    object_id: str
    mime: str
    data: bytes
    sha256: str
    consent_id: str


@dataclass
class ModelMessage:
    role: str                 # system | user | assistant | tool
    content: str
    tool_call_id: str | None = None
    tool_calls: list[dict] | None = None   # assistant turn that requested tools: [{"id","name","arguments"}]


@dataclass
class ModelRequest:
    task: str                                   # chat | title | summary | plan | tool_workflow | vision
    messages: list[ModelMessage]
    tools: list[dict] = field(default_factory=list)    # JSON-schema tool definitions offered to the model
    json_schema: dict | None = None
    images: list[ImageInput] = field(default_factory=list)
    max_output_tokens: int = 2048
    temperature: float = 0.4
    data_class: str = "user_content"            # user_content | synthetic
    idempotency_key: str | None = None


@dataclass
class TextDelta:
    text: str


@dataclass
class ToolCallRequest:
    id: str
    name: str
    arguments: Any          # dict, or the raw string when the model produced invalid JSON


@dataclass
class UsageReport:
    input_tokens: int | None
    output_tokens: int | None
    measured: bool
    cost_micro_usd: int | None     # None = unknown, never assumed zero
    cost_state: str                # zero | measured | estimated | unknown
    upstream_provider: str | None = None


@dataclass
class Finish:
    reason: str             # stop | length | tool_calls | cancelled | content_filter


StreamEvent = TextDelta | ToolCallRequest | UsageReport | Finish

ERROR_CLASSES = ("rate_limited", "quota", "timeout", "unavailable", "content_policy", "invalid_output",
                 "context_too_large", "unknown")


class ProviderError(Exception):
    """Sanitised provider failure. `cls` is a ProviderErrorClass; `effect` says whether anything visible may have
    been produced (none | partial_output | unknown)."""

    def __init__(self, cls: str, *, retryable: bool = False, retry_after_s: int | None = None, effect: str = "none",
                 note: str = ""):
        assert cls in ERROR_CLASSES, cls
        super().__init__(f"{cls}: {note}"[:200])
        self.cls, self.retryable, self.retry_after_s, self.effect = cls, retryable, retry_after_s, effect

    def envelope(self) -> dict:
        return {"class": self.cls, "retryable": self.retryable, "retry_after_s": self.retry_after_s,
                "effect": self.effect}


class Adapter(Protocol):
    provider_id: str
    model: str

    def stream(self, req: ModelRequest, cancelled: Callable[[], bool]) -> Iterator[StreamEvent]: ...
