"""Idempotency-Key handling (SPEC §5.1, §4.3).

A key is registered as in progress in its own committed transaction before the effect runs, so a late copy of the
same request observes `idempotency_in_progress` (or, once finished, the stored response) instead of running twice.
The final response is written in the SAME transaction as the effect: either both commit or neither does. If the
process dies mid-effect the transaction rolls back and the in-progress lease expires, after which the key may be
claimed again — the effect provably did not commit."""
from __future__ import annotations

import datetime as dt
import json

from fastapi.responses import JSONResponse, Response

from . import db
from .config import limit
from .contract import errors, sha256_of
from .problems import ApiError, utcnow

LEASE_S = 60
_STORED_HEADERS = ("etag", "location", "blueberry-sync-seq")


def claim(account_id: str, scope: str, key: str, fingerprint: str, now: dt.datetime | None = None):
    """Returns None when this caller now owns the key, or a stored (status, body, headers) to replay."""
    now = now or utcnow()
    expires = now + dt.timedelta(days=limit("idempotency.retention_days"))
    with db.scoped(account_id) as conn:
        row = db.one(conn, """
            INSERT INTO idempotency_records (account_id, scope, key, fingerprint, state, lease_until, created_at, expires_at)
            VALUES (:a, :s, :k, :f, 'in_progress', :lease, :now, :exp)
            ON CONFLICT (account_id, scope, key) DO NOTHING RETURNING key""",
                     a=account_id, s=scope, k=key, f=fingerprint, lease=now + dt.timedelta(seconds=LEASE_S), now=now,
                     exp=expires)
        if row:
            return None
        rec = db.one(conn, "SELECT * FROM idempotency_records WHERE account_id=:a AND scope=:s AND key=:k FOR UPDATE",
                     a=account_id, s=scope, k=key)
        if rec["expires_at"] <= now:
            db.exec_(conn, """UPDATE idempotency_records SET fingerprint=:f, state='in_progress', lease_until=:lease,
                              status_code=NULL, response=NULL, created_at=:now, expires_at=:exp
                              WHERE account_id=:a AND scope=:s AND key=:k""",
                     f=fingerprint, lease=now + dt.timedelta(seconds=LEASE_S), now=now, exp=expires, a=account_id,
                     s=scope, k=key)
            return None
        if rec["fingerprint"] != fingerprint:
            raise ApiError("idempotency_key_reused")
        if rec["state"] == "done":
            stored = rec["response"]
            return rec["status_code"], stored.get("body"), stored.get("headers") or {}
        if rec["lease_until"] and rec["lease_until"] > now:
            raise ApiError("idempotency_in_progress", retry_after_s=1)
        db.exec_(conn, "UPDATE idempotency_records SET lease_until=:lease WHERE account_id=:a AND scope=:s AND key=:k",
                 lease=now + dt.timedelta(seconds=LEASE_S), a=account_id, s=scope, k=key)
        return None


def finish(conn, account_id: str, scope: str, key: str, status: int, body, headers: dict | None = None):
    hdrs = {k: v for k, v in (headers or {}).items() if k.lower() in _STORED_HEADERS}
    db.exec_(conn, """UPDATE idempotency_records SET state='done', lease_until=NULL, status_code=:st,
                      response=CAST(:r AS jsonb) WHERE account_id=:a AND scope=:s AND key=:k""",
             st=status, r=json.dumps({"body": body, "headers": hdrs}), a=account_id, s=scope, k=key)


def release(account_id: str, scope: str, key: str):
    with db.scoped(account_id) as conn:
        db.exec_(conn, "DELETE FROM idempotency_records WHERE account_id=:a AND scope=:s AND key=:k AND state='in_progress'",
                 a=account_id, s=scope, k=key)


_NOT_STORED = {"idempotency_in_progress", "idempotency_key_reused", "rate_limited", "service_unavailable",
               "internal_error", "unauthenticated", "token_expired", "session_revoked"}


def run(account_id: str, scope: str, key: str, request_doc, effect, *, conn_factory=None):
    """effect(conn) -> (status, body, headers). Executes once per (account, scope, key)."""
    fp = sha256_of(request_doc)
    replay = claim(account_id, scope, key, fp)
    if replay is not None:
        return _response(*replay)
    factory = conn_factory or (lambda: db.scoped(account_id))
    try:
        with factory() as conn:
            try:
                status, body, headers = effect(conn)
            except ApiError as e:
                if e.code in _NOT_STORED or errors()[e.code]["retryable"]:
                    raise
                status, body, headers = e.status, {"__problem__": e.code, "detail": e.detail, "errors": e.errors,
                                                   "current": e.current}, {}
                # Deterministic refusal: record it so a retry with the same key gets the same answer. The effect's
                # own writes are discarded by raising after the record is stored in a separate transaction below.
                raise _Stored(status, body)
            finish(conn, account_id, scope, key, status, body, headers)
        return _response(status, body, headers)
    except _Stored as s:
        with db.scoped(account_id) as conn:
            finish(conn, account_id, scope, key, s.status, s.body, {})
        return _response(s.status, s.body, {})
    except BaseException:
        release(account_id, scope, key)
        raise


class _Stored(Exception):
    def __init__(self, status, body):
        self.status, self.body = status, body


def _response(status, body, headers):
    if isinstance(body, dict) and "__problem__" in body:
        raise ApiError(body["__problem__"], body.get("detail"), errors_=body.get("errors"), current=body.get("current"))
    if body is None:
        return Response(status_code=status, headers=headers)
    return JSONResponse(body, status_code=status, headers=headers)
