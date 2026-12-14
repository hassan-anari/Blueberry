"""Revisioned domain store and synchronisation (SPEC §2, §4).

Every accepted change is one transaction that: locks the workspace sequence row and the entity head, validates the
op, writes the new head and an immutable revision row (whose content-free columns are the RevisionEvidence),
appends `sync.changed` to every stream identity, writes the outbox wake-up, refreshes or invalidates derived index
rows and completes the idempotency record. There is no last-write-wins: a stale base is a conflict, and only the
contract's disjoint independent-field merge is offered as a MergeProposal."""
from __future__ import annotations

import copy
import datetime as dt
import json
import uuid

from sqlalchemy.exc import IntegrityError

from . import stage_policy, authz, db, events, idem
from .config import limit
from .contract import DATA_DEF, TOMBSTONE_SHA256, canonical, merge_policy, sha256_of
from .http import decode_cursor, encode_cursor, validate_ref
from .identity import Actor, audit
from .problems import ApiError, problem, ts, utcnow

REFERENCE_FIELDS = {"brief": ["content_id"], "calendar_entry": ["content_id"], "document": ["content_id"],
                    "asset": ["content_id"]}


# ------------------------------------------------------------------ serialisation

def entity_json(row) -> dict:
    out = {"kind": row["kind"], "id": str(row["id"]), "workspace_id": str(row["workspace_id"]),
           "brand_id": str(row["brand_id"]) if row["brand_id"] else None, "rev": int(row["rev"]),
           "parent_rev": int(row["parent_rev"]) if row["parent_rev"] is not None else None, "sha256": row["sha256"],
           "created_at": ts(row["created_at"]), "updated_at": ts(row["updated_at"]),
           "deleted_at": ts(row["deleted_at"]), "data": row["data"]}
    if row.get("origin_device_id") is not None:
        out["origin_device_id"] = str(row["origin_device_id"])
    return out


def _revision_entity(rev_row, created_at) -> dict:
    return entity_json({"kind": rev_row["kind"], "id": rev_row["id"], "workspace_id": rev_row["workspace_id"],
                        "brand_id": rev_row["brand_id"], "rev": rev_row["rev"], "parent_rev": rev_row["parent_rev"],
                        "sha256": rev_row["sha256"], "created_at": created_at, "updated_at": rev_row["created_at"],
                        "deleted_at": rev_row["created_at"] if rev_row["deleted"] else None,
                        "origin_device_id": rev_row["origin_device_id"], "data": rev_row["data"]})


def head_ref(row) -> dict:
    return {"rev": int(row["rev"]), "sha256": row["sha256"], "deleted": row["deleted_at"] is not None}


def evidence_json(row) -> dict:
    """sync.v1.json RevisionEvidence (content-free)."""
    return {"kind": row["kind"], "id": str(row["id"]), "rev": int(row["rev"]),
            "parent_rev": int(row["parent_rev"]) if row["parent_rev"] is not None else None, "sha256": row["sha256"],
            "deleted": row["deleted"], "origin_device_id": str(row["origin_device_id"]) if row["origin_device_id"] else None,
            "origin_op_id": str(row["origin_op_id"]) if row["origin_op_id"] else None,
            "server_seq": int(row["server_seq"]), "created_at": ts(row["created_at"]), "payload_purged": row["payload_purged"]}


# ------------------------------------------------------------------ workspace link

def link_workspace(actor: Actor, workspace_id: str, body: dict, key: str):
    tenant_id = body["tenant_id"]

    def effect(conn):
        authz.check(actor, "link_workspace", tenant_id)
        if sha256_of(body["data"]) != body["sha256"]:
            raise ApiError("validation_failed", errors_=[{"pointer": "/sha256", "code": "hash_mismatch"}])
        existing = db.one(conn, "SELECT * FROM workspace_links WHERE workspace_id=:w FOR UPDATE", w=workspace_id)
        if existing is None and db.one(conn, "SELECT bb_workspace_linked_elsewhere(:w, :t) AS x", w=workspace_id,
                                       t=tenant_id)["x"]:
            raise ApiError("id_collision")
        now = utcnow()
        if existing is not None:
            if str(existing["tenant_id"]) != tenant_id:
                raise ApiError("id_collision")
            if existing["state"] == "deleted":
                raise ApiError("id_collision")
            db.exec_(conn, "UPDATE workspace_links SET state='linked', name=:n WHERE workspace_id=:w",
                     n=body["data"]["name"], w=workspace_id)
            row = db.one(conn, "SELECT * FROM workspace_links WHERE workspace_id=:w", w=workspace_id)
            return 200, _link_json(row), {}
        try:
            with conn.begin_nested():
                db.exec_(conn, """INSERT INTO workspace_links (workspace_id, tenant_id, name, linked_by, linked_at, state)
                                  VALUES (:w, :t, :n, :a, :at, 'linked')""",
                         w=workspace_id, t=tenant_id, n=body["data"]["name"], a=actor.account_id, at=now)
        except IntegrityError:
            raise ApiError("id_collision")
        db.exec_(conn, """INSERT INTO stream_heads (stream, tenant_id, workspace_id, brand_id) VALUES (:s, :t, :w, NULL)
                          ON CONFLICT DO NOTHING""", s=events.stream_id(workspace_id), t=tenant_id, w=workspace_id)
        audit(conn, "workspace.link", account_id=actor.account_id, tenant_id=tenant_id, workspace_id=workspace_id)
        row = db.one(conn, "SELECT * FROM workspace_links WHERE workspace_id=:w", w=workspace_id)
        return 201, _link_json(row), {}

    return idem.run(actor.account_id, f"PUT /workspaces/{workspace_id}/link", key, body, effect)


def _link_json(row) -> dict:
    return {"workspace_id": str(row["workspace_id"]), "tenant_id": str(row["tenant_id"]),
            "linked_by": str(row["linked_by"]), "linked_at": ts(row["linked_at"]), "state": row["state"]}


def list_workspaces(actor: Actor, cursor: str | None, lim: int) -> dict:
    state = decode_cursor(f"workspaces:{actor.account_id}", cursor) or {}
    after = state.get("after", "")
    with db.scoped(actor.account_id) as conn:
        rows = db.all_(conn, """SELECT * FROM workspace_links WHERE state <> 'deleted' AND workspace_id::text > :after
                                ORDER BY workspace_id LIMIT :n""", after=after, n=lim + 1)
    rows = [r for r in rows if actor.membership(r["tenant_id"])]
    more = len(rows) > lim
    rows = rows[:lim]
    nxt = encode_cursor(f"workspaces:{actor.account_id}", {"after": str(rows[-1]["workspace_id"])}) if more else None
    return {"items": [_link_json(r) for r in rows], "page": {"next_cursor": nxt, "limit": lim}}


def list_members(actor: Actor, tenant_id: str, cursor: str | None, lim: int) -> dict:
    from .identity import membership_json
    authz.check(actor, "read", tenant_id)
    state = decode_cursor(f"members:{tenant_id}", cursor) or {}
    after = state.get("after", "")
    with db.scoped(actor.account_id) as conn:
        rows = db.all_(conn, """SELECT * FROM memberships WHERE tenant_id=:t AND account_id::text > :after
                                ORDER BY account_id LIMIT :n""", t=tenant_id, after=after, n=lim + 1)
    more = len(rows) > lim
    rows = rows[:lim]
    nxt = encode_cursor(f"members:{tenant_id}", {"after": str(rows[-1]["account_id"])}) if more else None
    return {"items": [membership_json(r) for r in rows], "page": {"next_cursor": nxt, "limit": lim}}


# ------------------------------------------------------------------ op application

class OpOutcome(Exception):
    """A non-accepted result for one op, carried out of the op transaction (which then rolls back)."""

    def __init__(self, result: dict):
        self.result = result


def _rej(op, code, **extra):
    return OpOutcome({"op_id": op["op_id"], "status": "rejected", "problem": problem(code, **extra)})


def _conflict(op, reason, head, merge=None):
    return OpOutcome({"op_id": op["op_id"], "status": "conflict", "reason": reason,
                      "server_head": entity_json(head) if head else None, "merge": merge})


def _blocked(op, reason, by=None):
    return OpOutcome({"op_id": op["op_id"], "status": "blocked", "reason": reason, "blocked_by": by})


def _top_changes(a, b):
    a, b = a or {}, b or {}
    return {"/" + k for k in set(a) | set(b) if canonical(a.get(k)) != canonical(b.get(k))}


def _merge(conn, kind, op, head) -> dict:
    none = {"possible": False, "fields": [], "merged_data": None, "merged_sha256": None}
    if op["op"] != "update" or head["deleted_at"] is not None or op["base_rev"] is None:
        return none
    base = db.one(conn, "SELECT * FROM entity_revisions WHERE kind=:k AND id=:i AND rev=:r", k=kind, i=op["entity_id"],
                  r=op["base_rev"])
    if base is None or base["sha256"] != op["base_sha256"] or base["data"] is None:
        return none
    local = set(op.get("changed_fields") or _top_changes(base["data"], op["data"]))
    remote = _top_changes(base["data"], head["data"])
    indep = set(merge_policy()["independent_fields"].get(kind, []))
    if not local <= indep or not remote <= indep or local & remote:
        return none
    merged = copy.deepcopy(head["data"])
    for f in local:
        k = f[1:]
        if k in op["data"]:
            merged[k] = copy.deepcopy(op["data"][k])
        else:
            merged.pop(k, None)
    return {"possible": True, "fields": sorted(local), "merged_data": merged, "merged_sha256": sha256_of(merged)}


def _target_brand(kind: str, op: dict, req_brand):
    if kind == "workspace":
        return None
    if kind == "brand":
        return op["entity_id"]
    return req_brand


def _check_refs(conn, kind, data, ws, brand, op):
    """Cross-entity references must resolve inside the same workspace AND brand. Another brand's or tenant's id is
    indistinguishable from a missing one (blocked dependency_missing), so there is no existence oracle."""
    ids: list[tuple[str | None, str]] = []
    for f in REFERENCE_FIELDS.get(kind, []):
        if data.get(f):
            ids.append(("content_item", data[f]))
    if kind == "plan":
        ids += [("content_item", it["content_id"]) for it in data.get("items") or []]
    if kind == "approval":
        t = data["target"]
        ids.append((t["kind"], t["id"]))
    for k, i in ids:
        row = db.one(conn, """SELECT kind FROM entity_heads WHERE id=:i AND (CAST(:k AS text) IS NULL OR kind=CAST(:k AS text))
                              AND workspace_id=:w AND brand_id IS NOT DISTINCT FROM CAST(:b AS uuid) LIMIT 1""",
                     i=i, k=k, w=ws, b=brand)
        if row is None:
            raise _blocked(op, "dependency_missing")
    if kind == "approval":
        t = data["target"]
        rev = db.one(conn, """SELECT sha256 FROM entity_revisions WHERE kind=:k AND id=:i AND rev=:r AND workspace_id=:w
                              AND brand_id IS NOT DISTINCT FROM CAST(:b AS uuid)""", k=t["kind"], i=t["id"], r=t["rev"], w=ws, b=brand)
        if rev is None or ("sha256" in t and rev["sha256"] != t["sha256"]):
            raise _blocked(op, "dependency_missing")


def _check_stage_policy(conn, kind, op, head, data, ws, brand) -> None:
    """PH03-W02-I02 D-01/D-02/D-03 and Issue #79, at the one server writer (push, PUT/DELETE, restore/undo all use
    apply_op), after the per-workspace `workspace_links ... FOR UPDATE` lock: concurrent ops of one workspace are
    serialised, so the checks below and the write are atomic (READ COMMITTED: each statement sees committed rows)."""
    def refuse(bad):
        raise _rej(op, "validation_failed", errors=[{"pointer": bad[0], "code": bad[1]}])

    head_data = head["data"] if head is not None else None
    if kind == "content_item":
        bad = stage_policy.check_content_op(op["op"], head_data, data)
        if bad:
            refuse(bad)
        return
    if kind not in stage_policy.CHILD_KINDS:
        return
    cid = (data or head_data or {}).get("content_id")
    if not cid:
        return
    parent = db.one(conn, """SELECT data->>'stage' AS st FROM entity_heads WHERE kind='content_item' AND id=CAST(:i AS uuid)
                             AND workspace_id=:w AND deleted_at IS NULL""", i=cid, w=ws)
    bad = stage_policy.check_child_op(parent["st"] if parent else None)
    if bad:
        refuse(bad)
    if kind == "brief" and op["op"] == "create":
        dup = db.one(conn, """SELECT id FROM entity_heads WHERE kind='brief' AND workspace_id=:w
                              AND brand_id IS NOT DISTINCT FROM CAST(:b AS uuid) AND deleted_at IS NULL
                              AND data->>'content_id'=:c AND id<>CAST(:i AS uuid) LIMIT 1""",
                     w=ws, b=brand, c=cid, i=op["entity_id"])
        if dup is not None:
            refuse(("/data/content_id", "brief_exists"))   # existing duplicates are kept; only a new one is refused


PLAN_BLOCK_SPAN_MAX = 366   # S-W06-1 (domain 1.2.0): longest blocked range, inclusive days


def plan_structural_errors(data: dict, base: str = "") -> list[dict]:
    """S-W06-1 rules the schema cannot express for PlanData (domain.v1 1.2.0): every blocked range has
    end_date >= start_date (code blocked_range_reversed) and spans at most 366 days inclusive (blocked_range_too_long).
    Counts (<= 64 ranges) and unique publishing_days are schema rules (maxItems / uniqueItems). Runs after the writer
    schema, so dates are valid common.v1 Date strings. Mirrored by tools/contracts/contractlib.py plan_blocked_errors."""
    errs = []
    for i, b in enumerate(data.get("blocked_dates") or []):
        try:
            a, z = dt.date.fromisoformat(b["start_date"]), dt.date.fromisoformat(b["end_date"])
        except (KeyError, TypeError, ValueError):
            errs.append({"pointer": f"{base}/blocked_dates/{i}", "code": "invalid_date"})
            continue
        if z < a:
            errs.append({"pointer": f"{base}/blocked_dates/{i}/end_date", "code": "blocked_range_reversed"})
        elif (z - a).days + 1 > PLAN_BLOCK_SPAN_MAX:
            errs.append({"pointer": f"{base}/blocked_dates/{i}/end_date", "code": "blocked_range_too_long"})
    return errs[:50]


def apply_op(conn, actor: Actor, device_id: str | None, ws_row, req_brand, op: dict, origin_op_id: str | None) -> dict:
    """Applies one op inside `conn` (a scoped transaction). Returns an Accepted result or raises OpOutcome."""
    kind = op["entity"]
    ws = str(ws_row["workspace_id"])
    tenant = str(ws_row["tenant_id"])
    target_brand = _target_brand(kind, op, req_brand)
    # PH03-W02-I02 P-01: an approval entity is a decision that needs `approve` (roles.v1), not `write`
    action = "manage_brand" if kind == "brand" else "approve" if kind == "approval" else ("delete" if op["op"] == "delete" else "write")
    try:
        authz.check(actor, action, tenant, target_brand)
    except ApiError as e:
        raise _rej(op, e.code)
    # structural rules the schema cannot express
    if kind == "workspace" and op["entity_id"] != ws:
        raise _rej(op, "validation_failed", errors=[{"pointer": "/entity_id", "code": "workspace_mismatch"}])
    if kind not in ("workspace", "brand") and req_brand is None:
        raise _rej(op, "validation_failed", errors=[{"pointer": "/brand_id", "code": "brand_required"}])
    if kind == "brand_profile" and op["entity_id"] != req_brand:
        raise _rej(op, "validation_failed", errors=[{"pointer": "/entity_id", "code": "brand_profile_id"}])
    if op["op"] != "create" and op["entity_rev"] != (op["base_rev"] or 0) + 1:
        raise _rej(op, "validation_failed", errors=[{"pointer": "/entity_rev", "code": "not_successor"}])
    data = op["data"]
    if data is not None:
        if sha256_of(data) != op["sha256"]:
            raise _rej(op, "validation_failed", errors=[{"pointer": "/sha256", "code": "hash_mismatch"}])
        errs = validate_ref(f"domain.v1.json#/$defs/{DATA_DEF[kind]}", data, "/data")
        if errs:
            raise _rej(op, "validation_failed", errors=errs)
        if len(canonical(data).encode("utf-8")) > limit("entity.snapshot_max_bytes"):
            raise _rej(op, "payload_too_large")
        if kind == "content_item" and len(data.get("tags") or []) > limit("entity.tags_max"):
            raise _rej(op, "validation_failed", errors=[{"pointer": "/data/tags", "code": "max_items"}])
        if kind == "plan":
            errs = plan_structural_errors(data, "/data")
            if errs:
                raise _rej(op, "validation_failed", errors=errs)

    # Serialise per workspace: this row lock orders server_seq allocation with commit order.
    seq_row = db.one(conn, "SELECT last_seq FROM workspace_links WHERE workspace_id=:w FOR UPDATE", w=ws)
    if seq_row is None:
        raise _rej(op, "not_found")
    if kind not in ("workspace", "brand"):
        if db.one(conn, "SELECT 1 AS x FROM brands WHERE brand_id=:b AND workspace_id=:w", b=req_brand, w=ws) is None:
            raise _rej(op, "not_found")

    head = db.one(conn, "SELECT * FROM entity_heads WHERE kind=:k AND id=:i FOR UPDATE", k=kind, i=op["entity_id"])
    if op["op"] == "create":
        if head is not None:
            if str(head["workspace_id"]) != ws or (head["brand_id"] and str(head["brand_id"]) != str(target_brand)):
                raise _rej(op, "id_collision")
            raise _conflict(op, "already_exists", head)
        if db.one(conn, "SELECT bb_entity_exists_anywhere(:k, :i) AS x", k=kind, i=op["entity_id"])["x"]:
            raise _rej(op, "id_collision")
        if kind == "brand" and db.one(conn, "SELECT 1 AS x FROM brands WHERE brand_id=:b", b=op["entity_id"]):
            raise _rej(op, "id_collision")
    else:
        if head is None or str(head["workspace_id"]) != ws or \
                (str(head["brand_id"]) if head["brand_id"] else None) != (str(target_brand) if target_brand else None):
            raise _rej(op, "not_found")
        if head["deleted_at"] is not None:
            raise _conflict(op, "deleted", head)
        if head["rev"] != op["base_rev"] or head["sha256"] != op["base_sha256"]:
            raise _conflict(op, "stale_base", head, _merge(conn, kind, op, head))
        if data is not None:
            for f in merge_policy()["immutable_fields"].get(kind, []):
                k = f[1:]
                if canonical(data.get(k)) != canonical(head["data"].get(k)):
                    raise _rej(op, "validation_failed", errors=[{"pointer": "/data" + f, "code": "immutable"}])
            if kind == "approval" and head["data"].get("revoked_at") is not None and data.get("revoked_at") is None:
                raise _rej(op, "validation_failed", errors=[{"pointer": "/data/revoked_at", "code": "revoke_only"}])
    _check_stage_policy(conn, kind, op, head, data, ws, target_brand)
    if data is not None:
        _check_refs(conn, kind, data, ws, target_brand, op)

    now = utcnow()
    seq = db.one(conn, "UPDATE workspace_links SET last_seq = last_seq + 1 WHERE workspace_id=:w RETURNING last_seq",
                 w=ws)["last_seq"]
    sha = op["sha256"] if data is not None else TOMBSTONE_SHA256
    deleted_at = now if op["op"] == "delete" else None
    if kind == "brand" and op["op"] == "create":
        db.exec_(conn, "INSERT INTO brands (brand_id, tenant_id, workspace_id, created_at) VALUES (:b, :t, :w, :c)",
                 b=op["entity_id"], t=tenant, w=ws, c=now)
    params = dict(k=kind, i=op["entity_id"], t=tenant, w=ws, b=target_brand, r=op["entity_rev"], p=op["base_rev"],
                  s=sha, c=now, d=deleted_at, o=device_id, data=json.dumps(data) if data is not None else None, q=seq)
    if head is None:
        db.exec_(conn, """INSERT INTO entity_heads (kind, id, tenant_id, workspace_id, brand_id, rev, parent_rev, sha256,
                              created_at, updated_at, deleted_at, origin_device_id, data, server_seq)
                          VALUES (:k, :i, :t, :w, :b, :r, :p, :s, :c, :c, :d, :o, CAST(:data AS jsonb), :q)""", **params)
    else:
        db.exec_(conn, """UPDATE entity_heads SET rev=:r, parent_rev=:p, sha256=:s, updated_at=:c, deleted_at=:d,
                              origin_device_id=:o, data=CAST(:data AS jsonb), server_seq=:q WHERE kind=:k AND id=:i""",
                 **params)
    db.exec_(conn, """INSERT INTO entity_revisions (kind, id, rev, tenant_id, workspace_id, brand_id, parent_rev, sha256,
                          deleted, origin_device_id, origin_op_id, server_seq, created_at, data)
                      VALUES (:k, :i, :r, :t, :w, :b, :p, :s, :del, :o, :op, :q, :c, CAST(:data AS jsonb))""",
             **params, op=origin_op_id, **{"del": op["op"] == "delete"})
    _derived_after_write(conn, kind, op["entity_id"], tenant, ws, target_brand, op["entity_rev"], data)
    events.append(conn, tenant, ws, target_brand, "sync.changed",
                  {"workspace_id": ws, "brand_id": str(target_brand) if target_brand else None, "server_seq": int(seq)})
    return {"op_id": op["op_id"], "status": "accepted", "acked_rev": op["entity_rev"],
            "acked_sha256": op["sha256"], "server_seq": int(seq), "duplicate": False}


# ------------------------------------------------------------------ derived retrieval data

def _derived_after_write(conn, kind, eid, tenant, ws, brand, rev, data) -> None:
    """Search rows are derived from the head. A write replaces them; a delete removes them in the same transaction."""
    invalidate_derived(conn, kind, eid)
    if data is None:
        return
    text_parts = [data.get(k) for k in ("title", "name", "topic", "display_name") if isinstance(data.get(k), str)]
    if text_parts:
        db.exec_(conn, """INSERT INTO derived_index (subject_kind, subject_id, tenant_id, workspace_id, brand_id,
                              source_rev, index_name, content, created_at)
                          VALUES (:k, :i, :t, :w, :b, :r, 'search', :c, :at)""",
                 k=kind, i=eid, t=tenant, w=ws, b=brand, r=rev, c=" ".join(text_parts)[:2000], at=utcnow())


def invalidate_derived(conn, subject_kind: str, subject_id) -> int:
    """Deletion-time invalidation interface: removes every derived row (indexes, future embeddings, caches) of a
    subject. Called before a deletion is acknowledged, in the deleting transaction."""
    return db.exec_(conn, "DELETE FROM derived_index WHERE subject_kind=:k AND subject_id=:i",
                    k=subject_kind, i=subject_id).rowcount


def invalidate_derived_scope(conn, workspace_id=None, tenant_id=None) -> int:
    if workspace_id:
        return db.exec_(conn, "DELETE FROM derived_index WHERE workspace_id=:w", w=workspace_id).rowcount
    return db.exec_(conn, "DELETE FROM derived_index WHERE tenant_id=:t", t=tenant_id).rowcount


# ------------------------------------------------------------------ push

def _op_fingerprint(op: dict) -> str:
    return sha256_of({k: v for k, v in op.items() if k not in ("seq", "client_created_at")})


def push(actor: Actor, req: dict) -> dict:
    if req["device_id"] != actor.device_id:
        raise ApiError("validation_failed", errors_=[{"pointer": "/device_id", "code": "device_mismatch"}])
    ops = req["ops"]
    if len(ops) > limit("sync.push_max_ops"):
        raise ApiError("payload_too_large")
    seqs = [o["seq"] for o in ops]
    if any(b <= a for a, b in zip(seqs, seqs[1:])):
        raise ApiError("validation_failed", errors_=[{"pointer": "/ops", "code": "seq_not_ascending"}])
    results, unresolved = [], {}
    for op in ops:
        key = (op["entity"], op["entity_id"])
        if key in unresolved:
            results.append({"op_id": op["op_id"], "status": "blocked", "reason": "earlier_op_unresolved",
                            "blocked_by": unresolved[key]})
            continue
        r = push_one(actor, req, op)
        if r["status"] != "accepted":
            unresolved[key] = op["op_id"]
        results.append(r)
    return {"results": results}


def sync_scope(device_id: str) -> str:
    return f"sync:{device_id}"


def push_one(actor: Actor, req: dict, op: dict) -> dict:
    ws = req["workspace_id"]
    scope = sync_scope(req["device_id"])
    # Scope/role first (not recorded under the key), mirroring the authorisation order.
    with db.scoped(actor.account_id) as conn:
        try:
            ws_row = authz.workspace(conn, actor, ws)
        except ApiError as e:
            return {"op_id": op["op_id"], "status": "rejected", "problem": problem(e.code)}
    try:
        replay = idem.claim(actor.account_id, scope, op["idempotency_key"], _op_fingerprint(op))
    except ApiError as e:
        if e.code == "idempotency_in_progress":
            return {"op_id": op["op_id"], "status": "retry", "problem": problem(e.code, retry_after_s=1)}
        return {"op_id": op["op_id"], "status": "rejected", "problem": problem(e.code)}
    if replay is not None:
        res = dict(replay[1])
        res["duplicate"] = True
        return res
    try:
        with db.scoped(actor.account_id) as conn:
            res = apply_op(conn, actor, req["device_id"], ws_row, req["brand_id"], op, op["op_id"])
            idem.finish(conn, actor.account_id, scope, op["idempotency_key"], 200, res)
        return res
    except OpOutcome as o:
        idem.release(actor.account_id, scope, op["idempotency_key"])
        return o.result
    except IntegrityError:
        # A concurrent writer won a race on the same id: nothing of this op committed.
        idem.release(actor.account_id, scope, op["idempotency_key"])
        return {"op_id": op["op_id"], "status": "retry", "problem": problem("service_unavailable", retry_after_s=1)}
    except BaseException:
        idem.release(actor.account_id, scope, op["idempotency_key"])
        raise


# ------------------------------------------------------------------ direct entity REST (one sync op)

def _visible_head(conn, actor: Actor, kind: str, eid: str):
    head = db.one(conn, "SELECT * FROM entity_heads WHERE kind=:k AND id=:i", k=kind, i=eid)
    if head is None:
        raise ApiError("not_found")
    authz.check(actor, "read", head["tenant_id"], head["brand_id"])
    return head


def get_entity(actor: Actor, kind: str, eid: str):
    with db.scoped(actor.account_id) as conn:
        head = _visible_head(conn, actor, kind, eid)
    authz.check(actor, "read", head["tenant_id"], head["brand_id"], deleted=head["deleted_at"] is not None)
    return entity_json(head)


def put_entity(actor: Actor, kind: str, eid: str, body: dict, rev_match: int | None, none_match: str | None, key: str):
    """Online direct write with the semantics of one sync op (SPEC §5.1 concurrency)."""
    creating = none_match == "*"
    if not creating and rev_match is None:
        raise ApiError("precondition_required")
    ws = body["workspace_id"]
    brand = body["brand_id"]
    op_id = str(uuid.uuid4())

    def effect(conn):
        ws_row = authz.workspace(conn, actor, ws)
        if creating:
            op = {"op_id": op_id, "entity": kind, "entity_id": eid, "entity_rev": 1, "op": "create", "base_rev": None,
                  "base_sha256": None, "data": body["data"], "sha256": body["sha256"]}
        else:
            head = db.one(conn, "SELECT * FROM entity_heads WHERE kind=:k AND id=:i", k=kind, i=eid)
            if head is None or str(head["workspace_id"]) != ws:
                raise ApiError("not_found")
            authz.check(actor, "read", head["tenant_id"], head["brand_id"])
            if head["deleted_at"] is not None:
                raise ApiError("entity_deleted")
            if head["rev"] != rev_match or (body["base_sha256"] is not None and body["base_sha256"] != head["sha256"]):
                raise ApiError("revision_conflict", current={"kind": kind, "id": eid, "rev": int(head["rev"]),
                                                             "sha256": head["sha256"]})
            op = {"op_id": op_id, "entity": kind, "entity_id": eid, "entity_rev": rev_match + 1, "op": "update",
                  "base_rev": rev_match, "base_sha256": head["sha256"], "data": body["data"], "sha256": body["sha256"]}
        try:
            apply_op(conn, actor, actor.device_id, ws_row, brand, op, None)
        except OpOutcome as o:
            raise _outcome_error(o.result, kind, eid)
        row = db.one(conn, "SELECT * FROM entity_heads WHERE kind=:k AND id=:i", k=kind, i=eid)
        return (201 if creating else 200), entity_json(row), {"ETag": f'"rev-{row["rev"]}"'}

    return idem.run(actor.account_id, f"PUT /entities/{kind}/{eid}", key, {"body": body, "if_match": rev_match,
                                                                          "if_none_match": none_match}, effect)


def delete_entity(actor: Actor, kind: str, eid: str, rev_match: int | None, key: str):
    if rev_match is None:
        raise ApiError("precondition_required")

    def effect(conn):
        head = db.one(conn, "SELECT * FROM entity_heads WHERE kind=:k AND id=:i", k=kind, i=eid)
        if head is None:
            raise ApiError("not_found")
        authz.check(actor, "read", head["tenant_id"], head["brand_id"])
        if head["deleted_at"] is not None:
            raise ApiError("entity_deleted")
        if head["rev"] != rev_match:
            raise ApiError("revision_conflict", current={"kind": kind, "id": eid, "rev": int(head["rev"]),
                                                         "sha256": head["sha256"]})
        ws_row = authz.workspace(conn, actor, str(head["workspace_id"]))
        op = {"op_id": str(uuid.uuid4()), "entity": kind, "entity_id": eid, "entity_rev": rev_match + 1, "op": "delete",
              "base_rev": rev_match, "base_sha256": head["sha256"], "data": None, "sha256": None}
        req_brand = str(head["brand_id"]) if head["brand_id"] and kind != "brand" else None
        try:
            apply_op(conn, actor, actor.device_id, ws_row, req_brand, op, None)
        except OpOutcome as o:
            raise _outcome_error(o.result, kind, eid)
        row = db.one(conn, "SELECT * FROM entity_heads WHERE kind=:k AND id=:i", k=kind, i=eid)
        return 200, entity_json(row), {"ETag": f'"rev-{row["rev"]}"'}

    return idem.run(actor.account_id, f"DELETE /entities/{kind}/{eid}", key, {"if_match": rev_match}, effect)


def _outcome_error(result: dict, kind, eid) -> ApiError:
    st = result["status"]
    if st == "rejected":
        p = result["problem"]
        return ApiError(p["code"], errors_=p.get("errors"))
    if st == "conflict":
        h = result.get("server_head")
        if result["reason"] == "already_exists" and h:
            return ApiError("revision_conflict", current={"kind": kind, "id": eid, "rev": h["rev"], "sha256": h["sha256"]})
        if result["reason"] == "deleted":
            return ApiError("entity_deleted")
        return ApiError("revision_conflict", current={"kind": kind, "id": eid, "rev": h["rev"], "sha256": h["sha256"]} if h else None)
    if st == "blocked":
        return ApiError("validation_failed", errors_=[{"pointer": "/data", "code": result["reason"]}])
    return ApiError("service_unavailable")


def list_revisions(actor: Actor, kind: str, eid: str, cursor: str | None, lim: int) -> dict:
    binding = f"revisions:{kind}:{eid}"
    after = (decode_cursor(binding, cursor) or {}).get("after", 0)
    with db.scoped(actor.account_id) as conn:
        head = _visible_head(conn, actor, kind, eid)
        rows = db.all_(conn, """SELECT * FROM entity_revisions WHERE kind=:k AND id=:i AND rev > :a
                                AND (data IS NOT NULL OR deleted) ORDER BY rev LIMIT :n""", k=kind, i=eid, a=after, n=lim + 1)
    more = len(rows) > lim
    rows = rows[:lim]
    return {"items": [_revision_entity(r, head["created_at"]) for r in rows],
            "page": {"next_cursor": encode_cursor(binding, {"after": int(rows[-1]["rev"])}) if more else None, "limit": lim}}


def get_revision(actor: Actor, kind: str, eid: str, rev: int) -> dict:
    with db.scoped(actor.account_id) as conn:
        head = _visible_head(conn, actor, kind, eid)
        row = db.one(conn, "SELECT * FROM entity_revisions WHERE kind=:k AND id=:i AND rev=:r", k=kind, i=eid, r=rev)
    if row is None:
        raise ApiError("not_found")
    if row["data"] is None and not row["deleted"]:
        raise ApiError("entity_deleted")          # payload purged by retention
    return _revision_entity(row, head["created_at"])


# ------------------------------------------------------------------ pull

def _brand_filter_ok(actor: Actor, ws_row, brand_id):
    if brand_id is not None:
        with db.scoped(actor.account_id) as conn:
            authz.brand_in_workspace(conn, actor, ws_row, brand_id)


def changes(actor: Actor, workspace_id: str, brand_id: str | None, cursor: str | None, lim: int) -> dict:
    binding = f"changes:{workspace_id}:{brand_id}"
    state = decode_cursor(binding, cursor)
    now = utcnow()
    with db.scoped(actor.account_id) as conn:
        ws_row = authz.workspace(conn, actor, workspace_id)
        authz.check(actor, "read", ws_row["tenant_id"], brand_id)
        if brand_id:
            authz.brand_in_workspace(conn, actor, ws_row, brand_id)
        after = 0
        if state is not None:
            after = int(state["seq"])
            issued = dt.datetime.fromtimestamp(state["at"], dt.timezone.utc)
            if now - issued > dt.timedelta(days=limit("sync.change_log_retention_days")) or after < ws_row["purge_floor_seq"]:
                raise ApiError("snapshot_required")
        elif ws_row["purge_floor_seq"] > 0:
            pass  # a fresh pull starts from the retained heads, which is complete by construction
        lim = min(lim, limit("sync.changes_max_items"))
        m = actor.membership(ws_row["tenant_id"])
        allowed = None if m["brand_ids"] is None else [str(b) for b in m["brand_ids"]]
        rows = db.all_(conn, """SELECT * FROM entity_heads WHERE workspace_id=:w AND server_seq > :a
                                AND (CAST(:b AS uuid) IS NULL OR brand_id IS NULL OR brand_id = CAST(:b AS uuid))
                                AND (CAST(:allowed AS uuid[]) IS NULL OR brand_id IS NULL OR brand_id = ANY(CAST(:allowed AS uuid[])))
                                ORDER BY server_seq LIMIT :n""",
                       w=workspace_id, a=after, b=brand_id, allowed=allowed, n=lim + 1)
        watermark = ws_row["last_seq"]
    more = len(rows) > lim
    rows = rows[:lim]
    last = int(rows[-1]["server_seq"]) if (rows and more) else max(after, int(watermark))
    return {"changes": [entity_json(r) for r in rows],
            "next_cursor": encode_cursor(binding, {"seq": last, "at": int(now.timestamp())}),
            "has_more": more, "server_time": ts(now)}


def list_entities(actor: Actor, workspace_id: str, kind: str | None, brand_id: str | None, include_deleted: bool,
                  cursor: str | None, lim: int):
    binding = f"entities:{workspace_id}:{kind}:{brand_id}:{include_deleted}"
    state = decode_cursor(binding, cursor) or {}
    with db.engine().connect() as raw:
        raw = raw.execution_options(isolation_level="REPEATABLE READ")
        with raw.begin():
            db.set_actor(raw, actor.account_id)
            ws_row = authz.workspace(raw, actor, workspace_id)
            authz.check(actor, "read", ws_row["tenant_id"], brand_id)
            if brand_id:
                authz.brand_in_workspace(raw, actor, ws_row, brand_id)
            m = actor.membership(ws_row["tenant_id"])
            allowed = None if m["brand_ids"] is None else [str(b) for b in m["brand_ids"]]
            rows = db.all_(raw, """SELECT * FROM entity_heads WHERE workspace_id=:w
                    AND (CAST(:k AS text) IS NULL OR kind = :k)
                    AND (CAST(:b AS uuid) IS NULL OR brand_id IS NULL OR brand_id = CAST(:b AS uuid))
                    AND (CAST(:allowed AS uuid[]) IS NULL OR brand_id IS NULL OR brand_id = ANY(CAST(:allowed AS uuid[])))
                    AND (:inc OR deleted_at IS NULL)
                    AND (kind, id::text) > (:ak, :ai)
                    ORDER BY kind, id LIMIT :n""",
                           w=workspace_id, k=kind, b=brand_id, allowed=allowed, inc=include_deleted,
                           ak=state.get("k", ""), ai=state.get("i", ""), n=lim + 1)
            # Watermark for resuming /sync/changes: taken in the same snapshot as the rows (SPEC §4.7).
            watermark = int(state.get("w") or db.one(raw, "SELECT last_seq FROM workspace_links WHERE workspace_id=:w",
                                                     w=workspace_id)["last_seq"])
    more = len(rows) > lim
    rows = rows[:lim]
    nxt = encode_cursor(binding, {"k": rows[-1]["kind"], "i": str(rows[-1]["id"]), "w": watermark}) if more else None
    return {"items": [entity_json(r) for r in rows], "page": {"next_cursor": nxt, "limit": lim}}, watermark


def sync_cursor_for(workspace_id: str, brand_id: str | None, seq: int) -> str:
    """Cursor equivalent to a Blueberry-Sync-Seq watermark (for clients resuming after a snapshot)."""
    return encode_cursor(f"changes:{workspace_id}:{brand_id}", {"seq": seq, "at": int(utcnow().timestamp())})


# ------------------------------------------------------------------ reconciliation (SPEC §4.6)

def reconcile(actor: Actor, req: dict) -> dict:
    if req["device_id"] != actor.device_id:
        raise ApiError("validation_failed", errors_=[{"pointer": "/device_id", "code": "device_mismatch"}])
    out = []
    with db.scoped(actor.account_id) as conn:
        ws_row = db.one(conn, "SELECT * FROM workspace_links WHERE workspace_id=:w", w=req["workspace_id"])
        ws_visible = ws_row is not None and actor.membership(ws_row["tenant_id"]) is not None
        for q in req["ops"]:
            out.append(_reconcile_one(conn, actor, req["device_id"], q, req["workspace_id"] if ws_visible else None))
    return {"results": out}


def _reconcile_one(conn, actor: Actor, device: str, q: dict, workspace_id: str | None) -> dict:
    now = utcnow()
    base = {"idempotency_key": q["idempotency_key"], "op_id": q["op_id"], "state": "indeterminate", "evidence": "none",
            "acked_rev": None, "acked_sha256": None, "server_seq": None, "server_head": None, "same_effect": None}
    not_applied = dict(base, state="not_applied", evidence="revision_history")
    rec = db.one(conn, "SELECT * FROM idempotency_records WHERE account_id=:a AND scope=:s AND key=:k",
                 a=actor.account_id, s=sync_scope(device), k=q["idempotency_key"])
    if rec is not None and rec["expires_at"] > now and rec["state"] == "in_progress" and \
            (rec["lease_until"] is None or rec["lease_until"] > now):
        return dict(base, state="in_progress")
    if workspace_id is None:
        return not_applied                      # workspace outside scope: exactly like an id that never existed
    kind, eid, rev = q["entity"], q["entity_id"], q["entity_rev"]
    head = db.one(conn, "SELECT * FROM entity_heads WHERE kind=:k AND id=:i", k=kind, i=eid)
    marker = db.one(conn, "SELECT * FROM purge_markers WHERE kind=:k AND id=:i", k=kind, i=eid)
    scope_row = head or marker
    visible = False
    if scope_row is not None:
        m = actor.membership(scope_row["tenant_id"])
        visible = (m is not None and str(scope_row["workspace_id"]) == workspace_id and
                   (m["brand_ids"] is None or scope_row["brand_id"] is None or
                    str(scope_row["brand_id"]) in {str(b) for b in m["brand_ids"]}))
    headref = head_ref(head) if (head is not None and visible) else None
    if rec is not None and rec["expires_at"] > now and rec["state"] == "done" and visible:
        r = rec["response"]["body"]
        if r.get("status") == "accepted" and r["acked_rev"] == rev and r["acked_sha256"] == q["sha256"]:
            return dict(base, state="applied", evidence="idempotency_record", acked_rev=rev, acked_sha256=q["sha256"],
                        server_seq=r["server_seq"], server_head=headref)
    if scope_row is not None and not visible:
        return not_applied
    if marker is not None and head is None:
        return dict(base, server_head={"rev": int(marker["final_rev"]), "sha256": marker["sha256"], "deleted": True})
    if head is None:
        return not_applied
    row = db.one(conn, "SELECT * FROM entity_revisions WHERE kind=:k AND id=:i AND rev=:r", k=kind, i=eid, r=rev)
    if row is None:
        if head["rev"] < rev:
            return dict(not_applied, server_head=headref)
        return dict(base, server_head=headref)   # evidence gap: never assumed not applied
    mine = row["origin_device_id"] is not None and str(row["origin_device_id"]) == device and \
        row["origin_op_id"] is not None and str(row["origin_op_id"]) == q["op_id"]
    same = row["deleted"] if q["op"] == "delete" else ((not row["deleted"]) and row["sha256"] == q["sha256"])
    if mine and same:
        return dict(base, state="applied", evidence="revision_history", acked_rev=rev, acked_sha256=q["sha256"],
                    server_seq=int(row["server_seq"]), server_head=headref)
    return dict(base, state="superseded", evidence="revision_history", server_head=headref, same_effect=same)


# ------------------------------------------------------------------ retention primitives (SPEC §4.5, §7)

def purge_payloads(conn, kind: str, eid: str) -> int:
    """Tombstoned entity past retention.tombstone_payload_days: revision payloads go, evidence stays."""
    db.exec_(conn, "SELECT set_config('app.purge', 'on', true)")
    n = db.exec_(conn, """UPDATE entity_revisions SET data = NULL, payload_purged = true
                          WHERE kind=:k AND id=:i AND (data IS NOT NULL OR NOT payload_purged)""", k=kind, i=eid).rowcount
    db.exec_(conn, "SELECT set_config('app.purge', 'off', true)")
    invalidate_derived(conn, kind, eid)
    return n


def purge_entity(conn, kind: str, eid: str) -> None:
    """Tombstone purged: head, revisions and evidence collapse to a content-free purge marker (kept until account
    deletion). Clients with a cursor from before the purge must resnapshot (purge_floor_seq)."""
    head = db.one(conn, "SELECT * FROM entity_heads WHERE kind=:k AND id=:i FOR UPDATE", k=kind, i=eid)
    if head is None or head["deleted_at"] is None:
        raise ValueError("only tombstoned entities are purged")
    db.exec_(conn, """INSERT INTO purge_markers (kind, id, tenant_id, workspace_id, brand_id, final_rev, sha256, purged_at)
                      VALUES (:k, :i, :t, :w, :b, :r, :s, :at) ON CONFLICT (kind, id) DO NOTHING""",
             k=kind, i=eid, t=head["tenant_id"], w=head["workspace_id"], b=head["brand_id"], r=head["rev"],
             s=head["sha256"], at=utcnow())
    db.exec_(conn, "SELECT set_config('app.purge', 'on', true)")
    db.exec_(conn, "DELETE FROM entity_revisions WHERE kind=:k AND id=:i", k=kind, i=eid)
    db.exec_(conn, "SELECT set_config('app.purge', 'off', true)")
    db.exec_(conn, "DELETE FROM entity_heads WHERE kind=:k AND id=:i", k=kind, i=eid)
    db.exec_(conn, "UPDATE workspace_links SET purge_floor_seq = last_seq WHERE workspace_id=:w", w=head["workspace_id"])
    invalidate_derived(conn, kind, eid)
