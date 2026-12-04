"""Live adapter for OpenAI-compatible chat-completions endpoints.

Many vendors (OpenAI, DeepSeek, Mistral, Together, Fireworks, Groq, OpenRouter,
Qwen intl, Gemini's OpenAI-compat layer, local llama.cpp/vLLM) expose this shape,
which keeps the core portable. It is DISABLED unless BLUEBERRY_LIVE_EVAL=1 and a
key env var is present; ordinary CI never instantiates it with network access.
Phase 01C status: implemented, NOT RUN against any live provider (no credentials,
provider eligibility unresolved — see AI_PROVIDER_EVALUATION.md).
"""
from __future__ import annotations

import json
import os
import time
import urllib.error
import urllib.request

from .base import Capability, ModelRequest, ModelResponse, ProviderError, ToolCall, Usage


class OpenAICompatAdapter:
    def __init__(self, name: str, model: str, base_url: str, key_env: str,
                 capabilities: frozenset[Capability], price_in_per_mtok: float,
                 price_out_per_mtok: float, timeout_s: float = 60.0):
        self.name, self.model, self.base_url, self.key_env = name, model, base_url.rstrip("/"), key_env
        self.capabilities = capabilities
        self.price_in_per_mtok, self.price_out_per_mtok = price_in_per_mtok, price_out_per_mtok
        self.timeout_s = timeout_s

    def _enabled(self) -> str:
        if os.environ.get("BLUEBERRY_LIVE_EVAL") != "1":
            raise ProviderError("live evaluation disabled (set BLUEBERRY_LIVE_EVAL=1)", kind="refused")
        key = os.environ.get(self.key_env)
        if not key:
            raise ProviderError(f"missing credential env {self.key_env}", kind="auth")
        return key

    def build_payload(self, req: ModelRequest) -> dict:
        content: list | str = req.user
        if req.images:
            content = [{"type": "text", "text": req.user}] + [
                {"type": "image_url", "image_url": {"url": f"data:{i.media_type};base64,{i.data_b64}"}}
                for i in req.images if i.data_b64 and i.consent_id]
        body: dict = {"model": self.model, "temperature": req.temperature,
                      "max_tokens": req.max_output_tokens,
                      "messages": [{"role": "system", "content": req.system},
                                   {"role": "user", "content": content}]}
        if req.json_schema:
            body["response_format"] = {"type": "json_schema",
                                       "json_schema": {"name": req.task.replace(".", "_"),
                                                       "schema": req.json_schema, "strict": False}}
        if req.tools:
            body["tools"] = [{"type": "function", "function": t} for t in req.tools]
        return body

    def complete(self, req: ModelRequest) -> ModelResponse:
        key = self._enabled()
        data = json.dumps(self.build_payload(req)).encode()
        r = urllib.request.Request(f"{self.base_url}/chat/completions", data=data, method="POST",
                                   headers={"Authorization": f"Bearer {key}", "Content-Type": "application/json"})
        t0 = time.perf_counter()
        try:
            with urllib.request.urlopen(r, timeout=self.timeout_s) as resp:
                body = json.loads(resp.read())
        except urllib.error.HTTPError as e:
            kind = {401: "auth", 403: "refused", 429: "rate_limit"}.get(e.code, "error")
            raise ProviderError(f"HTTP {e.code}", retryable=e.code in (429, 500, 502, 503), kind=kind) from None
        except (urllib.error.URLError, TimeoutError):
            raise ProviderError("network/timeout", retryable=True, kind="timeout") from None
        msg = body["choices"][0]["message"]
        calls = [ToolCall(c["function"]["name"], json.loads(c["function"]["arguments"] or "{}"))
                 for c in msg.get("tool_calls") or []]
        u = body.get("usage", {})
        return ModelResponse(self.name, self.model, msg.get("content") or "", calls,
                             Usage(u.get("prompt_tokens", 0), u.get("completion_tokens", 0),
                                   (u.get("prompt_tokens_details") or {}).get("cached_tokens", 0), measured=True),
                             (time.perf_counter() - t0) * 1000, False)
