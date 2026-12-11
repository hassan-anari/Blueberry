"""OpenRouter development adapter (OPENROUTER_EVALUATION.md "Adapter and no-spend guard").

Backend-only: POST {base}/chat/completions with `stream: true`, normalised into Blueberry stream events. The request
always pins one exact `:free` model id (no `openrouter/auto`, no `models` fallback list), disables provider
fallbacks, requires every sent parameter (`provider.require_parameters`), caps every price dimension at zero
(`provider.max_price`), sends no plugins/web search/transforms and asks for usage accounting. Live model metadata
(`GET /models`) is read before dispatch and every price dimension must be exactly zero (fail closed).

No call is made unless the admission in config.admit passed (live provider explicitly allowed, key configured,
model admitted or synthetic-eval admitted). This task makes no authenticated live call; tests drive this adapter
against a local fake HTTP server only. The key is sent only to the configured base URL host and never logged."""
from __future__ import annotations

import json
import time
import urllib.parse
from typing import Callable, Iterator

import httpx

from ..settings import agent_settings
from .base import (Finish, ModelRequest, ProviderError, StreamEvent, TextDelta, ToolCallRequest, UsageReport)

PRICE_MAP = {"prompt": "prompt", "completion": "completion", "request": "request", "image": "image",
             "web_search": "web_search", "internal_reasoning": "internal_reasoning"}
MAX_LINE_BYTES = 256 * 1024
MAX_TOOL_ARG_BYTES = 64 * 1024


def _client(timeout_s: float) -> httpx.Client:
    s = agent_settings()
    host = urllib.parse.urlsplit(s.openrouter_base_url).hostname
    return httpx.Client(base_url=s.openrouter_base_url, timeout=httpx.Timeout(timeout_s, connect=10.0),
                        follow_redirects=False, headers={"X-Title": "Blueberry development evaluation"},
                        trust_env=False, event_hooks={"request": [_only_host(host)]})


def _only_host(host):
    def hook(request: httpx.Request):
        if request.url.host != host:
            raise ProviderError("unavailable", note="egress host not allowed")
    return hook


def _auth() -> dict:
    key = agent_settings().openrouter_api_key
    if key is None:
        raise ProviderError("unavailable", note="no key configured")
    return {"Authorization": f"Bearer {key.get_secret_value()}"}


def live_pricing(model: str, timeout_s: float = 15.0) -> dict | None:
    """Pricing of one exact model from live metadata, mapped to Blueberry dimensions; None when not listed/unknown."""
    try:
        with _client(timeout_s) as c:
            r = c.get("/models", headers=_auth())
    except httpx.HTTPError:
        return None
    if r.status_code != 200:
        return None
    try:
        data = r.json().get("data", [])
    except ValueError:
        return None
    m = next((x for x in data if x.get("id") == model), None)
    if not m or not isinstance(m.get("pricing"), dict):
        return None
    p = m["pricing"]
    out = {dim: p.get(src) for dim, src in PRICE_MAP.items()}
    # dimensions the listing omits are unknown (None) -> admission fails closed; extra priced dimensions are kept
    for k, v in p.items():
        if k not in out:
            out[k] = v
    return out


def request_body(model: str, req: ModelRequest) -> dict:
    msgs = []
    for m in req.messages:
        if m.role == "tool":
            msgs.append({"role": "tool", "tool_call_id": m.tool_call_id, "content": m.content})
        elif m.role == "assistant" and m.tool_calls:
            msgs.append({"role": "assistant", "content": m.content or "", "tool_calls": [
                {"id": t["id"], "type": "function", "function": {"name": t["name"],
                                                                 "arguments": json.dumps(t["arguments"], ensure_ascii=False)}}
                for t in m.tool_calls]})
        else:
            msgs.append({"role": m.role, "content": m.content})
    if req.images:
        import base64
        last_user = max(i for i, m in enumerate(msgs) if m["role"] == "user")
        parts = [{"type": "text", "text": msgs[last_user]["content"]}]
        for im in req.images:
            parts.append({"type": "image_url", "image_url": {
                "url": f"data:{im.mime};base64,{base64.b64encode(im.data).decode()}"}})
        msgs[last_user]["content"] = parts
    body = {"model": model, "messages": msgs, "stream": True, "max_tokens": req.max_output_tokens,
            "temperature": req.temperature, "usage": {"include": True},
            "provider": {"allow_fallbacks": False, "require_parameters": True,
                         "max_price": {"prompt": 0, "completion": 0, "request": 0, "image": 0}}}
    if req.tools:
        body["tools"] = [{"type": "function", "function": t} for t in req.tools]
    if req.json_schema:
        body["response_format"] = {"type": "json_schema", "json_schema": {"name": "blueberry", "strict": True,
                                                                          "schema": req.json_schema}}
    return body


def classify_status(status: int, retry_after: str | None) -> ProviderError:
    ra = int(retry_after) if retry_after and retry_after.isdigit() else None
    if status == 429:
        return ProviderError("rate_limited", retryable=True, retry_after_s=ra)
    if status == 402:
        return ProviderError("quota", retryable=False)            # never buys credits, never falls back to paid
    if status in (408, 504):
        return ProviderError("timeout", retryable=True)
    if status == 413:
        return ProviderError("context_too_large")
    if status == 400:
        return ProviderError("invalid_output", note="request refused")
    if status == 403:
        return ProviderError("content_policy")
    if status >= 500:
        return ProviderError("unavailable", retryable=True, retry_after_s=ra)
    return ProviderError("unknown")


class OpenRouterAdapter:
    def __init__(self, model: str, timeout_s: float = 90.0):
        self.provider_id, self.model, self.timeout_s = "openrouter", model, timeout_s

    def stream(self, req: ModelRequest, cancelled: Callable[[], bool]) -> Iterator[StreamEvent]:
        body = request_body(self.model, req)
        visible = False
        tool_acc: dict[int, dict] = {}
        usage: UsageReport | None = None
        finish = "stop"
        started = time.monotonic()
        try:
            with _client(self.timeout_s) as c, c.stream("POST", "/chat/completions", json=body, headers=_auth()) as r:
                if r.status_code != 200:
                    raise classify_status(r.status_code, r.headers.get("retry-after"))
                for line in r.iter_lines():
                    if cancelled():
                        yield Finish("cancelled")
                        return
                    if time.monotonic() - started > self.timeout_s:
                        raise ProviderError("timeout", retryable=True, effect="partial_output" if visible else "none")
                    if len(line.encode("utf-8")) > MAX_LINE_BYTES:
                        raise ProviderError("invalid_output", effect="partial_output" if visible else "none")
                    if not line.startswith("data:"):
                        continue                                    # comments / keep-alives
                    data = line[5:].strip()
                    if data == "[DONE]":
                        break
                    try:
                        chunk = json.loads(data)
                    except json.JSONDecodeError:
                        raise ProviderError("invalid_output", effect="partial_output" if visible else "none")
                    if "error" in chunk:
                        code = (chunk["error"] or {}).get("code")
                        err = classify_status(int(code) if isinstance(code, int) else 500, None)
                        err.effect = "partial_output" if visible else "none"
                        raise err
                    if chunk.get("usage"):
                        u = chunk["usage"]
                        cost = u.get("cost")
                        cost_micro = int(round(float(cost) * 1_000_000)) if isinstance(cost, (int, float)) else None
                        usage = UsageReport(u.get("prompt_tokens"), u.get("completion_tokens"),
                                            u.get("prompt_tokens") is not None,
                                            cost_micro, "zero" if cost_micro == 0 else
                                            ("measured" if cost_micro is not None else "unknown"),
                                            upstream_provider=chunk.get("provider"))
                    for ch in chunk.get("choices") or []:
                        delta = ch.get("delta") or {}
                        if delta.get("content"):
                            visible = True
                            yield TextDelta(delta["content"])
                        for tc in delta.get("tool_calls") or []:
                            acc = tool_acc.setdefault(tc.get("index", 0), {"id": None, "name": "", "args": ""})
                            acc["id"] = tc.get("id") or acc["id"]
                            fn = tc.get("function") or {}
                            acc["name"] += fn.get("name") or ""
                            acc["args"] += fn.get("arguments") or ""
                            if len(acc["args"]) > MAX_TOOL_ARG_BYTES:
                                raise ProviderError("invalid_output", effect="partial_output" if visible else "none")
                        if ch.get("finish_reason"):
                            finish = ch["finish_reason"]
        except httpx.TimeoutException:
            raise ProviderError("timeout", retryable=True, effect="partial_output" if visible else "unknown")
        except httpx.HTTPError:
            raise ProviderError("unavailable", retryable=True, effect="partial_output" if visible else "unknown")
        for i in sorted(tool_acc):
            a = tool_acc[i]
            try:
                args = json.loads(a["args"]) if a["args"] else {}
            except json.JSONDecodeError:
                args = a["args"]
            yield ToolCallRequest(id=a["id"] or f"call_{i}", name=a["name"], arguments=args)
        yield usage or UsageReport(None, None, False, None, "unknown")
        yield Finish("tool_calls" if tool_acc else finish)
