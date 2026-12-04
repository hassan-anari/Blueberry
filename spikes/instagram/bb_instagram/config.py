"""Configuration and secret boundary.

Secrets are read from the process environment only (populated by the server's
secret store in deployment, by GitHub Actions *environment* secrets for gated
live jobs). They are never written to disk, logged or included in ``repr``.
"""
from __future__ import annotations

import os
from dataclasses import dataclass, field
from typing import Mapping

from . import API_VERSION_PIN

ENV_APP_ID = "BB_IG_APP_ID"                      # Instagram app ID (not secret, but env-managed)
ENV_APP_SECRET = "BB_IG_APP_SECRET"              # SECRET: Instagram app secret
ENV_REDIRECT_URI = "BB_IG_REDIRECT_URI"          # exact HTTPS OAuth redirect URI registered in the app
ENV_WEBHOOK_VERIFY_TOKEN = "BB_IG_WEBHOOK_VERIFY_TOKEN"  # SECRET: webhook subscription verify token
ENV_API_VERSION = "BB_IG_API_VERSION"            # defaults to API_VERSION_PIN
ENV_TOKEN_ENC_KEY = "BB_TOKEN_ENCRYPTION_KEY"    # SECRET: Fernet key (urlsafe base64, 32 bytes)
ENV_STATE_SIGNING_KEY = "BB_OAUTH_STATE_KEY"     # SECRET: HMAC key for OAuth state
ENV_MEDIA_URL_SIGNING_KEY = "BB_MEDIA_URL_KEY"   # SECRET: HMAC key for temporary media URLs
ENV_PUBLIC_BASE_URL = "BB_PUBLIC_BASE_URL"       # public HTTPS base URL for webhook + media fetch

# Gated live validation (never set in ordinary CI)
ENV_LIVE = "BB_IG_LIVE"                          # "1" enables read-only live checks
ENV_LIVE_PUBLISH = "BB_IG_LIVE_PUBLISH"          # "1" additionally allows publishing to the test account
ENV_LIVE_MESSAGE = "BB_IG_LIVE_MESSAGE"          # "1" allows sending DMs to an allowlisted tester only
ENV_TEST_IG_USER_ID = "BB_IG_TEST_USER_ID"       # professional TEST account id (allowlist)
ENV_TEST_ACCESS_TOKEN = "BB_IG_TEST_ACCESS_TOKEN"  # SECRET: long-lived token for the test account
ENV_TEST_RECIPIENT_IGSID = "BB_IG_TEST_RECIPIENT_IGSID"  # tester IGSID allowed to receive DMs
ENV_TEST_IMAGE_URL = "BB_IG_TEST_IMAGE_URL"      # public JPEG used for a live publish test

SECRET_ENV_NAMES = frozenset({
    ENV_APP_SECRET, ENV_WEBHOOK_VERIFY_TOKEN, ENV_TOKEN_ENC_KEY,
    ENV_STATE_SIGNING_KEY, ENV_MEDIA_URL_SIGNING_KEY, ENV_TEST_ACCESS_TOKEN,
})


class Secret:
    """Opaque wrapper; never reveals its value via str/repr/format."""

    __slots__ = ("_v",)

    def __init__(self, value: str) -> None:
        self._v = value

    def reveal(self) -> str:
        return self._v

    def __repr__(self) -> str:  # pragma: no cover - trivial
        return "Secret(***)"

    __str__ = __repr__

    def __format__(self, spec: str) -> str:
        return "***"

    def __bool__(self) -> bool:
        return bool(self._v)


@dataclass(frozen=True)
class Settings:
    app_id: str
    app_secret: Secret = field(repr=False)
    redirect_uri: str
    webhook_verify_token: Secret = field(repr=False)
    api_version: str = API_VERSION_PIN
    public_base_url: str = ""

    @staticmethod
    def from_env(env: Mapping[str, str] | None = None) -> "Settings":
        env = os.environ if env is None else env
        missing = [n for n in (ENV_APP_ID, ENV_APP_SECRET, ENV_REDIRECT_URI, ENV_WEBHOOK_VERIFY_TOKEN)
                   if not env.get(n)]
        if missing:
            raise ConfigError("missing required environment variables: " + ", ".join(missing))
        redirect = env[ENV_REDIRECT_URI]
        if not redirect.startswith("https://"):
            raise ConfigError(f"{ENV_REDIRECT_URI} must be an https:// URL")
        return Settings(
            app_id=env[ENV_APP_ID],
            app_secret=Secret(env[ENV_APP_SECRET]),
            redirect_uri=redirect,
            webhook_verify_token=Secret(env[ENV_WEBHOOK_VERIFY_TOKEN]),
            api_version=env.get(ENV_API_VERSION, API_VERSION_PIN),
            public_base_url=env.get(ENV_PUBLIC_BASE_URL, ""),
        )


class ConfigError(RuntimeError):
    pass


def redact(text: str, secrets: list[str]) -> str:
    """Replace any secret substring (and access_token query values) in log text."""
    import re

    out = text
    for s in secrets:
        if s:
            out = out.replace(s, "***")
    return re.sub(r"(access_token|client_secret|code)=([^&\s\"']+)", r"\1=***", out)
