"""F4: consent-bound private uploads against a real S3-compatible store over TLS — signed single PUT, checksum and
size enforcement (by the store and again at finalize), type verification, scope isolation, cancellation, expiry,
short-lived downloads and cleanup."""
import base64
import hashlib
import os

import httpx
import pytest
from sqlalchemy import text

from blueberry_server import db, jobs, objects
from blueberry_server.problems import utcnow
from helpers import NOW, assert_problem, assert_schema, new_id

pytestmark = pytest.mark.usefixtures("s3")
CA = os.environ.get("BLUEBERRY_S3_CA_BUNDLE") or True
PDF = b"%PDF-1.7\n" + os.urandom(2048)


def _intent(api, http, u, ws, b, body=PDF, mime="application/pdf", purpose="attachment", consent_sha=None, **extra):
    sha = hashlib.sha256(body).hexdigest()
    req = {"scope": {"workspace_id": ws, "brand_id": b}, "purpose": purpose, "display_name": "brief.pdf", "mime": mime,
           "size": len(body), "sha256": sha,
           "consent": {"consent_id": new_id(), "granted_at": NOW, "purpose": purpose, "asset_sha256": consent_sha or sha}}
    req.update(extra)
    return http.post("/objects/upload-intents", json=req, headers=u.hk()), sha


def _put(intent, body):
    up = intent["upload"]
    return httpx.put(up["url"], content=body, headers=up["headers"], verify=CA)


def _world(api):
    u = api.user()
    ws, (b1, b2) = api.setup_workspace(u, brands=2)
    return u, ws, b1, b2


def test_upload_finalize_download(api, http):
    u, ws, b, _ = _world(api)
    r, sha = _intent(api, http, u, ws, b)
    it = assert_schema("createUploadIntent", r, 201)
    assert it["object"]["state"] == "pending_upload" and it["upload"]["url"].startswith("https://")
    assert "X-Amz-Credential" in it["upload"]["url"] and "secret" not in it["upload"]["url"]
    assert it["upload"]["headers"]["x-amz-checksum-sha256"] == base64.b64encode(bytes.fromhex(sha)).decode()
    oid = it["object"]["id"]
    # completing before the bytes exist is not ready (retryable), never a silent success
    assert_problem(http.post(f"/objects/{oid}/complete", json={"sha256": sha, "size": len(PDF)}, headers=u.hk()),
                   "object_not_ready", 409)
    assert _put(it, PDF).status_code == 200
    done = http.post(f"/objects/{oid}/complete", json={"sha256": sha, "size": len(PDF)}, headers=u.hk())
    assert assert_schema("completeUpload", done, 200)["state"] == "ready"
    assert assert_schema("getObject", http.get(f"/objects/{oid}", headers=u.h))["state"] == "ready"
    dl = assert_schema("createDownloadIntent", http.post(f"/objects/{oid}/download-intents", headers=u.h), 201)
    got = httpx.get(dl["download"]["url"], verify=CA)
    assert got.status_code == 200 and hashlib.sha256(got.content).hexdigest() == dl["sha256"] == sha


def test_store_rejects_tampered_bytes(api, http):
    u, ws, b, _ = _world(api)
    r, sha = _intent(api, http, u, ws, b)
    it = r.json()
    tampered = b"%PDF-1.7\n" + os.urandom(2048)
    assert _put(it, tampered).status_code in (400, 403)            # signed checksum/length enforced by the store
    assert _put(it, PDF + b"x").status_code in (400, 403)


def test_finalize_verifies_digest_and_type(api, http, s3):
    u, ws, b, _ = _world(api)
    # declared digest differs from the intent
    r, sha = _intent(api, http, u, ws, b)
    oid = r.json()["object"]["id"]
    assert_problem(http.post(f"/objects/{oid}/complete", json={"sha256": "0" * 64, "size": len(PDF)}, headers=u.hk()),
                   "checksum_mismatch", 422)
    # bytes replaced out of band behind the signed URL -> rejected at finalize, bytes removed
    with db.scoped(u.account_id) as conn:
        key = db.one(conn, "SELECT storage_key FROM objects WHERE id=:i", i=oid)["storage_key"]
    from blueberry_server.config import settings
    s3.s3().put_object(Bucket=settings().s3_bucket, Key=key, Body=b"%PDF-" + os.urandom(len(PDF) - 5))
    assert_problem(http.post(f"/objects/{oid}/complete", json={"sha256": sha, "size": len(PDF)}, headers=u.hk()),
                   "checksum_mismatch", 422)
    assert http.get(f"/objects/{oid}", headers=u.h).json()["state"] == "rejected"
    # declared type does not match the content -> quarantined, not downloadable
    png_lie = b"not really a png" * 10
    r, sha = _intent(api, http, u, ws, b, body=png_lie, mime="image/png")
    it = r.json()
    assert _put(it, png_lie).status_code == 200
    done = http.post(f"/objects/{it['object']['id']}/complete", json={"sha256": sha, "size": len(png_lie)}, headers=u.hk())
    assert done.json()["state"] == "quarantined"
    assert_problem(http.post(f"/objects/{it['object']['id']}/download-intents", headers=u.h), "object_not_ready", 409)


def test_consent_rules(api, http):
    u, ws, b, _ = _world(api)
    req_no_consent = {"scope": {"workspace_id": ws, "brand_id": b}, "purpose": "attachment", "display_name": "a.pdf",
                      "mime": "application/pdf", "size": 10, "sha256": "a" * 64}
    assert_problem(http.post("/objects/upload-intents", json=req_no_consent, headers=u.hk()), "consent_required", 422)
    r, _ = _intent(api, http, u, ws, b, consent_sha="b" * 64)
    assert_problem(r, "consent_required", 422)
    # a consent is single-use: a second object with the same consent needs new consent
    body = PDF
    sha = hashlib.sha256(body).hexdigest()
    consent = {"consent_id": new_id(), "granted_at": NOW, "purpose": "attachment", "asset_sha256": sha}
    req = {"scope": {"workspace_id": ws, "brand_id": b}, "purpose": "attachment", "display_name": "a.pdf",
           "mime": "application/pdf", "size": len(body), "sha256": sha, "consent": consent}
    assert http.post("/objects/upload-intents", json=req, headers=u.hk()).status_code == 201
    assert_problem(http.post("/objects/upload-intents", json=req, headers=u.hk()), "consent_required", 422)
    # purpose rules
    r, _ = _intent(api, http, u, ws, b, purpose="artifact")
    assert_problem(r, "validation_failed", 422)
    r, _ = _intent(api, http, u, ws, b, mime="application/x-msdownload")
    assert_problem(r, "unsupported_media_type", 415)


def test_scope_isolation(api, http):
    u, ws, b1, b2 = _world(api)
    other = api.user()
    ed = api.user()
    api.add_member(u.tenant_id, ed, "editor", [b1])
    r, sha = _intent(api, http, u, ws, b2)
    oid = r.json()["object"]["id"]
    for who in (other, ed):
        assert_problem(http.get(f"/objects/{oid}", headers=who.h), "not_found", 404)
        assert_problem(http.post(f"/objects/{oid}/download-intents", headers=who.h), "not_found", 404)
        assert_problem(http.delete(f"/objects/{oid}", headers=who.hk()), "not_found", 404)
    r, _ = _intent(api, http, other, ws, b1)
    assert_problem(r, "not_found", 404)
    r, _ = _intent(api, http, ed, ws, b2)
    assert_problem(r, "not_found", 404)
    # anonymous bucket listing is not possible
    from blueberry_server.config import settings
    assert httpx.get(f"{settings().s3_public_origin}/{settings().s3_bucket}", verify=CA).status_code in (401, 403)


def test_cancel_and_expiry_cleanup(api, http, owner_engine, s3):
    u, ws, b, _ = _world(api)
    r, sha = _intent(api, http, u, ws, b)
    it = r.json()
    _put(it, PDF)
    oid = it["object"]["id"]
    assert http.delete(f"/objects/{oid}", headers=u.hk()).status_code == 204
    assert_problem(http.get(f"/objects/{oid}", headers=u.h), "not_found", 404)
    assert objects._head(f"t/{u.tenant_id}/w/{ws}/b/{b}/o/{oid}") is None
    r, sha = _intent(api, http, u, ws, b)
    oid2 = r.json()["object"]["id"]
    with owner_engine.begin() as c:
        c.execute(text("UPDATE objects SET intent_expires_at = now() - interval '1 minute' WHERE id=:i"), {"i": oid2})
    assert_problem(http.post(f"/objects/{oid2}/complete", json={"sha256": sha, "size": len(PDF)}, headers=u.hk()),
                   "intent_expired", 410)
    assert http.get(f"/objects/{oid2}", headers=u.h).json()["state"] == "rejected"
    with owner_engine.begin() as c:
        c.execute(text("UPDATE objects SET rejected_at = now() - interval '8 days', deleted_at = now() - interval '8 days'"))
    with db.scoped(u.account_id) as conn:
        stats = objects.cleanup_account(conn, utcnow())
    assert stats["purged"] == 2
    with owner_engine.begin() as c:
        assert c.execute(text("SELECT count(*) FROM objects")).scalar() == 0


def test_large_object_verified_by_job(api, http, monkeypatch):
    monkeypatch.setattr(objects, "INLINE_VERIFY_MAX_BYTES", 1024)
    u, ws, b, _ = _world(api)
    r, sha = _intent(api, http, u, ws, b)
    it = r.json()
    _put(it, PDF)
    oid = it["object"]["id"]
    done = http.post(f"/objects/{oid}/complete", json={"sha256": sha, "size": len(PDF)}, headers=u.hk())
    assert done.json()["state"] == "verifying"
    listed = http.get("/jobs", params={"workspace_id": ws}, headers=u.h).json()["items"]
    assert [j["kind"] for j in listed] == ["object.verify"] and listed[0]["scope"]["brand_id"] == b
    jobs.load_handlers()
    assert jobs.run_until_idle() == 1
    assert http.get(f"/objects/{oid}", headers=u.h).json()["state"] == "ready"
    j = http.get(f"/jobs/{listed[0]['id']}", headers=u.h).json()
    assert j["state"] == "succeeded" and j["result_ref"]["id"] == oid
