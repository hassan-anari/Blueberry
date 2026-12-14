"""Typed artifacts with immutable revisions (agent.v1.json Artifact; AGENT_OUTPUT_CONTRACT.md).

* Owner-only and brand-scoped; produced only by the `artifact.create` tool from validated typed data.
* A revision is immutable. A file is produced by a deterministic exporter, written to private storage under an
  attempt-unique key inside the brand prefix (t/<tenant>/w/<ws>/b/<brand>/...), and published only by the fenced
  database commit that records it (the Agent-side application of QA-F1's rule: external effects are per attempt and
  only the fenced commit publishes them). Bytes of an attempt that lost its lease are unreferenced and fall under the
  workspace/account prefix purge.
* Download: short-lived intent for one exact revision; size and SHA-256 come from the revision row and are re-checked
  against the stored object; tombstoned artifacts answer 410 and their bytes are removed."""
from __future__ import annotations

import datetime as dt
import hashlib

from .. import db, objects
from ..config import limit, settings
from ..problems import ApiError, ts, utcnow
from . import exporters
from .core import new_id, owned, scope_json, tx

SCHEMAS = {"content_plan": "blueberry.artifact.content_plan.v1", "script": "blueberry.artifact.script.v1",
           "shot_list": "blueberry.artifact.shot_list.v1", "calendar_proposal": "blueberry.artifact.calendar_proposal.v1",
           "generated_file": "blueberry.artifact.generated_file.v1"}
SUPPORTED_KINDS = tuple(SCHEMAS)        # location_assessment (vision eval) and analytics_summary (Phase 08) excluded


def artifact_json(a, r) -> dict:
    file = None
    if r["object_id"] is not None and r["status"] != "deleted":
        file = {"object_id": str(r["object_id"]), "display_name": r["display_name"], "mime": r["mime"],
                "size": int(r["size"]), "sha256": r["file_sha256"]}
    return {"id": str(a["id"]), "scope": scope_json(a), "revision": int(r["revision"]), "kind": r["kind"],
            "schema": r["schema"], "status": "deleted" if a["deleted_at"] else r["status"],
            "source": {"conversation_id": str(a["conversation_id"]) if a["conversation_id"] else None,
                       "run_id": str(a["run_id"]) if a["run_id"] else None, "inputs": r["inputs"] or []},
            "generator": {"name": r["generator_name"], "version": r["generator_version"]},
            "file": file, "data": r["data"] if not a["deleted_at"] else None, "created_at": ts(r["created_at"])}


def create(conn, run, *, kind: str, title: str, data: dict, fmt: str | None, inputs: list[dict], token: str) -> dict:
    """Inside the tool's fenced transaction: export (deterministic), store bytes (attempt-unique key), record."""
    from ..contract import sha256_of
    aid, now = new_id(), utcnow()
    obj_id = file_sha = mime = size = name = None
    if fmt:
        body = exporters.export(kind, title, data, fmt)
        mime, ext = exporters.FORMATS[fmt]
        obj_id = new_id()
        file_sha = hashlib.sha256(body).hexdigest()
        size = len(body)
        name = _safe_name(title, ext)
        key = objects._key(run["tenant_id"], run["workspace_id"], run["brand_id"], obj_id)   # unique per attempt
        objects.s3().put_object(Bucket=settings().s3_bucket, Key=key, Body=body, ContentType=mime)
        db.exec_(conn, """INSERT INTO objects (id, account_id, tenant_id, workspace_id, brand_id, purpose, state,
                              display_name, mime, size, sha256, source, storage_key, created_at, verified_at)
                          VALUES (:i, :a, :t, :w, :b, 'artifact', 'ready', :n, :m, :s, :h, NULL, :k, :c, :c)""",
                 i=obj_id, a=run["account_id"], t=run["tenant_id"], w=run["workspace_id"], b=run["brand_id"], n=name,
                 m=mime, s=size, h=file_sha, k=key, c=now)
    a = db.one(conn, """INSERT INTO agent_artifacts (id, conversation_id, run_id, created_at, updated_at, account_id,
                            tenant_id, workspace_id, brand_id) VALUES (:i, :c, :r, :n, :n, :a, :t, :w, :b) RETURNING *""",
               i=aid, c=run["conversation_id"], r=run["id"], n=now, a=run["account_id"], t=run["tenant_id"],
               w=run["workspace_id"], b=run["brand_id"])
    r = db.one(conn, """INSERT INTO agent_artifact_revisions (artifact_id, revision, kind, schema, status, data, data_sha256,
                            inputs, generator_name, generator_version, object_id, display_name, mime, size, file_sha256,
                            summary, created_at, account_id, tenant_id, workspace_id, brand_id)
                        VALUES (:i, 1, :k, :sc, 'ready', CAST(:d AS jsonb), :ds, CAST(:inp AS jsonb), :gn, :gv, :o, :dn,
                                :m, :sz, :fs, :su, :n, :a, :t, :w, :b) RETURNING *""",
               i=aid, k=kind, sc=SCHEMAS[kind], d=__import__("json").dumps(data, ensure_ascii=False),
               ds=sha256_of(data), inp=__import__("json").dumps(inputs), gn=exporters.GENERATOR[0],
               gv=exporters.GENERATOR[1], o=obj_id, dn=name, m=mime, sz=size, fs=file_sha, su=title[:2000], n=now,
               a=run["account_id"], t=run["tenant_id"], w=run["workspace_id"], b=run["brand_id"])
    return artifact_json(a, r)


def _safe_name(title: str, ext: str) -> str:
    bad = '\\/:*?"<>|'
    base = "".join("_" if (c in bad or ord(c) < 32) else c for c in title).strip(" .")[:80] or "artifact"
    if base.split(".")[0].upper() in ("CON", "PRN", "AUX", "NUL") or base.upper()[:3] in ("COM", "LPT"):
        base = "_" + base
    return f"{base}.{ext}"


def _load(conn, actor, aid: str):
    a = db.one(conn, "SELECT * FROM agent_artifacts WHERE id=:i", i=aid)
    owned(actor, a, "read", kind="conversation")
    return a


def get(actor, aid: str, revision: int | None) -> dict:
    with tx(actor.account_id) as conn:
        a = _load(conn, actor, aid)
        if a["deleted_at"] is not None:
            raise ApiError("entity_deleted")
        rev = revision or int(a["current_revision"])
        r = db.one(conn, "SELECT * FROM agent_artifact_revisions WHERE artifact_id=:i AND revision=:r", i=aid, r=rev)
        if r is None:
            raise ApiError("not_found")
        return artifact_json(a, r)


def download_intent(actor, aid: str, revision: int) -> dict:
    with tx(actor.account_id) as conn:
        a = _load(conn, actor, aid)
        if a["deleted_at"] is not None:
            raise ApiError("entity_deleted")
        r = db.one(conn, "SELECT * FROM agent_artifact_revisions WHERE artifact_id=:i AND revision=:r", i=aid, r=revision)
        if r is None:
            raise ApiError("not_found")
        if r["status"] == "building":
            raise ApiError("object_not_ready", retry_after_s=2)
        if r["object_id"] is None or r["status"] != "ready":
            raise ApiError("revision_conflict", "this artifact revision has no file")
        o = db.one(conn, "SELECT * FROM objects WHERE id=:i", i=r["object_id"])
        if o is None or o["state"] != "ready" or o["sha256"] != r["file_sha256"] or int(o["size"]) != int(r["size"]):
            raise ApiError("entity_deleted")
    head = objects._head(o["storage_key"])
    if head is None or int(head.get("ContentLength", -1)) != int(r["size"]):
        raise ApiError("entity_deleted")
    ttl = limit("objects.download_url_ttl_s")
    url = objects.s3_public().generate_presigned_url(
        "get_object", Params={"Bucket": settings().s3_bucket, "Key": o["storage_key"], "ResponseContentType": r["mime"],
                              "ResponseContentDisposition": "attachment"}, ExpiresIn=ttl)
    return {"object_id": str(o["id"]), "sha256": r["file_sha256"], "size": int(r["size"]), "mime": r["mime"],
            "display_name": r["display_name"],
            "download": {"method": "GET", "url": url, "headers": {},
                         "expires_at": ts(utcnow() + dt.timedelta(seconds=ttl))}}


def on_conversation_deleted(conn, conv) -> None:
    """Artifacts produced in a deleted conversation are tombstoned and their bytes removed (no new intents)."""
    for a in db.all_(conn, "SELECT * FROM agent_artifacts WHERE conversation_id=:c AND deleted_at IS NULL", c=conv["id"]):
        tombstone(conn, a)


def tombstone(conn, a) -> None:
    now = utcnow()
    for r in db.all_(conn, "SELECT * FROM agent_artifact_revisions WHERE artifact_id=:i", i=a["id"]):
        if r["object_id"] is not None:
            o = db.one(conn, "SELECT storage_key FROM objects WHERE id=:i", i=r["object_id"])
            if o is not None:
                objects._delete_bytes(o["storage_key"])
                db.exec_(conn, "UPDATE objects SET state='deleted', deleted_at=:n WHERE id=:i", n=now, i=r["object_id"])
        db.exec_(conn, "UPDATE agent_artifact_revisions SET status='deleted', data=NULL WHERE artifact_id=:i AND "
                       "revision=:r", i=a["id"], r=r["revision"])
    db.exec_(conn, "UPDATE agent_artifacts SET deleted_at=:n, updated_at=:n WHERE id=:i", n=now, i=a["id"])
    from ..domain import invalidate_derived
    invalidate_derived(conn, "artifact", a["id"])
