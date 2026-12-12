"""Agent namespace foundations: bounded transactions, scope resolution and owner checks.

Every Agent transaction runs under the actor's RLS scope (db.scoped) and sets per-transaction lock, statement and
idle-in-transaction timeouts, so a frozen worker or request can never hold an Agent row lock indefinitely (this is the
Agent-side share of Phase 03 finding QA-F5 / remediation R5; the Phase 03 job code itself is left to that
remediation)."""
from __future__ import annotations

import contextlib
import uuid

from .. import authz, db
from ..identity import Actor
from ..problems import ApiError

LOCK_TIMEOUT = "5s"
STATEMENT_TIMEOUT = "20s"
IDLE_TX_TIMEOUT = "30s"


@contextlib.contextmanager
def tx(account_id):
    with db.scoped(account_id) as conn:
        bound(conn)
        yield conn


def bound(conn) -> None:
    db.exec_(conn, "SELECT set_config('lock_timeout', :a, true), set_config('statement_timeout', :b, true), "
                   "set_config('idle_in_transaction_session_timeout', :c, true)",
             a=LOCK_TIMEOUT, b=STATEMENT_TIMEOUT, c=IDLE_TX_TIMEOUT)


def new_id() -> str:
    return str(uuid.uuid4())


def resolve_scope(conn, actor: Actor, scope: dict, action: str) -> dict:
    """workspace link + brand in workspace + membership/brand restriction (404) + role (403)."""
    ws = authz.workspace(conn, actor, scope["workspace_id"])
    authz.brand_in_workspace(conn, actor, ws, scope["brand_id"])
    authz.check(actor, action, ws["tenant_id"], scope["brand_id"])
    return {"tenant_id": str(ws["tenant_id"]), "workspace_id": str(ws["workspace_id"]), "brand_id": scope["brand_id"]}


def owned(actor: Actor, row, action: str = "read", *, kind: str = "conversation"):
    """Owner-only resources (SPEC §3 step 3): outside scope or another owner -> 404, then role -> 403."""
    if row is None:
        raise ApiError("not_found")
    authz.check(actor, action, row["tenant_id"], row["brand_id"], kind=kind, owner_account_id=row["account_id"])
    return row


def scope_json(row) -> dict:
    return {"workspace_id": str(row["workspace_id"]), "brand_id": str(row["brand_id"])}


def scope_cols(row) -> dict:
    return {"account_id": str(row["account_id"]), "tenant_id": str(row["tenant_id"]),
            "workspace_id": str(row["workspace_id"]), "brand_id": str(row["brand_id"])}
