"""Agent-only server settings (environment prefix BLUEBERRY_AGENT_), kept apart from the Phase 03 settings module.

The OpenRouter key is a server secret: SecretStr, never logged, never returned, never put in a prompt or artifact.
Live provider calls additionally require `allow_live_provider` (default off). CI and tests run the `mock` profile."""
from __future__ import annotations

import functools

from pydantic import Field, SecretStr
from pydantic_settings import BaseSettings, SettingsConfigDict


class AgentSettings(BaseSettings):
    model_config = SettingsConfigDict(env_prefix="BLUEBERRY_AGENT_", extra="ignore")

    provider_profile: str = Field("mock", pattern="^(mock|openrouter-dev)$")
    openrouter_api_key: SecretStr | None = None
    openrouter_base_url: str = "https://openrouter.ai/api/v1"
    allow_live_provider: bool = False
    # Synthetic evaluation only: model ids an owner explicitly admitted for synthetic data (comma separated).
    eval_admitted_models: str = ""
    worker_flush_ms: int = 150
    worker_flush_bytes: int = 2048


@functools.lru_cache
def agent_settings() -> AgentSettings:
    return AgentSettings()
