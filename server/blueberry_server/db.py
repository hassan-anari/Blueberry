"""PostgreSQL access (SQLAlchemy 2 Core over psycopg 3).

The application connects as a NOSUPERUSER/NOBYPASSRLS role. Every transaction that touches tenant data runs inside
`scoped()`, which sets `app.account_id` with SET LOCAL semantics, so PostgreSQL row-level security evaluates the
actor's memberships (SPEC §3, defence in depth). `system()` runs without an actor: RLS-protected tables are then
invisible (default deny); it is used only for identity tables that have no tenant scope."""
from __future__ import annotations

import contextlib
import functools
import uuid

from sqlalchemy import create_engine, event, text
from sqlalchemy.engine import Connection, Engine

from .config import settings


@functools.lru_cache
def engine() -> Engine:
    s = settings()
    eng = create_engine(s.database_url, pool_size=s.db_pool_size, max_overflow=s.db_pool_size, pool_pre_ping=True,
                        future=True)
    event.listen(eng, "connect", _session_limits)
    return eng


def _session_limits(dbapi_conn, _record) -> None:
    """R5: no application or worker session may wait, run or sit in a transaction without bound (PostgreSQL defaults
    are 0 = forever). A frozen process (SIGSTOP, VM pause, GC stall, half-open TCP) therefore loses its transaction and
    row locks after db_idle_in_transaction_timeout_ms at the latest; job-row transactions use tighter, lease-derived
    limits (jobs.job_tx)."""
    s = settings()
    cur = dbapi_conn.cursor()
    try:
        cur.execute(f"SET statement_timeout = {int(s.db_statement_timeout_ms)}")
        cur.execute(f"SET lock_timeout = {int(s.db_lock_timeout_ms)}")
        cur.execute(f"SET idle_in_transaction_session_timeout = {int(s.db_idle_in_transaction_timeout_ms)}")
        cur.execute("SHOW server_version_num")
        if int(cur.fetchone()[0]) >= 170000:
            cur.execute(f"SET transaction_timeout = {int(s.db_transaction_timeout_ms)}")
        dbapi_conn.commit()
    finally:
        cur.close()


def reset_engine():
    if engine.cache_info().currsize:
        engine().dispose()
    engine.cache_clear()


@contextlib.contextmanager
def system():
    with engine().begin() as conn:
        conn.execute(text("SELECT set_config('app.account_id', '', true)"))
        yield conn


@contextlib.contextmanager
def scoped(account_id: str | uuid.UUID, *, idle_ms: int | None = None, lock_ms: int | None = None):
    with engine().begin() as conn:
        if idle_ms is not None:
            conn.execute(text("SELECT set_config('idle_in_transaction_session_timeout', :v, true)"), {"v": str(int(idle_ms))})
        if lock_ms is not None:
            conn.execute(text("SELECT set_config('lock_timeout', :v, true)"), {"v": str(int(lock_ms))})
        set_actor(conn, account_id)
        yield conn


def set_actor(conn: Connection, account_id) -> None:
    conn.execute(text("SELECT set_config('app.account_id', :a, true)"), {"a": str(account_id)})


def one(conn: Connection, sql: str, **params):
    return conn.execute(text(sql), params).mappings().first()


def all_(conn: Connection, sql: str, **params):
    return list(conn.execute(text(sql), params).mappings())


def exec_(conn: Connection, sql: str, **params):
    return conn.execute(text(sql), params)
