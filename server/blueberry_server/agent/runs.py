"""Durable Agent runs: explicit state machine, gap-free per-run event stream, cancellation, retry (SPEC §5.3, §6;
state-machines.v1.json `agent_run`).

* A run is created in the same transaction as its input message (send/edit/regenerate/retry) together with an
  account-level durable job (`agent.run`, Phase 03 jobs table and outbox dispatch). The job is only a wake-up and a
  lease: the run row is the record, and a run is executed only by the holder of its current lease token.
* Every event of `run:<id>` takes seq = last_event_seq + 1 under the run row lock in the transaction that makes the
  change it describes; a stale worker (token rotated) can neither append nor change state (`Fenced`).
* Disconnecting a stream never cancels; cancellation is a durable request (`cancel_requested`) honoured at the
  worker's next boundary. Committed effects are kept and reported."""
from __future__ import annotations

import datetime as dt
import functools
import json

from .. import db, idem, jobs
from ..config import limit, settings
from ..contract import load_json
from ..identity import Actor, audit
from ..problems import ApiError, problem, ts, utcnow
from .core import bound, new_id, owned, tx

TERMINAL = ("completed", "failed", "cancelled")
GENERATING = ("queued", "running", "waiting_approval", "cancel_requested")
POLICY_VERSION = "agent-policy.v1"
RUN_DEADLINE_S = 600


class Fenced(Exception):
    """The caller no longer holds the run's lease token (or the run was deleted)."""


@functools.lru_cache
def transitions() -> set[tuple[str, str]]:
    sm = load_json(settings().contract_dir / "policy" / "state-machines.v1.json")["machines"]["agent_run"]
    return {(t["from"], t["to"]) for t in sm["transitions"]}


def check_transition(old: str, new: str) -> None:
    if old != new and (old, new) not in transitions():
        raise ValueError(f"illegal run transition {old} -> {new}")


def run_json(row) -> dict:
    route = ({"route_id": row["route_id"], "config_version": row["config_version"]}
             if row["route_id"] and row["config_version"] else None)
    return {"id": str(row["id"]), "conversation_id": str(row["conversation_id"]), "branch_id": str(row["branch_id"]),
            "input_message_id": str(row["input_message_id"]),
            "output_message_id": str(row["output_message_id"]) if row["output_message_id"] else None,
            "attempt_of": str(row["attempt_of"]) if row["attempt_of"] else None, "state": row["state"],
            "partial": bool(row["partial"]), "last_event_seq": int(row["last_event_seq"]), "model_route": route,
            "usage": row["usage"], "error": row["error"], "created_at": ts(row["created_at"]),
            "updated_at": ts(row["updated_at"])}


# ------------------------------------------------------------------ events

def append(conn, run_id, etype: str, data: dict, *, token: str | None = None, must_understand: bool = False) -> int:
    """Appends one event to run:<run_id> under the run row lock. With a token, only the current lease holder may."""
    body = json.dumps(data, ensure_ascii=False, separators=(",", ":"))
    if len(body.encode("utf-8")) > limit("sse.event_data_max_bytes"):
        raise ValueError(f"event {etype} exceeds sse.event_data_max_bytes")
    row = db.one(conn, "UPDATE agent_runs SET last_event_seq = last_event_seq + 1, updated_at = :n WHERE id = :r"
                       + (" AND lease_token = :tok" if token else "") + " RETURNING *",
                 r=str(run_id), n=utcnow(), tok=token)
    if row is None:
        raise Fenced(str(run_id))
    db.exec_(conn, """INSERT INTO agent_run_events (run_id, seq, conversation_id, type, data, must_understand, created_at,
                          account_id, tenant_id, workspace_id, brand_id)
                      VALUES (:r, :s, :c, :t, CAST(:d AS jsonb), :mu, :n, :a, :te, :w, :b)""",
             r=str(run_id), s=row["last_event_seq"], c=row["conversation_id"], t=etype, d=body, mu=must_understand,
             n=utcnow(), a=row["account_id"], te=row["tenant_id"], w=row["workspace_id"], b=row["brand_id"])
    return int(row["last_event_seq"])


def set_state(conn, run_id, new: str, *, token: str | None = None, event: str | None = "run.status", **fields) -> dict:
    cur = db.one(conn, "SELECT * FROM agent_runs WHERE id=:r FOR UPDATE", r=str(run_id))
    if cur is None or (token is not None and cur["lease_token"] != token):
        raise Fenced(str(run_id))
    check_transition(cur["state"], new)
    sets = ["state=:st", "updated_at=:n"]
    params = {"st": new, "n": utcnow(), "r": str(run_id)}
    if new in TERMINAL:
        sets.append("finished_at=:n")
    for k, v in fields.items():
        if k in ("usage", "error", "context_refs"):
            sets.append(f"{k}=CAST(:{k} AS jsonb)")
            params[k] = json.dumps(v) if v is not None else None
        else:
            sets.append(f"{k}=:{k}")
            params[k] = v
    db.exec_(conn, f"UPDATE agent_runs SET {', '.join(sets)} WHERE id=:r", **params)
    if event:
        append(conn, run_id, event, {"run": _snapshot_after(conn, run_id)}, token=token)
    return db.one(conn, "SELECT * FROM agent_runs WHERE id=:r", r=str(run_id))


def _snapshot_after(conn, run_id) -> dict:
    """The run snapshot an event carries: last_event_seq already counts the event that carries it."""
    row = dict(db.one(conn, "SELECT * FROM agent_runs WHERE id=:r", r=str(run_id)))
    row["last_event_seq"] = int(row["last_event_seq"]) + 1
    return run_json(row)


# ------------------------------------------------------------------ creation

def create_run(conn, actor: Actor, conv, branch_id, input_msg, mode: str, *, attempt_of=None, route_mode=None) -> str:
    from . import quota
    from .providers.config import default_route_mode
    quota.charge_run(conn, actor.account_id)
    rid = new_id()
    now = utcnow()
    db.exec_(conn, """INSERT INTO agent_runs (id, conversation_id, branch_id, input_message_id, attempt_of, account_id,
                          tenant_id, workspace_id, brand_id, state, agent_mode, route_mode, policy_version, deadline_at,
                          created_at, updated_at)
                      VALUES (:i, :c, :b, :m, :ao, :a, :t, :w, :br, 'queued', :mode, :rm, :pv, :dl, :n, :n)""",
             i=rid, c=conv["id"], b=branch_id, m=input_msg["id"], ao=attempt_of, a=conv["account_id"],
             t=conv["tenant_id"], w=conv["workspace_id"], br=conv["brand_id"], mode=mode,
             rm=route_mode or default_route_mode(), pv=POLICY_VERSION, dl=now + dt.timedelta(seconds=RUN_DEADLINE_S),
             n=now)
    job = jobs.create(conn, str(conv["account_id"]), "agent.run", payload={"run_id": rid},
                      dedupe_key=f"agent.run:{rid}", max_attempts=3)
    db.exec_(conn, "UPDATE agent_runs SET job_id=:j WHERE id=:i", j=job["id"], i=rid)
    append(conn, rid, "run.status", {"run": _snapshot_after(conn, rid)})
    audit(conn, "agent.run.create", account_id=str(conv["account_id"]), tenant_id=conv["tenant_id"],
          workspace_id=conv["workspace_id"], brand_id=conv["brand_id"], target_kind="agent_run", target_id=rid)
    return rid


# ------------------------------------------------------------------ API

def load(conn, actor: Actor, run_id: str, action: str = "read", lock: bool = False):
    row = db.one(conn, "SELECT * FROM agent_runs WHERE id=:r" + (" FOR UPDATE" if lock else ""), r=run_id)
    return owned(actor, row, action, kind="agent_run")


def get(actor: Actor, run_id: str) -> dict:
    with tx(actor.account_id) as conn:
        return run_json(load(conn, actor, run_id))


def cancel(actor: Actor, run_id: str, key: str):
    def effect(conn):
        bound(conn)
        row = load(conn, actor, run_id, "agent_use", lock=True)
        st = row["state"]
        if st in ("cancel_requested", "cancelled"):
            return 202, run_json(row), {}
        if st in ("completed", "failed", "unknown"):
            raise ApiError("revision_conflict", "run is not cancellable in its current state")
        if st == "queued":
            from . import orchestrator
            orchestrator.finish_cancelled_queued(conn, row)
        else:
            set_state(conn, run_id, "cancel_requested", cancel_requested_at=utcnow())
        audit(conn, "agent.run.cancel", account_id=actor.account_id, tenant_id=row["tenant_id"],
              brand_id=row["brand_id"], target_kind="agent_run", target_id=run_id)
        return 202, run_json(db.one(conn, "SELECT * FROM agent_runs WHERE id=:r", r=run_id)), {}
    return idem.run(actor.account_id, f"POST /agent/runs/{run_id}/cancel", key, {"run": run_id}, effect)


def retry(actor: Actor, run_id: str, key: str):
    """A new linked attempt (attempt_of) on a new branch forked at the same input message. Only after a terminal
    failed/cancelled state; an `unknown` run must be reconciled first (an uncertain effect is never repeated)."""
    def effect(conn):
        bound(conn)
        row = load(conn, actor, run_id, "agent_use", lock=True)
        if row["state"] not in ("failed", "cancelled"):
            raise ApiError("revision_conflict", "only a failed or cancelled run can be retried")
        from . import store
        conv = store.load_conversation(conn, actor, str(row["conversation_id"]), "agent_use", lock=True)
        inp = store.load_message(conn, conv, str(row["input_message_id"]))
        now = utcnow()
        branch_id = store._new_branch(conn, conv, str(row["branch_id"]), str(inp["id"]), str(inp["id"]), now)
        new_run = store._start_run(conn, actor, conv, branch_id, inp, row["agent_mode"], attempt_of=run_id)
        store._touch(conn, conv, now, active_branch=branch_id)
        return 202, run_json(db.one(conn, "SELECT * FROM agent_runs WHERE id=:r", r=new_run)), {}
    return idem.run(actor.account_id, f"POST /agent/runs/{run_id}/retry", key, {"run": run_id}, effect)


def fail_problem(code: str, detail: str | None = None, **extra) -> dict:
    return problem(code, None, detail, **extra)
