"""PH03-W02-I01 Content Domain R-01/R-02 on the server: exact historical revision read, truthful revision state, safe
manual restore against an exact current base and compare-and-apply undo, with provenance (alembic 0007).

Same rules as the native store (src/storage/bb_stg_revision.c; shared vectors tests/storage/fixtures/
revision_restore_vectors.json). Domain functions only: no route, no OpenAPI or contracts/v1 change (the proposed wire
form is docs/development/phase03/workstreams/W02-I01-revision-restore/INTERFACE_DELTA.md, not adopted).

Every write is ONE scoped transaction that locks the entity head (FOR UPDATE), verifies the exact base, writes the new
revision through the one admitted writer (domain.apply_op: authorisation, schema validation, immutable fields, refs,
server_seq, sync.changed event, derived-data refresh) and the provenance row. A concurrent writer either commits first
(the base is then stale and this call is refused) or waits on the head lock and is refused itself. Nothing is retried
or merged. Refusals raise RevisionRefused (a domain outcome, not an HTTP problem: mapping is part of the delta) or the
existing authorisation ApiError (not_found before forbidden, as authz.check)."""
from __future__ import annotations

import copy
import json
import uuid

from . import authz, db
from .contract import TOMBSTONE_SHA256, canonical, merge_policy, sha256_of
from .domain import OpOutcome, apply_op
from .identity import Actor
from .problems import ApiError, ts, utcnow

KEPT = {"content_item": ("stage", "legacy_status")}          # stage-controlled: held from the base head
NOT_RESTORABLE = ("workspace", "brand", "approval")         # lifecycle is not a document restore


class RevisionRefused(Exception):
    """A refused read/restore/undo. code: unavailable | purged | tombstone | mismatched | stale_base |
    target_changed_since_apply | previous_mismatch | previous_unknown | not_undoable | immutable_differs | no_change |
    nothing_to_undo | deleted | unsupported_kind | invalid_ref. current: the head ref when relevant."""

    def __init__(self, code: str, detail: str = "", current: dict | None = None):
        super().__init__(f"{code}: {detail}" if detail else code)
        self.code, self.detail, self.current = code, detail, current


def _sha_ok(s) -> bool:
    return isinstance(s, str) and len(s) == 64 and all(c in "0123456789abcdef" for c in s)


def _check_ref(rev, sha, what="revision"):
    if not isinstance(rev, int) or isinstance(rev, bool) or rev < 1 or not _sha_ok(sha):
        raise RevisionRefused("invalid_ref", f"{what} is (rev >= 1, sha256 = 64 lowercase hex)")


def _state(row, sha: str) -> str:
    """available | tombstone | purged | mismatched | unavailable for the exact (rev, sha) asked."""
    if row is None or row["sha256"] != sha:
        return "unavailable"            # server revs are unique: another digest at this rev is not this revision
    if row["deleted"]:
        return "tombstone"
    if row["payload_purged"] or row["data"] is None:
        return "purged"
    if sha256_of(row["data"]) != row["sha256"]:
        return "mismatched"
    return "available"


def _refuse_state(state: str, what: str, rev: int):
    if state != "available":
        raise RevisionRefused(state, f"{what} revision {rev}")


def _head_for(conn, actor: Actor, kind: str, eid: str, action: str, lock: bool = False):
    head = db.one(conn, "SELECT * FROM entity_heads WHERE kind=:k AND id=:i" + (" FOR UPDATE" if lock else ""), k=kind, i=eid)
    if head is None:
        raise ApiError("not_found")
    authz.check(actor, action, head["tenant_id"], head["brand_id"])
    return head


def _provenance(conn, kind, eid, rev):
    p = db.one(conn, "SELECT * FROM revision_provenance WHERE kind=:k AND id=:i AND rev=:r", k=kind, i=eid, r=rev)
    if p is None:
        return None
    return {"action": p["action"],
            "source": None if p["source_rev"] is None else {"rev": int(p["source_rev"]), "sha256": p["source_sha256"]},
            "base": {"rev": int(p["base_rev"]), "sha256": p["base_sha256"]}, "actor_account_id": str(p["actor_account_id"]),
            "actor_device_id": str(p["actor_device_id"]) if p["actor_device_id"] else None,
            "kept_fields": list(p["kept_fields"]), "origin_op_id": str(p["origin_op_id"]), "created_at": ts(p["created_at"])}


def revision_state(actor: Actor, kind: str, eid: str, rev: int, sha256: str) -> str:
    _check_ref(rev, sha256)
    with db.scoped(actor.account_id) as conn:
        _head_for(conn, actor, kind, eid, "read")
        row = db.one(conn, "SELECT * FROM entity_revisions WHERE kind=:k AND id=:i AND rev=:r", k=kind, i=eid, r=rev)
        return _state(row, sha256)


def get_revision_exact(actor: Actor, kind: str, eid: str, rev: int, sha256: str) -> dict:
    """Exact read keyed by (kind, id, rev, sha256). unavailable -> RevisionRefused('unavailable'); mismatched ->
    RevisionRefused('mismatched'); purged and tombstone are returned with data null and their state."""
    _check_ref(rev, sha256)
    with db.scoped(actor.account_id) as conn:
        head = _head_for(conn, actor, kind, eid, "read")
        row = db.one(conn, "SELECT * FROM entity_revisions WHERE kind=:k AND id=:i AND rev=:r", k=kind, i=eid, r=rev)
        state = _state(row, sha256)
        if state in ("unavailable", "mismatched"):
            raise RevisionRefused(state, f"{kind} revision {rev}")
        prov = _provenance(conn, kind, eid, rev)
    return {"kind": kind, "id": eid, "rev": int(row["rev"]), "sha256": row["sha256"],
            "parent_rev": int(row["parent_rev"]) if row["parent_rev"] is not None else None,
            "state": state, "payload": "tombstone" if row["deleted"] else ("purged" if row["payload_purged"] else "present"),
            "data": row["data"] if state == "available" else None,
            "is_head": int(head["rev"]) == rev and head["sha256"] == sha256, "acknowledged": True,
            "origin_device_id": str(row["origin_device_id"]) if row["origin_device_id"] else None,
            "origin_op_id": str(row["origin_op_id"]) if row["origin_op_id"] else None,
            "server_seq": int(row["server_seq"]), "created_at": ts(row["created_at"]), "provenance": prov}


def _build(kind: str, src: dict, head: dict) -> tuple[dict, list[str]]:
    for f in merge_policy()["immutable_fields"].get(kind, []):
        k = f[1:]
        if (k in src) != (k in head) or canonical(src.get(k)) != canonical(head.get(k)):
            raise RevisionRefused("immutable_differs", f"data{f} of the source differs from the head")
    out, kept = copy.deepcopy(src), []
    for k in KEPT.get(kind, ()):
        if (k in src) == (k in head) and (k not in src or canonical(src[k]) == canonical(head[k])):
            continue
        if k in head:
            out[k] = copy.deepcopy(head[k])
        else:
            out.pop(k, None)
        kept.append("/" + k)
    return out, kept


def _write(actor: Actor, kind: str, eid: str, *, undo: bool, source: tuple[int, str] | None, base: tuple[int, str],
           expect_prev: tuple[int, str] | None = None) -> dict:
    if kind in NOT_RESTORABLE:
        raise RevisionRefused("unsupported_kind", f"{kind} revisions are not restored or undone")
    _check_ref(*base, what="base")
    if source is not None:
        _check_ref(*source, what="source")
    with db.scoped(actor.account_id) as conn:
        head = _head_for(conn, actor, kind, eid, "read", lock=True)
        authz.check(actor, "write", head["tenant_id"], head["brand_id"])     # role before any content outcome
        ref = {"rev": int(head["rev"]), "sha256": head["sha256"], "deleted": head["deleted_at"] is not None}
        if int(head["rev"]) != base[0] or head["sha256"] != base[1]:
            raise RevisionRefused("target_changed_since_apply" if undo else "stale_base",
                                  f"base rev {base[0]}, head rev {head['rev']}", ref)
        op_kind, src_ref = "update", source
        if undo:
            applied = db.one(conn, "SELECT * FROM entity_revisions WHERE kind=:k AND id=:i AND rev=:r", k=kind, i=eid, r=base[0])
            if applied is None or applied["sha256"] != base[1]:
                raise RevisionRefused("unavailable", f"applied revision {base[0]}")
            if applied["deleted"]:
                raise RevisionRefused("not_undoable", "a delete is never undone (no resurrection)")
            if applied["parent_rev"] is None:                      # the applied change was the create
                if expect_prev is not None:
                    raise RevisionRefused("previous_mismatch", "a create has no previous revision")
                op_kind, src_ref = "delete", None
            else:
                parent = db.one(conn, "SELECT * FROM entity_revisions WHERE kind=:k AND id=:i AND rev=:r", k=kind, i=eid,
                                r=applied["parent_rev"])
                if parent is None:
                    raise RevisionRefused("previous_unknown", "the applied revision's parent is not stored")
                src_ref = (int(parent["rev"]), parent["sha256"])
                if expect_prev is not None and tuple(expect_prev) != src_ref:
                    raise RevisionRefused("previous_mismatch", f"the applied revision's parent is rev {src_ref[0]}")
        if head["deleted_at"] is not None:
            raise RevisionRefused("deleted", f"{kind} {eid} is a tombstone", ref)
        kept: list[str] = []
        doc = None
        if op_kind == "update":
            row = db.one(conn, "SELECT * FROM entity_revisions WHERE kind=:k AND id=:i AND rev=:r", k=kind, i=eid, r=src_ref[0])
            _refuse_state(_state(row, src_ref[1]), "previous" if undo else "source", src_ref[0])
            doc, kept = _build(kind, row["data"], head["data"])
            if canonical(doc) == canonical(head["data"]):
                raise RevisionRefused("nothing_to_undo" if undo else "no_change",
                                      "only stage-controlled fields differ" if undo else "the restored document equals the head")
            # PH03-W02-I02 D-03 (QA F-02 / F-I01-03): restored content of an approved head is not the approved content:
            # demote to review in the same revision (edge approved -> review, approval_revoked_or_edited), as natively.
            # Scheduled/published heads are refused by apply_op (publication_active / published_content_protected).
            if kind == "content_item" and doc.get("stage") == "approved":
                doc["stage"] = "review"
        ws_row = authz.workspace(conn, actor, str(head["workspace_id"]))
        req_brand = str(head["brand_id"]) if head["brand_id"] and kind != "brand" else None
        op_id = str(uuid.uuid4())
        op = {"op_id": op_id, "entity": kind, "entity_id": eid, "entity_rev": base[0] + 1, "op": op_kind,
              "base_rev": base[0], "base_sha256": base[1], "data": doc,
              "sha256": sha256_of(doc) if doc is not None else None}
        try:
            res = apply_op(conn, actor, actor.device_id, ws_row, req_brand, op, op_id)
        except OpOutcome as o:
            r = o.result
            if r["status"] == "rejected":
                raise ApiError(r["problem"]["code"], errors_=r["problem"].get("errors"))
            raise RevisionRefused(r.get("reason") or r["status"], json.dumps(r, default=str)[:300], ref)
        new_sha = res["acked_sha256"] if doc is not None else TOMBSTONE_SHA256
        db.exec_(conn, """INSERT INTO revision_provenance (kind, id, rev, sha256, tenant_id, workspace_id, brand_id, action,
                              source_rev, source_sha256, base_rev, base_sha256, actor_account_id, actor_device_id,
                              kept_fields, origin_op_id, created_at)
                          VALUES (:k, :i, :r, :s, :t, :w, :b, :a, :sr, :ss, :br, :bs, :acc, :dev, CAST(:kf AS jsonb), :op, :c)""",
                 k=kind, i=eid, r=base[0] + 1, s=new_sha, t=head["tenant_id"], w=head["workspace_id"], b=head["brand_id"],
                 a="undo" if undo else "restore", sr=src_ref[0] if src_ref else None, ss=src_ref[1] if src_ref else None,
                 br=base[0], bs=base[1], acc=actor.account_id, dev=actor.device_id, kf=json.dumps(kept), op=op_id,
                 c=utcnow())
    return {"kind": kind, "id": eid, "rev": base[0] + 1, "sha256": new_sha, "server_seq": res["server_seq"],
            "origin_op_id": op_id, "kept_fields": kept}


def restore_entity(actor: Actor, kind: str, eid: str, source_rev: int, source_sha256: str, base_rev: int,
                   base_sha256: str) -> dict:
    """Manual restore of the stored revision (source_rev, source_sha256) as a NEW revision on the exact current head
    (base_rev, base_sha256). Rules: REVISION_AND_UNDO §3 + #79 (see module docstring)."""
    return _write(actor, kind, eid, undo=False, source=(source_rev, source_sha256), base=(base_rev, base_sha256))


def undo_entity(actor: Actor, kind: str, eid: str, applied_rev: int, applied_sha256: str,
                expect_prev: tuple[int, str] | None = None) -> dict:
    """Compare-and-apply undo of one applied change whose result is (applied_rev, applied_sha256): refused
    target_changed_since_apply unless that is still exactly the head; a create is undone by a tombstone; a delete is
    never undone; stage-controlled fields are not undone."""
    return _write(actor, kind, eid, undo=True, source=None, base=(applied_rev, applied_sha256), expect_prev=expect_prev)
