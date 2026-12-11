"""PH03-W02-QA01 — independent QA regression set for Content Domain R-01/R-02 on the server (QA-only; reviewed candidate
a41b6efd60dc278c90b6a8420205af4d6aefaf68, PR #81). Real PostgreSQL under FORCE RLS as the application role, setup through
the real API (conftest), no mocks of persistence. Complements (does not replace) the author suite
tests/test_w02_revision_restore.py; nothing in the reviewed code is changed.

  QS-01  undo racing a concurrent user update on the same applied head: never both; the loser writes nothing
  QS-02  authorisation precedes every content outcome: a viewer with a STALE base sees forbidden, not stale_base
  QS-03  undo of a restore returns the pre-restore document; provenance chain restore -> undo is exact
  QS-04  no overwrite of a later user change: once a user edits after a restore/undo, both refuse and write nothing
  QS-05  cross-entity digest reuse: a (rev, sha256) of entity A never resolves for entity B
  QS-06  effective approval after restore: QA #83 characterised F-I01-03 (kept /stage may read "approved"); re-targeted
         by PH03-W02-I02 to the new rule: the restored head is demoted to "review" (never reads approved)
  QS-07  alembic 0007: 0001..0006 bytes pinned to Foundation c2572623; upgrade 0006 -> 0007 on a populated database;
         interrupted upgrade leaves 0006 intact and is recoverable; downgrade refused; an older build (scripts without
         0007) refuses the 0007 database
  QS-08  workspace deletion (the lifecycle purge job, unchanged by #81) succeeds with provenance rows present and
         removes them (FK cascade under the app.purge escape); needs the S3-compatible store (CI)"""
from __future__ import annotations

import concurrent.futures
import hashlib
import os
import pathlib
import shutil
import threading
import uuid

import pytest
from sqlalchemy import create_engine, text

from blueberry_server import revision
from blueberry_server.identity import authenticate
from blueberry_server.problems import ApiError
from blueberry_server.revision import RevisionRefused
from helpers import legacy_writer, new_id, op_create, op_update

SERVER_DIR = pathlib.Path(__file__).resolve().parents[1]
VERSIONS = SERVER_DIR / "migrations" / "versions"

# sha256 of the alembic version files at Foundation c2572623458c30697067e02d8f22e0acbda2e91a (git blob bytes)
FOUNDATION_VERSION_SHA256 = {
    "0001_foundation.py": "11b5d2a5eccaac379a001c97850fdb75fbed070db44f2688581f477a013fb314",
    "0002_identity.py": "24e648c502e4bec6abe1a76d5e564f5aa05b5ecf06bfcc037659c4ee5ce76547",
    "0003_domain_sync.py": "e425acf2c5ea9a35390cd2d7088e2e2f0a795b39577e8860d9dab47348000af0",
    "0004_objects_retention.py": "ea8d7b1e5cd85d4860e260614e2cf693b2e4eabf754e671a5d568465b0afb80a",
    "0005_job_scope_levels.py": "649e377120e4d9b7d15f6ef714ebcfc3f9f99f35367f345e5b1643d9525ee54c",
    "0006_qa_remediation.py": "77ac1304009f00d38d2adf82a5ce58e82540b3937a624995b029aca7d8e81d40",
}


def _actor(u):
    return authenticate(f"Bearer {u.access}")


def _push(api, u, ws, b, ops):
    r = api.push(u, ws, b, ops)
    assert r.status_code == 200, r.text
    return r.json()["results"]


def _create(api, u, ws, b, kind, data):
    with legacy_writer():   # PH03-W02-I02: fixture history of a pre-I02 writer (stage gate under test elsewhere)
        eid = new_id()
        res = _push(api, u, ws, b, [op_create(kind, eid, data)])[0]
        assert res["status"] == "accepted", res
        return eid, (res["acked_rev"], res["acked_sha256"])


def _update(api, u, ws, b, kind, eid, base, data):
    with legacy_writer():   # PH03-W02-I02: fixture history of a pre-I02 writer (stage gate under test elsewhere)
        res = _push(api, u, ws, b, [op_update(kind, eid, base[0], base[1], data)])[0]
        assert res["status"] == "accepted", res
        return res["acked_rev"], res["acked_sha256"]


def _counts(owner_engine):
    with owner_engine.begin() as c:
        return tuple(c.execute(text(f"SELECT count(*) FROM {t}")).scalar()
                     for t in ("entity_revisions", "revision_provenance", "events"))


def _head(owner_engine, kind, eid):
    with owner_engine.begin() as c:
        return c.execute(text("SELECT rev, sha256, data FROM entity_heads WHERE kind=:k AND id=:i"),
                         {"k": kind, "i": eid}).first()


def _setup(api):
    u = api.user()
    ws, (b,) = api.setup_workspace(u)
    return u, ws, b


# ------------------------------------------------------------------ QS-01
def test_qs01_undo_races_user_update(api, owner_engine):
    u, ws, b = _setup(api)
    a = _actor(u)
    cid, c1 = _create(api, u, ws, b, "content_item", {"title": "c", "stage": "draft", "tags": []})
    for round_ in range(4):
        bid, r1 = _create(api, u, ws, b, "brief", {"content_id": cid, "topic": f"before {round_}"})
        r2 = _update(api, u, ws, b, "brief", bid, r1, {"content_id": cid, "topic": f"agent {round_}"})
        barrier = threading.Barrier(2)

        def undo():
            barrier.wait()
            try:
                return ("undo", revision.undo_entity(a, "brief", bid, r2[0], r2[1], expect_prev=r1))
            except RevisionRefused as e:
                return ("undo", e.code)

        def user():
            barrier.wait()
            res = _push(api, u, ws, b, [op_update("brief", bid, r2[0], r2[1], {"content_id": cid, "topic": "user"})])[0]
            return ("user", res["status"])

        with concurrent.futures.ThreadPoolExecutor(2) as ex:
            out = dict(f.result() for f in [ex.submit(undo), ex.submit(user)])
        undo_won = isinstance(out["undo"], dict)
        user_won = out["user"] == "accepted"
        assert undo_won != user_won, out                                   # exactly one commits
        if not undo_won:
            assert out["undo"] == "target_changed_since_apply", out
        h = _head(owner_engine, "brief", bid)
        assert h[0] == 3
        assert h[2]["topic"] == (f"before {round_}" if undo_won else "user")
        with owner_engine.begin() as c:
            n = c.execute(text("SELECT count(*) FROM revision_provenance WHERE id=:i"), {"i": bid}).scalar()
        assert n == (1 if undo_won else 0)


# ------------------------------------------------------------------ QS-02
def test_qs02_forbidden_before_content_outcome(api, owner_engine):
    owner = api.user()
    ws, (b,) = api.setup_workspace(owner)
    cid, r1 = _create(api, owner, ws, b, "content_item", {"title": "t1", "stage": "draft", "tags": []})
    r2 = _update(api, owner, ws, b, "content_item", cid, r1, {"title": "t2", "stage": "draft", "tags": []})
    viewer = api.user()
    api.add_member(owner.tenant_id, viewer, "viewer", None)
    va = _actor(api.session(viewer, viewer.device_id))
    before = _counts(owner_engine)
    cases = [lambda: revision.restore_entity(va, "content_item", cid, 1, r1[1], 1, r1[1]),        # stale base
             lambda: revision.restore_entity(va, "content_item", cid, 2, r2[1], 2, r2[1]),        # would be no_change
             lambda: revision.undo_entity(va, "content_item", cid, 1, r1[1]),                     # moved target
             lambda: revision.undo_entity(va, "content_item", cid, 2, r2[1], expect_prev=(1, "0" * 64))]
    for f in cases:
        with pytest.raises(ApiError) as e:
            f()
        assert e.value.code == "forbidden"
    assert _counts(owner_engine) == before


# ------------------------------------------------------------------ QS-03
def test_qs03_undo_of_restore(api, owner_engine):
    u, ws, b = _setup(api)
    a = _actor(u)
    cid, r1 = _create(api, u, ws, b, "content_item", {"title": "v1", "stage": "draft", "tags": ["a"]})
    r2 = _update(api, u, ws, b, "content_item", cid, r1, {"title": "v2", "stage": "draft", "tags": ["b"]})
    rs = revision.restore_entity(a, "content_item", cid, 1, r1[1], 2, r2[1])
    assert rs["rev"] == 3 and rs["sha256"] == r1[1] and rs["kept_fields"] == []          # same digest, new identity
    un = revision.undo_entity(a, "content_item", cid, 3, rs["sha256"], expect_prev=r2)
    assert un["rev"] == 4 and un["sha256"] == r2[1]
    assert _head(owner_engine, "content_item", cid)[2] == {"title": "v2", "stage": "draft", "tags": ["b"]}
    p3 = revision.get_revision_exact(a, "content_item", cid, 3, rs["sha256"])["provenance"]
    p4 = revision.get_revision_exact(a, "content_item", cid, 4, un["sha256"])["provenance"]
    assert p3["action"] == "restore" and p3["source"] == {"rev": 1, "sha256": r1[1]} and p3["base"] == {"rev": 2, "sha256": r2[1]}
    assert p4["action"] == "undo" and p4["source"] == {"rev": 2, "sha256": r2[1]} and p4["base"] == {"rev": 3, "sha256": rs["sha256"]}
    # rev 1 and rev 3 share a digest; exact reads stay distinct by revision number
    assert revision.get_revision_exact(a, "content_item", cid, 1, r1[1])["provenance"] is None


# ------------------------------------------------------------------ QS-04
def test_qs04_later_user_change_never_overwritten(api, owner_engine):
    u, ws, b = _setup(api)
    a = _actor(u)
    cid, r1 = _create(api, u, ws, b, "content_item", {"title": "v1", "stage": "draft", "tags": []})
    r2 = _update(api, u, ws, b, "content_item", cid, r1, {"title": "v2", "stage": "draft", "tags": []})
    rs = revision.restore_entity(a, "content_item", cid, 1, r1[1], 2, r2[1])
    user = _update(api, u, ws, b, "content_item", cid, (rs["rev"], rs["sha256"]), {"title": "v1", "stage": "draft", "tags": ["user"]})
    before = _counts(owner_engine)
    with pytest.raises(RevisionRefused) as e:
        revision.undo_entity(a, "content_item", cid, rs["rev"], rs["sha256"])
    assert e.value.code == "target_changed_since_apply" and e.value.current["rev"] == user[0]
    with pytest.raises(RevisionRefused) as e:
        revision.restore_entity(a, "content_item", cid, 2, r2[1], rs["rev"], rs["sha256"])
    assert e.value.code == "stale_base" and e.value.current["sha256"] == user[1]
    assert _counts(owner_engine) == before
    assert _head(owner_engine, "content_item", cid)[2]["tags"] == ["user"]


# ------------------------------------------------------------------ QS-05
def test_qs05_cross_entity_digest_never_resolves(api, owner_engine):
    u, ws, b = _setup(api)
    a = _actor(u)
    same = {"title": "same", "stage": "draft", "tags": []}
    ida, ra = _create(api, u, ws, b, "content_item", same)
    idb, rb = _create(api, u, ws, b, "content_item", {"title": "other", "stage": "draft", "tags": []})
    rb2 = _update(api, u, ws, b, "content_item", idb, rb, {"title": "other 2", "stage": "draft", "tags": []})
    ra2 = _update(api, u, ws, b, "content_item", ida, ra, {"title": "a2", "stage": "draft", "tags": []})
    before = _counts(owner_engine)
    # B's rev 1 digest exists for A? no: A's rev 1 digest used against B
    assert revision.revision_state(a, "content_item", idb, 1, ra[1]) == "unavailable"
    with pytest.raises(RevisionRefused) as e:
        revision.restore_entity(a, "content_item", idb, 1, ra[1], rb2[0], rb2[1])
    assert e.value.code == "unavailable"
    with pytest.raises(RevisionRefused) as e:                    # base of another entity
        revision.restore_entity(a, "content_item", idb, 1, rb[1], ra2[0], ra2[1])
    assert e.value.code == "stale_base"
    assert _counts(owner_engine) == before


# ------------------------------------------------------------------ QS-06
def test_qs06_effective_approval_after_restore_characterisation(api, owner_engine):
    """F-I01-03: restore keeps /stage from the head. An item whose head reads stage=approved keeps reading "approved"
    after a restore of different content. The server baseline has no stage gate/approval binding (I02 D-01..D-03), so
    nothing may treat the stored stage as an approval of the restored content. Characterisation, not a pass condition
    of the product feature."""
    u, ws, b = _setup(api)
    a = _actor(u)
    cid, r1 = _create(api, u, ws, b, "content_item", {"title": "draft cut", "stage": "draft", "tags": []})
    r2 = _update(api, u, ws, b, "content_item", cid, r1, {"title": "approved cut", "stage": "approved", "tags": []})
    rs = revision.restore_entity(a, "content_item", cid, 1, r1[1], 2, r2[1])
    assert rs["kept_fields"] == ["/stage"]
    h = _head(owner_engine, "content_item", cid)
    # PH03-W02-I02 D-02/D-03 intentionally supersede the QA #83 characterisation ("approved" kept): restored content of
    # an approved head is demoted to "review" in the same revision (QA F-02 resolved; see the W02-I02 HANDOFF)
    assert h[2] == {"title": "draft cut", "stage": "review", "tags": []}
    assert h[1] not in (r1[1], r2[1])                                  # a digest no approval was ever bound to


# ------------------------------------------------------------------ QS-07 alembic 0007 compatibility
def _admin_url():
    return os.environ.get("BB_TEST_PG_ADMIN_URL") or "postgresql+psycopg://postgres:postgres@127.0.0.1:5432/postgres"


def _fresh_db(name):
    adm = create_engine(_admin_url(), isolation_level="AUTOCOMMIT", future=True)
    with adm.connect() as c:
        c.execute(text(f'DROP DATABASE IF EXISTS "{name}" WITH (FORCE)'))
        c.execute(text(f'CREATE DATABASE "{name}" OWNER blueberry_owner'))
    adm.dispose()
    own = create_engine(_admin_url().rsplit("/", 1)[0] + f"/{name}", isolation_level="AUTOCOMMIT", future=True)
    with own.connect() as c:
        c.execute(text("ALTER SCHEMA public OWNER TO blueberry_owner"))
    own.dispose()
    return os.environ["BLUEBERRY_MIGRATION_DATABASE_URL"].rsplit("/", 1)[0] + f"/{name}"


def _cfg(url, script_location):
    from alembic.config import Config
    cfg = Config(str(SERVER_DIR / "alembic.ini"))
    cfg.set_main_option("script_location", str(script_location))
    cfg.attributes["url"] = url
    return cfg


def _version(url):
    eng = create_engine(url, future=True)
    with eng.begin() as c:
        v = c.execute(text("SELECT version_num FROM alembic_version")).scalar()
        t = c.execute(text("SELECT to_regclass('public.revision_provenance') IS NOT NULL")).scalar()
    eng.dispose()
    return v, t


def test_qs07_previous_migration_bytes_unchanged():
    for name, want in FOUNDATION_VERSION_SHA256.items():
        assert hashlib.sha256((VERSIONS / name).read_bytes()).hexdigest() == want, name
    heads = sorted(p.name for p in VERSIONS.glob("0*.py"))
    assert heads == sorted(FOUNDATION_VERSION_SHA256) + ["0007_revision_provenance.py"]


def test_qs07_upgrade_interruption_recovery_and_older_build_refusal(database, tmp_path, monkeypatch):
    from alembic import command, op as alembic_op
    from alembic.util.exc import CommandError
    name = "bb_qa_w02_mig_" + uuid.uuid4().hex[:8]
    url = _fresh_db(name)
    cfg = _cfg(url, SERVER_DIR / "migrations")
    try:
        command.upgrade(cfg, "0006")
        assert _version(url) == ("0006", False)
        # populate at 0006: a revisioned entity row survives the upgrade unchanged
        eng = create_engine(url, future=True)
        with eng.begin() as c:
            before = c.execute(text("SELECT (SELECT count(*) FROM entity_revisions), (SELECT count(*) FROM entity_heads)")).first()
        eng.dispose()
        # interruption: the 0007 step fails after its DDL statement (before GRANT); transaction_per_migration rolls back
        real_execute = alembic_op.execute
        calls = {"n": 0}

        def failing_execute(sql, *a, **k):
            calls["n"] += 1
            if calls["n"] == 2:
                raise RuntimeError("QA injected interruption inside 0007")
            return real_execute(sql, *a, **k)

        # PH04-AB-INT02 (IP-5): 0006 also leads to the Agent line (ag01..ag06) and the merge mg01, so the injected
        # interruption targets the 0007 step alone (upgrade to "0007"), then the merged head is reached separately
        monkeypatch.setattr(alembic_op, "execute", failing_execute)
        with pytest.raises(RuntimeError):
            command.upgrade(cfg, "0007")
        monkeypatch.setattr(alembic_op, "execute", real_execute)
        assert calls["n"] == 2
        assert _version(url) == ("0006", False)                     # nothing of 0007 committed
        # recovery: the next upgrade completes
        command.upgrade(cfg, "0007")
        assert _version(url) == ("0007", True)
        command.upgrade(cfg, "head")
        assert _version(url) == ("mg01", True)
        eng = create_engine(url, future=True)
        with eng.begin() as c:
            after = c.execute(text("SELECT (SELECT count(*) FROM entity_revisions), (SELECT count(*) FROM entity_heads)")).first()
            assert tuple(after) == tuple(before)
            assert c.execute(text("SELECT relrowsecurity AND relforcerowsecurity FROM pg_class WHERE relname='revision_provenance'")).scalar()
        eng.dispose()
        # idempotent re-run at head
        command.upgrade(cfg, "head")
        assert _version(url) == ("mg01", True)
        # forward-only: downgrade refused, nothing changed
        for target in ("0007", "ag06", "0006"):
            with pytest.raises(NotImplementedError):
                command.downgrade(cfg, target)
            assert _version(url) == ("mg01", True)
        # older build: migration scripts without 0007 (and so without the merge) refuse the database (no silent "repair")
        old = tmp_path / "migrations_0006"
        shutil.copytree(SERVER_DIR / "migrations", old, ignore=shutil.ignore_patterns("0007_*", "mg01_*", "__pycache__"))
        with pytest.raises(CommandError):
            command.upgrade(_cfg(url, old), "head")
        assert _version(url) == ("mg01", True)
    finally:
        adm = create_engine(_admin_url(), isolation_level="AUTOCOMMIT", future=True)
        with adm.connect() as c:
            c.execute(text(f'DROP DATABASE IF EXISTS "{name}" WITH (FORCE)'))
        adm.dispose()


# ------------------------------------------------------------------ QS-08
def test_qs08_workspace_deletion_with_provenance(api, http, owner_engine, s3):
    from blueberry_server import jobs
    u, ws, b = _setup(api)
    a = _actor(u)
    cid, r1 = _create(api, u, ws, b, "content_item", {"title": "w1", "stage": "draft", "tags": []})
    r2 = _update(api, u, ws, b, "content_item", cid, r1, {"title": "w2", "stage": "draft", "tags": []})
    rs = revision.restore_entity(a, "content_item", cid, 1, r1[1], 2, r2[1])
    revision.undo_entity(a, "content_item", cid, rs["rev"], rs["sha256"], expect_prev=r2)
    with owner_engine.begin() as c:
        assert c.execute(text("SELECT count(*) FROM revision_provenance WHERE workspace_id=:w"), {"w": ws}).scalar() == 2
    jid = http.delete(f"/workspaces/{ws}", headers=u.hk()).json()["id"]
    jobs.run_until_idle(10)
    with owner_engine.begin() as c:
        assert c.execute(text("SELECT state FROM jobs WHERE id=:i"), {"i": str(jid)}).scalar() == "succeeded"
        assert c.execute(text("SELECT count(*) FROM revision_provenance WHERE workspace_id=:w"), {"w": ws}).scalar() == 0
        assert c.execute(text("SELECT count(*) FROM entity_revisions WHERE workspace_id=:w"), {"w": ws}).scalar() == 0
