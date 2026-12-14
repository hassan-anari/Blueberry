"""F4: SSE scope streams — separate stream identities, gap-free seq, watermark, live delivery, bounded replay and
expiry, snapshot recovery, authorisation on connect/replay and while streaming."""
import json
import threading
import time

import httpx
import pytest
from sqlalchemy import text

from blueberry_server import db
from blueberry_server.contract import reader, sha256_of
from blueberry_server.lifecycle import expire_events
from blueberry_server.problems import utcnow
from helpers import assert_problem, content, new_id, op_create, op_update


class Stream:
    """Minimal SSE reader over a real HTTP connection (frames validated with the reader profile)."""

    def __init__(self, base_url, user, params, last_event_id=None):
        h = dict(user.h)
        if last_event_id is not None:
            h["Last-Event-ID"] = str(last_event_id)
        self.client = httpx.Client(base_url=base_url + "/api/v1", timeout=httpx.Timeout(10, read=10))
        self.cm = self.client.stream("GET", "/events", params=params, headers=h)
        self.resp = self.cm.__enter__()
        self.lines = self.resp.iter_lines()
        self.comments = 0

    @property
    def status(self):
        return self.resp.status_code

    def frames(self, n, timeout=8.0):
        out, cur, deadline = [], {}, time.monotonic() + timeout
        while len(out) < n and time.monotonic() < deadline:
            line = next(self.lines)
            if line == "":
                if cur:
                    out.append(cur)
                    cur = {}
            elif line.startswith(":"):
                self.comments += 1
            else:
                k, _, v = line.partition(": ")
                cur[k] = v
        envs = []
        for f in out:
            env = json.loads(f["data"])
            assert not list(reader().ref_validator("events.v1.json#/$defs/Envelope").iter_errors(env))
            assert int(f["id"]) == env["seq"] and f["event"] == env["type"]
            envs.append(env)
        return envs

    def close(self):
        try:
            self.cm.__exit__(None, None, None)
        finally:
            self.client.close()


def _world(api):
    u = api.user()
    ws, (b1, b2) = api.setup_workspace(u, brands=2)
    return u, ws, b1, b2


def test_watermark_live_and_stream_identities(api, base_url, owner_engine):
    u, ws, b1, b2 = _world(api)
    s_ws = Stream(base_url, u, {"workspace_id": ws})
    s_b1 = Stream(base_url, u, {"workspace_id": ws, "brand_id": b1})
    try:
        assert s_ws.status == 200 and s_b1.status == 200
        w_ws = int(s_ws.resp.headers["blueberry-event-seq"])
        w_b1 = int(s_b1.resp.headers["blueberry-event-seq"])
        assert w_ws == 3 and w_b1 == 1           # ws: workspace + 2 brands; b1: its own creation only
        api.push(u, ws, b1, [op_create("content_item", new_id(), content())])
        api.push(u, ws, b2, [op_create("content_item", new_id(), content())])
        f_ws = s_ws.frames(2)
        f_b1 = s_b1.frames(1)
        assert [f["seq"] for f in f_ws] == [w_ws + 1, w_ws + 2] and f_ws[0]["stream"] == f"scope:{ws}"
        assert [f["seq"] for f in f_b1] == [w_b1 + 1] and f_b1[0]["stream"] == f"scope:{ws}:{b1}"
        assert f_b1[0]["type"] == "sync.changed" and f_b1[0]["data"]["brand_id"] == b1
        # the sync sequence is not the event seq
        assert f_ws[1]["data"]["server_seq"] == 5
    finally:
        s_ws.close()
        s_b1.close()
    # workspace-level events reach every brand stream; each stream stays gap-free
    d0 = {"name": "Personal"}
    api.push(u, ws, None, [op_update("workspace", ws, 1, sha256_of(d0), {"name": "Renamed"})])
    with owner_engine.begin() as c:
        for sid in (f"scope:{ws}", f"scope:{ws}:{b1}", f"scope:{ws}:{b2}"):
            seqs = [r[0] for r in c.execute(text("SELECT seq FROM events WHERE stream=:s ORDER BY seq"), {"s": sid})]
            assert seqs == list(range(1, len(seqs) + 1)), (sid, seqs)
        last = c.execute(text("SELECT type, event_brand_id FROM events WHERE stream=:s ORDER BY seq DESC LIMIT 1"),
                         {"s": f"scope:{ws}:{b2}"}).first()
        assert last == ("sync.changed", None)


def test_replay_from_last_event_id_and_bounds(api, base_url, http):
    u, ws, b1, _ = _world(api)
    for _ in range(3):
        api.push(u, ws, b1, [op_create("content_item", new_id(), content())])
    s = Stream(base_url, u, {"workspace_id": ws}, last_event_id=2)
    try:
        assert s.status == 200 and "blueberry-event-seq" not in s.resp.headers
        assert [f["seq"] for f in s.frames(4)] == [3, 4, 5, 6]
    finally:
        s.close()
    # ahead of the stream -> snapshot_required
    assert_problem(http.get("/events", params={"workspace_id": ws}, headers={**u.h, "Last-Event-ID": "999"}),
                   "snapshot_required", 409)


def test_replay_expiry_requires_snapshot(api, http, owner_engine):
    u, ws, b1, _ = _world(api)
    api.push(u, ws, b1, [op_create("content_item", new_id(), content())])
    with owner_engine.begin() as c:
        c.execute(text("UPDATE events SET created_at = now() - interval '25 hours' WHERE seq <= 2"))
    with db.scoped(u.account_id) as conn:
        assert expire_events(conn, utcnow()) > 0
    assert_problem(http.get("/events", params={"workspace_id": ws}, headers={**u.h, "Last-Event-ID": "0"}),
                   "snapshot_required", 409)
    s = http.get  # still able to subscribe without Last-Event-ID (watermark path) — exercised in other tests


def test_scope_recovery_race_safe(api, base_url, http):
    """SPEC §5.3: subscribe (W), buffer, snapshot, apply W+1.. idempotently — with a change racing the snapshot."""
    u, ws, b1, _ = _world(api)
    s = Stream(base_url, u, {"workspace_id": ws, "brand_id": b1})
    try:
        w = int(s.resp.headers["blueberry-event-seq"])
        racing = new_id()
        api.push(u, ws, b1, [op_create("content_item", racing, content("raced"))])     # after W, before snapshot
        snap = http.get("/sync/changes", params={"workspace_id": ws, "brand_id": b1}, headers=u.h).json()
        assert racing in {e["id"] for e in snap["changes"]}                         # snapshot already reflects it
        frames = s.frames(1)
        assert frames[0]["seq"] == w + 1                                              # gap-free continuation
        # applying the buffered hint is idempotent: pulling from the snapshot cursor yields nothing new
        again = http.get("/sync/changes", params={"workspace_id": ws, "brand_id": b1, "cursor": snap["next_cursor"]},
                         headers=u.h).json()
        assert again["changes"] == []
    finally:
        s.close()


def test_stream_closes_when_session_revoked(api, base_url, http, monkeypatch):
    u, ws, b1, _ = _world(api)
    from blueberry_server import config
    lim = dict(config.limits())
    lim["sse.heartbeat_interval_s"] = 1
    monkeypatch.setattr(config, "limits", lambda: lim)
    s = Stream(base_url, u, {"workspace_id": ws})
    try:
        assert s.status == 200
        assert http.post("/auth/logout", headers=u.h).status_code == 204
        ended = threading.Event()

        def drain():
            try:
                for _ in s.lines:
                    pass
            except httpx.HTTPError:
                pass
            ended.set()
        threading.Thread(target=drain, daemon=True).start()
        assert ended.wait(8), "stream stayed open after the session was revoked"
    finally:
        s.close()


def test_job_updated_on_brand_streams_and_account_jobs_polled(api, http, owner_engine):
    from blueberry_server import jobs
    u, ws, b1, _ = _world(api)
    with db.scoped(u.account_id) as conn:
        row = jobs.create(conn, u.account_id, "object.verify", tenant_id=u.tenant_id, workspace_id=ws, brand_id=b1,
                          payload={"object_id": new_id()})
        jobs.update(conn, row["id"], stage="x")
    with owner_engine.begin() as c:
        evs = c.execute(text("SELECT stream, data FROM events WHERE type='job.updated' ORDER BY stream, seq")).all()
    streams = {e[0] for e in evs}
    assert streams == {f"scope:{ws}", f"scope:{ws}:{b1}"}
    versions = [e[1]["job"]["version"] for e in evs if e[0] == f"scope:{ws}"]
    assert versions == sorted(versions) and versions[-1] == 2
    listed = http.get("/jobs", params={"workspace_id": ws, "brand_id": b1}, headers=u.h).json()["items"]
    assert [j["id"] for j in listed] == [str(row["id"])]
    # account-level jobs are on no stream; they are polled
    r = http.post("/account/export", headers=u.hk())
    assert r.status_code == 202 and r.json()["scope"] is None
    g = http.get(f"/jobs/{r.json()['id']}", headers=u.h)
    assert g.status_code == 200 and "retry-after" in g.headers
    with owner_engine.begin() as c:
        assert c.execute(text("SELECT count(*) FROM events WHERE data->'job'->>'id' = :j"), {"j": r.json()["id"]}).scalar() == 0
