"""Conversations, branches, messages and blocks (SPEC §6; agent.v1.json Conversation/Message/Block).

Model
* A conversation is owned by one account and bound to one brand scope for life (owner-only, independent of the
  owner's role in the brand: another member of the same brand gets 404, like an id that never existed).
* A branch is a path. Every message records the branch it was created on, its parent and its depth; the path of a
  branch is the parent chain from the branch head to the root, so branches share their common prefix and nothing is
  ever copied or overwritten. Edit and regenerate fork a new branch; the old branch keeps its head.
* Blocks are ordered (ordinal) and typed; a `complete` block is immutable (database trigger).
"""
from __future__ import annotations

import json

from sqlalchemy.exc import IntegrityError

from .. import db, idem
from ..config import limit
from ..contract import sha256_of
from ..http import decode_cursor, encode_cursor, etag
from ..identity import Actor, audit
from ..problems import ApiError, ts, utcnow
from . import attachments as att
from .core import bound, new_id, owned, resolve_scope, scope_cols, scope_json, tx
from .text import FALLBACK_TITLE, normalize_for_match, title_from

GENERATING = ("queued", "running", "waiting_approval", "cancel_requested")


# ------------------------------------------------------------------ serialisation

def conversation_json(row) -> dict:
    return {"id": str(row["id"]), "scope": scope_json(row), "owner_account_id": str(row["account_id"]),
            "title": row["title"], "content_id": str(row["content_id"]) if row["content_id"] else None,
            "active_branch_id": str(row["active_branch_id"]), "revision": int(row["revision"]),
            "created_at": ts(row["created_at"]), "updated_at": ts(row["updated_at"]),
            "archived_at": ts(row["archived_at"]), "deleted_at": ts(row["deleted_at"])}


def block_json(b) -> dict:
    return {"block_id": str(b["block_id"]), "ordinal": int(b["ordinal"]), "kind": b["kind"], "schema_version": 1,
            "state": b["state"], "revision": int(b["revision"]), "required": bool(b["required"]),
            "fallback_text": b["fallback_text"], "payload": b["payload"]}


def messages_json(conn, rows) -> list[dict]:
    ids = [str(r["id"]) for r in rows]
    blocks: dict[str, list] = {i: [] for i in ids}
    atts: dict[str, list] = {i: [] for i in ids}
    if ids:
        for b in db.all_(conn, "SELECT * FROM agent_blocks WHERE message_id = ANY(CAST(:i AS uuid[])) ORDER BY ordinal",
                         i=ids):
            blocks[str(b["message_id"])].append(block_json(b))
        for a in db.all_(conn, """SELECT message_id, object_id FROM agent_message_attachments
                                  WHERE message_id = ANY(CAST(:i AS uuid[])) ORDER BY position""", i=ids):
            atts[str(a["message_id"])].append(str(a["object_id"]))
    out = []
    for r in rows:
        i = str(r["id"])
        out.append({"id": i, "conversation_id": str(r["conversation_id"]), "branch_id": str(r["branch_id"]),
                    "parent_message_id": str(r["parent_message_id"]) if r["parent_message_id"] else None,
                    "client_message_id": str(r["client_message_id"]) if r["client_message_id"] else None,
                    "role": r["role"], "schema_version": 1, "revision": int(r["revision"]), "status": r["status"],
                    "created_at": ts(r["created_at"]), "run_id": str(r["run_id"]) if r["run_id"] else None,
                    "blocks": blocks[i], "attachments": atts[i]})
    return out


def message_json(conn, row) -> dict:
    return messages_json(conn, [row])[0]


# ------------------------------------------------------------------ lookups

def load_conversation(conn, actor: Actor, cid: str, action: str = "read", *, lock: bool = False, allow_deleted=False):
    row = db.one(conn, "SELECT * FROM agent_conversations WHERE id=:i" + (" FOR UPDATE" if lock else ""), i=cid)
    owned(actor, row, action)
    if row["deleted_at"] is not None and not allow_deleted:
        raise ApiError("entity_deleted")
    return row


def load_message(conn, conv, mid: str):
    row = db.one(conn, "SELECT * FROM agent_messages WHERE id=:m AND conversation_id=:c", m=mid, c=conv["id"])
    if row is None:
        raise ApiError("not_found")
    return row


def branch_path(conn, head_id, after_depth: int = 0, n: int | None = None):
    if head_id is None:
        return []
    sql = """WITH RECURSIVE p AS (SELECT * FROM agent_messages WHERE id = :h
                 UNION ALL SELECT m.* FROM agent_messages m JOIN p ON m.id = p.parent_message_id)
             SELECT * FROM p WHERE depth > :a ORDER BY depth""" + (" LIMIT :n" if n else "")
    return db.all_(conn, sql, h=head_id, a=after_depth, n=n)


def active_run_on(conn, branch_id):
    return db.one(conn, "SELECT id FROM agent_runs WHERE branch_id=:b AND state = ANY(CAST(:g AS text[]))",
                  b=branch_id, g=list(GENERATING))


# ------------------------------------------------------------------ conversations

def create_conversation(actor: Actor, body: dict, key: str):
    def effect(conn):
        bound(conn)
        scope = resolve_scope(conn, actor, body["scope"], "agent_use")
        dup = db.one(conn, "SELECT * FROM agent_conversations WHERE account_id=:a AND client_request_id=:r",
                     a=actor.account_id, r=body["client_request_id"])
        if dup is not None:
            if dup["brand_id"] is None or str(dup["brand_id"]) != scope["brand_id"]:
                raise ApiError("idempotency_key_reused", "client_request_id already used")
            return 201, conversation_json(dup), {"ETag": etag(dup["revision"])}
        if body.get("content_id"):
            _check_content(conn, scope, body["content_id"])
        now = utcnow()
        cid, bid = new_id(), new_id()
        locale = _locale(conn, actor)
        title = body.get("title")
        src = "user" if title else "fallback"
        title = title or FALLBACK_TITLE[locale]
        row = db.one(conn, """INSERT INTO agent_conversations (id, account_id, tenant_id, workspace_id, brand_id,
                                  client_request_id, title, title_source, content_id, active_branch_id, search_text,
                                  created_at, updated_at)
                              VALUES (:i, :a, :t, :w, :b, :r, :ti, :ts, :c, :ab, :st, :n, :n) RETURNING *""",
                     i=cid, a=actor.account_id, t=scope["tenant_id"], w=scope["workspace_id"], b=scope["brand_id"],
                     r=body["client_request_id"], ti=title, ts=src, c=body.get("content_id"), ab=bid,
                     st=normalize_for_match(title) if src == "user" else "", n=now)
        db.exec_(conn, """INSERT INTO agent_branches (id, conversation_id, account_id, tenant_id, workspace_id, brand_id,
                              created_at) VALUES (:i, :c, :a, :t, :w, :b, :n)""",
                 i=bid, c=cid, n=now, a=actor.account_id, t=scope["tenant_id"], w=scope["workspace_id"],
                 b=scope["brand_id"])
        audit(conn, "agent.conversation.create", account_id=actor.account_id, tenant_id=scope["tenant_id"],
              workspace_id=scope["workspace_id"], brand_id=scope["brand_id"], target_kind="conversation", target_id=cid)
        return 201, conversation_json(row), {"ETag": etag(1)}
    return idem.run(actor.account_id, "POST /conversations", key, body, effect)


def _locale(conn, actor: Actor) -> str:
    r = db.one(conn, "SELECT locale FROM accounts WHERE id=:a", a=actor.account_id)
    return r["locale"] if r and r["locale"] in FALLBACK_TITLE else "fa"


def _check_content(conn, scope: dict, content_id: str) -> None:
    row = db.one(conn, """SELECT 1 AS x FROM entity_heads WHERE kind='content_item' AND id=:i AND workspace_id=:w
                          AND brand_id=:b AND deleted_at IS NULL""", i=content_id, w=scope["workspace_id"],
                 b=scope["brand_id"])
    if row is None:
        raise ApiError("validation_failed", errors_=[{"pointer": "/content_id", "code": "not_in_scope"}])


def get_conversation(actor: Actor, cid: str):
    with tx(actor.account_id) as conn:
        row = load_conversation(conn, actor, cid)
        return conversation_json(row), {"ETag": etag(row["revision"])}


def list_conversations(actor: Actor, brand_id: str, q: str | None, archived: bool | None, cursor: str | None,
                       lim: int) -> dict:
    qn = normalize_for_match(q) if q else None
    binding = f"conversations:{actor.account_id}:{brand_id}:{qn}:{archived}"
    st = decode_cursor(binding, cursor) or {}
    with tx(actor.account_id) as conn:
        # brand must be visible to the caller (404 otherwise); listing is owner-only by construction
        b = db.one(conn, "SELECT tenant_id, workspace_id FROM brands WHERE brand_id=:b", b=brand_id)
        if b is None:
            raise ApiError("not_found")
        from .. import authz
        authz.check(actor, "read", b["tenant_id"], brand_id)
        like = None
        if qn:
            like = "%" + qn.replace("\\", "\\\\").replace("%", "\\%").replace("_", "\\_") + "%"
        rows = db.all_(conn, """
            SELECT c.* FROM agent_conversations c
             WHERE c.account_id = :a AND c.brand_id = :b AND c.deleted_at IS NULL
               AND (CAST(:arch AS boolean) IS NULL OR (c.archived_at IS NOT NULL) = CAST(:arch AS boolean))
               AND (CAST(:like AS text) IS NULL OR c.search_text LIKE :like OR EXISTS (
                     SELECT 1 FROM agent_messages m WHERE m.conversation_id = c.id AND m.search_text LIKE :like))
               AND (CAST(:cu AS timestamptz) IS NULL OR (c.updated_at, c.id::text) < (CAST(:cu AS timestamptz), :ci))
             ORDER BY c.updated_at DESC, c.id::text DESC LIMIT :n""",
                       a=actor.account_id, b=brand_id, arch=False if archived is None else archived, like=like,
                       cu=st.get("u"), ci=st.get("i", ""), n=lim + 1)
    more = len(rows) > lim
    rows = rows[:lim]
    nxt = encode_cursor(binding, {"u": rows[-1]["updated_at"].isoformat(), "i": str(rows[-1]["id"])}) if more else None
    return {"items": [conversation_json(r) for r in rows], "page": {"next_cursor": nxt, "limit": lim}}


def patch_conversation(actor: Actor, cid: str, body: dict, rev_match: int | None):
    if rev_match is None:
        raise ApiError("precondition_required")
    with tx(actor.account_id) as conn:
        row = load_conversation(conn, actor, cid, "agent_use", lock=True)
        if row["revision"] != rev_match:
            raise ApiError("revision_conflict", current={"kind": "conversation", "id": cid, "rev": int(row["revision"])})
        sets, params = [], {}
        if "title" in body:
            sets += ["title=:ti", "title_source='user'", "search_text=:st"]
            params.update(ti=body["title"], st=normalize_for_match(body["title"]))
        if "archived" in body:
            sets.append("archived_at=:ar")
            params["ar"] = (row["archived_at"] or utcnow()) if body["archived"] else None
        if "active_branch_id" in body:
            br = db.one(conn, "SELECT id FROM agent_branches WHERE id=:b AND conversation_id=:c",
                        b=body["active_branch_id"], c=cid)
            if br is None:
                raise ApiError("validation_failed", errors_=[{"pointer": "/active_branch_id", "code": "unknown_branch"}])
            sets.append("active_branch_id=:ab")
            params["ab"] = body["active_branch_id"]
        row = db.one(conn, f"UPDATE agent_conversations SET {', '.join(sets)}, revision=revision+1, updated_at=:n "
                           "WHERE id=:i RETURNING *", n=utcnow(), i=cid, **params)
        return conversation_json(row), {"ETag": etag(row["revision"])}


def delete_conversation(actor: Actor, cid: str, rev_match: int | None, key: str):
    """Tombstone: the conversation row stays (410 on read) while every message, block, branch, run, event and derived
    row is removed in the same transaction (retrieval denied before the deletion is acknowledged). A generating run
    is thereby cancelled: its worker is fenced out (the run row no longer exists)."""
    if rev_match is None:
        raise ApiError("precondition_required")

    def effect(conn):
        bound(conn)
        row = load_conversation(conn, actor, cid, "agent_use", lock=True)
        if row["revision"] != rev_match:
            raise ApiError("revision_conflict", current={"kind": "conversation", "id": cid, "rev": int(row["revision"])})
        db.exec_(conn, "SELECT set_config('app.purge', 'on', true)")
        from . import hooks
        hooks.before_conversation_purge(conn, row)
        db.exec_(conn, "DELETE FROM agent_runs WHERE conversation_id=:c", c=cid)
        db.exec_(conn, "UPDATE agent_branches SET head_message_id=NULL WHERE conversation_id=:c", c=cid)
        db.exec_(conn, "DELETE FROM agent_messages WHERE conversation_id=:c", c=cid)
        db.exec_(conn, "DELETE FROM agent_branches WHERE conversation_id=:c", c=cid)
        db.exec_(conn, "SELECT set_config('app.purge', 'off', true)")
        from ..domain import invalidate_derived
        invalidate_derived(conn, "conversation", cid)
        row = db.one(conn, """UPDATE agent_conversations SET deleted_at=:n, updated_at=:n, revision=revision+1,
                                  title=:t, search_text='' WHERE id=:i RETURNING *""",
                     n=utcnow(), i=cid, t=FALLBACK_TITLE["en"])
        audit(conn, "agent.conversation.delete", account_id=actor.account_id, tenant_id=row["tenant_id"],
              workspace_id=row["workspace_id"], brand_id=row["brand_id"], target_kind="conversation", target_id=cid,
              rev=row["revision"])
        return 202, conversation_json(row), {}
    return idem.run(actor.account_id, f"DELETE /conversations/{cid}", key, {"if_match": rev_match}, effect)


# ------------------------------------------------------------------ messages

def list_messages(actor: Actor, cid: str, branch_id: str | None, cursor: str | None, lim: int) -> dict:
    with tx(actor.account_id) as conn:
        conv = load_conversation(conn, actor, cid)
        bid = branch_id or str(conv["active_branch_id"])
        br = db.one(conn, "SELECT * FROM agent_branches WHERE id=:b AND conversation_id=:c", b=bid, c=cid)
        if br is None:
            raise ApiError("not_found")
        binding = f"messages:{cid}:{bid}"
        st = decode_cursor(binding, cursor) or {}
        rows = branch_path(conn, br["head_message_id"], int(st.get("d", 0)), lim + 1)
        more = len(rows) > lim
        rows = rows[:lim]
        items = messages_json(conn, rows)
    nxt = encode_cursor(binding, {"d": int(rows[-1]["depth"])}) if more else None
    return {"items": items, "page": {"next_cursor": nxt, "limit": lim}}


def _check_text(text: str) -> None:
    if len(text.encode("utf-8")) > limit("agent.message_text_max_bytes"):
        raise ApiError("payload_too_large")


def _insert_message(conn, conv, branch_id, parent, role, status, *, client_message_id=None, run_id=None, now=None,
                    context=None):
    now = now or utcnow()
    mid = new_id()
    depth = int(parent["depth"]) + 1 if parent is not None else 1
    return db.one(conn, """INSERT INTO agent_messages (id, conversation_id, branch_id, parent_message_id, client_message_id,
                               account_id, tenant_id, workspace_id, brand_id, role, status, depth, run_id, context,
                               created_at, updated_at)
                           VALUES (:i, :c, :b, :p, :cm, :a, :t, :w, :br, :r, :s, :d, :run, CAST(:ctx AS jsonb), :n, :n)
                           RETURNING *""",
                  i=mid, c=conv["id"], b=branch_id, p=parent["id"] if parent is not None else None,
                  cm=client_message_id, r=role, s=status, d=depth, run=run_id,
                  ctx=json.dumps(context) if context else None, n=now, **_sc(conv))


def _sc(conv) -> dict:
    return {"a": str(conv["account_id"]), "t": str(conv["tenant_id"]), "w": str(conv["workspace_id"]),
            "br": str(conv["brand_id"])}


def insert_block(conn, conv, message_id, ordinal: int, kind: str, payload: dict, *, state="complete", required=False,
                 fallback_text: str = "", block_id: str | None = None):
    sha = sha256_of(payload) if state == "complete" else None
    return db.one(conn, """INSERT INTO agent_blocks (message_id, conversation_id, block_id, ordinal, kind, state, required,
                               fallback_text, payload, sha256, account_id, tenant_id, workspace_id, brand_id)
                           VALUES (:m, :c, :bid, :o, :k, :s, :rq, :f, CAST(:p AS jsonb), :sh, :a, :t, :w, :br)
                           RETURNING *""",
                  m=message_id, c=conv["id"], bid=block_id or new_id(), o=ordinal, k=kind, s=state, rq=required,
                  f=fallback_text[:2000], p=json.dumps(payload, ensure_ascii=False), sh=sha, **_sc(conv))


def _new_branch(conn, conv, parent_branch_id, fork_parent_id, head_id, now):
    bid = new_id()
    db.exec_(conn, """INSERT INTO agent_branches (id, conversation_id, account_id, tenant_id, workspace_id, brand_id,
                          parent_branch_id, fork_parent_message_id, head_message_id, created_at)
                      VALUES (:i, :c, :a, :t, :w, :br, :pb, :fp, :h, :n)""",
             i=bid, c=conv["id"], pb=parent_branch_id, fp=fork_parent_id, h=head_id, n=now, **_sc(conv))
    return bid


def _user_message(conn, actor, conv, branch_id, parent, body, now):
    _check_text(body["text"])
    attached = att.resolve(conn, actor, conv, body.get("attachments") or [])
    ctx = body.get("context") or None
    if ctx and ctx.get("content"):
        ref = ctx["content"]
        row = db.one(conn, """SELECT sha256 FROM entity_revisions WHERE kind=:k AND id=:i AND rev=:r AND brand_id=:b
                              AND workspace_id=:w AND data IS NOT NULL""", k=ref["kind"], i=ref["id"], r=ref["rev"],
                     b=conv["brand_id"], w=conv["workspace_id"])
        if row is None or (ref.get("sha256") and ref["sha256"] != row["sha256"]):
            raise ApiError("validation_failed", errors_=[{"pointer": "/context/content", "code": "not_in_scope"}])
    if ctx and (ctx.get("device") or ctx.get("capabilities")):
        # PH04-AB-M1: local actions bind to the device of the authenticated session; a capability snapshot without
        # (or with another) device binding is refused, never silently re-bound.
        dev = (ctx.get("device") or {}).get("device_id")
        if dev is None or str(dev) != str(actor.device_id):
            raise ApiError("validation_failed", errors_=[{"pointer": "/context/device", "code": "device_mismatch"}])
    msg = _insert_message(conn, conv, branch_id, parent, "user", "completed",
                          client_message_id=body["client_message_id"], now=now, context=ctx)
    insert_block(conn, conv, msg["id"], 0, "markdown", {"text": body["text"], "direction": "auto"},
                 fallback_text=body["text"][:2000])
    att.attach(conn, conv, msg["id"], attached)
    db.exec_(conn, "UPDATE agent_messages SET search_text=:s WHERE id=:i", s=normalize_for_match(body["text"])[:8000],
             i=msg["id"])
    return msg


def _touch(conn, conv, now, *, active_branch=None, first_text: str | None = None):
    sets, params = ["updated_at=:n"], {"n": now, "i": conv["id"]}
    bump = False
    if active_branch is not None and str(active_branch) != str(conv["active_branch_id"]):
        sets.append("active_branch_id=:ab")
        params["ab"] = active_branch
        bump = True
    if first_text is not None and conv["title_source"] == "fallback":
        t = title_from(first_text)
        if t:
            sets += ["title=:ti", "title_source='auto'", "search_text=:st"]
            params.update(ti=t[:500], st=normalize_for_match(t))
            bump = True
    if bump:
        sets.append("revision=revision+1")
    db.exec_(conn, f"UPDATE agent_conversations SET {', '.join(sets)} WHERE id=:i", **params)


def _accepted(conv, msg, branch_id, run_id, generate) -> dict:
    return {"conversation_id": str(conv["id"]), "message_id": str(msg["id"]), "branch_id": str(branch_id),
            "run_id": run_id, "status": "queued" if generate else "stored"}


def _guard_active(conn, branch_id):
    if active_run_on(conn, branch_id):
        raise ApiError("active_run")


def _start_run(conn, actor, conv, branch_id, input_msg, mode: str, attempt_of=None) -> str:
    from . import runs
    try:
        with conn.begin_nested():
            return runs.create_run(conn, actor, conv, branch_id, input_msg, mode, attempt_of=attempt_of)
    except IntegrityError:
        raise ApiError("active_run")


def send_message(actor: Actor, cid: str, body: dict, key: str):
    if body["generate"]:
        from . import quota
        quota.precheck_run(actor.account_id)

    def effect(conn):
        bound(conn)
        conv = load_conversation(conn, actor, cid, "agent_use", lock=True)
        dup = db.one(conn, "SELECT * FROM agent_messages WHERE conversation_id=:c AND client_message_id=:m",
                     c=cid, m=body["client_message_id"])
        if dup is not None:
            raise ApiError("idempotency_key_reused", "client_message_id already used in this conversation")
        now = utcnow()
        active = db.one(conn, "SELECT * FROM agent_branches WHERE id=:b", b=conv["active_branch_id"])
        if body["parent_message_id"] is None:
            branch_id, parent = str(active["id"]), (load_message(conn, conv, str(active["head_message_id"]))
                                                    if active["head_message_id"] else None)
            fork = False
        else:
            parent = load_message(conn, conv, body["parent_message_id"])
            heads = db.all_(conn, """SELECT id FROM agent_branches WHERE conversation_id=:c AND head_message_id=:h
                                     ORDER BY (id = :ab) DESC, created_at DESC""", c=cid, h=parent["id"],
                            ab=conv["active_branch_id"])
            fork = not heads
            branch_id = str(heads[0]["id"]) if heads else None
        if parent is not None and parent["status"] in ("pending", "streaming"):
            raise ApiError("active_run")
        if fork:
            branch_id = _new_branch(conn, conv, str(parent["branch_id"]), str(parent["id"]), None, now)
        else:
            _guard_active(conn, branch_id)
        msg = _user_message(conn, actor, conv, branch_id, parent, body, now)
        db.exec_(conn, "UPDATE agent_branches SET head_message_id=:m WHERE id=:b", m=msg["id"], b=branch_id)
        run_id = _start_run(conn, actor, conv, branch_id, msg, body["mode"]) if body["generate"] else None
        _touch(conn, conv, now, active_branch=branch_id, first_text=body["text"] if parent is None else None)
        return 202, _accepted(conv, msg, branch_id, run_id, body["generate"]), {}
    return idem.run(actor.account_id, f"POST /conversations/{cid}/messages", key, body, effect)


def edit_message(actor: Actor, cid: str, mid: str, body: dict, key: str):
    if body["generate"]:
        from . import quota
        quota.precheck_run(actor.account_id)

    def effect(conn):
        bound(conn)
        conv = load_conversation(conn, actor, cid, "agent_use", lock=True)
        orig = load_message(conn, conv, mid)
        if orig["role"] != "user":
            raise ApiError("validation_failed", errors_=[{"pointer": "/message_id", "code": "not_a_user_message"}])
        if db.one(conn, "SELECT 1 AS x FROM agent_messages WHERE conversation_id=:c AND client_message_id=:m",
                  c=cid, m=body["client_message_id"]):
            raise ApiError("idempotency_key_reused", "client_message_id already used in this conversation")
        now = utcnow()
        parent = load_message(conn, conv, str(orig["parent_message_id"])) if orig["parent_message_id"] else None
        branch_id = _new_branch(conn, conv, str(orig["branch_id"]), str(parent["id"]) if parent else None, None, now)
        msg = _user_message(conn, actor, conv, branch_id, parent, {**body, "client_message_id": body["client_message_id"]},
                            now)
        db.exec_(conn, "UPDATE agent_branches SET head_message_id=:m WHERE id=:b", m=msg["id"], b=branch_id)
        run_id = _start_run(conn, actor, conv, branch_id, msg, "auto") if body["generate"] else None
        _touch(conn, conv, now, active_branch=branch_id)
        return 202, _accepted(conv, msg, branch_id, run_id, body["generate"]), {}
    return idem.run(actor.account_id, f"POST /conversations/{cid}/messages/{mid}/edit", key, body, effect)


def regenerate_message(actor: Actor, cid: str, mid: str, body: dict, key: str):
    """A new assistant sibling on a new branch forked at the input user message; committed effects of the earlier
    answer (proposals, artifacts) are referenced, never repeated."""
    from . import quota
    quota.precheck_run(actor.account_id)

    def effect(conn):
        bound(conn)
        conv = load_conversation(conn, actor, cid, "agent_use", lock=True)
        target = load_message(conn, conv, mid)
        if target["role"] == "assistant":
            if target["parent_message_id"] is None:
                raise ApiError("validation_failed", errors_=[{"pointer": "/message_id", "code": "no_input"}])
            if target["status"] in ("pending", "streaming"):
                raise ApiError("active_run")
            inp = load_message(conn, conv, str(target["parent_message_id"]))
        elif target["role"] == "user":
            inp = target
        else:
            raise ApiError("validation_failed", errors_=[{"pointer": "/message_id", "code": "not_regenerable"}])
        now = utcnow()
        branch_id = _new_branch(conn, conv, str(target["branch_id"]), str(inp["id"]), str(inp["id"]), now)
        prev = db.one(conn, "SELECT agent_mode FROM agent_runs WHERE input_message_id=:m ORDER BY created_at DESC LIMIT 1",
                      m=inp["id"])
        run_id = _start_run(conn, actor, conv, branch_id, inp, prev["agent_mode"] if prev else "auto")
        _touch(conn, conv, now, active_branch=branch_id)
        return 202, _accepted(conv, inp, branch_id, run_id, True), {}
    return idem.run(actor.account_id, f"POST /conversations/{cid}/messages/{mid}/regenerate", key, body, effect)
