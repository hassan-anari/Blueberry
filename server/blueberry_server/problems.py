"""application/problem+json (common.v1.json Problem) from the error catalogue policy/errors.v1.json.

A Problem never carries tokens, stacks, upstream payloads or out-of-scope facts (SPEC §5.1)."""
from __future__ import annotations

import datetime as dt
import secrets

from .contract import errors


def utcnow() -> dt.datetime:
    now = dt.datetime.now(dt.timezone.utc)
    return now.replace(microsecond=(now.microsecond // 1000) * 1000)


def ts(value: dt.datetime | None) -> str | None:
    """RFC 3339 UTC with millisecond precision and Z (SPEC §2 Time)."""
    if value is None:
        return None
    v = value.astimezone(dt.timezone.utc)
    ms = v.microsecond // 1000
    base = v.strftime("%Y-%m-%dT%H:%M:%S")
    return f"{base}.{ms:03d}Z" if ms else f"{base}Z"


def new_trace_id() -> str:
    return secrets.token_hex(16)


def problem(code: str, trace_id: str | None = None, detail: str | None = None, **extra) -> dict:
    e = errors()[code]
    p = {"type": f"urn:blueberry:problem:{code}", "title": code.replace("_", " ").capitalize(), "status": e["status"],
         "code": code, "trace_id": trace_id or new_trace_id(), "retryable": e["retryable"]}
    if detail:
        p["detail"] = detail[:1000]
    for k, v in extra.items():
        if v is not None:
            p[k] = v
    return p


class ApiError(Exception):
    """Raised anywhere in request handling; rendered as a Problem by the app's exception handler."""

    def __init__(self, code: str, detail: str | None = None, *, errors_: list | None = None, current: dict | None = None,
                 retry_after_s: int | None = None, headers: dict | None = None):
        super().__init__(code)
        self.code = code
        self.detail = detail
        self.errors = errors_
        self.current = current
        self.retry_after_s = retry_after_s
        self.headers = headers or {}

    @property
    def status(self) -> int:
        return errors()[self.code]["status"]

    def body(self, trace_id: str) -> dict:
        return problem(self.code, trace_id, self.detail, errors=self.errors[:50] if self.errors else None,
                       current=self.current, retry_after_s=self.retry_after_s)
