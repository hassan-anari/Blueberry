"""Private object storage boundary (SPEC §7): consent-bound upload intents, single signed PUT, verified finalize,
short-lived download intents, cancellation and cleanup.

The storage is any S3-compatible service (development/CI: SeaweedFS over TLS). Buckets are private; the server never
lists or exposes objects publicly. Signed URLs carry no credentials and expire (objects.upload_intent_ttl_s,
objects.download_url_ttl_s). Nothing is ever uploaded implicitly: an intent needs a consent bound to the exact
asset SHA-256 and purpose."""
from __future__ import annotations

import base64
import datetime as dt
import functools
import hashlib
import json
import uuid

from . import authz, db, idem, jobs
from .config import limit, settings
from .identity import Actor, audit
from .problems import ApiError, ts, utcnow

INLINE_VERIFY_MAX_BYTES = 8 * 1024 * 1024
PURPOSE_LIMIT = {"attachment": "objects.attachment_max_bytes", "publication_media": "objects.publication_media_max_bytes",
                 "asset_backup": "objects.single_put_max_bytes"}
PURPOSE_MIME = {
    "attachment": ("image/", "video/", "audio/", "application/pdf", "text/plain", "text/markdown", "application/json"),
    "publication_media": ("image/jpeg", "image/png", "video/mp4", "video/quicktime"),
    "asset_backup": ("",),   # any declared type; verified by digest
}
# Leading-byte signatures used to verify the declared type at finalize (mismatch -> quarantined).
MAGIC = {"application/pdf": [b"%PDF-"], "image/png": [b"\x89PNG\r\n\x1a\n"], "image/jpeg": [b"\xff\xd8\xff"],
         "video/mp4": [b"ftyp"], "video/quicktime": [b"ftyp", b"moov", b"wide", b"mdat"]}


@functools.lru_cache
def s3():
    import boto3
    from botocore.config import Config
    s = settings()
    return boto3.client("s3", endpoint_url=s.s3_endpoint, aws_access_key_id=s.s3_access_key,
                        aws_secret_access_key=s.s3_secret_key, region_name=s.s3_region,
                        verify=s.s3_ca_bundle if s.s3_ca_bundle else True,
                        config=Config(signature_version="s3v4", s3={"addressing_style": "path"},
                                      retries={"max_attempts": 3, "mode": "standard"}))


@functools.lru_cache
def s3_public():
    """Signer whose URLs point at the advertised public storage origin."""
    import boto3
    from botocore.config import Config
    s = settings()
    return boto3.client("s3", endpoint_url=s.s3_public_origin, aws_access_key_id=s.s3_access_key,
                        aws_secret_access_key=s.s3_secret_key, region_name=s.s3_region,
                        config=Config(signature_version="s3v4", s3={"addressing_style": "path"}))


def ensure_bucket() -> None:
    from botocore.exceptions import ClientError
    try:
        s3().head_bucket(Bucket=settings().s3_bucket)
    except ClientError:
        s3().create_bucket(Bucket=settings().s3_bucket)


def object_json(row) -> dict:
    return {"id": str(row["id"]), "scope": {"workspace_id": str(row["workspace_id"]), "brand_id": str(row["brand_id"])},
            "purpose": row["purpose"], "state": row["state"], "display_name": row["display_name"], "mime": row["mime"],
            "size": int(row["size"]), "sha256": row["sha256"], "source": row["source"],
            "consent_id": str(row["consent_id"]) if row["consent_id"] else None, "created_at": ts(row["created_at"]),
            "expires_at": ts(row["intent_expires_at"]) if row["state"] == "pending_upload" else None}


def _b64(sha_hex: str) -> str:
    return base64.b64encode(bytes.fromhex(sha_hex)).decode()


def _key(tenant, ws, brand, oid) -> str:
    return f"t/{tenant}/w/{ws}/b/{brand}/o/{oid}"


def create_intent(actor: Actor, body: dict, key: str):
    scope = body["scope"]
    purpose = body["purpose"]
    if purpose == "artifact":
        raise ApiError("validation_failed", errors_=[{"pointer": "/purpose", "code": "server_only_purpose"}])
    consent = body["consent"]
    if consent["purpose"] != purpose or consent["asset_sha256"] != body["sha256"]:
        raise ApiError("consent_required")
    now = utcnow()
    granted = consent["granted_at"]
    if dt.datetime.fromisoformat(granted.replace("Z", "+00:00")) > now + dt.timedelta(minutes=5):
        raise ApiError("consent_required")
    if body["size"] > limit(PURPOSE_LIMIT[purpose]) or body["size"] > limit("objects.single_put_max_bytes"):
        raise ApiError("payload_too_large")
    if not any(body["mime"].startswith(p) for p in PURPOSE_MIME[purpose]):
        raise ApiError("unsupported_media_type")

    def effect(conn):
        ws = authz.workspace(conn, actor, scope["workspace_id"])
        authz.check(actor, "write", ws["tenant_id"], scope["brand_id"])
        authz.brand_in_workspace(conn, actor, ws, scope["brand_id"])
        src = body.get("source")
        if src is not None:
            rev = db.one(conn, """SELECT data FROM entity_revisions WHERE kind=:k AND id=:i AND rev=:r AND workspace_id=:w
                                  AND brand_id=:b""", k=src["kind"], i=src["id"], r=src["rev"], w=scope["workspace_id"],
                         b=scope["brand_id"])
            if rev is None or rev["data"] is None:
                raise ApiError("not_found")
            if src["kind"] == "asset" and rev["data"].get("sha256") != body["sha256"]:
                raise ApiError("consent_required")
        if db.one(conn, "SELECT 1 AS x FROM upload_consents WHERE consent_id=:c", c=consent["consent_id"]):
            raise ApiError("consent_required")          # single-use: a changed or second file needs new consent
        oid = str(uuid.uuid4())
        skey = _key(ws["tenant_id"], scope["workspace_id"], scope["brand_id"], oid)
        expires = now + dt.timedelta(seconds=limit("objects.upload_intent_ttl_s"))
        row = db.one(conn, """INSERT INTO objects (id, account_id, tenant_id, workspace_id, brand_id, purpose, state,
                                  display_name, mime, size, sha256, source, consent_id, storage_key, created_at,
                                  intent_expires_at)
                              VALUES (:i, :a, :t, :w, :b, :p, 'pending_upload', :dn, :m, :sz, :sh, CAST(:src AS jsonb),
                                  :c, :k, :n, :x) RETURNING *""",
                     i=oid, a=actor.account_id, t=ws["tenant_id"], w=scope["workspace_id"], b=scope["brand_id"],
                     p=purpose, dn=body["display_name"], m=body["mime"], sz=body["size"], sh=body["sha256"],
                     src=json.dumps(src) if src is not None else None, c=consent["consent_id"], k=skey, n=now, x=expires)
        db.exec_(conn, """INSERT INTO upload_consents (consent_id, account_id, tenant_id, workspace_id, brand_id, purpose,
                              asset_sha256, granted_at, object_id) VALUES (:c, :a, :t, :w, :b, :p, :s, :g, :o)""",
                 c=consent["consent_id"], a=actor.account_id, t=ws["tenant_id"], w=scope["workspace_id"],
                 b=scope["brand_id"], p=purpose, s=consent["asset_sha256"], g=granted, o=oid)
        audit(conn, "object.upload_intent", account_id=actor.account_id, tenant_id=ws["tenant_id"],
              workspace_id=scope["workspace_id"], brand_id=scope["brand_id"], target_kind="object", target_id=oid)
        return 201, intent_json(row), {}

    return idem.run(actor.account_id, "POST /objects/upload-intents", key, body, effect)


def intent_json(row) -> dict:
    checksum = _b64(row["sha256"])
    url = s3_public().generate_presigned_url(
        "put_object", Params={"Bucket": settings().s3_bucket, "Key": row["storage_key"], "ContentType": row["mime"],
                              "ContentLength": int(row["size"]), "ChecksumSHA256": checksum},
        ExpiresIn=max(1, int((row["intent_expires_at"] - utcnow()).total_seconds())))
    return {"object": object_json(row),
            "upload": {"method": "PUT", "url": url,
                       "headers": {"content-type": row["mime"], "x-amz-checksum-sha256": checksum},
                       "expires_at": ts(row["intent_expires_at"])}}


def _visible_object(conn, actor: Actor, object_id: str, action: str = "read", lock: bool = False):
    row = db.one(conn, "SELECT * FROM objects WHERE id=:i" + (" FOR UPDATE" if lock else ""), i=object_id)
    if row is None or row["state"] == "deleted":
        raise ApiError("not_found")
    authz.check(actor, action, row["tenant_id"], row["brand_id"])
    return row


def get(actor: Actor, object_id: str) -> dict:
    with db.scoped(actor.account_id) as conn:
        return object_json(_visible_object(conn, actor, object_id))


def complete(actor: Actor, object_id: str, body: dict, key: str):
    def effect(conn):
        row = _visible_object(conn, actor, object_id, "write", lock=True)
        if row["state"] != "pending_upload":
            return 200, object_json(row), {}
        if body["sha256"] != row["sha256"] or body["size"] != row["size"]:
            raise ApiError("checksum_mismatch")
        if row["intent_expires_at"] <= utcnow():
            _reject(conn, row, "intent_expired")
            raise _Commit(ApiError("intent_expired"))
        head = _head(row["storage_key"])
        if head is None:
            raise ApiError("object_not_ready", "no bytes were uploaded for this intent", retry_after_s=2)
        if int(head["ContentLength"]) != int(row["size"]):
            _reject(conn, row, "size_mismatch")
            raise _Commit(ApiError("checksum_mismatch"))
        if int(row["size"]) > INLINE_VERIFY_MAX_BYTES:
            row = db.one(conn, "UPDATE objects SET state='verifying' WHERE id=:i RETURNING *", i=object_id)
            jobs.create(conn, actor.account_id, "object.verify", tenant_id=row["tenant_id"],
                        workspace_id=row["workspace_id"], brand_id=row["brand_id"], payload={"object_id": object_id},
                        dedupe_key=f"object.verify:{object_id}")
            return 200, object_json(row), {}
        row = verify_bytes(conn, row)
        if row["state"] == "rejected":
            raise _Commit(ApiError("checksum_mismatch"))
        return 200, object_json(row), {}

    try:
        return idem.run(actor.account_id, f"POST /objects/{object_id}/complete", key, body, effect,
                        conn_factory=lambda: _CommitOnError(actor.account_id))
    except _Commit as c:
        raise c.error


class _Commit(Exception):
    """Carries an error out of a transaction whose state change (rejected) must still commit."""

    def __init__(self, error: ApiError):
        self.error = error


class _CommitOnError:
    def __init__(self, account_id):
        self.account_id = account_id

    def __enter__(self):
        self.cm = db.scoped(self.account_id)
        return self.cm.__enter__()

    def __exit__(self, et, ev, tb):
        if et is _Commit:
            self.cm.__exit__(None, None, None)    # commit the rejection, then propagate the error
            return False
        return self.cm.__exit__(et, ev, tb)


def _head(storage_key: str):
    from botocore.exceptions import ClientError
    try:
        return s3().head_object(Bucket=settings().s3_bucket, Key=storage_key)
    except ClientError:
        return None


def verify_bytes(conn, row):
    """Streams the stored bytes and checks size, SHA-256 and the declared type."""
    obj = s3().get_object(Bucket=settings().s3_bucket, Key=row["storage_key"])
    h = hashlib.sha256()
    size = 0
    first = b""
    for chunk in obj["Body"].iter_chunks(1024 * 1024):
        if len(first) < 64:
            first += chunk[:64 - len(first)]
        h.update(chunk)
        size += len(chunk)
    if size != int(row["size"]) or h.hexdigest() != row["sha256"]:
        return _reject(conn, row, "checksum_mismatch")
    sigs = MAGIC.get(row["mime"])
    if sigs and not any(s in first[:16] for s in sigs):
        _delete_bytes(row["storage_key"])
        return db.one(conn, "UPDATE objects SET state='quarantined', reject_reason='type_mismatch', rejected_at=:t "
                            "WHERE id=:i RETURNING *", t=utcnow(), i=row["id"])
    return db.one(conn, "UPDATE objects SET state='ready', verified_at=:t WHERE id=:i RETURNING *", t=utcnow(), i=row["id"])


def _reject(conn, row, reason: str):
    _delete_bytes(row["storage_key"])
    return db.one(conn, "UPDATE objects SET state='rejected', reject_reason=:r, rejected_at=:t WHERE id=:i RETURNING *",
                  r=reason, t=utcnow(), i=row["id"])


def _delete_bytes(storage_key: str) -> None:
    from botocore.exceptions import ClientError
    try:
        s3().delete_object(Bucket=settings().s3_bucket, Key=storage_key)
    except ClientError:
        pass


def delete(actor: Actor, object_id: str, key: str):
    def effect(conn):
        row = _visible_object(conn, actor, object_id, "delete", lock=True)
        _delete_bytes(row["storage_key"])
        db.exec_(conn, "UPDATE objects SET state='deleted', deleted_at=:t, intent_expires_at=NULL WHERE id=:i",
                 t=utcnow(), i=object_id)
        from .domain import invalidate_derived
        invalidate_derived(conn, "object", object_id)
        audit(conn, "object.delete", account_id=actor.account_id, tenant_id=row["tenant_id"], target_kind="object",
              target_id=object_id)
        return 204, None, {}
    return idem.run(actor.account_id, f"DELETE /objects/{object_id}", key, {"object": object_id}, effect)


def download_intent(actor: Actor, object_id: str) -> dict:
    with db.scoped(actor.account_id) as conn:
        row = _visible_object(conn, actor, object_id)
    if row["state"] in ("pending_upload", "verifying", "quarantined"):
        raise ApiError("object_not_ready", retry_after_s=2 if row["state"] == "verifying" else None)
    if row["state"] != "ready":
        raise ApiError("not_found")
    ttl = limit("objects.download_url_ttl_s")
    url = s3_public().generate_presigned_url(
        "get_object", Params={"Bucket": settings().s3_bucket, "Key": row["storage_key"],
                              "ResponseContentType": row["mime"],
                              "ResponseContentDisposition": "attachment"}, ExpiresIn=ttl)
    return {"object_id": str(row["id"]), "sha256": row["sha256"], "size": int(row["size"]), "mime": row["mime"],
            "display_name": row["display_name"],
            "download": {"method": "GET", "url": url, "headers": {}, "expires_at": ts(utcnow() + dt.timedelta(seconds=ttl))}}


# ------------------------------------------------------------------ cleanup (retention.unreferenced_object_days)

def cleanup_account(conn, now: dt.datetime | None = None) -> dict:
    """Runs under one account's RLS scope: expired intents are rejected (bytes removed); rejected, quarantined and
    deleted objects are purged after retention.unreferenced_object_days; asset backups no asset references are
    purged after the same window."""
    now = now or utcnow()
    horizon = now - dt.timedelta(days=limit("retention.unreferenced_object_days"))
    expired = db.all_(conn, "SELECT * FROM objects WHERE state='pending_upload' AND intent_expires_at <= :n", n=now)
    for row in expired:
        _reject(conn, row, "intent_expired")
    stale = db.all_(conn, """SELECT * FROM objects o WHERE
               (o.state IN ('rejected','quarantined') AND COALESCE(o.rejected_at, o.created_at) <= :h)
            OR (o.state = 'deleted' AND o.deleted_at <= :h)
            OR (o.state = 'ready' AND o.purpose = 'asset_backup' AND o.verified_at <= :h AND NOT EXISTS (
                  SELECT 1 FROM entity_heads e WHERE e.kind='asset' AND e.workspace_id = o.workspace_id
                     AND e.data->>'object_id' = o.id::text))""", h=horizon)
    for row in stale:
        _delete_bytes(row["storage_key"])
        db.exec_(conn, "DELETE FROM objects WHERE id=:i", i=row["id"])
        from .domain import invalidate_derived
        invalidate_derived(conn, "object", row["id"])
    return {"expired": len(expired), "purged": len(stale)}
