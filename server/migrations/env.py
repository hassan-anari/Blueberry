"""Alembic environment: migrations are explicit SQL (DDL, RLS policies, triggers) run as the owner role."""
from alembic import context
from sqlalchemy import create_engine

from blueberry_server.config import settings


def run_migrations_online():
    url = context.config.attributes.get("url") or settings().migration_database_url
    connectable = create_engine(url, future=True)
    with connectable.connect() as connection:
        context.configure(connection=connection, target_metadata=None, transaction_per_migration=True)
        with context.begin_transaction():
            context.run_migrations()


if context.is_offline_mode():
    raise SystemExit("offline mode is not supported; migrations need a live database")
run_migrations_online()
