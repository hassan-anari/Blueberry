"""Chat attachments (SPEC §6/§7, AGENT_CHAT_UX "Rich rendering", BB-AGT-006).

An attachment is a private object of purpose `attachment` that the sender uploaded with an explicit consent bound to
the exact SHA-256 and purpose (Phase 03 upload foundation, OV-06). Attaching it to a message re-checks, inside the
sending transaction: same brand scope, same owner (consent is the uploader's own), `ready` state, consent digest ==
object digest, consent purpose == `attachment`, size and the supported-format policy below. The message stores the
object id, digest and consent id, so the reference survives restart and reconnect, and a later object deletion is
visible (file_ref status `deleted`), never silently replaced.

Supported-format policy (bounded, server-side; parser decisions still open are listed in ATTACHMENTS.md):
  * `analyze_inline`: image/png, image/jpeg (vision models only), text/plain, text/markdown, application/json
    (UTF-8, size-bounded, passed to the model as untrusted data);
  * `reference_only`: application/pdf, other image/*, audio/*, video/* — stored and shown as file/image references,
    never parsed or sent to a provider in Phase 04 (no PDF/DOCX parser selected, no media upload to providers);
  * anything else is refused (`unsupported_media_type`)."""
from __future__ import annotations

from .. import db
from ..config import limit
from ..problems import ApiError

ANALYZE_INLINE = {"image/png": "image", "image/jpeg": "image", "text/plain": "text", "text/markdown": "text",
                  "application/json": "text"}
REFERENCE_PREFIXES = ("application/pdf", "image/", "audio/", "video/")
TEXT_INLINE_MAX_BYTES = 256 * 1024
IMAGE_INLINE_MAX_BYTES = 5 * 1024 * 1024


def policy(mime: str) -> str | None:
    if mime in ANALYZE_INLINE:
        return "analyze_inline"
    if any(mime.startswith(p) for p in REFERENCE_PREFIXES):
        return "reference_only"
    return None


def advertised_mimes() -> list[str]:
    return sorted(ANALYZE_INLINE) + ["application/pdf"]


def resolve(conn, actor, conv, object_ids: list[str]) -> list[dict]:
    if len(object_ids) > limit("agent.attachments_per_message"):
        raise ApiError("validation_failed", errors_=[{"pointer": "/attachments", "code": "max_items"}])
    out = []
    for i, oid in enumerate(object_ids):
        ptr = f"/attachments/{i}"
        row = db.one(conn, """SELECT o.*, c.consent_id AS c_id, c.asset_sha256 AS c_sha, c.purpose AS c_purpose,
                                     c.account_id AS c_account
                                FROM objects o LEFT JOIN upload_consents c ON c.object_id = o.id WHERE o.id=:i""", i=oid)
        # Out of scope, other brand or other owner: indistinguishable from absent (no existence oracle).
        if row is None or str(row["brand_id"]) != str(conv["brand_id"]) or \
                str(row["workspace_id"]) != str(conv["workspace_id"]) or str(row["account_id"]) != actor.account_id:
            raise ApiError("not_found")
        if row["purpose"] != "attachment" or row["c_id"] is None or row["c_sha"] != row["sha256"] or \
                row["c_purpose"] != "attachment" or str(row["c_account"]) != actor.account_id:
            raise ApiError("consent_required", errors_=[{"pointer": ptr, "code": "consent_not_bound"}])
        if row["state"] in ("pending_upload", "verifying"):
            raise ApiError("object_not_ready", errors_=[{"pointer": ptr, "code": row["state"]}])
        if row["state"] != "ready":
            raise ApiError("validation_failed", errors_=[{"pointer": ptr, "code": "object_" + row["state"]}])
        if int(row["size"]) > limit("objects.attachment_max_bytes"):
            raise ApiError("payload_too_large")
        if policy(row["mime"]) is None:
            raise ApiError("unsupported_media_type")
        out.append(row)
    if len({str(r["id"]) for r in out}) != len(out):
        raise ApiError("validation_failed", errors_=[{"pointer": "/attachments", "code": "unique_items"}])
    return out


def attach(conn, conv, message_id, rows: list[dict]) -> None:
    for pos, r in enumerate(rows):
        db.exec_(conn, """INSERT INTO agent_message_attachments (message_id, conversation_id, position, object_id,
                              object_sha256, consent_id, account_id, tenant_id, workspace_id, brand_id)
                          VALUES (:m, :c, :p, :o, :s, :ci, :a, :t, :w, :b)""",
                 m=message_id, c=conv["id"], p=pos, o=r["id"], s=r["sha256"], ci=r["c_id"], a=conv["account_id"],
                 t=conv["tenant_id"], w=conv["workspace_id"], b=conv["brand_id"])


def for_message(conn, message_id) -> list[dict]:
    """Attachment references of a message with their current object state (deleted objects stay visible as such)."""
    return db.all_(conn, """SELECT a.position, a.object_id, a.object_sha256, a.consent_id, o.state, o.mime, o.size,
                                   o.display_name, o.storage_key, o.sha256 AS current_sha
                              FROM agent_message_attachments a LEFT JOIN objects o ON o.id = a.object_id
                             WHERE a.message_id=:m ORDER BY a.position""", m=message_id)
