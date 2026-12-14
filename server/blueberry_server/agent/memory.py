"""Brand memory (SPEC §6 Memory; AGENT_SESSIONS_AND_MEMORY.md "Context and memory"; BB-AGT-007, BB-BRAND-012).

* Facts are brand-scoped and revisioned; every change writes an immutable revision row (actor, change, status,
  provenance). `model_inferred` facts start `proposed`; only `approved` facts are ever retrieved.
* Approving (status approved) needs the `memory_approve` permission; an explicit user-stated fact may be saved as
  approved by such a user. Correction = new revision with new value. Disable/enable toggles retrieval.
* Delete: status deleted, value redacted on the fact and on every revision in the same transaction, derived rows
  invalidated; retrieval is denied before the 204 is sent. Content-free history remains.
* Source deletion (a conversation deleted): `proposed` facts inferred from it are deleted (unconfirmed); approved facts
  stay as independently confirmed by an authorised user, with their historical source reference.
* Retrieval: PostgreSQL full-text (simple config) over Persian-normalised text, ranked, bounded; no vector database."""
from __future__ import annotations

import json

from .. import authz, db, idem
from ..http import decode_cursor, encode_cursor, etag
from ..identity import Actor, audit
from ..problems import ApiError, ts, utcnow
from .core import bound, new_id, tx
from .text import normalize_for_match


def fact_json(row) -> dict:
    return {"id": str(row["id"]), "brand_id": str(row["brand_id"]), "revision": int(row["revision"]),
            "category": row["category"],
            "value": {"text": row["value_text"], "structured": row["value_structured"]},
            "origin": row["origin"], "source": row["source"], "status": row["status"],
            "author_account_id": str(row["author_account_id"]) if row["author_account_id"] else None,
            "approved_by": str(row["approved_by"]) if row["approved_by"] else None,
            "created_at": ts(row["created_at"]), "updated_at": ts(row["updated_at"])}


def _brand(conn, actor: Actor, brand_id: str, action: str):
    b = db.one(conn, "SELECT tenant_id, workspace_id FROM brands WHERE brand_id=:b", b=brand_id)
    if b is None:
        raise ApiError("not_found")
    link = db.one(conn, "SELECT state FROM workspace_links WHERE workspace_id=:w", w=b["workspace_id"])
    if link is None or link["state"] != "linked":
        raise ApiError("not_found")
    authz.check(actor, action, b["tenant_id"], brand_id)
    return {"tenant_id": str(b["tenant_id"]), "workspace_id": str(b["workspace_id"]), "brand_id": brand_id}


def _revision(conn, row, actor_id, change: str) -> None:
    db.exec_(conn, """INSERT INTO agent_memory_revisions (fact_id, revision, tenant_id, workspace_id, brand_id, category,
                          value_text, value_structured, origin, source, status, actor_account_id, change, created_at)
                      VALUES (:f, :r, :t, :w, :b, :c, :v, CAST(:vs AS jsonb), :o, CAST(:s AS jsonb), :st, :a, :ch, :n)""",
             f=row["id"], r=row["revision"], t=row["tenant_id"], w=row["workspace_id"], b=row["brand_id"],
             c=row["category"], v=row["value_text"],
             vs=json.dumps(row["value_structured"]) if row["value_structured"] is not None else None, o=row["origin"],
             s=json.dumps(row["source"]) if row["source"] is not None else None, st=row["status"], a=actor_id,
             ch=change, n=utcnow())


def _search_text(category: str, text: str) -> str:
    return normalize_for_match(f"{category.replace('_', ' ')} {text}")[:4000]


def insert_fact(conn, scope: dict, *, category: str, value: dict, origin: str, status: str, author: str | None,
                approved_by: str | None = None, source: dict | None = None, source_conversation_id=None,
                client_request_id=None) -> dict:
    now = utcnow()
    row = db.one(conn, """INSERT INTO agent_memory_facts (id, tenant_id, workspace_id, brand_id, client_request_id, category,
                              value_text, value_structured, origin, source, source_kind, source_id,
                              source_conversation_id, status, author_account_id, approved_by, search_text, created_at,
                              updated_at)
                          VALUES (:i, :t, :w, :b, :cr, :c, :v, CAST(:vs AS jsonb), :o, CAST(:s AS jsonb), :sk, :si,
                                  :sc, :st, :au, :ap, :se, :n, :n) RETURNING *""",
                     i=new_id(), t=scope["tenant_id"], w=scope["workspace_id"], b=scope["brand_id"],
                     cr=client_request_id, c=category, v=value["text"],
                     vs=json.dumps(value.get("structured")) if value.get("structured") is not None else None,
                     o=origin, s=json.dumps(source) if source else None, sk=source["kind"] if source else None,
                     si=source["id"] if source else None, sc=source_conversation_id, st=status, au=author,
                     ap=approved_by, se=_search_text(category, value["text"]), n=now)
    _revision(conn, row, author, "create")
    return row


def list_facts(actor: Actor, brand_id: str, status: str | None, cursor: str | None, lim: int) -> dict:
    binding = f"memories:{brand_id}:{status}"
    st = decode_cursor(binding, cursor) or {}
    with tx(actor.account_id) as conn:
        _brand(conn, actor, brand_id, "read")
        rows = db.all_(conn, """SELECT * FROM agent_memory_facts WHERE brand_id=:b
                   AND (CAST(:s AS text) IS NULL AND status <> 'deleted' OR status = CAST(:s AS text))
                   AND (CAST(:cu AS timestamptz) IS NULL OR (updated_at, id::text) < (CAST(:cu AS timestamptz), :ci))
                   ORDER BY updated_at DESC, id::text DESC LIMIT :n""",
                       b=brand_id, s=status, cu=st.get("u"), ci=st.get("i", ""), n=lim + 1)
    more = len(rows) > lim
    rows = rows[:lim]
    nxt = encode_cursor(binding, {"u": rows[-1]["updated_at"].isoformat(), "i": str(rows[-1]["id"])}) if more else None
    return {"items": [fact_json(r) for r in rows], "page": {"next_cursor": nxt, "limit": lim}}


def create_fact(actor: Actor, brand_id: str, body: dict, key: str):
    def effect(conn):
        bound(conn)
        scope = _brand(conn, actor, brand_id, "write")
        if body["status"] == "approved":
            authz.check(actor, "memory_approve", scope["tenant_id"], brand_id)
        dup = db.one(conn, "SELECT * FROM agent_memory_facts WHERE brand_id=:b AND client_request_id=:c", b=brand_id,
                     c=body["client_request_id"])
        if dup is not None:
            raise ApiError("idempotency_key_reused", "client_request_id already used")
        row = insert_fact(conn, scope, category=body["category"], value=body["value"], origin="user_stated",
                          status=body["status"], author=actor.account_id,
                          approved_by=actor.account_id if body["status"] == "approved" else None,
                          client_request_id=body["client_request_id"])
        audit(conn, "agent.memory.create", account_id=actor.account_id, tenant_id=scope["tenant_id"],
              workspace_id=scope["workspace_id"], brand_id=brand_id, target_kind="memory_fact", target_id=row["id"],
              rev=1)
        return 201, fact_json(row), {"ETag": etag(1)}
    return idem.run(actor.account_id, f"POST /brands/{brand_id}/memories", key, body, effect)


def _load(conn, actor: Actor, brand_id: str, fact_id: str, action: str):
    scope = _brand(conn, actor, brand_id, action)
    row = db.one(conn, "SELECT * FROM agent_memory_facts WHERE id=:i AND brand_id=:b FOR UPDATE", i=fact_id, b=brand_id)
    if row is None:
        raise ApiError("not_found")
    return scope, row


def patch_fact(actor: Actor, brand_id: str, fact_id: str, body: dict, rev_match: int | None):
    """MemoryWrite as a full replacement: correct (value/category), approve, disable/enable. New revision."""
    if rev_match is None:
        raise ApiError("precondition_required")
    with tx(actor.account_id) as conn:
        scope, row = _load(conn, actor, brand_id, fact_id, "write")
        if row["status"] == "deleted":
            raise ApiError("entity_deleted")
        if row["revision"] != rev_match:
            raise ApiError("revision_conflict", current={"kind": "memory_fact", "id": fact_id, "rev": int(row["revision"])})
        new_status = body["status"]
        changed_value = body["value"]["text"] != row["value_text"] or body["category"] != row["category"] or \
            (body["value"].get("structured") != row["value_structured"])
        approving = new_status == "approved" and (row["status"] != "approved" or changed_value)
        if approving or (row["status"] == "approved" and new_status != "approved"):
            authz.check(actor, "memory_approve", scope["tenant_id"], brand_id)
        if row["status"] == "proposed" and new_status == "disabled":
            raise ApiError("validation_failed", errors_=[{"pointer": "/status", "code": "illegal_transition"}])
        if row["status"] in ("approved", "disabled") and new_status == "proposed":
            raise ApiError("validation_failed", errors_=[{"pointer": "/status", "code": "illegal_transition"}])
        change = "correct" if changed_value else {"approved": "approve" if row["status"] == "proposed" else "enable",
                                                   "disabled": "disable"}.get(new_status, "status")
        approved_by = actor.account_id if new_status == "approved" and approving else (
            row["approved_by"] if new_status == "approved" else row["approved_by"])
        row = db.one(conn, """UPDATE agent_memory_facts SET category=:c, value_text=:v, value_structured=CAST(:vs AS jsonb),
                                  status=:s, approved_by=:ap, revision=revision+1, search_text=:se, updated_at=:n
                              WHERE id=:i RETURNING *""",
                     c=body["category"], v=body["value"]["text"],
                     vs=json.dumps(body["value"].get("structured")) if body["value"].get("structured") is not None else None,
                     s=new_status, ap=approved_by, se=_search_text(body["category"], body["value"]["text"]), n=utcnow(),
                     i=fact_id)
        _revision(conn, row, actor.account_id, change)
        audit(conn, f"agent.memory.{change}", account_id=actor.account_id, tenant_id=scope["tenant_id"],
              brand_id=brand_id, target_kind="memory_fact", target_id=fact_id, rev=row["revision"])
        return fact_json(row), {"ETag": etag(row["revision"])}


def delete_fact(actor: Actor, brand_id: str, fact_id: str, rev_match: int | None) -> None:
    if rev_match is None:
        raise ApiError("precondition_required")
    with tx(actor.account_id) as conn:
        scope, row = _load(conn, actor, brand_id, fact_id, "delete")
        if row["status"] == "deleted":
            raise ApiError("entity_deleted")
        if row["revision"] != rev_match:
            raise ApiError("revision_conflict", current={"kind": "memory_fact", "id": fact_id, "rev": int(row["revision"])})
        if row["status"] == "approved":
            authz.check(actor, "memory_approve", scope["tenant_id"], brand_id)
        redact(conn, row, actor.account_id, "delete")
        audit(conn, "agent.memory.delete", account_id=actor.account_id, tenant_id=scope["tenant_id"],
              brand_id=brand_id, target_kind="memory_fact", target_id=fact_id, rev=int(row["revision"]) + 1)


def redact(conn, row, actor_id, change: str) -> None:
    now = utcnow()
    db.exec_(conn, """UPDATE agent_memory_facts SET status='deleted', deleted_at=:n, updated_at=:n, value_text='',
                          value_structured=NULL, search_text='', revision=revision+1 WHERE id=:i""", n=now, i=row["id"])
    db.exec_(conn, "UPDATE agent_memory_revisions SET value_text=NULL, value_structured=NULL, redacted=true "
                   "WHERE fact_id=:i AND NOT redacted", i=row["id"])
    db.exec_(conn, """INSERT INTO agent_memory_revisions (fact_id, revision, tenant_id, workspace_id, brand_id, category,
                          value_text, origin, source, status, actor_account_id, change, redacted, created_at)
                      VALUES (:f, :r, :t, :w, :b, :c, NULL, :o, CAST(:s AS jsonb), 'deleted', :a, :ch, true, :n)""",
             f=row["id"], r=int(row["revision"]) + 1, t=row["tenant_id"], w=row["workspace_id"], b=row["brand_id"],
             c=row["category"], o=row["origin"], s=json.dumps(row["source"]) if row["source"] is not None else None,
             a=actor_id, ch=change, n=now)
    from ..domain import invalidate_derived
    invalidate_derived(conn, "memory_fact", row["id"])


def on_conversation_deleted(conn, conversation_id, actor_id) -> int:
    rows = db.all_(conn, "SELECT * FROM agent_memory_facts WHERE source_conversation_id=:c AND status='proposed' "
                         "FOR UPDATE", c=conversation_id)
    for r in rows:
        redact(conn, r, actor_id, "source_deleted")
    return len(rows)


def retrieve(conn, brand_id: str, query: str, k: int = 12) -> list[dict]:
    """Relevant APPROVED facts of one brand only (RLS + explicit brand filter). Full-text rank first, then recency, so
    a fact is retrievable even when the query shares no terms (bounded by k)."""
    q = normalize_for_match(query or "")
    terms = [t for t in q.replace("\u200c", " ").split() if len(t) > 1][:32]
    tsq = " | ".join("".join(ch for ch in t if ch.isalnum()) for t in terms if any(ch.isalnum() for ch in t))
    return db.all_(conn, """SELECT id, revision, category, value_text, origin, source, updated_at,
                                   CASE WHEN :q = '' THEN 0 ELSE ts_rank(search_tsv, to_tsquery('simple', :q)) END AS rank
                              FROM agent_memory_facts WHERE brand_id=:b AND status='approved'
                             ORDER BY rank DESC, updated_at DESC, id LIMIT :k""", b=brand_id, q=tsq, k=k)
