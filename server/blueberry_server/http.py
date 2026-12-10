"""HTTP helpers shared by the routers: bounded JSON bodies validated with the writer schemas, header parsing,
idempotency keys, If-Match / If-None-Match, pagination limits and opaque signed cursors."""
from __future__ import annotations

import base64
import hashlib
import hmac
import json
import re

from fastapi import Request
from fastapi.responses import JSONResponse, Response

from .config import limit, settings
from .contract import writer
from .problems import ApiError

IDEMPOTENCY_RE = re.compile(r"^[A-Za-z0-9._:-]{1,191}$")
IF_MATCH_RE = re.compile(r'^"rev-([1-9][0-9]{0,15})"$')
UUID_RE = re.compile(r"^[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}$")
NIL_UUID = "00000000-0000-0000-0000-000000000000"


async def read_json(request: Request, max_bytes: int | None = None):
    max_bytes = max_bytes or limit("http.json_body_max_bytes")
    declared = request.headers.get("content-length")
    if declared and declared.isdigit() and int(declared) > max_bytes:
        raise ApiError("payload_too_large")
    chunks, size = [], 0
    async for chunk in request.stream():
        size += len(chunk)
        if size > max_bytes:
            raise ApiError("payload_too_large")
        chunks.append(chunk)
    raw = b"".join(chunks)
    ctype = request.headers.get("content-type", "")
    if raw and not ctype.split(";")[0].strip().lower() in ("application/json", "application/merge-patch+json"):
        raise ApiError("unsupported_media_type")
    try:
        return json.loads(raw.decode("utf-8")) if raw else None
    except (UnicodeDecodeError, json.JSONDecodeError):
        raise ApiError("invalid_request", "body is not valid UTF-8 JSON")


def _pointer(path) -> str:
    return "".join("/" + str(p).replace("~", "~0").replace("/", "~1") for p in path)


def validate_request(operation_id: str, body) -> None:
    if body is None:
        raise ApiError("invalid_request", "request body required")
    v = writer().request_validator(operation_id)
    errs = sorted(v.iter_errors(body), key=lambda e: list(e.absolute_path))
    if errs:
        raise ApiError("validation_failed", errors_=[{"pointer": _pointer(e.absolute_path), "code": _code(e)} for e in errs[:50]])


def validate_ref(target: str, value, pointer_prefix: str = "") -> list[dict]:
    v = writer().ref_validator(target)
    return [{"pointer": pointer_prefix + _pointer(e.absolute_path), "code": _code(e)} for e in v.iter_errors(value)][:50]


def _code(err) -> str:
    return re.sub(r"[^a-z0-9_]", "_", str(err.validator).lower())[:64] or "invalid"


def uuid_param(value: str) -> str:
    if not UUID_RE.match(value or "") or value == NIL_UUID:
        raise ApiError("invalid_request", "malformed id")
    return value


def idempotency_key(request: Request, required: bool = True) -> str | None:
    key = request.headers.get("idempotency-key")
    if key is None:
        if required:
            raise ApiError("invalid_request", "Idempotency-Key header required")
        return None
    if not IDEMPOTENCY_RE.match(key):
        raise ApiError("invalid_request", "malformed Idempotency-Key")
    return key


def if_match(request: Request) -> int | None:
    v = request.headers.get("if-match")
    if v is None:
        return None
    m = IF_MATCH_RE.match(v)
    if not m:
        raise ApiError("invalid_request", "malformed If-Match")
    return int(m.group(1))


def etag(rev: int) -> str:
    return f'"rev-{rev}"'


def page_limit(value: int | None) -> int:
    if value is None:
        return limit("page.limit_default")
    if value < 1 or value > 200:
        raise ApiError("invalid_request", "limit out of range")
    return value


# ---- opaque, signed, query-bound cursors (SPEC §5.1)

def _mac(payload: bytes) -> bytes:
    return hmac.new(settings().cursor_key.encode(), payload, hashlib.sha256).digest()[:16]


def encode_cursor(binding: str, state: dict) -> str:
    payload = json.dumps({"b": hashlib.sha256(binding.encode()).hexdigest()[:24], "s": state},
                         separators=(",", ":")).encode()
    return base64.urlsafe_b64encode(_mac(payload) + payload).decode().rstrip("=")


def decode_cursor(binding: str, cursor: str | None) -> dict | None:
    if cursor is None:
        return None
    if not re.match(r"^[A-Za-z0-9_-]{1,512}$", cursor):
        raise ApiError("invalid_request", "malformed cursor")
    try:
        raw = base64.urlsafe_b64decode(cursor + "=" * (-len(cursor) % 4))
        mac, payload = raw[:16], raw[16:]
        if not hmac.compare_digest(mac, _mac(payload)):
            raise ValueError
        doc = json.loads(payload)
        if doc["b"] != hashlib.sha256(binding.encode()).hexdigest()[:24]:
            raise ValueError
        return doc["s"]
    except (ValueError, KeyError, json.JSONDecodeError):
        raise ApiError("invalid_request", "cursor is not valid for this query")


def json_response(body, status: int = 200, headers: dict | None = None) -> JSONResponse:
    return JSONResponse(body, status_code=status, headers=headers)


def empty(status: int = 204, headers: dict | None = None) -> Response:
    return Response(status_code=status, headers=headers)
