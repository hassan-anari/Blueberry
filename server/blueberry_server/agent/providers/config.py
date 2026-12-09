"""Versioned provider/routing configuration, capability- and policy-based admission (PROVIDER_OPERATIONS.md,
OPENROUTER_EVALUATION.md "development-free-only").

Admission is a pure function of (candidate, request, runtime controls) and fails closed. A candidate is admitted only
if every check passes:
  enabled      provider and model enabled in config, and not disabled by the runtime kill switch;
  eligibility  admission state `admitted_ci` (mock) or `admitted` — or, for synthetic data only, listed in
               BLUEBERRY_AGENT_EVAL_ADMITTED_MODELS; `pending` never passes;
  live         a non-mock provider needs BLUEBERRY_AGENT_ALLOW_LIVE_PROVIDER and a configured key;
  capability   required capabilities (text, tools when tools are offered, json_schema, vision for images);
  parameters   the request's required parameters are in supported_parameters (require_parameters semantics);
  data class   the request's data class is allowed for the model (OpenRouter: synthetic only), consent bound for
               every image;
  zero spend   every price dimension is present and exactly zero (missing, unknown or nonzero -> rejected);
  budget       the output bound fits the model's limits.
There is no paid fallback and no random routing: candidates are tried in the configured order only."""
from __future__ import annotations

import functools
import json
import pathlib
from dataclasses import dataclass
from decimal import Decimal, InvalidOperation

from ..settings import agent_settings
from .base import ModelRequest

CONFIG_PATH = pathlib.Path(__file__).with_name("providers.v1.json")
PRICE_DIMENSIONS = ("prompt", "completion", "request", "image", "web_search", "internal_reasoning")


@functools.lru_cache
def config() -> dict:
    return json.loads(CONFIG_PATH.read_text(encoding="utf-8"))


def config_version() -> str:
    return config()["config_version"]


def profile() -> dict:
    return config()["profiles"][agent_settings().provider_profile]


def default_route_mode() -> str:
    return profile()["default_route_mode"]


def limits() -> dict:
    return config()["limits"]


@dataclass(frozen=True)
class Candidate:
    provider_id: str
    kind: str
    model: str
    spec: dict

    @property
    def route_key(self) -> str:
        return f"{self.provider_id}/{self.model}"


def candidates(route_mode: str) -> list[Candidate]:
    cfg = config()
    out = []
    for key in profile()["routes"][route_mode]:
        pid, _, model = key.partition("/")
        prov = cfg["providers"][pid]
        out.append(Candidate(pid, prov["kind"], model, prov["models"][model]))
    return out


def required_capabilities(req: ModelRequest) -> set[str]:
    req_caps = {"text", "streaming"}
    if req.tools:
        req_caps.add("tools")
    if req.json_schema:
        req_caps.add("json_schema")
    if req.images:
        req_caps.add("vision")
    return req_caps


def required_parameters(req: ModelRequest) -> set[str]:
    p = {"max_tokens", "stream"}
    if req.tools:
        p.add("tools")
    if req.json_schema:
        p.add("response_format")
    return p


def zero_priced(pricing) -> bool:
    if not isinstance(pricing, dict):
        return False
    for dim in PRICE_DIMENSIONS:
        v = pricing.get(dim)
        if v is None:
            return False
        try:
            if Decimal(str(v)) != 0:
                return False
        except InvalidOperation:
            return False
    return all(Decimal(str(v)) == 0 for v in pricing.values())


def admit(c: Candidate, req: ModelRequest, *, killed: set[str], live_pricing: dict | None = None) -> str | None:
    """None when admitted, else the (redacted) rejection reason."""
    cfg = config()
    s = agent_settings()
    explicitly_enabled = (c.kind == "openrouter" and s.provider_profile == "openrouter-dev" and s.allow_live_provider)
    if not cfg["providers"][c.provider_id]["enabled"] and not explicitly_enabled:
        return "provider_disabled"
    if c.provider_id in killed or c.route_key in killed:
        return "kill_switch"
    if not c.spec.get("enabled"):
        return "model_disabled"
    eval_ok = c.model in {m.strip() for m in s.eval_admitted_models.split(",") if m.strip()} and \
        req.data_class == "synthetic"
    if c.spec.get("admission") not in ("admitted", "admitted_ci") and not eval_ok:
        return "not_admitted"
    if c.kind == "mock" and c.spec.get("admission") != "admitted_ci":
        return "not_admitted"
    if c.kind != "mock":
        if not s.allow_live_provider or s.openrouter_api_key is None:
            return "live_provider_not_allowed"
    if not required_capabilities(req) <= set(c.spec.get("capabilities", [])):
        return "capability_unsupported"
    if not required_parameters(req) <= set(c.spec.get("supported_parameters", [])) | {"max_tokens", "stream"}:
        return "parameter_unsupported"
    if req.data_class not in c.spec.get("data_classes", []):
        return "data_class_not_allowed"
    if any(not im.consent_id for im in req.images):
        return "consent_missing"
    pricing = live_pricing if c.kind != "mock" else c.spec.get("pricing")
    if not zero_priced(pricing):
        return "pricing_not_zero_or_unknown"
    if req.max_output_tokens > int(c.spec.get("max_output_tokens", 0)):
        return "output_bound_exceeded"
    return None
