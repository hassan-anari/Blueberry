"""Authorisation in the contract's order (SPEC §3, refmodel.authorize): 401 unauthenticated -> scope (404, no existence
oracle) -> owner-only resources (404) -> role (403) -> tombstone on read (410).

The application check runs first and is authoritative for the answer; PostgreSQL RLS (bb_visible) independently
hides every row outside the actor's tenant/brand scope, so a missing application check still cannot read or write
another scope's rows."""
from __future__ import annotations

from . import db
from .contract import roles
from .identity import Actor
from .problems import ApiError


def membership_for(actor: Actor, tenant_id) -> dict | None:
    return actor.membership(tenant_id)


def check(actor: Actor, action: str, tenant_id, brand_id=None, *, kind: str = "entity", owner_account_id=None,
          deleted: bool = False) -> dict:
    m = membership_for(actor, tenant_id)
    if m is None:
        raise ApiError("not_found")
    restricted = m["brand_ids"] is not None
    if restricted and brand_id is not None and str(brand_id) not in {str(b) for b in m["brand_ids"]}:
        raise ApiError("not_found")
    if kind == "scope_stream" and brand_id is None and restricted:
        raise ApiError("forbidden")
    if kind in ("conversation", "message", "agent_run") and str(owner_account_id) != actor.account_id:
        raise ApiError("not_found")
    if action not in roles()[m["role"]]:
        raise ApiError("forbidden")
    if deleted and action == "read":
        raise ApiError("entity_deleted")
    return m


def workspace(conn, actor: Actor, workspace_id: str, *, require_linked: bool = True):
    """The caller-visible link row of a workspace, else 404 (RLS hides other tenants' links)."""
    row = db.one(conn, "SELECT * FROM workspace_links WHERE workspace_id=:w", w=workspace_id)
    if row is None or membership_for(actor, row["tenant_id"]) is None:
        raise ApiError("not_found")
    if require_linked and row["state"] != "linked":
        raise ApiError("not_found")
    return row


def brand_in_workspace(conn, actor: Actor, ws_row, brand_id: str) -> None:
    row = db.one(conn, "SELECT brand_id FROM brands WHERE brand_id=:b AND workspace_id=:w", b=brand_id,
                 w=ws_row["workspace_id"])
    if row is None:
        raise ApiError("not_found")
    m = membership_for(actor, ws_row["tenant_id"])
    if m["brand_ids"] is not None and brand_id not in {str(b) for b in m["brand_ids"]}:
        raise ApiError("not_found")
