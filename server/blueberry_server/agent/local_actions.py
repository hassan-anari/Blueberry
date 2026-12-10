"""PH04-AB-M1: local actions (Agent contract 1.1.0 candidate C2; EXECUTION_PROTOCOL §3-§5, §12).

A tool whose execution location is the desktop never executes on the server. Inside the run's fenced tool
transaction it records an immutable LocalActionRequest bound to the run's scope, the run owner, the device that sent
the input message (verified against the session at send time), the op, its canonical args, input revisions, the
catalogue digest the desktop advertised, the policy version and an expiry; it then emits a `local_action` block.

State machine (server): requested -> acknowledged (bound desktop durably recorded it) -> terminal; silence is never
treated as non-delivery or non-execution: unacknowledged past expires_at = delivery_uncertain; acknowledged without
outcome past expires_at + grace = effect_unknown. Neither is ever retried by the server. Terminal states are final
(DB trigger); a contradicting report is kept as evidence and answered 409. Only the bound account (RLS; others get
404, no disclosure) and the bound device may acknowledge or report, also after expiry."""
from __future__ import annotations

import datetime as dt
import json

from .. import db, idem
from ..contract import sha256_of
from ..identity import Actor
from ..problems import ApiError, ts, utcnow
from . import numbers
from .core import new_id, scope_json, tx

POLICY_VERSION = "m1.1"
TERMINAL = ("succeeded", "failed", "cancelled", "timed_out", "refused", "expired_unexecuted")

# Approved initial defaults (Amendment C: configurable, not architecture constants). Overridable by settings.
DEFAULTS = {"ttl_navigate_s": 300, "ttl_compute_s": 900, "grace_s": 86400, "max_actions_per_run": 5}

# Local operations the server may request (AgentCapabilities.local_ops). Per op: version, ttl class, the only
# summary keys a desktop may report (never media, transcript text, paths or file names).
LOCAL_OPS = {
    "ui.navigate": {"op_version": 1, "ttl": "ttl_navigate_s", "confirmation": "confirm",
                    "summary_keys": {"route_id": str, "navigated": bool}},
}


def settings() -> dict:
    import os
    out = dict(DEFAULTS)
    for k in out:
        v = os.environ.get("BLUEBERRY_AGENT_LOCAL_" + k.upper())
        if v and v.isdigit():
            out[k] = int(v)
    return out


def request_digest(req: dict) -> str:
    keys = ("action_id", "run_id", "scope", "account_id", "device_id", "op", "op_version", "args", "inputs",
            "catalogue_digest", "policy_version", "expires_at")
    return sha256_of({k: req[k] for k in keys})


def message_context(conn, run) -> dict:
    row = db.one(conn, "SELECT context FROM agent_messages WHERE id=:m", m=run["input_message_id"])
    ctx = (row or {}).get("context") if row else None
    return ctx if isinstance(ctx, dict) else {}


def snapshot_state(ctx: dict, op: str) -> str | None:
    """State the desktop advertised for `op` in this run's input message, or None (no snapshot / not listed)."""
    snap = ctx.get("capabilities") if ctx else None
    if not isinstance(snap, dict) or not isinstance(ctx.get("device"), dict):
        return None
    for o in snap.get("ops") or []:
        if o.get("op") == op and o.get("op_version") == LOCAL_OPS.get(op, {}).get("op_version"):
            return o.get("state")
    return None


def offerable(ctx: dict, op: str) -> bool:
    return op in LOCAL_OPS and snapshot_state(ctx, op) in ("ready", "busy")


def create(conn, w, op: str, args: dict, inputs: list[dict]) -> dict:
    """Record the request inside the tool's fenced transaction and emit the local_action block."""
    spec = LOCAL_OPS[op]
    # R3 (QA-M1-F04): only numbers both canonical forms represent identically are bound into the digest
    if numbers.unsafe_number(args) or numbers.unsafe_number(inputs):
        raise LocalRefusal("unsafe_number")
    ctx = message_context(conn, w.run)
    if not offerable(ctx, op):
        raise LocalRefusal("capability_not_ready")
    n = db.one(conn, "SELECT count(*) AS n FROM agent_local_actions WHERE run_id=:r", r=w.run_id)["n"]
    st = settings()
    if n >= st["max_actions_per_run"]:
        raise LocalRefusal("local_action_limit")
    now = utcnow()
    expires = now + dt.timedelta(seconds=st[spec["ttl"]])
    req = {"action_id": new_id(), "run_id": str(w.run_id), "conversation_id": str(w.run["conversation_id"]),
           "scope": scope_json(w.run), "account_id": str(w.run["account_id"]),
           "device_id": str(ctx["device"]["device_id"]), "op": op, "op_version": spec["op_version"],
           "args": args, "inputs": inputs, "catalogue_digest": ctx["capabilities"]["digest"],
           "policy_version": POLICY_VERSION, "requires_confirmation": spec["confirmation"], "expires_at": ts(expires)}
    req["digest"] = request_digest(req)
    db.exec_(conn, """INSERT INTO agent_local_actions (id, run_id, conversation_id, tool_call_id, device_id, op,
                          op_version, request, digest, state, expires_at, created_at, updated_at, account_id, tenant_id,
                          workspace_id, brand_id)
                      VALUES (:i, :r, :c, :tc, :d, :op, :v, CAST(:rq AS jsonb), :h, 'requested', :e, :n, :n, :a, :t,
                              :w, :b)""",
             i=req["action_id"], r=w.run_id, c=w.run["conversation_id"], tc=new_id(), d=req["device_id"], op=op,
             v=spec["op_version"], rq=json.dumps(req), h=req["digest"], e=expires, n=now, a=w.run["account_id"],
             t=w.run["tenant_id"], w=w.run["workspace_id"], b=w.run["brand_id"])
    return req


class LocalRefusal(Exception):
    def __init__(self, code: str):
        super().__init__(code)
        self.code = code


# ------------------------------------------------------------------ reads and lazy state advancement
def _advance(conn, row):
    """Time-based transitions; never to a terminal state (silence proves nothing)."""
    now = utcnow()
    if row["state"] == "requested" and row["expires_at"] <= now:
        row = db.one(conn, "UPDATE agent_local_actions SET state='delivery_uncertain', updated_at=:n WHERE id=:i "
                           "AND state='requested' RETURNING *", n=now, i=row["id"]) or row
    elif row["state"] == "acknowledged" and row["expires_at"] + dt.timedelta(seconds=settings()["grace_s"]) <= now:
        row = db.one(conn, "UPDATE agent_local_actions SET state='effect_unknown', updated_at=:n WHERE id=:i "
                           "AND state='acknowledged' RETURNING *", n=now, i=row["id"]) or row
    return row


def action_json(row) -> dict:
    return {"request": row["request"], "state": row["state"],
            "acknowledged_at": ts(row["acknowledged_at"]) if row["acknowledged_at"] else None,
            "outcome": row["outcome"], "updated_at": ts(row["updated_at"])}


def _load(conn, actor: Actor, action_id: str, lock: bool = False):
    row = db.one(conn, "SELECT * FROM agent_local_actions WHERE id=:i" + (" FOR UPDATE" if lock else ""), i=action_id)
    if row is None or str(row["account_id"]) != str(actor.account_id):
        raise ApiError("not_found")          # RLS already hides other accounts; never disclose existence
    return row


def get(actor: Actor, action_id: str) -> dict:
    with tx(actor.account_id) as conn:
        return action_json(_advance(conn, _load(conn, actor, action_id, lock=True)))


def _check_binding(actor: Actor, row, body: dict) -> None:
    if str(actor.device_id) != str(row["device_id"]) or body["device_id"] != str(row["device_id"]):
        raise ApiError("revision_conflict", "device_mismatch: the action is bound to another device")
    if body["digest"] != row["digest"]:
        raise ApiError("revision_conflict", "digest_mismatch")


def ack(actor: Actor, action_id: str, body: dict, key: str):
    def effect(conn):
        row = _advance(conn, _load(conn, actor, action_id, lock=True))
        _check_binding(actor, row, body)
        if row["state"] in ("requested", "delivery_uncertain"):
            now = utcnow()
            row = db.one(conn, "UPDATE agent_local_actions SET state='acknowledged', acknowledged_at=:n, updated_at=:n "
                               "WHERE id=:i RETURNING *", n=now, i=action_id)
        return 200, action_json(row), {}
    return idem.run(actor.account_id, f"POST /agent/local-actions/{action_id}/ack", key, body, effect)


def _check_summary(op: str, summary: dict) -> None:
    allowed = LOCAL_OPS.get(op, {}).get("summary_keys", {})
    for k, v in summary.items():
        if k not in allowed or not isinstance(v, allowed[k]):
            raise ApiError("validation_failed", errors_=[{"pointer": f"/summary/{k}", "code": "not_allowed"}])


def outcome(actor: Actor, action_id: str, body: dict, key: str):
    """Amendment B / QA-M1-F06 (PH04-AB-M1-R01 R5): the decision "accept / idempotent repeat / contradicting" and the
    evidence write are made in ONE transaction, under the row lock, together with the Idempotency-Key record:
      - open record: the report becomes the terminal state (first committed report wins);
      - terminal record, same content: idempotent success (200, the record);
      - terminal record, contradicting content: the winning state is kept, the report is appended to the record's
        evidence and the admitted conflict (409 revision_conflict) is stored as this key's answer in the same commit.
    A replay of the same key returns the stored answer and records nothing twice; a contradicting report with a new
    key is a new received report and is kept again. Nothing is accepted or discarded silently, also when the loser
    passed an earlier open-record read before the winner committed (there is no earlier read any more)."""
    def effect(conn):
        row = _load(conn, actor, action_id, lock=True)
        _check_binding(actor, row, body)
        _check_summary(row["op"], body["summary"])
        if row["state"] in TERMINAL:
            if (row["outcome"] or {}) == body:
                return 200, action_json(row), {}
            ev = list(row["evidence"] or []) + [{"at": ts(utcnow()), "report": body}]
            db.exec_(conn, "UPDATE agent_local_actions SET evidence=CAST(:e AS jsonb) WHERE id=:i",
                     e=json.dumps(ev[-20:]), i=action_id)
            # stored as this key's answer in this transaction (idem.run finish): evidence and decision commit together
            return 409, {"__problem__": "revision_conflict", "detail": "terminal outcome already recorded",
                         "errors": None, "current": None}, {}
        now = utcnow()
        new_state = body["state"]
        row = db.one(conn, """UPDATE agent_local_actions SET state=:s, outcome=CAST(:o AS jsonb), updated_at=:n,
                                  acknowledged_at=coalesce(acknowledged_at, :n) WHERE id=:i RETURNING *""",
                     s=new_state, o=json.dumps(body), n=now, i=action_id)
        return 200, action_json(row), {}
    return idem.run(actor.account_id, f"POST /agent/local-actions/{action_id}/outcome", key, body, effect)
