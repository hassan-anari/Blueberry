"""F2: invite-only registration, verification, login, token rotation and reuse detection, device binding, logout,
recovery, password change, session management, throttling — through the real HTTP API and database."""
import concurrent.futures
import uuid

from sqlalchemy import text

from blueberry_server.identity import create_invite
from helpers import assert_problem, assert_schema, new_id


def _reg(http, email, code, password="correct horse battery"):
    return http.post("/auth/register", json={"invite_code": code, "email": email, "password": password,
                                             "display_name": "X", "locale": "en"},
                     headers={"Idempotency-Key": f"reg-{uuid.uuid4().hex}"})


def test_register_requires_invite(http):
    r = http.post("/auth/register", json={"email": "a@example.test", "password": "correct horse battery",
                                          "display_name": "X", "locale": "en"}, headers={"Idempotency-Key": "k1"})
    assert_problem(r, "invite_required", 403)


def test_invite_failures_are_one_answer(api, http):
    code = create_invite("bound@example.test")
    assert_problem(_reg(http, "other@example.test", code), "invite_invalid", 422)          # other email
    assert_problem(_reg(http, "bound@example.test", "X" * 43), "invite_invalid", 422)       # unknown
    assert _reg(http, "bound@example.test", code).status_code == 201
    assert_problem(_reg(http, "bound@example.test", code), "invite_invalid", 422)           # used
    code2 = create_invite("bound@example.test")
    assert_problem(_reg(http, "bound@example.test", code2), "invite_invalid", 422)          # already registered


def test_register_is_idempotent_by_key(http):
    code = create_invite("idem@example.test")
    body = {"invite_code": code, "email": "idem@example.test", "password": "correct horse battery",
            "display_name": "X", "locale": "en"}
    r1 = http.post("/auth/register", json=body, headers={"Idempotency-Key": "same-key"})
    r2 = http.post("/auth/register", json=body, headers={"Idempotency-Key": "same-key"})
    assert r1.status_code == r2.status_code == 201
    assert r1.json() == r2.json()
    body2 = dict(body, display_name="Y")
    assert_problem(http.post("/auth/register", json=body2, headers={"Idempotency-Key": "same-key"}),
                   "idempotency_key_reused", 409)


def test_password_rules_nfc(http):
    code = create_invite("pw@example.test")
    # 11 code points after NFC ("e" + combining acute composes to one code point)
    r = _reg(http, "pw@example.test", code, password="e\u0301" * 11 + "")
    assert r.status_code == 422
    assert_problem(r, "validation_failed")


def test_login_unverified_then_verified(api, http):
    api.register("v@example.test", verify=False)
    body = {"email": "v@example.test", "password": "correct horse battery",
            "device": {"device_id": new_id(), "name": "PC", "platform": "windows", "app_version": "0.3.0"}}
    assert_problem(http.post("/auth/login", json=body), "email_unverified", 403)
    bad = dict(body, password="wrong password!!")
    assert_problem(http.post("/auth/login", json=bad), "credentials_invalid", 401)
    assert_problem(http.post("/auth/login", json=dict(body, email="nobody@example.test")), "credentials_invalid", 401)
    tok = api.mail_code("v@example.test", "verify_email")
    assert http.post("/auth/verify-email", json={"token": tok}).status_code == 204
    assert_problem(http.post("/auth/verify-email", json={"token": tok}), "recovery_token_invalid", 422)
    r = http.post("/auth/login", json=body)
    pair = assert_schema("login", r, 200)
    assert pair["access_token"].startswith("bbat_") and pair["refresh_token"].startswith("bbrt_")
    me = assert_schema("getMe", http.get("/me", headers={"Authorization": "Bearer " + pair["access_token"]}), 200)
    assert me["tenants"][0]["kind"] == "personal" and me["tenants"][0]["role"] == "owner"
    assert me["memberships"][0]["brand_ids"] is None


def test_tokens_stored_as_hashes_only(api, owner_engine):
    u = api.user()
    with owner_engine.begin() as c:
        rows = c.execute(text("SELECT token_sha256 FROM access_tokens UNION ALL SELECT token_sha256 FROM refresh_tokens")).all()
    flat = {r[0] for r in rows}
    assert u.access not in flat and u.refresh not in flat
    import hashlib
    assert hashlib.sha256(u.access.encode()).hexdigest() in flat


def test_refresh_rotation_and_reuse_revokes_session(api, http):
    u = api.user()
    r = http.post("/auth/refresh", json={"refresh_token": u.refresh, "device_id": u.device_id})
    p2 = assert_schema("refresh", r, 200)
    assert p2["refresh_token"] != u.refresh and p2["session_id"] == u.session_id
    # old access token is invalidated by rotation; new one works
    assert http.get("/me", headers={"Authorization": "Bearer " + p2["access_token"]}).status_code == 200
    # reuse of the rotated token revokes the whole session
    assert_problem(http.post("/auth/refresh", json={"refresh_token": u.refresh, "device_id": u.device_id}),
                   "session_revoked", 401)
    assert_problem(http.get("/me", headers={"Authorization": "Bearer " + p2["access_token"]}), "session_revoked", 401)
    assert_problem(http.post("/auth/refresh", json={"refresh_token": p2["refresh_token"], "device_id": u.device_id}),
                   "session_revoked", 401)


def test_refresh_bound_to_device(api, http):
    u = api.user()
    assert_problem(http.post("/auth/refresh", json={"refresh_token": u.refresh, "device_id": new_id()}),
                   "session_revoked", 401)
    assert_problem(http.get("/me", headers=u.h), "session_revoked", 401)


def test_concurrent_refresh_single_winner(api, base_url):
    import httpx
    u = api.user()

    def go(_):
        with httpx.Client(base_url=base_url + "/api/v1") as c:
            return c.post("/auth/refresh", json={"refresh_token": u.refresh, "device_id": u.device_id}).status_code

    with concurrent.futures.ThreadPoolExecutor(4) as ex:
        codes = list(ex.map(go, range(4)))
    # exactly one rotation succeeds; the losers present a rotated token, which is reuse -> session revoked
    assert codes.count(200) == 1 and codes.count(401) == 3


def test_access_token_expiry(api, http, owner_engine):
    u = api.user()
    with owner_engine.begin() as c:
        c.execute(text("UPDATE access_tokens SET expires_at = now() - interval '1 second'"))
    assert_problem(http.get("/me", headers=u.h), "token_expired", 401)
    assert_problem(http.get("/me", headers={"Authorization": "Bearer bbat_" + "x" * 43}), "unauthenticated", 401)
    assert_problem(http.get("/me"), "unauthenticated", 401)


def test_logout_and_remote_revoke(api, http):
    u = api.user()
    u2 = api.session(u, new_id())
    sessions = assert_schema("listSessions", http.get("/auth/sessions", headers=u.h), 200)["items"]
    assert {s["id"] for s in sessions} == {u.session_id, u2.session_id}
    assert [s["current"] for s in sessions if s["id"] == u.session_id] == [True]
    assert http.delete(f"/auth/sessions/{u2.session_id}", headers=u.h).status_code == 204
    assert_problem(http.get("/me", headers=u2.h), "session_revoked", 401)
    assert_problem(http.delete(f"/auth/sessions/{new_id()}", headers=u.h), "not_found", 404)
    assert http.post("/auth/logout", headers=u.h).status_code == 204
    assert_problem(http.get("/me", headers=u.h), "session_revoked", 401)


def test_other_account_session_is_not_found(api, http):
    a, b = api.user(), api.user()
    assert_problem(http.delete(f"/auth/sessions/{b.session_id}", headers=a.h), "not_found", 404)
    assert http.get("/me", headers=b.h).status_code == 200


def test_one_session_per_device(api, http):
    u = api.user()
    u_again = api.session(u, u.device_id)
    assert_problem(http.get("/me", headers=u.h), "session_revoked", 401)
    assert http.get("/me", headers=u_again.h).status_code == 200


def test_recovery_no_oracle_and_reset_revokes(api, http):
    u = api.user()
    assert http.post("/auth/recovery/start", json={"email": "nobody@example.test"}).status_code == 202
    assert http.post("/auth/recovery/start", json={"email": u.email}).status_code == 202
    tok = api.mail_code(u.email, "recovery")
    assert_problem(http.post("/auth/recovery/complete", json={"token": tok, "new_password": "short"}), "validation_failed", 422)
    assert http.post("/auth/recovery/complete", json={"token": tok, "new_password": "a brand new passphrase"}).status_code == 204
    assert_problem(http.get("/me", headers=u.h), "session_revoked", 401)
    assert_problem(http.post("/auth/recovery/complete", json={"token": tok, "new_password": "another new passphrase"}),
                   "recovery_token_invalid", 422)
    api.login(u.email, "a brand new passphrase")


def test_password_change(api, http):
    u = api.user()
    other = api.session(u, new_id())
    assert_problem(http.post("/auth/password", headers=u.h, json={"current_password": "wrong", "new_password": "x" * 12,
                                                                  "revoke_other_sessions": True}), "credentials_invalid", 401)
    r = http.post("/auth/password", headers=u.h, json={"current_password": u.password, "new_password": "new password here",
                                                        "revoke_other_sessions": True})
    assert r.status_code == 204
    assert http.get("/me", headers=u.h).status_code == 200
    assert_problem(http.get("/me", headers=other.h), "session_revoked", 401)


def test_login_throttled(api, http):
    u = api.user()
    body = {"email": u.email, "password": "definitely wrong", "device": {"device_id": new_id(), "name": "PC",
                                                                        "platform": "windows", "app_version": "1"}}
    codes = [http.post("/auth/login", json=body).status_code for _ in range(11)]
    assert codes[:10] == [401] * 10 and codes[10] == 429
    r = http.post("/auth/login", json=dict(body, password=u.password))
    assert_problem(r, "rate_limited", 429)
    assert "retry-after" in r.headers
