"""Config/secret boundary, error mapping, OAuth, token storage."""
import pytest
from cryptography.fernet import Fernet

from bb_instagram import API_VERSION_PIN
from bb_instagram.config import ConfigError, Secret, Settings, redact
from bb_instagram.errors import ErrorCategory, classify
from bb_instagram.oauth import (OAuthClient, StateError, TokenGrant, authorize_url, make_state,
                                missing_scopes, needs_refresh, verify_state)
from bb_instagram.tokens import EncryptedSqliteTokenStore
from bb_instagram.transport import Response, TransportTimeout


def test_version_pin():
    assert API_VERSION_PIN == "v25.0"


def test_settings_requires_env_and_https():
    with pytest.raises(ConfigError):
        Settings.from_env({})
    env = {"BB_IG_APP_ID": "1", "BB_IG_APP_SECRET": "s3cr3t", "BB_IG_REDIRECT_URI": "http://x",
           "BB_IG_WEBHOOK_VERIFY_TOKEN": "v"}
    with pytest.raises(ConfigError):
        Settings.from_env(env)
    env["BB_IG_REDIRECT_URI"] = "https://app.example/cb"
    s = Settings.from_env(env)
    assert "s3cr3t" not in repr(s) and "s3cr3t" not in f"{s.app_secret}"
    assert s.app_secret.reveal() == "s3cr3t"


def test_redact():
    out = redact("GET /me?access_token=EAAB123&x=1 secret=abc", ["abc"])
    assert "EAAB123" not in out and "abc" not in out


@pytest.mark.parametrize("status,body,cat", [
    (400, {"error": {"code": 190, "error_subcode": 463}}, ErrorCategory.AUTH_EXPIRED),
    (400, {"error": {"code": 190, "error_subcode": 460}}, ErrorCategory.AUTH_REVOKED),
    (400, {"error": {"code": 4}}, ErrorCategory.RATE_LIMIT),
    (400, {"error": {"code": 80002}}, ErrorCategory.RATE_LIMIT),
    (400, {"error": {"code": 9, "error_subcode": 2207042}}, ErrorCategory.PUBLISH_LIMIT),
    (400, {"error": {"code": 9007, "error_subcode": 2207027}}, ErrorCategory.MEDIA_NOT_READY),
    (400, {"error": {"code": 24, "error_subcode": 2207008}}, ErrorCategory.CONTAINER_EXPIRED),
    (400, {"error": {"code": 4, "error_subcode": 2207051}}, ErrorCategory.POLICY),
    (400, {"error": {"code": 25, "error_subcode": 2207050}}, ErrorCategory.POLICY),
    (400, {"error": {"code": 36001, "error_subcode": 2207005}}, ErrorCategory.INVALID_MEDIA),
    (403, {"error": {"code": 10}}, ErrorCategory.PERMISSION),
    (500, {"error": {"code": 1}}, ErrorCategory.TRANSIENT),
    (400, {"error": {"code": 12345}}, ErrorCategory.UNKNOWN),
])
def test_classify(status, body, cat):
    assert classify(status, body).category == cat


def test_spam_subcode_is_not_retryable_even_with_code_4():
    # 4/2207051 "suspected spam" must never be auto-retried.
    e = classify(400, {"error": {"code": 4, "error_subcode": 2207051}})
    assert e.category == ErrorCategory.POLICY and not e.retryable


def test_state_roundtrip_and_replay(clock):
    key = b"k" * 32
    used: set = set()
    st = make_state(key, "ws1", "u1", clock)
    assert verify_state(key, st, clock, used)["w"] == "ws1"
    with pytest.raises(StateError):
        verify_state(key, st, clock, used)  # replay
    st2 = make_state(key, "ws1", "u1", clock)
    with pytest.raises(StateError):
        verify_state(b"x" * 32, st2, clock, set())
    clock.advance(601)
    with pytest.raises(StateError):
        verify_state(key, st2, clock, set())


def test_authorize_url_has_no_password_and_official_host(clock):
    u = authorize_url("123", "https://a/cb", ["instagram_business_basic"], "S")
    assert u.startswith("https://www.instagram.com/oauth/authorize?")
    assert "password" not in u


class FakeOAuthTransport:
    def __init__(self):
        self.calls = []

    def request(self, method, url, params=None, headers=None, timeout=30.0):
        self.calls.append((method, url, dict(params or {})))
        if url.endswith("/oauth/access_token"):
            if params["code"] != "GOOD":
                return Response(400, {"error_type": "OAuthException", "code": 400,
                                      "error_message": "Invalid code"}, {})
            return Response(200, {"data": [{"access_token": "SHORT", "user_id": 42,
                                            "permissions": "instagram_business_basic,"
                                                           "instagram_business_content_publish"}]}, {})
        if url.endswith("/access_token"):
            return Response(200, {"access_token": "LONG", "token_type": "bearer", "expires_in": 5183944}, {})
        if url.endswith("/refresh_access_token"):
            return Response(200, {"access_token": "LONG2", "expires_in": 5183944}, {})
        raise TransportTimeout()


def test_exchange_and_refresh(clock):
    t = FakeOAuthTransport()
    o = OAuthClient(t, "app", "secret", "https://a/cb", clock, "v25.0")
    g = o.exchange_code("GOOD")
    assert g.access_token == "LONG" and g.ig_user_id == "42"
    assert "instagram_business_content_publish" in g.scopes
    assert "LONG" not in repr(g)
    with pytest.raises(ValueError):
        o.refresh(g)  # < 24h old
    clock.advance(50 * 86400)
    assert needs_refresh(g, clock.now())
    g2 = o.refresh(g)
    assert g2.access_token == "LONG2" and g2.expires_at > g.expires_at
    with pytest.raises(Exception):
        o.exchange_code("BAD")


def test_expired_token_cannot_refresh(clock):
    o = OAuthClient(FakeOAuthTransport(), "app", "secret", "https://a/cb", clock, "v25.0")
    g = TokenGrant("1", "T", clock.now(), clock.now() + 100, frozenset())
    clock.advance(86400 * 2)
    with pytest.raises(Exception):
        o.refresh(g)


def test_missing_scopes():
    assert missing_scopes(frozenset({"instagram_business_basic"}), "publish") == \
        ["instagram_business_content_publish"]


def test_token_store_encrypts_and_revokes(db, clock):
    s = EncryptedSqliteTokenStore(db, Fernet.generate_key())
    g = TokenGrant("99", "PLAINTEXT_TOKEN", clock.now(), clock.now() + 1000, frozenset({"a"}))
    s.put("ws", g)
    raw = db.execute("SELECT token_ct FROM oauth_grant").fetchone()[0]
    assert b"PLAINTEXT_TOKEN" not in raw
    assert s.get("ws", "99").access_token == "PLAINTEXT_TOKEN"
    assert s.get("other_ws", "99") is None  # tenant isolation
    s.revoke("ws", "99", "user_disconnected")
    assert s.get("ws", "99") is None and s.status("ws", "99") == "REVOKED"
    assert db.execute("SELECT token_ct FROM oauth_grant").fetchone()[0] is None


def test_secret_wrapper():
    assert "x" not in repr(Secret("x"))
