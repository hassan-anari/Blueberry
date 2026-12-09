"""Account export, account deletion, workspace deletion, object verification and the retention sweep (SPEC §7).

Development retention defaults come only from contracts/v1/policy/limits.v1.json (retention.*), approved for
development by the owner on 2026-12-09. They are NOT a production or legal retention approval (O-15/O-16).

Conversation history and approved memory do not exist on the server in Phase 03 (Phase 04 modules); nothing here
expires them, and the sweep has no time-based rule for active history."""
from __future__ import annotations

import datetime as dt
import hashlib
import json
import logging
import uuid

from . import authz, db, domain, events, idem, jobs, objects
from .config import limit, settings
from .contract import sha256_of
from .identity import Actor, audit, revoke_sessions
from .problems import ApiError, ts, utcnow
from .security import verify_password

log = logging.getLogger("blueberry.lifecycle")


# ------------------------------------------------------------------ account export (never blocked by quota)

def request_export(actor: Actor, key: str):
    def effect(conn):
        row = jobs.create(conn, actor.account_id, "account.export", payload={})
        audit(conn, "account.export_requested", account_id=actor.account_id)
        return 202, jobs.job_json(row), {"Retry-After": str(max(1, limit("jobs.poll_interval_ms") // 1000))}
    return idem.run(actor.account_id, "POST /account/export", key, {}, effect)


@jobs.handler("account.export")
def _export(ctx: jobs.JobContext, job) -> dict:
    """Builds a JSON export of everything the account owns and stores it privately (account prefix). Idempotent: the
    object key is derived from the job id, so a retried attempt overwrites the same object."""
    acct = ctx.account_id
    ctx.heartbeat(0.1, "collect")
    with db.scoped(acct) as conn:
        account = db.one(conn, "SELECT id, email, display_name, locale, calendar, time_zone, status, created_at "
                               "FROM accounts WHERE id=:a", a=acct)
        tenants = db.all_(conn, "SELECT tenant_id, role FROM memberships WHERE account_id=:a", a=acct)
        links = db.all_(conn, "SELECT * FROM workspace_links WHERE state <> 'deleted' ORDER BY workspace_id")
        heads = db.all_(conn, "SELECT * FROM entity_heads ORDER BY workspace_id, kind, id")
        revs = db.all_(conn, "SELECT * FROM entity_revisions WHERE data IS NOT NULL OR deleted ORDER BY kind, id, rev")
        objs = db.all_(conn, "SELECT * FROM objects WHERE state <> 'deleted' ORDER BY id")
    ctx.heartbeat(0.6, "write")
    doc = {"format": "blueberry.account_export.v1", "generated_at": ts(utcnow()),
           "account": {k: (ts(v) if isinstance(v, dt.datetime) else str(v) if isinstance(v, uuid.UUID) else v)
                       for k, v in dict(account).items()},
           "memberships": [{"tenant_id": str(t["tenant_id"]), "role": t["role"]} for t in tenants],
           "workspaces": [{"workspace_id": str(w["workspace_id"]), "tenant_id": str(w["tenant_id"]), "name": w["name"],
                           "state": w["state"]} for w in links],
           "entities": [domain.entity_json(h) for h in heads],
           "revisions": [domain.evidence_json(r) | {"data": r["data"]} for r in revs],
           "objects": [objects.object_json(o) for o in objs]}
    body = json.dumps(doc, ensure_ascii=False, sort_keys=True).encode("utf-8")
    digest = hashlib.sha256(body).hexdigest()
    objects.s3().put_object(Bucket=settings().s3_bucket, Key=f"accounts/{acct}/exports/{ctx.job_id}.json", Body=body,
                            ContentType="application/json")
    return {"kind": "account_export", "id": ctx.job_id, "rev": 1, "sha256": digest}


# ------------------------------------------------------------------ account deletion (grace period, then purge)

def deletion_json(row) -> dict:
    return {"id": str(row["id"]), "state": row["state"], "requested_at": ts(row["requested_at"]),
            "purge_after": ts(row["purge_after"])}


def request_deletion(actor: Actor, password: str, key: str):
    authz_row = None
    with db.system() as conn:
        authz_row = db.one(conn, "SELECT password_hash FROM accounts WHERE id=:a", a=actor.account_id)
    if not verify_password(authz_row["password_hash"], password):
        raise ApiError("credentials_invalid")
    if not any(m["role"] == "owner" for m in actor.memberships):
        raise ApiError("forbidden")

    def effect(conn):
        now = utcnow()
        existing = db.one(conn, "SELECT * FROM deletion_requests WHERE account_id=:a AND state IN ('scheduled','purging')",
                          a=actor.account_id)
        if existing:
            return 202, deletion_json(existing), {}
        did = str(uuid.uuid4())
        purge_after = now + dt.timedelta(days=limit("retention.account_deletion_grace_days"))
        job = jobs.create(conn, actor.account_id, "account.purge", payload={"deletion_id": did}, run_after=purge_after,
                          dedupe_key=f"account.purge:{did}", max_attempts=10)
        row = db.one(conn, """INSERT INTO deletion_requests (id, account_id, state, requested_at, purge_after, job_id, updated_at)
                              VALUES (:i, :a, 'scheduled', :n, :p, :j, :n) RETURNING *""",
                     i=did, a=actor.account_id, n=now, p=purge_after, j=job["id"])
        db.exec_(conn, "UPDATE accounts SET status='deletion_pending' WHERE id=:a", a=actor.account_id)
        revoke_sessions(conn, actor.account_id, "account_deletion", keep=actor.session_id)
        audit(conn, "account.deletion_requested", account_id=actor.account_id)
        return 202, deletion_json(row), {}

    return idem.run(actor.account_id, "POST /account/deletion", key, {"request": "deletion"}, effect)


def cancel_deletion(actor: Actor, deletion_id: str) -> dict:
    with db.scoped(actor.account_id) as conn:
        row = db.one(conn, "SELECT * FROM deletion_requests WHERE id=:i FOR UPDATE", i=deletion_id)
        if row is None:
            raise ApiError("not_found")
        if row["state"] == "cancelled":
            return deletion_json(row)
        if row["state"] != "scheduled":
            raise ApiError("revision_conflict", "deletion already purging")
        row = db.one(conn, "UPDATE deletion_requests SET state='cancelled', updated_at=:t WHERE id=:i RETURNING *",
                     t=utcnow(), i=deletion_id)
        db.exec_(conn, "UPDATE accounts SET status='active' WHERE id=:a AND status='deletion_pending'", a=actor.account_id)
        if row["job_id"]:
            j = db.one(conn, "SELECT state FROM jobs WHERE id=:i FOR UPDATE", i=row["job_id"])
            if j and j["state"] == "queued":
                jobs.update(conn, row["job_id"], state="cancelled", finished_at=utcnow())
        audit(conn, "account.deletion_cancelled", account_id=actor.account_id)
        return deletion_json(row)


@jobs.handler("account.purge")
def _purge_account(ctx: jobs.JobContext, job) -> dict | None:
    acct = ctx.account_id
    did = job["payload"]["deletion_id"]
    with db.scoped(acct) as conn:
        req = db.one(conn, "SELECT * FROM deletion_requests WHERE id=:i FOR UPDATE", i=did)
        if req is None or req["state"] == "cancelled":
            return None
        db.exec_(conn, "UPDATE deletion_requests SET state='purging', updated_at=:t WHERE id=:i", t=utcnow(), i=did)
        keys = [r["storage_key"] for r in db.all_(conn, "SELECT storage_key FROM objects")]
    for k in keys:
        objects._delete_bytes(k)
    _delete_prefix(f"accounts/{acct}/")
    with db.scoped(acct) as conn:
        revoke_sessions(conn, acct, "account_deletion")
        db.exec_(conn, "SELECT bb_purge_account(:a)", a=acct)
    log.info("account purged")
    return None


def _delete_prefix(prefix: str) -> None:
    c = objects.s3()
    token = None
    while True:
        kw = {"Bucket": settings().s3_bucket, "Prefix": prefix}
        if token:
            kw["ContinuationToken"] = token
        out = c.list_objects_v2(**kw)
        for o in out.get("Contents", []):
            c.delete_object(Bucket=settings().s3_bucket, Key=o["Key"])
        if not out.get("IsTruncated"):
            break
        token = out.get("NextContinuationToken")


# ------------------------------------------------------------------ workspace deletion

@jobs.handler("workspace.delete")
def _delete_workspace(ctx: jobs.JobContext, job) -> dict | None:
    ws = job["payload"]["workspace_id"]
    with db.scoped(ctx.account_id) as conn:
        link = db.one(conn, "SELECT * FROM workspace_links WHERE workspace_id=:w FOR UPDATE", w=ws)
        if link is None:
            return None
        keys = [r["storage_key"] for r in db.all_(conn, "SELECT storage_key FROM objects WHERE workspace_id=:w", w=ws)]
    ctx.heartbeat(0.3, "objects")
    for k in keys:
        objects._delete_bytes(k)
    ctx.heartbeat(0.6, "entities")
    with db.scoped(ctx.account_id) as conn:
        db.exec_(conn, "SELECT set_config('app.purge', 'on', true)")
        domain.invalidate_derived_scope(conn, workspace_id=ws)
        db.exec_(conn, "DELETE FROM objects WHERE workspace_id=:w", w=ws)
        db.exec_(conn, "DELETE FROM entity_revisions WHERE workspace_id=:w", w=ws)
        db.exec_(conn, "DELETE FROM entity_heads WHERE workspace_id=:w", w=ws)
        db.exec_(conn, "DELETE FROM purge_markers WHERE workspace_id=:w", w=ws)
        db.exec_(conn, "DELETE FROM jobs WHERE workspace_id=:w", w=ws)
        db.exec_(conn, "DELETE FROM events WHERE stream LIKE :s", s=f"scope:{ws}%")
        db.exec_(conn, "DELETE FROM stream_heads WHERE workspace_id=:w", w=ws)
        db.exec_(conn, "DELETE FROM brands WHERE workspace_id=:w", w=ws)
        db.exec_(conn, "SELECT set_config('app.purge', 'off', true)")
        # The link row stays as a content-free tombstone: the id remains bound to this tenant (no re-keying, no
        # adoption by another tenant), and old cursors must resnapshot.
        db.exec_(conn, "UPDATE workspace_links SET state='deleted', purge_floor_seq=last_seq WHERE workspace_id=:w", w=ws)
        db.exec_(conn, "INSERT INTO deletion_log (subject, subject_id_sha256, deleted_at) VALUES ('workspace', :h, :t)",
                 h=hashlib.sha256(ws.encode()).hexdigest(), t=utcnow())
        audit(conn, "workspace.deleted", account_id=ctx.account_id, workspace_id=ws)
    return None


# ------------------------------------------------------------------ object verification (large objects)

@jobs.handler("object.verify")
def _verify_object(ctx: jobs.JobContext, job) -> dict | None:
    oid = job["payload"]["object_id"]
    with db.scoped(ctx.account_id) as conn:
        row = db.one(conn, "SELECT * FROM objects WHERE id=:i FOR UPDATE", i=oid)
        if row is None or row["state"] != "verifying":
            return None
        row = objects.verify_bytes(conn, row)
    return {"kind": "object", "id": oid, "rev": 1, "sha256": row["sha256"]}


# ------------------------------------------------------------------ test-only job (worker restart tests)

if settings().environment in ("test", "ci"):
    @jobs.handler("test.sleep")
    def _sleep(ctx: jobs.JobContext, job) -> dict | None:
        import time
        steps = int(job["payload"].get("steps", 5))
        for i in range(steps):
            ctx.heartbeat(i / steps, f"step-{i}")
            time.sleep(float(job["payload"].get("step_s", 0.5)))
        return None


# ------------------------------------------------------------------ retention sweep

def sweep(now: dt.datetime | None = None) -> dict:
    """Periodic maintenance (Celery beat): idempotency expiry, tombstone payload purge, SSE replay expiry, object
    cleanup, account deletions that became due are left to their own durable jobs. Runs per account under RLS."""
    now = now or utcnow()
    stats = {"idempotency": 0, "payloads": 0, "events": 0, "objects": 0}
    with db.system() as conn:
        accounts = [str(r["id"]) for r in db.all_(conn, "SELECT id FROM accounts")]
        db.exec_(conn, "DELETE FROM auth_attempts WHERE at < :t", t=now - dt.timedelta(hours=1))
        db.exec_(conn, "DELETE FROM access_tokens WHERE expires_at < :t", t=now)
        db.exec_(conn, "DELETE FROM dev_mail_capture WHERE created_at < :t", t=now - dt.timedelta(days=7))
    payload_horizon = now - dt.timedelta(days=limit("retention.tombstone_payload_days"))
    for acct in accounts:
        with db.scoped(acct) as conn:
            stats["idempotency"] += db.exec_(conn, "DELETE FROM idempotency_records WHERE account_id=:a AND expires_at <= :n",
                                             a=acct, n=now).rowcount
            for h in db.all_(conn, """SELECT kind, id FROM entity_heads WHERE deleted_at IS NOT NULL AND deleted_at <= :h
                                      AND EXISTS (SELECT 1 FROM entity_revisions r WHERE r.kind=entity_heads.kind
                                                  AND r.id=entity_heads.id AND r.data IS NOT NULL)""", h=payload_horizon):
                stats["payloads"] += domain.purge_payloads(conn, h["kind"], str(h["id"]))
            stats["events"] += expire_events(conn, now)
            stats["objects"] += objects.cleanup_account(conn, now)["purged"]
    return stats


def expire_events(conn, now: dt.datetime) -> int:
    """Bounded replay (sse.replay_retention_hours / _events): drops old events and advances first_retained_seq."""
    n = 0
    horizon = now - dt.timedelta(hours=limit("sse.replay_retention_hours"))
    keep = limit("sse.replay_retention_events")
    for s in db.all_(conn, "SELECT stream, last_seq FROM stream_heads FOR UPDATE"):
        cut = db.one(conn, """SELECT COALESCE(max(seq), 0) AS m FROM events WHERE stream=:s
                              AND (created_at < :h OR seq <= :l)""", s=s["stream"], h=horizon,
                     l=int(s["last_seq"]) - keep)["m"]
        if cut:
            n += db.exec_(conn, "DELETE FROM events WHERE stream=:s AND seq <= :c", s=s["stream"], c=cut).rowcount
            db.exec_(conn, "UPDATE stream_heads SET first_retained_seq = GREATEST(first_retained_seq, :c + 1) WHERE stream=:s",
                     c=cut, s=s["stream"])
    return n


def process_due_deletions() -> int:
    """Nothing to do here beyond the durable account.purge jobs, which run at purge_after (kept for clarity)."""
    return 0
