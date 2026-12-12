"""Durable jobs (SPEC §5.2): PostgreSQL rows worked by leased, at-least-once workers with idempotent handlers.

* A job and its `job.dispatch` outbox row commit with the request that created it.
* Workers claim with bb_claim_job (FOR UPDATE SKIP LOCKED + lease). A worker that dies leaves an expired lease; the
  next claim takes the job over and increments `attempt`. Handlers are idempotent, so a repeated run is harmless.
* `version` is +1 on every persisted change; scoped jobs emit `job.updated` on their stream identities in the same
  transaction. Account-level jobs (scope null) are on no stream and are polled.
* Cancel is durable: queued -> cancelled, running -> cancel_requested; committed effects are not undone."""
from __future__ import annotations

import datetime as dt
import json
import logging
import time
import uuid

from . import authz, db, events, idem
from .config import limit, settings
from .identity import Actor, audit
from .http import decode_cursor, encode_cursor
from .problems import ApiError, problem, ts, utcnow

log = logging.getLogger("blueberry.jobs")
TERMINAL = ("succeeded", "failed", "cancelled")
HANDLERS: dict = {}
# Kinds whose external effects may be partially applied when an attempt dies (destructive purges). When such a job
# runs out of attempts it ends in `unknown` (state machine: effect_uncertain; only reconciliation leaves it), never
# in a "safe" `failed`. Every other kind is idempotent per attempt and fails normally.
UNCERTAIN_EFFECTS: set[str] = set()
# Kinds whose domain state must be closed when their job is finalised by the exhaustion reaper (R3) without the
# handler running again (Phase 04 integration: agent.run). Called in the reaper's job transaction.
EXHAUSTION_HOOKS: dict = {}
# Kinds whose domain state must follow a Job Center cancel (Phase 04 RK-3: agent.run). Called in the job's own
# transaction after its state changed to `cancelled` (no handler will run again) or `cancel_requested` (a worker holds
# the lease and observes the request).
CANCEL_HOOKS: dict = {}


def handler(kind: str, *, uncertain_effects: bool = False, on_exhausted=None, on_cancel=None):
    def deco(fn):
        HANDLERS[kind] = fn
        if uncertain_effects:
            UNCERTAIN_EFFECTS.add(kind)
        if on_exhausted is not None:
            EXHAUSTION_HOOKS[kind] = on_exhausted
        if on_cancel is not None:
            CANCEL_HOOKS[kind] = on_cancel
        return fn
    return deco


def scope_level(row) -> str:
    if row["tenant_id"] is None:
        return "account"
    return "workspace" if row["brand_id"] is None else "brand"


def job_json(row) -> dict:
    level = scope_level(row)
    out = {"id": str(row["id"]), "kind": row["kind"],
           # v1.0 member, unchanged: a brand Scope, or null for account- AND workspace-level jobs (P-2 keeps old
           # readers on their polling path; they never see an artificial brand).
           "scope": ({"workspace_id": str(row["workspace_id"]), "brand_id": str(row["brand_id"])}
                     if level == "brand" else None),
           # v1.1 members (P-2, x-since 1.1.0): the explicit level and the workspace of workspace/brand jobs.
           "scope_level": level,
           "workspace_id": str(row["workspace_id"]) if row["workspace_id"] is not None else None,
           "state": row["state"], "progress": row["progress"], "stage": row["stage"], "attempt": int(row["attempt"]),
           "created_at": ts(row["created_at"]), "updated_at": ts(row["updated_at"]),
           "finished_at": ts(row["finished_at"]), "result_ref": row["result_ref"], "error": row["error"],
           "version": int(row["version"])}
    return out


def _emit(conn, row) -> None:
    """job.updated on the job's stream identities: brand jobs on scope:<ws> and scope:<ws>:<brand>; workspace jobs on
    scope:<ws> and every brand stream of the workspace (workspace-level events, SPEC §5.3); account jobs on none.
    Nothing is appended once the workspace is deleted (its streams are gone; the job is polled)."""
    if row["tenant_id"] is None:
        return
    link = db.one(conn, "SELECT state FROM workspace_links WHERE workspace_id=:w", w=row["workspace_id"])
    if link is None or link["state"] == "deleted":
        return
    events.append(conn, row["tenant_id"], row["workspace_id"], row["brand_id"], "job.updated", {"job": job_json(row)})


def create(conn, account_id: str, kind: str, *, tenant_id=None, workspace_id=None, brand_id=None, payload=None,
           run_after: dt.datetime | None = None, dedupe_key: str | None = None, max_attempts: int = 5) -> dict:
    now = utcnow()
    jid = str(uuid.uuid4())
    row = db.one(conn, """INSERT INTO jobs (id, account_id, tenant_id, workspace_id, brand_id, kind, state, payload,
                              run_after, dedupe_key, created_at, updated_at, max_attempts)
                          VALUES (:i, :a, :t, :w, :b, :k, 'queued', CAST(:p AS jsonb), :ra, :dk, :n, :n, :m)
                          ON CONFLICT (dedupe_key) DO NOTHING RETURNING *""",
                 i=jid, a=account_id, t=tenant_id, w=workspace_id, b=brand_id, k=kind, p=json.dumps(payload or {}),
                 ra=run_after or now, dk=dedupe_key, n=now, m=max_attempts)
    if row is None:
        return db.one(conn, "SELECT * FROM jobs WHERE dedupe_key=:d", d=dedupe_key)
    _emit(conn, row)
    events.outbox(conn, "job.dispatch", {"job_id": jid})
    return row


def update(conn, job_id, **fields) -> dict:
    sets = ", ".join(f"{k} = :{k}" for k in fields)
    params = {k: (json.dumps(v) if k in ("result_ref", "error", "payload", "result_internal") and v is not None else v)
              for k, v in fields.items()}
    for k in ("result_ref", "error", "payload", "result_internal"):
        if k in fields:
            sets = sets.replace(f"{k} = :{k}", f"{k} = CAST(:{k} AS jsonb)")
    row = db.one(conn, f"UPDATE jobs SET {sets}, version = version + 1, updated_at = :_now WHERE id = :_id RETURNING *",
                 _now=utcnow(), _id=str(job_id), **params)
    _emit(conn, row)
    return row


# ------------------------------------------------------------------ API

def get(actor: Actor, job_id: str) -> dict:
    with db.scoped(actor.account_id) as conn:
        row = db.one(conn, "SELECT * FROM jobs WHERE id=:i", i=job_id)
    _visible(actor, row)
    return job_json(row)


def _visible(actor: Actor, row, action: str = "read"):
    if row is None:
        raise ApiError("not_found")
    if row["tenant_id"] is None:
        if str(row["account_id"]) != actor.account_id:
            raise ApiError("not_found")
    else:
        authz.check(actor, action, row["tenant_id"], row["brand_id"])


def list_(actor: Actor, workspace_id: str | None, brand_id: str | None, cursor: str | None, lim: int) -> dict:
    binding = f"jobs:{actor.account_id}:{workspace_id}:{brand_id}"
    state = decode_cursor(binding, cursor) or {}
    with db.scoped(actor.account_id) as conn:
        if workspace_id:
            ws = authz.workspace(conn, actor, workspace_id, require_linked=False)
            authz.check(actor, "read", ws["tenant_id"], brand_id)
            if brand_id:
                authz.brand_in_workspace(conn, actor, ws, brand_id)
            m = actor.membership(ws["tenant_id"])
            allowed = None if m["brand_ids"] is None else [str(b) for b in m["brand_ids"]]
            rows = db.all_(conn, """SELECT * FROM jobs WHERE workspace_id=:w
                      AND (CAST(:b AS uuid) IS NULL OR brand_id IS NULL OR brand_id = CAST(:b AS uuid))
                      AND (CAST(:al AS uuid[]) IS NULL OR brand_id IS NULL OR brand_id = ANY(CAST(:al AS uuid[])))
                      AND (created_at, id::text) > (CAST(:ac AS timestamptz), :ai)
                      ORDER BY created_at, id LIMIT :n""",
                           w=workspace_id, b=brand_id, al=allowed, ac=state.get("c", "1970-01-01T00:00:00Z"),
                           ai=state.get("i", ""), n=lim + 1)
        else:
            rows = db.all_(conn, """SELECT * FROM jobs WHERE account_id=:a AND tenant_id IS NULL
                      AND (created_at, id::text) > (CAST(:ac AS timestamptz), :ai) ORDER BY created_at, id LIMIT :n""",
                           a=actor.account_id, ac=state.get("c", "1970-01-01T00:00:00Z"), ai=state.get("i", ""), n=lim + 1)
    more = len(rows) > lim
    rows = rows[:lim]
    nxt = encode_cursor(binding, {"c": rows[-1]["created_at"].isoformat(), "i": str(rows[-1]["id"])}) if more else None
    return {"items": [job_json(r) for r in rows], "page": {"next_cursor": nxt, "limit": lim}}


def cancel(actor: Actor, job_id: str, key: str):
    def effect(conn):
        row = db.one(conn, "SELECT * FROM jobs WHERE id=:i FOR UPDATE", i=job_id)
        _visible(actor, row, "read")
        if row["tenant_id"] is not None:
            m = authz.check(actor, "write", row["tenant_id"], row["brand_id"])
            if row["brand_id"] is None:
                # workspace-level: only a member without brand restriction may act on the whole workspace, with the
                # permissions the job's request needed.
                if m["brand_ids"] is not None:
                    raise ApiError("forbidden")
                if row["kind"] == "workspace.delete":
                    # R4: exactly the permissions request_workspace_deletion needs (delete AND link_workspace)
                    authz.check(actor, "delete", row["tenant_id"])
                    authz.check(actor, "link_workspace", row["tenant_id"])
        elif str(row["account_id"]) != actor.account_id:
            raise ApiError("not_found")
        if row["state"] in TERMINAL or row["state"] == "unknown":
            raise ApiError("revision_conflict", "job is not cancellable in its current state")
        if row["state"] == "queued":
            row = update(conn, job_id, state="cancelled", finished_at=utcnow(), lease_owner=None, lease_until=None)
        elif row["state"] == "running":
            row = update(conn, job_id, state="cancel_requested")
        hook = CANCEL_HOOKS.get(row["kind"])
        if hook is not None:
            hook(conn, row)
        return 202, job_json(row), {}
    return idem.run(actor.account_id, f"POST /jobs/{job_id}/cancel", key, {"job": job_id}, effect)


def request_workspace_deletion(actor: Actor, workspace_id: str, rev_match: int | None, key: str):
    def effect(conn):
        ws = authz.workspace(conn, actor, workspace_id)
        authz.check(actor, "delete", ws["tenant_id"])
        authz.check(actor, "link_workspace", ws["tenant_id"])
        head = db.one(conn, "SELECT rev, sha256 FROM entity_heads WHERE kind='workspace' AND id=:w", w=workspace_id)
        if rev_match is not None and (head is None or head["rev"] != rev_match):
            raise ApiError("revision_conflict", current=({"kind": "workspace", "id": workspace_id, "rev": int(head["rev"]),
                                                          "sha256": head["sha256"]} if head else None))
        # P-2: a workspace-level job (no brand). Old readers see scope null and poll; new readers use scope_level.
        row = create(conn, actor.account_id, "workspace.delete", tenant_id=ws["tenant_id"], workspace_id=workspace_id,
                     payload={"workspace_id": workspace_id, "tenant_id": str(ws["tenant_id"])},
                     dedupe_key=f"workspace.delete:{workspace_id}:{ws['last_seq']}")
        audit(conn, "workspace.delete_requested", account_id=actor.account_id, tenant_id=ws["tenant_id"],
              workspace_id=workspace_id)
        return 202, job_json(row), {}
    return idem.run(actor.account_id, f"DELETE /workspaces/{workspace_id}", key, {"if_match": rev_match}, effect)


# ------------------------------------------------------------------ worker

class Cancelled(Exception):
    pass


def job_tx_limits() -> dict:
    """R5: lease-derived limits for transactions that lock a job row. A session that sits idle inside such a
    transaction (frozen worker) is terminated by PostgreSQL after half a lease, which releases the row lock, so a
    replacement can claim the job as soon as the lease has expired. Lock waits are bounded the same way."""
    ms = max(200, settings().job_lease_s * 1000 // 2)
    return {"idle_ms": ms, "lock_ms": ms}


def job_tx(account_id: str):
    return db.scoped(account_id, **job_tx_limits())


class JobContext:
    """Per-attempt context. `token` is unique per attempt (worker + attempt); handlers derive per-attempt external
    names from it (R1) and publish them only through the fenced success commit (`publish`)."""

    def __init__(self, job_id: str, account_id: str, worker: str, attempt: int = 1):
        self.job_id, self.account_id, self.worker, self.attempt = job_id, account_id, worker, attempt
        self.token = f"{attempt}-{uuid.uuid5(uuid.NAMESPACE_URL, worker).hex[:16]}"
        self.internal: dict | None = None
        self.abandon: list = []          # callbacks undoing this attempt's external effects if it does not win

    def transaction(self):
        """A short transaction holding this job's row lock (lease-derived timeouts); raises Cancelled when the
        lease was lost or a cancel was requested."""
        return _LockedJob(self)

    def heartbeat(self, progress: float | None = None, stage: str | None = None) -> None:
        """Extends the lease, records progress and honours a durable cancel request between steps. The transaction
        holds only the row lock and the update (R5)."""
        with self.transaction() as conn:
            fields = {"lease_until": utcnow() + dt.timedelta(seconds=settings().job_lease_s)}
            if progress is not None:
                fields["progress"] = progress
            if stage is not None:
                fields["stage"] = stage
            update(conn, self.job_id, **fields)

    def publish(self, internal: dict, abandon=None) -> None:
        """Records server-internal result data (e.g. the attempt's storage key). It is written only by the fenced
        success commit; if this attempt does not win, `abandon` runs to remove the attempt's external effect."""
        self.internal = internal
        if abandon is not None:
            self.abandon.append(abandon)


class _LockedJob:
    def __init__(self, ctx: JobContext):
        self.ctx = ctx

    def __enter__(self):
        self.cm = job_tx(self.ctx.account_id)
        conn = self.cm.__enter__()
        try:
            row = db.one(conn, "SELECT state, lease_owner FROM jobs WHERE id=:i FOR UPDATE", i=self.ctx.job_id)
            if row is None or row["lease_owner"] != self.ctx.worker:
                raise Cancelled("lease lost")
            if row["state"] == "cancel_requested":
                raise Cancelled("cancel requested")
        except BaseException as e:
            self.cm.__exit__(type(e), e, e.__traceback__)
            raise
        return conn

    def __exit__(self, et, ev, tb):
        return self.cm.__exit__(et, ev, tb)


def _terminal_on_exhaustion(row) -> dict:
    if row["state"] == "cancel_requested":
        return {"state": "cancelled"}
    if row["kind"] in UNCERTAIN_EFFECTS:
        return {"state": "unknown", "error": problem("internal_error")}
    return {"state": "failed", "error": problem("internal_error")}


def reap_exhausted(now: dt.datetime | None = None, limit_: int = 20) -> int:
    """R3: jobs whose lease expired after their last allowed attempt are no longer claimable (bb_claim_job, 0006); they
    are finalised here, under the job's own RLS scope, in one transaction with their job.updated event."""
    now = now or utcnow()
    with db.system() as conn:
        rows = db.all_(conn, "SELECT * FROM bb_exhausted_jobs(:n, :l)", n=now, l=limit_)
    n = 0
    for r in rows:
        with job_tx(str(r["job_account"])) as conn:
            cur = db.one(conn, """SELECT * FROM jobs WHERE id=:i AND state IN ('running','cancel_requested')
                                  AND (lease_until IS NULL OR lease_until < :n) AND attempt >= max_attempts
                                  FOR UPDATE SKIP LOCKED""", i=str(r["job_id"]), n=now)
            if cur is None:
                continue
            fields = _terminal_on_exhaustion(cur)
            update(conn, cur["id"], finished_at=utcnow(), lease_owner=None, lease_until=None, **fields)
            hook = EXHAUSTION_HOOKS.get(cur["kind"])
            if hook is not None:
                hook(conn, cur)
            log.warning("job %s exhausted %s attempts after lease expiry -> %s", cur["id"], cur["max_attempts"],
                        fields["state"])
            n += 1
    return n


def _abandon(ctx: JobContext) -> None:
    for fn in ctx.abandon:
        try:
            fn()
        except Exception:  # noqa: BLE001 - leftovers are removed by the retention sweep
            log.warning("job %s: abandoned attempt cleanup failed", ctx.job_id)


def run_once(worker: str | None = None) -> str | None:
    """Claims and runs at most one due job. Returns the job id, or None when nothing is due."""
    worker = worker or f"{settings().worker_id}:{uuid.uuid4().hex[:8]}"
    reap_exhausted()
    with db.system() as conn:
        claimed = db.one(conn, "SELECT * FROM bb_claim_job(:w, :l, :n)", w=worker, l=settings().job_lease_s, n=utcnow())
    if claimed is None:
        return None
    job_id, account_id = str(claimed["job_id"]), str(claimed["job_account"])
    with job_tx(account_id) as conn:
        row = db.one(conn, "SELECT * FROM jobs WHERE id=:i", i=job_id)
        _emit(conn, row)                       # the claim's version bump is published like any other change
        if row["state"] == "cancel_requested":
            row = update(conn, job_id, state="cancelled", finished_at=utcnow(), lease_owner=None, lease_until=None)
            hook = CANCEL_HOOKS.get(row["kind"])
            if hook is not None:
                hook(conn, row)
            return job_id
    fn = HANDLERS.get(row["kind"])
    ctx = JobContext(job_id, account_id, worker, int(row["attempt"]))
    won = False
    try:
        try:
            if fn is None:
                raise RuntimeError(f"no handler for {row['kind']}")
            result_ref = fn(ctx, row)
            # the fenced commit: only the current lease owner publishes its result (and its internal reference)
            with job_tx(account_id) as conn:
                cur = db.one(conn, "SELECT lease_owner FROM jobs WHERE id=:i FOR UPDATE", i=job_id)
                if cur and cur["lease_owner"] == worker:
                    fields = {}
                    if ctx.internal is not None:
                        fields["result_internal"] = ctx.internal
                    update(conn, job_id, state="succeeded", progress=1.0, finished_at=utcnow(), result_ref=result_ref,
                           lease_owner=None, lease_until=None, **fields)
                    won = True
        except Cancelled:
            with job_tx(account_id) as conn:
                cur = db.one(conn, "SELECT state, lease_owner FROM jobs WHERE id=:i FOR UPDATE", i=job_id)
                if cur and cur["lease_owner"] == worker and cur["state"] == "cancel_requested":
                    update(conn, job_id, state="cancelled", finished_at=utcnow(), lease_owner=None, lease_until=None)
        except Exception as exc:  # noqa: BLE001 - every failure is recorded, sanitised
            log.warning("job %s attempt failed: %s", job_id, type(exc).__name__)
            with job_tx(account_id) as conn:
                cur = db.one(conn, "SELECT * FROM jobs WHERE id=:i FOR UPDATE", i=job_id)
                if cur and cur["lease_owner"] == worker:
                    if cur["attempt"] >= cur["max_attempts"]:
                        fields = _terminal_on_exhaustion(cur)
                        update(conn, job_id, finished_at=utcnow(), lease_owner=None, lease_until=None, **fields)
                    else:
                        backoff = min(300, 2 ** int(cur["attempt"]))
                        update(conn, job_id, state="queued", attempt=int(cur["attempt"]) + 1, lease_owner=None,
                               lease_until=None, run_after=utcnow() + dt.timedelta(seconds=backoff))
    finally:
        if not won:
            _abandon(ctx)
    return job_id


def run_until_idle(max_jobs: int = 100, worker: str | None = None) -> int:
    n = 0
    while n < max_jobs and run_once(worker):
        n += 1
    return n


def worker_loop(poll_s: float = 1.0, worker: str | None = None, stop=None) -> None:
    while stop is None or not stop():
        if run_once(worker) is None:
            time.sleep(poll_s)


def _ensure_handlers():
    from . import lifecycle  # noqa: F401  (registers handlers)
    from .agent import orchestrator  # noqa: F401  (Phase 04: registers agent.run)


_ensure_handlers_loaded = False


def load_handlers():
    global _ensure_handlers_loaded
    if not _ensure_handlers_loaded:
        _ensure_handlers()
        _ensure_handlers_loaded = True
