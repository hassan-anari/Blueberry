"""F1: migrations, role posture, RLS coverage, capabilities and contract wiring."""
from sqlalchemy import text

from helpers import assert_problem, assert_schema

SCOPED = ["tenants", "memberships", "idempotency_records", "workspace_links", "brands", "entity_heads",
          "entity_revisions", "purge_markers", "derived_index", "stream_heads", "events", "jobs", "objects",
          "upload_consents", "deletion_requests", "revision_provenance"]   # PH03-W02-I01: 0007 provenance is RLS-scoped too


def test_migrated_to_head(owner_engine):
    with owner_engine.begin() as c:
        assert c.execute(text("SELECT version_num FROM alembic_version")).scalar() == "0007"   # PH03-W02-I01: 0007_revision_provenance (forward-only)


def test_app_role_cannot_bypass_rls(owner_engine):
    with owner_engine.begin() as c:
        row = c.execute(text("SELECT rolsuper, rolbypassrls FROM pg_roles WHERE rolname='blueberry_app'")).first()
        assert row == (False, False)
        rls = dict(c.execute(text("""SELECT relname, relrowsecurity AND (relforcerowsecurity OR relname='memberships')
                                    FROM pg_class WHERE relname = ANY(:t)"""), {"t": SCOPED}).all())
    assert set(rls) == set(SCOPED)
    assert all(rls.values()), rls


def test_app_role_sees_nothing_without_actor(database):
    from blueberry_server import db
    with db.system() as conn:
        for t in SCOPED:
            assert db.one(conn, f"SELECT count(*) AS n FROM {t}")["n"] == 0


def test_capabilities(http):
    r = http.get("/capabilities")
    assert r.status_code == 200
    body = assert_schema("getCapabilities", r)
    assert body["registration"] == "invite_only"
    assert body["features"]["agent"] == "not_implemented"
    assert body["limits"]["auth.access_ttl_s"] == 900
    assert body["limits"]["retention.account_deletion_grace_days"] == 14
    assert all(o.startswith("https://") for o in body["storage_origins"])


def test_unknown_route_is_problem(http):
    assert_problem(http.get("/nope"), "not_found", 404)


def test_future_operation_is_unavailable_not_fabricated(api, http):
    u = api.user()
    assert_problem(http.get("/conversations", headers=u.h), "capability_unavailable", 503)
    assert_problem(http.post("/conversations", headers=u.h, json={}), "capability_unavailable", 503)
    assert_problem(http.get("/agent/capabilities"), "unauthenticated", 401)
