"""Integration test harness: a real PostgreSQL database (fresh per session, migrated by Alembic as the owner role),
the application role under FORCE RLS, Redis, the S3-compatible store over TLS, and the API served by a real uvicorn
server on a loopback port. Nothing here mocks persistence, isolation or HTTP."""
from __future__ import annotations

import os
import pathlib
import socket
import threading
import time
import uuid

# ---- environment before any blueberry_server import
PG_HOST = os.environ.get("BB_TEST_PG_HOST", "127.0.0.1")
PG_PORT = os.environ.get("BB_TEST_PG_PORT", "5432")
PG_ADMIN = os.environ.get("BB_TEST_PG_ADMIN_URL", f"postgresql+psycopg://postgres:postgres@{PG_HOST}:{PG_PORT}/postgres")
DB_NAME = os.environ.get("BB_TEST_DB", "blueberry_test")
os.environ.setdefault("BLUEBERRY_ENVIRONMENT", "test")
os.environ.setdefault("BLUEBERRY_DATABASE_URL", f"postgresql+psycopg://blueberry_app:blueberry_app_dev@{PG_HOST}:{PG_PORT}/{DB_NAME}")
os.environ.setdefault("BLUEBERRY_MIGRATION_DATABASE_URL",
                      f"postgresql+psycopg://blueberry_owner:blueberry_owner_dev@{PG_HOST}:{PG_PORT}/{DB_NAME}")
os.environ.setdefault("BLUEBERRY_ARGON2_TIME_COST", "1")
os.environ.setdefault("BLUEBERRY_ARGON2_MEMORY_KIB", "8192")
os.environ.setdefault("BLUEBERRY_CURSOR_KEY", "test-cursor-key")
os.environ.setdefault("BLUEBERRY_SSE_POLL_INTERVAL_MS", "50")
os.environ.setdefault("BLUEBERRY_S3_BUCKET", f"bb-test-{uuid.uuid4().hex[:8]}")
for k in ("NO_PROXY", "no_proxy"):
    os.environ[k] = ",".join(filter(None, [os.environ.get(k, ""), "127.0.0.1", "localhost"]))

import httpx  # noqa: E402
import pytest  # noqa: E402
from sqlalchemy import create_engine, text  # noqa: E402

SERVER_DIR = pathlib.Path(__file__).resolve().parents[1]


def _admin_engine():
    return create_engine(PG_ADMIN, isolation_level="AUTOCOMMIT", future=True)


def _recreate_database():
    eng = _admin_engine()
    with eng.connect() as c:
        c.execute(text(f'DROP DATABASE IF EXISTS "{DB_NAME}" WITH (FORCE)'))
        for role, bypass in (("blueberry_owner", "BYPASSRLS"), ("blueberry_app", "NOBYPASSRLS")):
            if not c.execute(text("SELECT 1 FROM pg_roles WHERE rolname=:r"), {"r": role}).first():
                c.execute(text(f"CREATE ROLE {role} LOGIN PASSWORD '{role}_dev' NOSUPERUSER {bypass}"))
        c.execute(text(f'CREATE DATABASE "{DB_NAME}" OWNER blueberry_owner'))
    eng.dispose()
    db_eng = create_engine(PG_ADMIN.rsplit("/", 1)[0] + f"/{DB_NAME}", isolation_level="AUTOCOMMIT", future=True)
    with db_eng.connect() as c:
        c.execute(text("ALTER SCHEMA public OWNER TO blueberry_owner"))
    db_eng.dispose()


def _migrate():
    from alembic import command
    from alembic.config import Config
    cfg = Config(str(SERVER_DIR / "alembic.ini"))
    cfg.set_main_option("script_location", str(SERVER_DIR / "migrations"))
    command.upgrade(cfg, "head")


@pytest.fixture(scope="session")
def database():
    _recreate_database()
    _migrate()
    yield
    from blueberry_server import db
    db.reset_engine()


@pytest.fixture(scope="session")
def owner_engine(database):
    """The owner role (test-only inspection and fixture setup the API does not expose, such as team memberships)."""
    eng = create_engine(os.environ["BLUEBERRY_MIGRATION_DATABASE_URL"], future=True)
    yield eng
    eng.dispose()


def s3_available() -> bool:
    try:
        from blueberry_server import objects
        objects.ensure_bucket()
        return True
    except Exception:  # noqa: BLE001
        return False


@pytest.fixture(scope="session")
def s3(database):
    if not s3_available():
        if os.environ.get("BB_TEST_REQUIRE_S3") == "1":
            pytest.fail("S3-compatible store required (BB_TEST_REQUIRE_S3=1) but unreachable")
        pytest.skip("S3-compatible store not reachable")
    from blueberry_server import objects
    return objects


TABLES = ["dev_mail_capture", "auth_attempts", "access_tokens", "refresh_tokens", "sessions", "devices", "email_tokens",
          "invites", "idempotency_records", "audit_log", "derived_index", "upload_consents", "objects", "events",
          "stream_heads", "jobs", "outbox", "entity_revisions", "purge_markers", "entity_heads", "brands",
          "workspace_links", "deletion_requests", "deletion_log", "memberships", "tenants", "accounts"]


@pytest.fixture(autouse=True)
def clean(request, database):
    if "nodb" in request.keywords:
        yield
        return
    eng = create_engine(os.environ["BLUEBERRY_MIGRATION_DATABASE_URL"], future=True)
    with eng.begin() as c:
        c.execute(text("SET LOCAL app.purge = 'on'"))
        c.execute(text("TRUNCATE " + ", ".join(TABLES) + " CASCADE"))
    eng.dispose()
    yield


class _Server(threading.Thread):
    def __init__(self, port):
        super().__init__(daemon=True)
        import uvicorn
        from blueberry_server.main import app
        self.server = uvicorn.Server(uvicorn.Config(app, host="127.0.0.1", port=port, log_level="warning",
                                                    timeout_graceful_shutdown=1))

    def run(self):
        self.server.run()


@pytest.fixture(scope="session")
def base_url(database):
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        port = s.getsockname()[1]
    srv = _Server(port)
    srv.start()
    url = f"http://127.0.0.1:{port}"
    for _ in range(100):
        try:
            if httpx.get(url + "/healthz", timeout=1).status_code == 200:
                break
        except httpx.HTTPError:
            time.sleep(0.1)
    yield url
    srv.server.should_exit = True
    srv.join(timeout=5)


@pytest.fixture
def http(base_url):
    with httpx.Client(base_url=base_url + "/api/v1", timeout=30) as c:
        yield c


from helpers import Api  # noqa: E402


@pytest.fixture
def api(http, owner_engine):
    return Api(http, owner_engine)
