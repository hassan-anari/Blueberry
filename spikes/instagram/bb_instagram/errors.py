"""Provider error taxonomy and mapping.

Maps Graph API error payloads to a small set of categories the domain acts on.
Codes are taken from Meta's public Graph API / Instagram Platform error
references (see INSTAGRAM_CAPABILITY_MATRIX.md, evidence URLs). Unknown codes
map to UNKNOWN and are NEVER treated as retry-safe for side-effecting calls.
"""
from __future__ import annotations

from dataclasses import dataclass
from enum import Enum


class ErrorCategory(str, Enum):
    AUTH_EXPIRED = "AUTH_EXPIRED"          # token expired / invalidated -> reconnect
    AUTH_REVOKED = "AUTH_REVOKED"          # user removed app / changed password
    PERMISSION = "PERMISSION"              # missing scope / not approved / not eligible
    RATE_LIMIT = "RATE_LIMIT"              # app, user or BUC throttling
    PUBLISH_LIMIT = "PUBLISH_LIMIT"        # 24h content publishing quota reached
    MEDIA_NOT_READY = "MEDIA_NOT_READY"    # container still processing
    INVALID_MEDIA = "INVALID_MEDIA"        # spec violation (format, ratio, size)
    CONTAINER_EXPIRED = "CONTAINER_EXPIRED"
    POLICY = "POLICY"                      # messaging window / policy restriction
    NOT_FOUND = "NOT_FOUND"
    TRANSIENT = "TRANSIENT"                # 5xx / is_transient / code 1, 2
    TIMEOUT = "TIMEOUT"                    # no response: outcome AMBIGUOUS
    INVALID_REQUEST = "INVALID_REQUEST"
    UNKNOWN = "UNKNOWN"


RETRYABLE = {ErrorCategory.RATE_LIMIT, ErrorCategory.MEDIA_NOT_READY, ErrorCategory.TRANSIENT}


@dataclass
class ProviderError(Exception):
    category: ErrorCategory
    message: str = ""
    code: int | None = None
    subcode: int | None = None
    http_status: int | None = None
    fbtrace_id: str | None = None
    ambiguous: bool = False  # True when the side effect may or may not have happened

    def __str__(self) -> str:
        return f"{self.category.value} code={self.code} subcode={self.subcode} {self.message}"

    @property
    def retryable(self) -> bool:
        return self.category in RETRYABLE


# subcodes observed in Instagram content publishing error docs
# Source: https://developers.facebook.com/docs/instagram-platform/instagram-graph-api/reference/error-codes
_PUBLISH_SUBCODES_INVALID_MEDIA = {2207004, 2207005, 2207009, 2207010, 2207023, 2207026, 2207028,
                                   2207040, 2207052, 2207057, 2207073}
_PUBLISH_SUBCODES_TRANSIENT = {2207001, 2207003, 2207032, 2207053}
_PUBLISH_SUBCODE_NOT_READY = 2207027
_PUBLISH_SUBCODES_EXPIRED = {2207008, 2207020}
_PUBLISH_SUBCODE_LIMIT = 2207042
_POLICY_SUBCODES = {2207050, 2207051}  # account restricted / suspected spam: never auto-retry


def classify(http_status: int, body: dict | None) -> ProviderError:
    err = (body or {}).get("error") or {}
    code = err.get("code")
    sub = err.get("error_subcode")
    msg = str(err.get("message", ""))[:300]
    trace = err.get("fbtrace_id")

    def mk(cat: ErrorCategory) -> ProviderError:
        return ProviderError(cat, msg, code, sub, http_status, trace)

    if code in (190, 102):
        if sub in (458, 460):  # app not installed / password changed
            return mk(ErrorCategory.AUTH_REVOKED)
        return mk(ErrorCategory.AUTH_EXPIRED)
    if sub in _POLICY_SUBCODES or code == 368:  # spam / restricted: checked before throttling codes
        return mk(ErrorCategory.POLICY)
    if code in (4, 17, 32, 341, 613) or (code is not None and 80000 <= code <= 80099):
        return mk(ErrorCategory.RATE_LIMIT)
    if code == 9 and sub == _PUBLISH_SUBCODE_LIMIT:
        return mk(ErrorCategory.PUBLISH_LIMIT)
    if code == 9007 or sub == _PUBLISH_SUBCODE_NOT_READY:
        return mk(ErrorCategory.MEDIA_NOT_READY)
    if sub in _PUBLISH_SUBCODES_EXPIRED:
        return mk(ErrorCategory.CONTAINER_EXPIRED)
    if sub in _POLICY_SUBCODES or code == 368:
        return mk(ErrorCategory.POLICY)
    if sub in _PUBLISH_SUBCODES_TRANSIENT:
        return mk(ErrorCategory.TRANSIENT)
    if sub in _PUBLISH_SUBCODES_INVALID_MEDIA or code == 36003:
        return mk(ErrorCategory.INVALID_MEDIA)
    if code in (10, 200) or (code is not None and 200 <= code <= 299):
        return mk(ErrorCategory.PERMISSION)
    if code == 551 or code == 2018278 or sub == 2534022:  # messaging outside allowed window
        return mk(ErrorCategory.POLICY)
    if sub == 2207006 or (code == 100 and http_status == 404):
        return mk(ErrorCategory.NOT_FOUND)
    if code in (1, 2) or err.get("is_transient") or http_status >= 500:
        return mk(ErrorCategory.TRANSIENT)
    if code == 100:
        return mk(ErrorCategory.INVALID_REQUEST)
    return mk(ErrorCategory.UNKNOWN)
