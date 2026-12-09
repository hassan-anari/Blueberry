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
import re
import uuid

from . import authz, db, domain, events, idem, jobs, objects
from .config import limit, limits_table, settings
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
    """Builds a JSON export of everything the account owns and stores it privately (account prefix).

    R1 (PH03-F02): every attempt writes its OWN object (`exports/<job>/<attempt token>.json`), so a stale attempt can
    never overwrite another attempt's bytes. The attempt's key is published only by the fenced success commit
    (jobs.result_internal, written together with result_ref.sha256); a losing attempt deletes its own object, and the
    sweep removes any leftover (a late write of an attempt that died)."""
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
    key = attempt_export_key(acct, ctx.job_id, ctx.token)
    ctx.publish({"storage_key": key, "sha256": digest, "size": len(body)},
                abandon=lambda: objects.s3().delete_object(Bucket=settings().s3_bucket, Key=key))
    objects.s3().put_object(Bucket=settings().s3_bucket, Key=key, Body=body, ContentType="application/json")
    return {"kind": "account_export", "id": ctx.job_id, "rev": 1, "sha256": digest}


def export_prefix(account_id: str, job_id: str) -> str:
    return f"accounts/{account_id}/exports/{job_id}/"


def attempt_export_key(account_id: str, job_id: str, token: str) -> str:
    return f"{export_prefix(account_id, job_id)}{token}.json"


def legacy_export_key(account_id: str, job_id: str) -> str:
    """Pre-0006 exports (one key per job)."""
    return f"accounts/{account_id}/exports/{job_id}.json"


def _committed_key(row) -> str:
    internal = row["result_internal"] if "result_internal" in row.keys() else None
    if internal and internal.get("storage_key"):
        return internal["storage_key"]
    return legacy_export_key(str(row["account_id"]), str(row["id"]))


def export_key(account_id: str, job_id: str) -> str:
    """The storage key of the export attempt that won the fenced commit (R1); legacy key for pre-0006 jobs."""
    with db.scoped(account_id) as conn:
        row = db.one(conn, "SELECT id, account_id, result_internal FROM jobs WHERE id=:i AND account_id=:a",
                     i=job_id, a=account_id)
    return _committed_key(row) if row else legacy_export_key(account_id, job_id)


def export_download_intent(actor: Actor, job_id: str) -> dict:
    """P-1 (owner-approved 2026-12-09): POST /account/export/{job_id}/download-intents.

    * Owner only: the job must be the caller's own `account.export`; anything else, including another account's
      export, answers 404 exactly like an id that never existed (no existence oracle; RLS hides the row as well).
    * Only a succeeded export whose file is still retained is downloadable: queued/running -> 409 object_not_ready
      (retryable, Retry-After); failed/cancelled -> 404; past retention.account_export_days or purged -> 410.
    * The URL is a short-lived (objects.download_url_ttl_s) presigned GET on the private bucket, served as an
      attachment; the bucket stays private. The digest and size let the client verify the bytes.
    * Revocation: the intent needs a live session (revoked sessions get 401); account purge deletes the file, so any
      URL already issued stops working, and the sweep deletes expired exports."""
    with db.scoped(actor.account_id) as conn:
        row = db.one(conn, "SELECT * FROM jobs WHERE id=:i", i=job_id)
    if (row is None or row["kind"] != "account.export" or row["tenant_id"] is not None
            or str(row["account_id"]) != actor.account_id):
        raise ApiError("not_found")
    if row["state"] in ("queued", "running", "cancel_requested", "unknown"):
        raise ApiError("object_not_ready", retry_after_s=max(1, limit("jobs.poll_interval_ms") // 1000))
    if row["state"] != "succeeded" or not row["result_ref"]:
        raise ApiError("not_found")
    if row["finished_at"] + dt.timedelta(days=limit("retention.account_export_days")) <= utcnow():
        raise ApiError("entity_deleted", "the export has expired; request a new export")
    key = _committed_key(row)                    # R1: only the reference published by the fenced commit
    try:
        head = objects.s3().head_object(Bucket=settings().s3_bucket, Key=key)
    except Exception as exc:  # noqa: BLE001 - a missing object is the purged/expired case
        code = getattr(exc, "response", {}).get("Error", {}).get("Code", "")
        if code in ("404", "NoSuchKey", "NotFound"):
            raise ApiError("entity_deleted", "the export has expired; request a new export") from None
        raise
    ttl = limit("objects.download_url_ttl_s")
    name = f"blueberry-export-{row['finished_at'].strftime('%Y%m%d')}.json"
    url = objects.s3_public().generate_presigned_url(
        "get_object", Params={"Bucket": settings().s3_bucket, "Key": key, "ResponseContentType": "application/json",
                              "ResponseContentDisposition": f'attachment; filename="{name}"'}, ExpiresIn=ttl)
    with db.scoped(actor.account_id) as conn:
        audit(conn, "account.export_download_intent", account_id=actor.account_id)
    return {"job_id": str(row["id"]), "sha256": row["result_ref"]["sha256"], "size": int(head["ContentLength"]),
            "mime": "application/json", "display_name": name,
            "download": {"method": "GET", "url": url, "headers": {"accept": "application/json"},
                         "expires_at": ts(utcnow() + dt.timedelta(seconds=ttl))}}


def expire_exports(conn, account_id: str, now: dt.datetime) -> int:
    """Deletes export files older than retention.account_export_days (P-1), every attempt's object included. Jobs stay
    as the record."""
    horizon = now - dt.timedelta(days=limit("retention.account_export_days"))
    rows = db.all_(conn, """SELECT id FROM jobs WHERE account_id=:a AND tenant_id IS NULL AND kind='account.export'
                            AND state='succeeded' AND finished_at <= :h AND result_ref IS NOT NULL""", a=account_id, h=horizon)
    n = 0
    for r in rows:
        try:
            _delete_prefix(export_prefix(account_id, str(r["id"])))
            objects.s3().delete_object(Bucket=settings().s3_bucket, Key=legacy_export_key(account_id, str(r["id"])))
            n += 1
        except Exception:  # noqa: BLE001 - retried on the next sweep
            log.warning("export expiry failed")
    return n


def cleanup_export_attempts(conn, account_id: str) -> int:
    """R1: removes export objects no fenced commit published — losing attempts whose worker died after its write, or
    late writes of a stale attempt. Only jobs that can no longer publish (terminal, or gone) are touched; the winning
    object of a succeeded job is kept."""
    prefix = f"accounts/{account_id}/exports/"
    keys = _list_prefix(prefix)
    if not keys:
        return 0
    by_job: dict[str, list[str]] = {}
    for k in keys:
        rest = k[len(prefix):]
        if "/" in rest:
            by_job.setdefault(rest.split("/", 1)[0], []).append(k)
    n = 0
    for jid, ks in by_job.items():
        try:
            uuid.UUID(jid)
        except ValueError:
            continue
        row = db.one(conn, "SELECT id, account_id, state, result_internal FROM jobs WHERE id=:i AND account_id=:a",
                     i=jid, a=account_id)
        if row is not None and row["state"] not in jobs.TERMINAL:
            continue                                   # an attempt may still be running and publish
        keep = _committed_key(row) if row is not None and row["state"] == "succeeded" else None
        for k in ks:
            if k != keep:
                objects.s3().delete_object(Bucket=settings().s3_bucket, Key=k)
                n += 1
    return n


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


@jobs.handler("account.purge", uncertain_effects=True)
def _purge_account(ctx: jobs.JobContext, job) -> dict | None:
    """R2: the storage prefixes of every tenant the purge removes and the account prefix are queued durably in the
    same transaction as the database purge, then purged at once and again after the maximum lifetime of any upload
    intent issued before the purge (storage_purge_queue), so bytes PUT late through a still-valid URL are removed."""
    acct = ctx.account_id
    did = job["payload"]["deletion_id"]
    with db.scoped(acct) as conn:
        req = db.one(conn, "SELECT * FROM deletion_requests WHERE id=:i FOR UPDATE", i=did)
        if req is None or req["state"] == "cancelled":
            return None
        db.exec_(conn, "UPDATE deletion_requests SET state='purging', updated_at=:t WHERE id=:i", t=utcnow(), i=did)
    with db.scoped(acct) as conn:
        tenants = [str(r[0]) for r in db.exec_(conn, "SELECT * FROM bb_purge_tenants(:a)", a=acct)]
        prefixes = [f"t/{t}/" for t in tenants] + [f"accounts/{acct}/"]
        queue_storage_purge(conn, prefixes, "account_purged")
        revoke_sessions(conn, acct, "account_deletion")
        db.exec_(conn, "SELECT bb_purge_account(:a)", a=acct)
    process_storage_purges(only=prefixes)
    log.info("account purged")
    return None


# ------------------------------------------------------------------ durable storage prefix purge (R2)

PURGE_CLAIM_S = 600
PURGE_SKEW_S = 300


def storage_purge_final_delay_s() -> int:
    """Longest possible life of an upload intent issued before a deletion: the hard ceiling of
    objects.upload_intent_ttl_s (not the current value, which an operator may lower after issuing longer URLs) plus a
    clock-skew margin between this server, the database and the object store."""
    return int(limits_table()["limits"]["objects.upload_intent_ttl_s"]["ceiling"]) + PURGE_SKEW_S


def queue_storage_purge(conn, prefixes: list[str], reason: str) -> None:
    """Inside the deletion transaction: durable, content-free (opaque ids only) record of what must be purged. The
    final pass is measured from the database clock at commit time of this transaction or later."""
    for p in prefixes:
        db.exec_(conn, """INSERT INTO storage_purge_queue (prefix, reason, next_at, final_after, created_at)
                          VALUES (:p, :r, now(), now() + make_interval(secs => :d), now())
                          ON CONFLICT (prefix) DO UPDATE SET final_after = GREATEST(storage_purge_queue.final_after,
                                                                                    EXCLUDED.final_after),
                                                            next_at = LEAST(storage_purge_queue.next_at, EXCLUDED.next_at)""",
                 p=p, r=reason, d=storage_purge_final_delay_s())


def process_storage_purges(now: dt.datetime | None = None, only: list[str] | None = None, limit_: int = 100) -> int:
    """Runs due purge passes. Each row is claimed for PURGE_CLAIM_S (a crashed worker's claim simply expires), its prefix
    is deleted, and the row is either rescheduled for its final pass or, after the final pass, removed (the content-free
    deletion_log entry remains). Safe to run concurrently and repeatedly."""
    now = now or utcnow()
    with db.system() as conn:
        rows = db.all_(conn, f"""UPDATE storage_purge_queue SET next_at = :claim
                                  WHERE id IN (SELECT id FROM storage_purge_queue WHERE next_at <= :n
                                               {"AND prefix = ANY(:only)" if only else ""}
                                               ORDER BY next_at LIMIT :l FOR UPDATE SKIP LOCKED)
                                  RETURNING id, prefix, final_after""",
                       claim=now + dt.timedelta(seconds=PURGE_CLAIM_S), n=now, l=limit_,
                       **({"only": only} if only else {}))
    done = 0
    for r in rows:
        try:
            _delete_prefix(r["prefix"])
        except Exception as exc:  # noqa: BLE001 - the claim expires and the pass is retried
            with db.system() as conn:
                db.exec_(conn, "UPDATE storage_purge_queue SET last_error=:e WHERE id=:i", e=type(exc).__name__, i=r["id"])
            continue
        with db.system() as conn:
            if now >= r["final_after"]:
                db.exec_(conn, "DELETE FROM storage_purge_queue WHERE id=:i AND final_after <= :n", i=r["id"], n=now)
            else:
                db.exec_(conn, """UPDATE storage_purge_queue SET next_at = final_after, passes = passes + 1, last_error = NULL
                                  WHERE id=:i""", i=r["id"])
        done += 1
    return done


_PREFIX_RE = re.compile(r"^(t/[0-9a-f-]{36}/(w/[0-9a-f-]{36}/)?|accounts/[0-9a-f-]{36}/)$")


def _list_prefix(prefix: str) -> list[str]:
    c, out, token = objects.s3(), [], None
    while True:
        kw = {"Bucket": settings().s3_bucket, "Prefix": prefix}
        if token:
            kw["ContinuationToken"] = token
        page = c.list_objects_v2(**kw)
        out += [o["Key"] for o in page.get("Contents", [])]
        if not page.get("IsTruncated"):
            return out
        token = page.get("NextContinuationToken")


def _delete_prefix(prefix: str) -> None:
    """Deletes every object under one account/tenant/workspace prefix. Only well-formed prefixes ending in '/' are
    accepted, so a prefix can never match another tenant's or workspace's keys (t/<a>/ is not a prefix of t/<ab>/)."""
    if not (_PREFIX_RE.match(prefix) or re.match(r"^accounts/[0-9a-f-]{36}/exports/[0-9a-f-]{36}/$", prefix)):
        raise ValueError("refusing to purge a malformed storage prefix")
    c = objects.s3()
    for k in _list_prefix(prefix):
        c.delete_object(Bucket=settings().s3_bucket, Key=k)


# ------------------------------------------------------------------ workspace deletion

@jobs.handler("workspace.delete", uncertain_effects=True)
def _delete_workspace(ctx: jobs.JobContext, job) -> dict | None:
    """Purges the server copy of one workspace. R2: the workspace's storage prefix is queued durably in the purge
    transaction and purged at once and again after the maximum upload-intent lifetime. QA-O2: other workspace.delete
    job rows of this workspace (content-free records clients may be polling) are kept; every other job is removed."""
    ws = job["payload"]["workspace_id"]
    with db.scoped(ctx.account_id) as conn:
        link = db.one(conn, "SELECT * FROM workspace_links WHERE workspace_id=:w", w=ws)
    if link is None or link["state"] == "deleted":
        return None                                       # already purged (a retry or a second request)
    ctx.heartbeat(0.3, "entities")
    prefix = f"t/{link['tenant_id']}/w/{ws}/"
    with db.scoped(ctx.account_id) as conn:
        link = db.one(conn, "SELECT * FROM workspace_links WHERE workspace_id=:w FOR UPDATE", w=ws)
        if link["state"] == "deleted":
            return None
        db.exec_(conn, "SELECT set_config('app.purge', 'on', true)")
        domain.invalidate_derived_scope(conn, workspace_id=ws)
        db.exec_(conn, "DELETE FROM objects WHERE workspace_id=:w", w=ws)
        db.exec_(conn, "DELETE FROM entity_revisions WHERE workspace_id=:w", w=ws)
        db.exec_(conn, "DELETE FROM entity_heads WHERE workspace_id=:w", w=ws)
        db.exec_(conn, "DELETE FROM purge_markers WHERE workspace_id=:w", w=ws)
        db.exec_(conn, "DELETE FROM jobs WHERE workspace_id=:w AND id <> :me AND kind <> 'workspace.delete'",
                 w=ws, me=ctx.job_id)
        db.exec_(conn, "DELETE FROM events WHERE stream LIKE :s", s=f"scope:{ws}%")
        db.exec_(conn, "DELETE FROM stream_heads WHERE workspace_id=:w", w=ws)
        db.exec_(conn, "DELETE FROM brands WHERE workspace_id=:w", w=ws)
        db.exec_(conn, "SELECT set_config('app.purge', 'off', true)")
        # The link row stays as a content-free tombstone: the id remains bound to this tenant (no re-keying, no
        # adoption by another tenant), and old cursors must resnapshot.
        db.exec_(conn, "UPDATE workspace_links SET state='deleted', purge_floor_seq=last_seq WHERE workspace_id=:w", w=ws)
        db.exec_(conn, "INSERT INTO deletion_log (subject, subject_id_sha256, deleted_at) VALUES ('workspace', :h, :t)",
                 h=hashlib.sha256(ws.encode()).hexdigest(), t=utcnow())
        queue_storage_purge(conn, [prefix], "workspace_deleted")
        audit(conn, "workspace.deleted", account_id=ctx.account_id, workspace_id=ws)
    process_storage_purges(only=[prefix])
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
        """Test-only. Optional deterministic freeze points for the worker-restart tests: after heartbeat `hold_step`,
        write `marker` and wait `hold_s` either outside any transaction or (hold_in_tx) inside a job transaction that
        holds the job's row lock, so a test can SIGSTOP the process at a known point."""
        import pathlib
        import time
        p = job["payload"]
        steps = int(p.get("steps", 5))
        for i in range(steps):
            ctx.heartbeat(i / steps, f"step-{i}")
            if p.get("marker") and i == int(p.get("hold_step", 0)) and ctx.attempt == int(p.get("hold_attempt", 1)):
                if p.get("hold_in_tx"):
                    with ctx.transaction():
                        pathlib.Path(p["marker"]).write_text("in-tx")
                        time.sleep(float(p.get("hold_s", 5)))
                else:
                    pathlib.Path(p["marker"]).write_text("outside-tx")
                    time.sleep(float(p.get("hold_s", 5)))
            time.sleep(float(p.get("step_s", 0.5)))
        return None


# ------------------------------------------------------------------ retention sweep

def sweep(now: dt.datetime | None = None) -> dict:
    """Periodic maintenance (Celery beat): idempotency expiry, tombstone payload purge, SSE replay expiry, object
    cleanup, account deletions that became due are left to their own durable jobs. Runs per account under RLS."""
    now = now or utcnow()
    stats = {"idempotency": 0, "payloads": 0, "events": 0, "objects": 0, "exports": 0, "export_attempts": 0}
    stats["storage_purges"] = process_storage_purges(now)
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
            stats["exports"] += expire_exports(conn, acct, now)
            stats["export_attempts"] += cleanup_export_attempts(conn, acct)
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
