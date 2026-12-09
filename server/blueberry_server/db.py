"""PostgreSQL access (SQLAlchemy 2 Core over psycopg 3).

The application connects as a NOSUPERUSER/NOBYPASSRLS role. Every transaction that touches tenant data runs inside
`scoped()`, which sets `app.account_id` with SET LOCAL semantics, so PostgreSQL row-level security evaluates the
actor's memberships (SPEC §3, defence in depth). `system()` runs without an actor: RLS-protected tables are then
invisible (default deny); it is used only for identity tables that have no tenant scope."""
from __future__ import annotations

import contextlib
import functools
import uuid

from sqlalchemy import create_engine, text
from sqlalchemy.engine import Connection, Engine

from .config import settings


@functools.lru_cache
def engine() -> Engine:
    s = settings()
    return create_engine(s.database_url, pool_size=s.db_pool_size, max_overflow=s.db_pool_size, pool_pre_ping=True,
                         future=True)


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
def scoped(account_id: str | uuid.UUID):
    with engine().begin() as conn:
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
