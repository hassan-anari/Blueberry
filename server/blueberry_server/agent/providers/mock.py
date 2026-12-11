"""Deterministic MockProvider (mandatory for CI and acceptance; no network, no credentials).

Reused idea from the Phase 01C ScriptedMockProvider (PR #3), rebuilt as a streaming adapter. Behaviour is a pure
function of the request, so the same input always yields the same events, also across worker processes. Synthetic
test directives are lines in the latest user message starting with `#mock:`; without directives the mock answers a
deterministic Markdown reply that echoes facts of the request it actually received (approved memory ids, history
length, attachments), which lets tests prove what the context builder sent. Mock output is never evidence of model
quality.

Directives (comma-free, one per line):
  #mock:text=<markdown>               reply text (\\n escapes allowed)
  #mock:chars=<n>                     reply of n code points (mixed Persian/Latin, multi-byte)
  #mock:chunk=<n>                     code points per delta (default 7)
  #mock:slow_ms=<n>                   sleep per delta (cancellation and restart tests)
  #mock:error=<class>[@<model>]       fail before any output (optionally only for one model id)
  #mock:error_after=<n>:<class>       fail after n code points of visible output
  #mock:retry_after=<s>               retry_after_s carried by the error
  #mock:tool=<name> <json>            request one tool call (repeatable); invalid JSON is passed through raw
  #mock:usage=measured|estimated|unknown|priced   usage reporting mode (default measured, cost zero)
  #mock:hang                          produce nothing until cancelled or the deadline
"""
from __future__ import annotations

import hashlib
import json
import re
import time
from typing import Callable, Iterator

from ..text import estimate_tokens
from .base import (Finish, ModelRequest, ProviderError, StreamEvent, TextDelta, ToolCallRequest, UsageReport)

DIRECTIVE = re.compile(r"^#mock:([a-z_]+)(?:=(.*))?$")
FILLER = "بلوبری تولید محتوا Blueberry ‌ریل‌ها 🎬 "


def directives(req: ModelRequest) -> list[tuple[str, str]]:
    user = next((m for m in reversed(req.messages) if m.role == "user"), None)
    out = []
    for line in (user.content if user else "").splitlines():
        m = DIRECTIVE.match(line.strip())
        if m:
            out.append((m.group(1), m.group(2) or ""))
    return out


class MockProvider:
    def __init__(self, provider_id: str, model: str):
        self.provider_id, self.model = provider_id, model

    def stream(self, req: ModelRequest, cancelled: Callable[[], bool]) -> Iterator[StreamEvent]:
        d = directives(req)
        opts: dict[str, str] = {}
        tools: list[str] = []
        for k, v in d:
            if k == "tool":
                tools.append(v)
            else:
                opts[k] = v
        err = opts.get("error")
        if err:
            cls, _, only = err.partition("@")
            if not only or only == self.model:
                raise ProviderError(cls, retryable=cls in ("rate_limited", "timeout", "unavailable"),
                                    retry_after_s=int(opts["retry_after"]) if "retry_after" in opts else None)
        if "hang" in opts:
            while not cancelled():
                time.sleep(0.02)
            yield Finish("cancelled")
            return
        has_tool_results = any(m.role == "tool" for m in req.messages)
        if tools and not has_tool_results:
            for i, t in enumerate(tools):
                name, _, raw = t.partition(" ")
                try:
                    args = json.loads(raw) if raw else {}
                except json.JSONDecodeError:
                    args = raw
                yield ToolCallRequest(id=f"call_{i}", name=name, arguments=args)
            yield self._usage(req, "", opts)
            yield Finish("tool_calls")
            return
        text = self._text(req, opts, has_tool_results)
        chunk = max(1, int(opts.get("chunk", 7)))
        slow = int(opts.get("slow_ms", 0)) / 1000
        fail_after = None
        if "error_after" in opts:
            n, _, cls = opts["error_after"].partition(":")
            fail_after = (int(n), cls or "unavailable")
        sent = 0
        for i in range(0, len(text), chunk):
            if cancelled():
                yield Finish("cancelled")
                return
            if fail_after and sent >= fail_after[0]:
                raise ProviderError(fail_after[1], retryable=True, effect="partial_output")
            piece = text[i:i + chunk]
            sent += len(piece)
            yield TextDelta(piece)
            if slow:
                time.sleep(slow)
        if fail_after and sent >= fail_after[0]:
            raise ProviderError(fail_after[1], retryable=True, effect="partial_output")
        yield self._usage(req, text, opts)
        yield Finish("stop")

    def _text(self, req: ModelRequest, opts: dict, after_tools: bool) -> str:
        if "text" in opts:
            return opts["text"].replace("\\n", "\n")
        if "chars" in opts:
            n = int(opts["chars"])
            return (FILLER * (n // len(FILLER) + 1))[:n]
        system = "\n".join(m.content for m in req.messages if m.role == "system")
        facts = sorted(set(re.findall(r"\[fact:([0-9a-f-]{36})\]", system)))
        history = sum(1 for m in req.messages if m.role in ("user", "assistant"))
        tool_lines = [m.content[:200] for m in req.messages if m.role == "tool"]
        digest = hashlib.sha256(json.dumps([m.content for m in req.messages], ensure_ascii=False).encode()).hexdigest()
        lines = ["**پاسخ آزمایشی (mock)**", "", f"- model: `{self.model}`", f"- history_messages: {history}",
                 f"- approved_facts: {', '.join(facts) if facts else 'none'}", f"- images: {len(req.images)}",
                 f"- request_digest: `{digest[:16]}`"]
        if after_tools:
            lines.append(f"- tool_results: {len(tool_lines)}")
        lines += ["", "| ستون | مقدار |", "|---|---|", "| زبان | فارسی |", ""]
        return "\n".join(lines)

    def _usage(self, req: ModelRequest, text: str, opts: dict) -> UsageReport:
        mode = opts.get("usage", "measured")
        tin = estimate_tokens("".join(m.content for m in req.messages))
        tout = estimate_tokens(text) if text else 8
        if mode == "unknown":
            return UsageReport(None, None, False, None, "unknown", upstream_provider="mock")
        if mode == "estimated":
            return UsageReport(tin, tout, False, 0, "estimated", upstream_provider="mock")
        if mode == "priced":
            return UsageReport(tin, tout, True, 1500, "measured", upstream_provider="mock")
        return UsageReport(tin, tout, True, 0, "zero", upstream_provider="mock")
