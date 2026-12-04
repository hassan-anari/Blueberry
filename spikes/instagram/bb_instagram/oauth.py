"""Official Instagram Login (Business Login for Instagram) OAuth flow.

Flow (documented, see APP_REVIEW_AND_SETUP_GUIDE.md):
 1. Redirect user to https://www.instagram.com/oauth/authorize with client_id,
    redirect_uri, response_type=code, scope=<comma list>, state=<signed>.
 2. Callback receives ?code=...&state=... (code is single-use, ~1h validity).
 3. POST https://api.instagram.com/oauth/access_token -> short-lived token (~1h).
 4. GET  https://graph.instagram.com/access_token?grant_type=ig_exchange_token
    -> long-lived token (60 days).
 5. GET  https://graph.instagram.com/refresh_access_token?grant_type=ig_refresh_token
    (token must be >= 24h old and unexpired) -> new 60-day token.

No password is ever requested; Blueberry only ever sees authorization codes and
tokens issued by Instagram.
"""
from __future__ import annotations

import base64
import hashlib
import hmac
import json
import os
import urllib.parse
from dataclasses import dataclass
from typing import Any

from .clock import Clock
from .errors import ErrorCategory, ProviderError, classify
from .transport import Transport, TransportTimeout

AUTHORIZE_URL = "https://www.instagram.com/oauth/authorize"
TOKEN_URL = "https://api.instagram.com/oauth/access_token"
GRAPH = "https://graph.instagram.com"

SCOPES_CORE = ("instagram_business_basic",)
SCOPES_BY_CAPABILITY = {
    "publish": "instagram_business_content_publish",
    "comments": "instagram_business_manage_comments",
    "messages": "instagram_business_manage_messages",
    "insights": "instagram_business_manage_insights",
}

STATE_TTL = 600
LONG_LIVED_TTL = 60 * 24 * 3600
REFRESH_MIN_AGE = 24 * 3600


class StateError(ValueError):
    pass


def _b64(b: bytes) -> str:
    return base64.urlsafe_b64encode(b).decode().rstrip("=")


def _unb64(s: str) -> bytes:
    return base64.urlsafe_b64decode(s + "=" * (-len(s) % 4))


def make_state(key: bytes, workspace_id: str, user_id: str, clock: Clock, nonce: str | None = None) -> str:
    """HMAC-signed, expiring, workspace-bound CSRF state."""
    payload = {"w": workspace_id, "u": user_id, "t": int(clock.now()),
               "n": nonce or _b64(os.urandom(12))}
    raw = json.dumps(payload, separators=(",", ":"), sort_keys=True).encode()
    sig = hmac.new(key, raw, hashlib.sha256).digest()
    return _b64(raw) + "." + _b64(sig)


def verify_state(key: bytes, state: str, clock: Clock, used_nonces: set[str]) -> dict[str, Any]:
    try:
        raw_b, sig_b = state.split(".", 1)
        raw, sig = _unb64(raw_b), _unb64(sig_b)
    except Exception as e:  # noqa: BLE001
        raise StateError("malformed state") from e
    if not hmac.compare_digest(sig, hmac.new(key, raw, hashlib.sha256).digest()):
        raise StateError("bad state signature")
    payload = json.loads(raw)
    if clock.now() - payload["t"] > STATE_TTL:
        raise StateError("state expired")
    if payload["n"] in used_nonces:
        raise StateError("state replayed")
    used_nonces.add(payload["n"])
    return payload


def authorize_url(app_id: str, redirect_uri: str, scopes: list[str], state: str) -> str:
    q = {"client_id": app_id, "redirect_uri": redirect_uri, "response_type": "code",
         "scope": ",".join(scopes), "state": state}
    return AUTHORIZE_URL + "?" + urllib.parse.urlencode(q)


@dataclass
class TokenGrant:
    ig_user_id: str
    access_token: str
    issued_at: float
    expires_at: float
    scopes: frozenset[str]

    def __repr__(self) -> str:
        return (f"TokenGrant(ig_user_id={self.ig_user_id!r}, access_token=***, "
                f"expires_at={self.expires_at}, scopes={sorted(self.scopes)})")


class OAuthClient:
    def __init__(self, transport: Transport, app_id: str, app_secret: str, redirect_uri: str,
                 clock: Clock, version: str) -> None:
        self.t, self.app_id, self._secret = transport, app_id, app_secret
        self.redirect_uri, self.clock, self.version = redirect_uri, clock, version

    def _req(self, method: str, url: str, params: dict[str, Any]) -> dict[str, Any]:
        try:
            r = self.t.request(method, url, params)
        except TransportTimeout as e:
            # token exchange has no external side effect beyond invalidating the code
            raise ProviderError(ErrorCategory.TIMEOUT, "timeout") from e
        if r.status >= 400 or "error" in r.body or "error_type" in r.body:
            if "error_type" in r.body:  # api.instagram.com legacy error shape
                return_body = {"error": {"code": r.body.get("code", 400),
                                         "message": r.body.get("error_message", "")}}
                raise classify(r.status, return_body)
            raise classify(r.status, r.body)
        return r.body

    def exchange_code(self, code: str) -> TokenGrant:
        body = self._req("POST", TOKEN_URL, {
            "client_id": self.app_id, "client_secret": self._secret, "grant_type": "authorization_code",
            "redirect_uri": self.redirect_uri, "code": code})
        data = body["data"][0] if "data" in body else body
        short = data["access_token"]
        scopes = frozenset(str(data.get("permissions", "")).split(",")) - {""}
        long = self._req("GET", f"{GRAPH}/access_token", {
            "grant_type": "ig_exchange_token", "client_secret": self._secret, "access_token": short})
        now = self.clock.now()
        return TokenGrant(str(data["user_id"]), long["access_token"], now,
                          now + float(long.get("expires_in", LONG_LIVED_TTL)), scopes)

    def refresh(self, grant: TokenGrant) -> TokenGrant:
        now = self.clock.now()
        if now - grant.issued_at < REFRESH_MIN_AGE:
            raise ValueError("token must be at least 24h old to refresh")
        if now >= grant.expires_at:
            raise ProviderError(ErrorCategory.AUTH_EXPIRED, "expired; user must reconnect")
        body = self._req("GET", f"{GRAPH}/refresh_access_token",
                         {"grant_type": "ig_refresh_token", "access_token": grant.access_token})
        return TokenGrant(grant.ig_user_id, body["access_token"], now,
                          now + float(body.get("expires_in", LONG_LIVED_TTL)), grant.scopes)


def needs_refresh(grant: TokenGrant, now: float, horizon: float = 10 * 24 * 3600) -> bool:
    """Refresh when inside the horizon before expiry and refresh-eligible."""
    return (now - grant.issued_at >= REFRESH_MIN_AGE) and (grant.expires_at - now <= horizon) \
        and now < grant.expires_at


def missing_scopes(granted: frozenset[str], capability: str) -> list[str]:
    need = set(SCOPES_CORE)
    if capability in SCOPES_BY_CAPABILITY:
        need.add(SCOPES_BY_CAPABILITY[capability])
    return sorted(need - granted)
