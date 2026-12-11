"""Digest-bound proposals and the approval gateway (SPEC §6 Tools and proposals; agent.v1.json Proposal,
ProposalDecision; state-machines `proposal`; reuses the Phase 01C ApprovalGateway idea: exact digest, single use).

* digest = SHA-256 of RFC 8785 canonical {scope, tool, ops, expires_at}; the decision must quote it exactly.
* The model can only create `pending` proposals through a typed tool; it can never decide one (decisions arrive only
  through the authenticated API from the owner with the `approve` permission).
* Approve: in ONE transaction -> lock the proposal, check pending/not expired/digest, re-check authorization and every
  selected target at base_rev/base_sha256, apply each selected op through the Phase 03 revision machinery
  (domain.apply_op: validation, composite scope, revision evidence, events), record the applied result and the undo
  plan, consume the proposal (state applied). Any changed target -> nothing changes, state `stale`, 409.
* Repeated, stale, expired, rejected, malformed or cross-scope decisions change nothing.
* Undo (internal revisions only): `proposal.revert` builds a NEW pending proposal that restores the previous data of
  updated entities and deletes entities the proposal created; it is approved like any other proposal. Deletions are
  not undoable (a tombstoned id cannot be recreated), external effects are never in scope."""
from __future__ import annotations

import contextlib
import datetime as dt
import json

from .. import authz, db, idem
from ..config import limit
from ..contract import TOMBSTONE_SHA256, sha256_of
from ..domain import OpOutcome, apply_op
from ..identity import Actor, audit
from ..problems import ApiError, ts, utcnow
from . import numbers
from .core import bound, new_id, owned, scope_json, tx

ALLOWED_KINDS = ("content_item", "plan", "brief", "calendar_entry", "document")


def digest_of(scope: dict, tool: str, ops: list, expires_at: str) -> str:
    return sha256_of({"scope": scope, "tool": tool, "ops": ops, "expires_at": expires_at})


def proposal_json(row) -> dict:
    return {"id": str(row["id"]), "run_id": str(row["run_id"]) if row["run_id"] else None, "scope": scope_json(row),
            "tool": row["tool"], "summary": row["summary"], "ops": row["ops"], "digest": row["digest"],
            "state": row["state"], "expires_at": ts(row["expires_at"]), "created_at": ts(row["created_at"]),
            "decided_at": ts(row["decided_at"])}


def create(conn, run, tool: str, summary: str, ops: list[dict], *, reverts=None) -> dict:
    """Validated ops -> pending proposal bound to the run's scope. Targets are checked to be in the run's brand."""
    scope = {"workspace_id": str(run["workspace_id"]), "brand_id": str(run["brand_id"])}
    now = utcnow()
    expires = now + dt.timedelta(seconds=limit("agent.proposal_ttl_s"))
    exp_s = ts(expires)
    for op in ops:
        t = op["target"]
        if numbers.unsafe_number(op.get("data")):   # R3 (QA-M1-F04): refused before any digest is computed
            raise ValueError("unsafe_number")
        if t["kind"] not in ALLOWED_KINDS:
            raise ValueError("target kind not allowed")
        head = db.one(conn, "SELECT brand_id, workspace_id, rev, sha256, deleted_at FROM entity_heads WHERE kind=:k "
                            "AND id=:i", k=t["kind"], i=t["id"])
        if op["op"] == "create":
            if head is not None or t["base_rev"] is not None:
                raise ValueError("create target exists")
        else:
            if head is None or str(head["brand_id"]) != scope["brand_id"] or \
                    str(head["workspace_id"]) != scope["workspace_id"] or head["deleted_at"] is not None:
                raise ValueError("target not in scope")
            if head["rev"] != t["base_rev"] or head["sha256"] != t["base_sha256"]:
                raise ValueError("target base is not the current head")
        if op["data"] is not None and sha256_of(op["data"]) != op["sha256"]:
            raise ValueError("data digest mismatch")
    digest = digest_of(scope, tool, ops, exp_s)
    return db.one(conn, """INSERT INTO agent_proposals (id, run_id, conversation_id, tool, summary, ops, digest, state,
                               expires_at, created_at, reverts_proposal_id, account_id, tenant_id, workspace_id, brand_id)
                           VALUES (:i, :r, :c, :t, :s, CAST(:o AS jsonb), :d, 'pending', :e, :n, :rv, :a, :te, :w, :b)
                           RETURNING *""",
                  i=new_id(), r=run["id"], c=run["conversation_id"], t=tool, s=summary[:2000], o=json.dumps(ops),
                  d=digest, e=expires, n=now, rv=reverts, a=run["account_id"], te=run["tenant_id"],
                  w=run["workspace_id"], b=run["brand_id"])


def get(actor: Actor, pid: str) -> dict:
    with tx(actor.account_id) as conn:
        row = owned(actor, db.one(conn, "SELECT * FROM agent_proposals WHERE id=:i", i=pid), "read", kind="conversation")
        row = _expire_if_due(conn, row)
        return proposal_json(row)


def _expire_if_due(conn, row):
    if row["state"] == "pending" and row["expires_at"] <= utcnow():
        return db.one(conn, "UPDATE agent_proposals SET state='expired' WHERE id=:i RETURNING *", i=row["id"])
    return row


class _Refusal(Exception):
    pass


@contextlib.contextmanager
def _commit_refusals(account_id):
    """Transaction that COMMITS when a decision is refused after a durable state change (stale/expired), so the state
    is recorded while the client receives the 409/410 (the refusal itself is then re-derived on a retry)."""
    refused = None
    with db.scoped(account_id) as conn:
        bound(conn)
        conn.info["bb_commit_refusal"] = False
        try:
            yield conn
        except Exception as e:  # noqa: BLE001
            if conn.info.get("bb_commit_refusal") and type(e).__name__ == "_Stored":
                refused = e          # leave the with-block normally: the state change commits
            else:
                raise
        finally:
            pass
    if refused is not None:
        raise _CommitThenRaise(refused)


class _CommitThenRaise(Exception):
    def __init__(self, inner):
        self.inner = inner


def decide(actor: Actor, pid: str, body: dict, key: str):
    def effect(conn):
        row = owned(actor, db.one(conn, "SELECT * FROM agent_proposals WHERE id=:i FOR UPDATE", i=pid), "read",
                    kind="conversation")
        authz.check(actor, "approve", row["tenant_id"], row["brand_id"])
        if row["state"] == "pending" and row["expires_at"] <= utcnow():
            db.exec_(conn, "UPDATE agent_proposals SET state='expired' WHERE id=:i", i=pid)
            conn.info["bb_commit_refusal"] = True
            raise ApiError("intent_expired")
        if row["state"] == "expired":
            raise ApiError("intent_expired")
        if row["state"] != "pending":
            raise ApiError("revision_conflict", "proposal already decided")
        if body["digest"] != row["digest"]:
            raise ApiError("revision_conflict", "digest does not match the proposal")
        now = utcnow()
        if body["decision"] == "reject":
            row = db.one(conn, "UPDATE agent_proposals SET state='rejected', decided_at=:n, decided_by=:a WHERE id=:i "
                               "RETURNING *", n=now, a=actor.account_id, i=pid)
            _audit(conn, actor, row, "reject")
            return 200, proposal_json(row), {}
        ops = row["ops"]
        idx = body["op_indexes"] if body["op_indexes"] is not None else list(range(len(ops)))
        if any(i >= len(ops) for i in idx):
            raise ApiError("validation_failed", errors_=[{"pointer": "/op_indexes", "code": "out_of_range"}])
        ws_row = db.one(conn, "SELECT * FROM workspace_links WHERE workspace_id=:w", w=row["workspace_id"])
        if ws_row is None or ws_row["state"] != "linked":
            raise ApiError("not_found")
        results, undo = [], []
        try:
            with conn.begin_nested():
                for i in sorted(idx):
                    op = ops[i]
                    t = op["target"]
                    before = db.one(conn, "SELECT data, rev, sha256 FROM entity_heads WHERE kind=:k AND id=:i",
                                    k=t["kind"], i=t["id"])
                    sync_op = {"op_id": new_id(), "entity": t["kind"], "entity_id": t["id"],
                               "entity_rev": (t["base_rev"] or 0) + 1, "op": op["op"], "base_rev": t["base_rev"],
                               "base_sha256": t["base_sha256"], "data": op["data"], "sha256": op["sha256"]}
                    res = apply_op(conn, actor, None, ws_row, str(row["brand_id"]), sync_op, None)
                    results.append({"index": i, "kind": t["kind"], "id": t["id"], "rev": res["acked_rev"],
                                    "sha256": res["acked_sha256"] or TOMBSTONE_SHA256})
                    if op["op"] == "update" and before is not None:
                        undo.append({"op": "update", "kind": t["kind"], "id": t["id"], "data": before["data"]})
                    elif op["op"] == "create":
                        undo.append({"op": "delete", "kind": t["kind"], "id": t["id"]})
        except OpOutcome as o:
            r = o.result
            # apply_op (the one domain writer) carries a refusal as status "rejected" with its Problem under "problem"
            code = (r.get("problem") or {}).get("code") if r.get("status") == "rejected" else None
            if code == "validation_failed":
                # PH04-AB-INT02 (IP-8): a domain rule refused the change (e.g. the W02 stage policy for a stage-controlled
                # field): answered truthfully as validation_failed (422) with the domain's errors, never as "stale";
                # nothing was applied (the savepoint rolled back) and the proposal stays pending (it can be rejected)
                raise ApiError("validation_failed", errors_=(r.get("problem") or {}).get("errors"))
            db.exec_(conn, "UPDATE agent_proposals SET state='stale', decided_at=:n, decided_by=:a WHERE id=:i",
                     n=now, a=actor.account_id, i=pid)
            conn.info["bb_commit_refusal"] = True
            if code == "forbidden":
                raise ApiError("forbidden")
            raise ApiError("revision_conflict", "a target changed; the proposal is stale")
        row = db.one(conn, """UPDATE agent_proposals SET state='applied', decided_at=:n, decided_by=:a,
                                  applied_ops=CAST(:ix AS integer[]), applied_result=CAST(:res AS jsonb),
                                  undo_ops=CAST(:u AS jsonb) WHERE id=:i RETURNING *""",
                     n=now, a=actor.account_id, ix=sorted(idx), res=json.dumps(results), u=json.dumps(undo), i=pid)
        _audit(conn, actor, row, "approve")
        return 200, proposal_json(row), {}

    try:
        return idem.run(actor.account_id, f"POST /agent/proposals/{pid}/decision", key, body, effect,
                        conn_factory=lambda: _commit_refusals(actor.account_id))
    except _CommitThenRaise as c:
        # the durable state change (stale/expired) committed; answer the refusal. A retry with the same key re-runs
        # the decision, which deterministically refuses again (the proposal is no longer pending).
        return idem._response(c.inner.status, c.inner.body, {})


def _audit(conn, actor, row, what):
    audit(conn, f"agent.proposal.{what}", account_id=actor.account_id, tenant_id=row["tenant_id"],
          workspace_id=row["workspace_id"], brand_id=row["brand_id"], target_kind="proposal", target_id=row["id"])


def revert_ops(conn, applied) -> list[dict]:
    """Inverse ops of an applied proposal against the CURRENT heads (each bound to its current revision)."""
    ops = []
    for u in applied["undo_ops"] or []:
        head = db.one(conn, "SELECT rev, sha256, deleted_at FROM entity_heads WHERE kind=:k AND id=:i",
                      k=u["kind"], i=u["id"])
        if head is None or head["deleted_at"] is not None:
            raise ValueError("target no longer revertible")
        data = u["data"] if u["op"] == "update" else None
        ops.append({"op": u["op"], "target": {"kind": u["kind"], "id": u["id"], "base_rev": int(head["rev"]),
                                              "base_sha256": head["sha256"]},
                    "data": data, "sha256": sha256_of(data) if data is not None else None})
    if not ops:
        raise ValueError("nothing to revert")
    return ops


def revert_route(actor: Actor, pid: str, key: str):
    """CP-K6 (Agent 1.1.0 candidate): POST /agent/proposals/{id}/revert -> 201 pending revert proposal bound to the
    current heads. Owner only; needs `approve`. The new proposal keeps the source's run/conversation as provenance."""
    def effect(conn):
        src = owned(actor, db.one(conn, "SELECT * FROM agent_proposals WHERE id=:i FOR UPDATE", i=pid), "read",
                    kind="conversation")
        authz.check(actor, "approve", src["tenant_id"], src["brand_id"])
        if src["state"] != "applied":
            raise ApiError("revision_conflict", "only an applied proposal can be reverted")
        try:
            ops = revert_ops(conn, src)
            run = {"id": src["run_id"], "conversation_id": src["conversation_id"], "account_id": src["account_id"],
                   "tenant_id": src["tenant_id"], "workspace_id": src["workspace_id"], "brand_id": src["brand_id"]}
            p = create(conn, run, "proposal.revert", f"Undo: {src['summary']}"[:500], ops, reverts=src["id"])
        except ValueError:
            raise ApiError("revision_conflict", "not revertible")
        _audit(conn, actor, p, "revert_requested")
        return 201, proposal_json(p), {}
    return idem.run(actor.account_id, f"POST /agent/proposals/{pid}/revert", key, {"proposal_id": pid}, effect)
