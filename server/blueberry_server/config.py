"""Server configuration (pydantic-settings, environment prefix BLUEBERRY_) and the contract limits table.

Effective limits start from contracts/v1/policy/limits.v1.json defaults; an override may only lower or raise a value
within its hard ceiling (SPEC §5.1). Nothing here selects production hosting or a provider (O-19)."""
from __future__ import annotations

import functools
import json
import pathlib

from pydantic import Field
from pydantic_settings import BaseSettings, SettingsConfigDict

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]


class Settings(BaseSettings):
    model_config = SettingsConfigDict(env_prefix="BLUEBERRY_", extra="ignore")

    environment: str = Field("development", pattern="^(development|test|ci)$")
    contract_dir: pathlib.Path = REPO_ROOT / "contracts" / "v1"

    # Application role: NOSUPERUSER, NOBYPASSRLS. Every scoped table has FORCE ROW LEVEL SECURITY.
    database_url: str = "postgresql+psycopg://blueberry_app:blueberry_app_dev@127.0.0.1:5432/blueberry"
    # Owner role used only by Alembic migrations.
    migration_database_url: str = "postgresql+psycopg://blueberry_owner:blueberry_owner_dev@127.0.0.1:5432/blueberry"
    db_pool_size: int = 10

    redis_url: str = "redis://127.0.0.1:6379/0"
    celery_broker_url: str | None = None

    # S3-compatible private object storage. The internal endpoint is used by the server; the public origin (https,
    # advertised in /capabilities.storage_origins) is where signed URLs point.
    s3_endpoint: str = "https://127.0.0.1:18333"
    s3_public_origin: str = "https://127.0.0.1:18333"
    s3_bucket: str = "blueberry-dev"
    s3_region: str = "us-east-1"
    s3_access_key: str = "bbdevaccess"
    s3_secret_key: str = "bbdevsecret-not-a-real-secret"
    s3_ca_bundle: str | None = None

    # HMAC key for opaque, signed, query-bound cursors. Development default only; CI/test set their own.
    cursor_key: str = "dev-cursor-key-not-secret"

    # Mail delivery: 'capture' writes messages to the dev_mail_capture table (deterministic test delivery). There is
    # NO real email provider in Phase 03; 'disabled' drops messages. No other value exists.
    mail_delivery: str = Field("capture", pattern="^(capture|disabled)$")

    # Limit overrides as JSON object {"auth.access_ttl_s": 60, ...}; checked against ceilings.
    limit_overrides: str = "{}"

    sse_poll_interval_ms: int = 250
    # R5 (PH03-F02): bounded PostgreSQL waits for every application/worker connection. transaction_timeout (PG >= 17)
    # stays below the idempotency in-progress lease (60 s, QA-O7) so an effect transaction can never outlive the lease
    # that protects it. Job-row transactions additionally get lease-derived limits (jobs.job_tx).
    db_statement_timeout_ms: int = 30000
    db_lock_timeout_ms: int = 10000
    db_idle_in_transaction_timeout_ms: int = 30000
    db_transaction_timeout_ms: int = 45000
    job_lease_s: int = 30
    worker_id: str = "worker"
    argon2_time_cost: int = 3
    argon2_memory_kib: int = 65536


@functools.lru_cache
def settings() -> Settings:
    return Settings()


@functools.lru_cache
def limits_table() -> dict:
    with open(settings().contract_dir / "policy" / "limits.v1.json", encoding="utf-8") as f:
        return json.load(f)


@functools.lru_cache
def limits() -> dict[str, int]:
    table = limits_table()["limits"]
    out = {k: v["default"] for k, v in table.items()}
    overrides = json.loads(settings().limit_overrides or "{}")
    for k, v in overrides.items():
        if k not in table:
            raise ValueError(f"unknown limit {k}")
        if not isinstance(v, int) or v < 0 or v > table[k]["ceiling"]:
            raise ValueError(f"limit {k}={v!r} outside 0..{table[k]['ceiling']}")
        out[k] = v
    return out


def limit(name: str) -> int:
    return limits()[name]
