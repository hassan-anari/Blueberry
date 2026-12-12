"""Credential primitives: Argon2id password hashing (NFC, 12..128 code points), opaque random tokens and their
SHA-256 digests. Only digests are persisted (policy/limits.v1.json security_defaults.tokens)."""
from __future__ import annotations

import hashlib
import secrets
import unicodedata

from argon2 import PasswordHasher
from argon2.exceptions import InvalidHashError, VerificationError, VerifyMismatchError

from .config import limit, settings
from .problems import ApiError

_hasher: PasswordHasher | None = None


def hasher() -> PasswordHasher:
    global _hasher
    if _hasher is None:
        s = settings()
        _hasher = PasswordHasher(time_cost=s.argon2_time_cost, memory_cost=s.argon2_memory_kib, parallelism=1)
    return _hasher


def normalize_password(pw: str, pointer: str = "/password") -> str:
    n = unicodedata.normalize("NFC", pw)
    count = len(n)
    if count < limit("auth.password_min_chars"):
        raise ApiError("validation_failed", errors_=[{"pointer": pointer, "code": "too_short"}])
    if count > limit("auth.password_max_chars"):
        raise ApiError("validation_failed", errors_=[{"pointer": pointer, "code": "too_long"}])
    return n


def hash_password(pw: str) -> str:
    return hasher().hash(pw)


_DUMMY: str | None = None


def verify_password(stored: str | None, pw: str) -> bool:
    """Constant work whether or not the account exists (identical timing class for unknown email)."""
    global _DUMMY
    if stored is None:
        if _DUMMY is None:
            _DUMMY = hasher().hash(secrets.token_urlsafe(16))
        stored = _DUMMY
        try:
            hasher().verify(stored, unicodedata.normalize("NFC", pw))
        except (VerificationError, InvalidHashError):
            pass
        return False
    try:
        return hasher().verify(stored, unicodedata.normalize("NFC", pw))
    except (VerifyMismatchError, VerificationError, InvalidHashError):
        return False


def new_token(prefix: str) -> str:
    # 32 random bytes = 256 bits, base64url without padding = 43 chars (contract: ^bbat_[A-Za-z0-9_-]{43,128}$)
    return prefix + secrets.token_urlsafe(32)


def new_code() -> str:
    return secrets.token_urlsafe(32)          # 43 chars, matches TokenRedeem ^[A-Za-z0-9_-]{32,256}$


def digest(value: str) -> str:
    return hashlib.sha256(value.encode("utf-8")).hexdigest()
