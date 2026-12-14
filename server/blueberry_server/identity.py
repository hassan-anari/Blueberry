"""Identity and sessions (SPEC §3): invite-only registration, email verification, login with account/device binding,
15-minute opaque access tokens, rotating refresh tokens with reuse detection, logout, recovery, password change and
session management. Answers never reveal whether an account exists."""
from __future__ import annotations

import dataclasses
import datetime as dt
import uuid

from . import db, mail
from .config import limit
from .problems import ApiError, ts, utcnow
from .security import digest, hash_password, new_code, new_token, normalize_password, verify_password

REGISTER_NS = uuid.UUID("6b1f0a52-3c4e-4d6a-9f0e-1b2c3d4e5f60")


@dataclasses.dataclass
class Actor:
    account_id: str
    session_id: str
    device_id: str
    status: str
    memberships: list[dict]

    def membership(self, tenant_id) -> dict | None:
        return next((m for m in self.memberships if str(m["tenant_id"]) == str(tenant_id)), None)


# ------------------------------------------------------------------ helpers

def account_json(row) -> dict:
    return {"id": str(row["id"]), "email": row["email"], "display_name": row["display_name"], "locale": row["locale"],
            "calendar": row["calendar"], "time_zone": row["time_zone"], "status": row["status"],
            "created_at": ts(row["created_at"])}


def _throttle(conn, bucket: str, key: str, now: dt.datetime, max_attempts: int, record: bool = False) -> None:
    kd = digest(f"{bucket}:{key}")
    window = now - dt.timedelta(minutes=15)
    n = db.one(conn, "SELECT count(*) AS n FROM auth_attempts WHERE bucket=:b AND key_sha256=:k AND at > :w",
               b=bucket, k=kd, w=window)["n"]
    if n >= max_attempts:
        raise ApiError("rate_limited", retry_after_s=60)
    if record:
        db.exec_(conn, "INSERT INTO auth_attempts (bucket, key_sha256, at) VALUES (:b, :k, :t)", b=bucket, k=kd, t=now)


def _record_attempt(bucket: str, key: str, now: dt.datetime) -> None:
    with db.system() as conn:
        db.exec_(conn, "INSERT INTO auth_attempts (bucket, key_sha256, at) VALUES (:b, :k, :t)",
                 b=bucket, k=digest(f"{bucket}:{key}"), t=now)


def _issue_email_token(conn, account_id, email: str, purpose: str, ttl_s: int, now) -> None:
    code = new_code()
    db.exec_(conn, """INSERT INTO email_tokens (token_sha256, account_id, purpose, created_at, expires_at)
                      VALUES (:h, :a, :p, :c, :e)""", h=digest(code), a=account_id, p=purpose, c=now,
             e=now + dt.timedelta(seconds=ttl_s))
    mail.deliver(conn, email, purpose, code, str(account_id))


# ------------------------------------------------------------------ operator: invites

def create_invite(email: str, ttl_s: int | None = None) -> str:
    """Operator action (CLI `python -m blueberry_server.cli invite`): returns the single-use code once."""
    code = new_code()
    now = utcnow()
    with db.system() as conn:
        db.exec_(conn, """INSERT INTO invites (id, code_sha256, email, created_at, expires_at)
                          VALUES (:i, :h, :e, :c, :x)""", i=str(uuid.uuid4()), h=digest(code), e=email.strip().lower(),
                 c=now, x=now + dt.timedelta(seconds=ttl_s or limit("auth.invite_ttl_s")))
    return code


# ------------------------------------------------------------------ registration and verification

def registration_scope_account(email: str) -> str:
    """Idempotency records need an owner; registration has no account yet, so the key is scoped to the email."""
    return str(uuid.uuid5(REGISTER_NS, email.strip().lower()))


def register_effect(body: dict, password_hash: str):
    def effect(conn):
        now = utcnow()
        email = body["email"].strip().lower()
        inv = db.one(conn, "SELECT * FROM invites WHERE code_sha256=:h FOR UPDATE", h=digest(body["invite_code"]))
        taken = db.one(conn, "SELECT 1 AS x FROM accounts WHERE email=:e", e=email)
        if inv is None or inv["used_at"] is not None or inv["expires_at"] <= now or inv["email"] != email or taken:
            raise ApiError("invite_invalid")
        account_id = str(uuid.uuid4())
        db.exec_(conn, """INSERT INTO accounts (id, email, password_hash, display_name, locale, status, created_at,
                                                password_changed_at)
                          VALUES (:i, :e, :p, :d, :l, 'pending_verification', :t, :t)""",
                 i=account_id, e=email, p=password_hash, d=body["display_name"], l=body["locale"], t=now)
        db.exec_(conn, "UPDATE invites SET used_at=:t, used_by=:a WHERE id=:i", t=now, a=account_id, i=inv["id"])
        db.exec_(conn, "SELECT bb_create_personal_tenant(:a, :t, :n, :at)", a=account_id, t=str(uuid.uuid4()),
                 n=body["display_name"], at=now)
        _issue_email_token(conn, account_id, email, "verify_email", limit("auth.verification_token_ttl_s"), now)
        audit(conn, "account.register", account_id=account_id, outcome="ok")
        return 201, {"account_id": account_id, "status": "pending_verification"}, {}
    return effect


def verify_email(token: str) -> None:
    now = utcnow()
    with db.system() as conn:
        row = db.one(conn, """SELECT * FROM email_tokens WHERE token_sha256=:h AND purpose='verify_email' FOR UPDATE""",
                     h=digest(token))
        if row is None or row["used_at"] is not None or row["expires_at"] <= now:
            raise ApiError("recovery_token_invalid")
        db.exec_(conn, "UPDATE email_tokens SET used_at=:t WHERE token_sha256=:h", t=now, h=row["token_sha256"])
        db.exec_(conn, """UPDATE accounts SET status = CASE WHEN status='pending_verification' THEN 'active' ELSE status END,
                          verified_at = COALESCE(verified_at, :t) WHERE id=:a""", t=now, a=row["account_id"])
        mail.consume(conn, "verify_email", token)


# ------------------------------------------------------------------ sessions and tokens

def _issue_pair(conn, session_id: str, account_row, generation: int, absolute_exp: dt.datetime, now: dt.datetime) -> dict:
    access = new_token("bbat_")
    refresh = new_token("bbrt_")
    access_exp = now + dt.timedelta(seconds=limit("auth.access_ttl_s"))
    refresh_exp = min(now + dt.timedelta(seconds=limit("auth.refresh_idle_ttl_s")), absolute_exp)
    db.exec_(conn, "INSERT INTO access_tokens (token_sha256, session_id, expires_at) VALUES (:h, :s, :e)",
             h=digest(access), s=session_id, e=access_exp)
    db.exec_(conn, """INSERT INTO refresh_tokens (token_sha256, session_id, generation, created_at, expires_at)
                      VALUES (:h, :s, :g, :c, :e)""", h=digest(refresh), s=session_id, g=generation, c=now, e=refresh_exp)
    db.exec_(conn, "UPDATE sessions SET idle_expires_at=:e, last_used_at=:n WHERE id=:s", e=refresh_exp, n=now, s=session_id)
    return {"session_id": session_id, "access_token": access, "access_expires_at": ts(access_exp),
            "refresh_token": refresh, "refresh_expires_at": ts(refresh_exp), "account": account_json(account_row)}


def revoke_sessions(conn, account_id, reason: str, *, only: str | None = None, keep: str | None = None,
                    device: str | None = None) -> int:
    now = utcnow()
    clauses = ["account_id = :a", "revoked_at IS NULL"]
    params = {"a": account_id, "t": now, "r": reason}
    if only:
        clauses.append("id = :only")
        params["only"] = only
    if keep:
        clauses.append("id <> :keep")
        params["keep"] = keep
    if device:
        clauses.append("device_id = :dev")
        params["dev"] = device
    rows = db.all_(conn, f"UPDATE sessions SET revoked_at=:t, revoke_reason=:r WHERE {' AND '.join(clauses)} RETURNING id",
                   **params)
    # Access-token rows stay until they expire, so a token of a revoked session answers session_revoked
    # (clear tokens, sign in again) rather than a generic unauthenticated.
    return len(rows)


def login(body: dict) -> dict:
    now = utcnow()
    email = body["email"].strip().lower()
    with db.system() as conn:
        _throttle(conn, "login", email, now, limit("auth.login_attempts_per_15min"))
        acct = db.one(conn, "SELECT * FROM accounts WHERE email=:e", e=email)
    ok = verify_password(acct["password_hash"] if acct else None, body["password"])
    if not ok or acct["status"] in ("locked", "deleted"):
        _record_attempt("login", email, now)
        raise ApiError("credentials_invalid")
    if acct["status"] == "pending_verification":
        raise ApiError("email_unverified")
    dev = body["device"]
    with db.system() as conn:
        acct = db.one(conn, "SELECT * FROM accounts WHERE id=:a FOR UPDATE", a=acct["id"])
        db.exec_(conn, """INSERT INTO devices (account_id, id, name, platform, os_version, app_version, created_at)
                          VALUES (:a, :i, :n, :p, :o, :v, :t)
                          ON CONFLICT (account_id, id) DO UPDATE SET name=EXCLUDED.name, os_version=EXCLUDED.os_version,
                             app_version=EXCLUDED.app_version""",
                 a=acct["id"], i=dev["device_id"], n=dev["name"], p=dev["platform"], o=dev.get("os_version"),
                 v=dev["app_version"], t=now)
        revoke_sessions(conn, acct["id"], "superseded", device=dev["device_id"])
        live = db.all_(conn, """SELECT id FROM sessions WHERE account_id=:a AND revoked_at IS NULL
                                AND absolute_expires_at > :t ORDER BY last_used_at ASC""", a=acct["id"], t=now)
        excess = len(live) - limit("auth.sessions_per_account_max") + 1
        for r in live[:max(0, excess)]:
            revoke_sessions(conn, acct["id"], "session_limit", only=str(r["id"]))
        sid = str(uuid.uuid4())
        absolute = now + dt.timedelta(seconds=limit("auth.refresh_absolute_ttl_s"))
        db.exec_(conn, """INSERT INTO sessions (id, account_id, device_id, created_at, last_used_at, absolute_expires_at,
                                                idle_expires_at) VALUES (:s, :a, :d, :t, :t, :x, :x)""",
                 s=sid, a=acct["id"], d=dev["device_id"], t=now, x=absolute)
        pair = _issue_pair(conn, sid, acct, 1, absolute, now)
        audit(conn, "session.login", account_id=str(acct["id"]), outcome="ok")
        return pair


def refresh(body: dict) -> dict:
    now = utcnow()
    outcome: dict | None = None
    revoked = False
    with db.system() as conn:
        rt = db.one(conn, """SELECT r.*, s.account_id, s.device_id, s.revoked_at AS s_revoked, s.absolute_expires_at
                             FROM refresh_tokens r JOIN sessions s ON s.id = r.session_id
                             WHERE r.token_sha256=:h FOR UPDATE OF r, s""", h=digest(body["refresh_token"]))
        if rt is None:
            raise ApiError("unauthenticated")
        if rt["s_revoked"] is not None:
            raise ApiError("session_revoked")
        if rt["rotated_at"] is not None:
            # Reuse of a rotated token: the whole session family is revoked (SPEC §3).
            revoke_sessions(conn, rt["account_id"], "refresh_reuse", only=str(rt["session_id"]))
            audit(conn, "session.refresh_reuse", account_id=str(rt["account_id"]), outcome="revoked")
            revoked = True
        elif str(rt["device_id"]) != body["device_id"]:
            revoke_sessions(conn, rt["account_id"], "device_mismatch", only=str(rt["session_id"]))
            audit(conn, "session.device_mismatch", account_id=str(rt["account_id"]), outcome="revoked")
            revoked = True
        elif rt["expires_at"] <= now or rt["absolute_expires_at"] <= now:
            raise ApiError("session_revoked")
        else:
            acct = db.one(conn, "SELECT * FROM accounts WHERE id=:a", a=rt["account_id"])
            if acct is None or acct["status"] not in ("active", "deletion_pending"):
                raise ApiError("session_revoked")
            db.exec_(conn, "UPDATE refresh_tokens SET rotated_at=:t WHERE token_sha256=:h", t=now, h=rt["token_sha256"])
            db.exec_(conn, "DELETE FROM access_tokens WHERE session_id=:s", s=rt["session_id"])
            outcome = _issue_pair(conn, str(rt["session_id"]), acct, rt["generation"] + 1, rt["absolute_expires_at"], now)
    if revoked or outcome is None:
        raise ApiError("session_revoked")
    return outcome


def authenticate(authorization: str | None) -> Actor:
    if not authorization or not authorization.startswith("Bearer "):
        raise ApiError("unauthenticated")
    token = authorization[7:].strip()
    if not token.startswith("bbat_") or len(token) > 140:
        raise ApiError("unauthenticated")
    now = utcnow()
    with db.system() as conn:
        row = db.one(conn, """SELECT a.expires_at, s.id AS session_id, s.device_id, s.revoked_at, s.last_used_at,
                                     acc.id AS account_id, acc.status
                              FROM access_tokens a JOIN sessions s ON s.id = a.session_id
                              JOIN accounts acc ON acc.id = s.account_id
                              WHERE a.token_sha256=:h""", h=digest(token))
        if row is None:
            raise ApiError("unauthenticated")
        if row["revoked_at"] is not None or row["status"] not in ("active", "deletion_pending"):
            raise ApiError("session_revoked")
        if row["expires_at"] <= now:
            raise ApiError("token_expired")
        if (now - row["last_used_at"]).total_seconds() > 60:
            db.exec_(conn, "UPDATE sessions SET last_used_at=:t WHERE id=:s", t=now, s=row["session_id"])
    return Actor(str(row["account_id"]), str(row["session_id"]), str(row["device_id"]), row["status"],
                 load_memberships(str(row["account_id"])))


def load_memberships(account_id: str) -> list[dict]:
    with db.scoped(account_id) as conn:
        return db.all_(conn, "SELECT tenant_id, account_id, role, brand_ids, created_at FROM memberships WHERE account_id=:a",
                       a=account_id)


def logout(actor: Actor) -> None:
    with db.system() as conn:
        revoke_sessions(conn, actor.account_id, "logout", only=actor.session_id)
        audit(conn, "session.logout", account_id=actor.account_id, outcome="ok")


# ------------------------------------------------------------------ recovery and password change

def recovery_start(email: str) -> None:
    now = utcnow()
    email = email.strip().lower()
    with db.system() as conn:
        _throttle(conn, "recovery", email, now, limit("auth.login_attempts_per_15min"), record=True)
        acct = db.one(conn, "SELECT id, status FROM accounts WHERE email=:e", e=email)
        if acct and acct["status"] in ("active", "pending_verification", "deletion_pending"):
            _issue_email_token(conn, acct["id"], email, "recovery", limit("auth.recovery_token_ttl_s"), now)


def recovery_complete(token: str, new_password: str) -> None:
    pw = normalize_password(new_password, "/new_password")
    hashed = hash_password(pw)
    now = utcnow()
    with db.system() as conn:
        row = db.one(conn, "SELECT * FROM email_tokens WHERE token_sha256=:h AND purpose='recovery' FOR UPDATE",
                     h=digest(token))
        if row is None or row["used_at"] is not None or row["expires_at"] <= now:
            raise ApiError("recovery_token_invalid")
        acct = db.one(conn, "SELECT status FROM accounts WHERE id=:a FOR UPDATE", a=row["account_id"])
        if acct is None or acct["status"] not in ("active", "pending_verification", "deletion_pending"):
            raise ApiError("recovery_token_invalid")
        db.exec_(conn, "UPDATE email_tokens SET used_at=:t WHERE account_id=:a AND purpose='recovery' AND used_at IS NULL",
                 t=now, a=row["account_id"])
        # Completing recovery proves control of the mailbox, so it also verifies the email.
        db.exec_(conn, """UPDATE accounts SET password_hash=:p, password_changed_at=:t, verified_at=COALESCE(verified_at,:t),
                          status = CASE WHEN status='pending_verification' THEN 'active' ELSE status END WHERE id=:a""",
                 p=hashed, t=now, a=row["account_id"])
        revoke_sessions(conn, row["account_id"], "password_reset")
        mail.consume(conn, "recovery", token)
        audit(conn, "account.password_reset", account_id=str(row["account_id"]), outcome="ok")


def change_password(actor: Actor, body: dict) -> None:
    pw = normalize_password(body["new_password"], "/new_password")
    with db.system() as conn:
        acct = db.one(conn, "SELECT password_hash FROM accounts WHERE id=:a", a=actor.account_id)
    if not verify_password(acct["password_hash"], body["current_password"]):
        raise ApiError("credentials_invalid")
    hashed = hash_password(pw)
    with db.system() as conn:
        db.exec_(conn, "UPDATE accounts SET password_hash=:p, password_changed_at=:t WHERE id=:a",
                 p=hashed, t=utcnow(), a=actor.account_id)
        if body["revoke_other_sessions"]:
            revoke_sessions(conn, actor.account_id, "password_change", keep=actor.session_id)
        audit(conn, "account.password_change", account_id=actor.account_id, outcome="ok")


def list_sessions(actor: Actor) -> dict:
    now = utcnow()
    with db.system() as conn:
        rows = db.all_(conn, """SELECT s.*, d.name, d.platform, d.os_version, d.app_version, d.created_at AS d_created
                                FROM sessions s JOIN devices d ON d.account_id = s.account_id AND d.id = s.device_id
                                WHERE s.account_id=:a AND s.absolute_expires_at > :t
                                ORDER BY s.created_at DESC LIMIT 100""", a=actor.account_id, t=now)
    items = []
    for r in rows:
        dev = {"id": str(r["device_id"]), "name": r["name"], "platform": r["platform"], "app_version": r["app_version"] or "",
               "created_at": ts(r["d_created"])}
        if r["os_version"] is not None:
            dev["os_version"] = r["os_version"]
        items.append({"id": str(r["id"]), "device": dev, "created_at": ts(r["created_at"]),
                      "last_used_at": ts(r["last_used_at"]), "expires_at": ts(r["idle_expires_at"]),
                      "current": str(r["id"]) == actor.session_id, "revoked_at": ts(r["revoked_at"])})
    return {"items": items}


def revoke_session(actor: Actor, session_id: str) -> None:
    with db.system() as conn:
        row = db.one(conn, "SELECT id FROM sessions WHERE id=:s AND account_id=:a", s=session_id, a=actor.account_id)
        if row is None:
            raise ApiError("not_found")
        revoke_sessions(conn, actor.account_id, "remote_revoke", only=session_id)


def me(actor: Actor) -> dict:
    with db.scoped(actor.account_id) as conn:
        acct = db.one(conn, "SELECT * FROM accounts WHERE id=:a", a=actor.account_id)
        rows = db.all_(conn, """SELECT t.*, m.role FROM tenants t JOIN memberships m ON m.tenant_id=t.id
                                WHERE m.account_id=:a ORDER BY t.created_at, t.id""", a=actor.account_id)
        ms = db.all_(conn, "SELECT * FROM memberships WHERE account_id=:a ORDER BY created_at", a=actor.account_id)
    return {"account": account_json(acct),
            "tenants": [{"id": str(t["id"]), "kind": t["kind"], "name": t["name"], "role": t["role"],
                         "created_at": ts(t["created_at"])} for t in rows],
            "memberships": [membership_json(m) for m in ms],
            "session_id": actor.session_id}


def membership_json(m) -> dict:
    return {"tenant_id": str(m["tenant_id"]), "account_id": str(m["account_id"]), "role": m["role"],
            "brand_ids": [str(b) for b in m["brand_ids"]] if m["brand_ids"] is not None else None,
            "created_at": ts(m["created_at"])}


def audit(conn, action: str, *, account_id=None, tenant_id=None, workspace_id=None, brand_id=None, target_kind=None,
          target_id=None, rev=None, outcome: str = "ok", trace_id=None) -> None:
    db.exec_(conn, """INSERT INTO audit_log (at, account_id, tenant_id, workspace_id, brand_id, action, target_kind,
                                             target_id, rev, outcome, trace_id)
                      VALUES (:at, :a, :t, :w, :b, :ac, :tk, :ti, :r, :o, :tr)""",
             at=utcnow(), a=account_id, t=tenant_id, w=workspace_id, b=brand_id, ac=action, tk=target_kind,
             ti=target_id, r=rev, o=outcome, tr=trace_id)
