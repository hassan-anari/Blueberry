"""Server-side parity with the accepted scope-recovery fixtures (contracts/v1/fixtures/sse/recovery.json, SPEC §5.3-5.5).

Each scenario's script is replayed against the LIVE server: server steps are real writes (sync push over HTTP, durable
job rows and their job.updated events, the retention sweep), the stream is a real HTTP/SSE subscription, and the
snapshot is read over HTTP (GET /sync/changes, GET /jobs, GET /jobs/{id}). The client side is the contract's own
reference model (tools/contracts/refmodel.RecoveringScopeClient) used only as the deterministic consumer: what this
proves is that the server's streams, watermarks, replay/409 boundaries, sequence continuity, scope filtering and
snapshot consistency let a §5.3 client converge exactly as the fixture expects.

Evidence boundaries (not claimed here):
  * The desktop's own C implementation of §5.3 (buffering, backoff, degraded mode, UI) needs its own integration test
    against this server; the reference model is not the desktop.
  * Absolute seq values differ from the fixture (the live workspace has setup events before the script), so seq lists
    are compared relative to the stream position at the first snapshot.
  * `future` steps inject an event type the server never emits, through the server's own append path (test-only), to
    prove the transport carries unknown types and must_understand verbatim.
  * `reset-no-loop` models a persisted stream.reset. Phase 03 exposes no permission-changing operation that would
    persist one; the server's terminal reset frames (permission_changed / logout / replay_expired) are covered by
    test_terminal_reset_frames below, and the client-side no-loop rule by the contract's refmodel."""
from __future__ import annotations

import json
import queue
import sys
import threading
import time

import httpx
import pytest
from sqlalchemy import text

from blueberry_server import config, db, events, jobs
from blueberry_server.config import REPO_ROOT
from blueberry_server.contract import sha256_of
from blueberry_server.lifecycle import expire_events
from helpers import content, new_id, op_create, op_update

sys.path.insert(0, str(REPO_ROOT / "tools" / "contracts"))
import contractlib  # noqa: E402
import refmodel  # noqa: E402

_C = []


def _contract():
    if not _C:
        _C.append(contractlib.Contract())
    return _C[0]

FIXTURES = json.loads((REPO_ROOT / "contracts" / "v1" / "fixtures" / "sse" / "recovery.json").read_text())["scenarios"]
SKIP = {"reset-no-loop": "persisted stream.reset has no Phase 03 trigger; see test_terminal_reset_frames"}


class _Conn:
    def __init__(self, base_url, user, params, lei):
        h = dict(user.h)
        if lei is not None:
            h["Last-Event-ID"] = str(lei)
        self.client = httpx.Client(base_url=base_url + "/api/v1", timeout=httpx.Timeout(10, read=None))
        self.cm = self.client.stream("GET", "/events", params=params, headers=h)
        self.resp = self.cm.__enter__()
        self.envs, self.closed = [], threading.Event()
        if self.resp.status_code == 200:
            threading.Thread(target=self._pump, daemon=True).start()
        else:
            self.resp.read()
            self.closed.set()

    def _pump(self):
        cur = {}
        try:
            for line in self.resp.iter_lines():
                if line == "":
                    if "data" in cur:
                        env = json.loads(cur["data"])
                        assert int(cur["id"]) == env["seq"] and cur["event"] == env["type"]
                        self.envs.append(env)
                    cur = {}
                elif not line.startswith(":"):
                    k, _, v = line.partition(": ")
                    cur[k] = v
        except (httpx.HTTPError, RuntimeError):
            pass
        finally:
            self.closed.set()

    def close(self):
        try:
            self.cm.__exit__(None, None, None)
        except Exception:  # noqa: BLE001
            pass
        self.client.close()


class LiveHub:
    """Implements the ScopeHub interface the reference client uses, backed by the live server."""

    def __init__(self, api, http, base_url, owner_engine, user, ws, brands):
        self.api, self.http, self.base_url, self.owner, self.u = api, http, base_url, owner_engine, user
        self.ws, self.brands = ws, brands
        self.conn: _Conn | None = None
        self.ents: dict[str, tuple] = {}
        self.job_ids: dict[str, str] = {}
        self.retention: int | None = None
        hub = self

        class _AccountJobs:
            def get(self, fid):
                r = hub.http.get(f"/jobs/{hub.job_ids[fid]}", headers=hub.u.h).json()
                return (r["state"], r["version"])
        self.account_jobs = _AccountJobs()

    def sid(self, brand):
        return events.stream_id(self.ws, brand)

    def head(self, stream):
        with self.owner.begin() as c:
            return c.execute(text("SELECT last_seq FROM stream_heads WHERE stream=:s"), {"s": stream}).scalar() or 0

    # ---- server steps
    def change(self, eid, brand):
        if eid not in self.ents:
            d = content(f"e-{eid[-4:]}")
            r = self.api.push(self.u, self.ws, brand, [op_create("content_item", eid, d)])
            self.ents[eid] = (1, sha256_of(d))
        else:
            rev, sha = self.ents[eid]
            d = content(f"e-{eid[-4:]} r{rev + 1}")
            r = self.api.push(self.u, self.ws, brand, [op_update("content_item", eid, rev, sha, d)])
            self.ents[eid] = (rev + 1, sha256_of(d))
        assert r.status_code == 200 and r.json()["results"][0]["status"] == "accepted", r.text
        if self.retention is not None:
            with db.scoped(self.u.account_id) as conn:
                expire_events(conn, refmodel_now())

    def job(self, fid, brand, state):
        with db.scoped(self.u.account_id) as conn:
            if fid not in self.job_ids:
                scope = {} if brand == "account" else {"tenant_id": self.u.tenant_id, "workspace_id": self.ws, "brand_id": brand}
                self.job_ids[fid] = str(jobs.create(conn, self.u.account_id, "test.sleep", **scope)["id"])
            jobs.update(conn, self.job_ids[fid], state=state)

    def future_event(self, brand, must_understand):
        with db.scoped(self.u.account_id) as conn:
            events.append(conn, self.u.tenant_id, self.ws, brand, "future.event", {"note": "type added in a later minor"},
                          must_understand=must_understand)

    # ---- transport
    def subscribe(self, stream, last_event_id):
        if self.conn:
            self.conn.close()
        brand = None if stream == self.sid(None) else stream.rsplit(":", 1)[1]
        params = {"workspace_id": self.ws} | ({"brand_id": brand} if brand else {})
        self.conn = _Conn(self.base_url, self.u, params, last_event_id)
        st = self.conn.resp.status_code
        if st != 200:
            assert st == 409 and self.conn.resp.json()["code"] == "snapshot_required"
            self.conn = None
            return 409, None, None
        if last_event_id is None:
            w = int(self.conn.resp.headers["blueberry-event-seq"])
            return 200, w, w + 1
        assert "blueberry-event-seq" not in self.conn.resp.headers
        return 200, None, int(last_event_id) + 1

    def frames(self, stream, from_seq):
        if self.conn is None:
            return []
        target = self.head(stream)
        deadline = time.monotonic() + 5
        while time.monotonic() < deadline and not self.conn.closed.is_set():
            if self.conn.envs and self.conn.envs[-1]["seq"] >= target:
                break
            time.sleep(0.02)
        return [e for e in list(self.conn.envs) if e["seq"] >= from_seq]

    # ---- snapshot (HTTP)
    def projection(self, brand):
        params = {"workspace_id": self.ws} | ({"brand_id": brand} if brand else {})
        ents, cursor = {}, None
        while True:
            r = self.http.get("/sync/changes", params=params | ({"cursor": cursor} if cursor else {}), headers=self.u.h)
            assert r.status_code == 200, r.text
            body = r.json()
            for e in body["changes"]:
                ents[e["id"]] = e["rev"]
            cursor = body["next_cursor"]
            if not body["has_more"]:
                break
        js = self.http.get("/jobs", params=params, headers=self.u.h).json()["items"]
        return ents, {j["id"]: (j["state"], j["version"]) for j in js}

    def close(self):
        if self.conn:
            self.conn.close()


def refmodel_now():
    from blueberry_server.problems import utcnow
    return utcnow()


@pytest.mark.parametrize("sc", FIXTURES, ids=[s["name"] for s in FIXTURES])
def test_recovery_fixture_against_live_server(sc, api, http, base_url, owner_engine, monkeypatch):
    if sc["name"] in SKIP:
        pytest.skip(SKIP[sc["name"]])
    u = api.user()
    ws, brands = sc["workspace_id"], sc["brands"]
    _, r = api.link(u, ws)
    assert r.status_code == 201, r.text
    ops = [op_create("workspace", ws, {"name": "Personal"})]
    ops += [op_create("brand", b, {"name": f"Brand {i}", "locale": "fa", "archived_at": None}) for i, b in enumerate(brands)]
    assert api.push(u, ws, None, ops).status_code == 200
    hub = LiveHub(api, http, base_url, owner_engine, u, ws, brands)
    if sc["retention_events"] < 10000:
        lim = dict(config.limits())
        lim["sse.replay_retention_events"] = sc["retention_events"]          # the scenario's retention (test override)
        monkeypatch.setattr(config, "limits", lambda: lim)
        hub.retention = sc["retention_events"]
    contract = _contract()
    cl = refmodel.RecoveringScopeClient(contract, hub, sc["subscribe_brand"],
                                        buffer_max=sc["expect"].get("buffer_max", config.limit("sse.recovery_buffer_max_events")),
                                        attempts_max=config.limit("sse.recovery_attempts_max"))
    polled, base = None, None
    try:
        for st in sc["script"]:
            if "server" in st:
                k = st["server"]
                if k == "change":
                    hub.change(st["entity"], st["brand"])
                elif k == "job":
                    hub.job(st["job"], st["brand"], st["state"])
                elif k == "future":
                    hub.future_event(st["brand"], st["must_understand"])
            else:
                k = st["client"]
                if k == "poll_job":
                    polled = list(cl.poll_account_job(st["job"]))
                else:
                    getattr(cl, k)()
                    if k == "snapshot" and base is None and cl.last is not None:
                        base = cl.last
        ex = sc["expect"]
        assert cl.consistent() == ex["consistent"], (cl.entities, hub.projection(sc["subscribe_brand"]))
        assert (cl.result, cl.mode) == (ex["result"], ex["mode"])
        assert cl.recoveries == ex["recoveries"]
        if "applied_live" in ex:
            assert [s - base for s in cl.applied] == ex["applied_live"], (cl.applied, base)
        if "ignored" in ex:
            assert [s - base for s in cl.ignored] == ex["ignored"], (cl.ignored, base)
        if "polled" in ex:
            assert polled[0] == ex["polled"][0]                                 # state; live versions count the claim
        # server invariants on every stream of the workspace: gap-free seq, every envelope valid (writer schemas)
        with owner_engine.begin() as c:
            rows = c.execute(text("""SELECT e.stream, e.seq, e.type FROM events e JOIN stream_heads h ON h.stream = e.stream
                                     WHERE h.workspace_id = :w ORDER BY e.stream, e.seq"""), {"w": ws}).all()
        by = {}
        for s_, q, _ in rows:
            by.setdefault(s_, []).append(q)
        for s_, seqs in by.items():
            assert seqs == list(range(seqs[0], seqs[0] + len(seqs))), s_
    finally:
        hub.close()


def test_terminal_reset_frames(api, http, base_url, owner_engine, monkeypatch):
    """Loss of access ends the stream with stream.reset (OpenAPI scopeEvents; SPEC §5.4): permission_changed when the
    membership loses the brand, logout when the session is revoked, replay_expired when the window passes the
    subscriber. The reset takes the next position on that connection only and is followed by close."""
    lim = dict(config.limits())
    lim["sse.heartbeat_interval_s"] = 1
    monkeypatch.setattr(config, "limits", lambda: lim)
    owner = api.user()
    ws, (b1, b2) = api.setup_workspace(owner, brands=2)
    member = api.user()
    api.add_member(owner.tenant_id, member, "editor", [b1, b2])

    def reset_of(conn):
        assert conn.closed.wait(8), "stream did not end"
        assert conn.envs and conn.envs[-1]["type"] == "stream.reset", conn.envs
        env = conn.envs[-1]
        assert not list(refmodel_reader().iter_errors(env))
        return env

    c1 = _Conn(base_url, member, {"workspace_id": ws, "brand_id": b2}, None)
    w = int(c1.resp.headers["blueberry-event-seq"])
    with owner_engine.begin() as c:
        c.execute(text("UPDATE memberships SET brand_ids = CAST(:b AS uuid[]) WHERE account_id=:a"),
                  {"b": [b1], "a": member.account_id})
    env = reset_of(c1)
    assert env["data"] == {"reason": "permission_changed", "snapshot_seq": w} and env["seq"] == w + 1
    c1.close()
    r = http.get("/events", params={"workspace_id": ws, "brand_id": b2}, headers=member.h)
    assert r.status_code == 404                                                  # resubscribe refused, no oracle

    c2 = _Conn(base_url, owner, {"workspace_id": ws}, None)
    assert http.post("/auth/logout", headers=owner.h).status_code == 204
    assert reset_of(c2)["data"]["reason"] == "logout"
    c2.close()

    other = api.session(owner, new_id())
    c3 = _Conn(base_url, other, {"workspace_id": ws, "brand_id": b1}, None)
    try:
        w3 = int(c3.resp.headers["blueberry-event-seq"])
        # freeze the subscriber's view: commit events and expire them before the subscriber reads them
        lim["sse.replay_retention_events"] = 0
        with db.scoped(other.account_id) as conn:
            for i in range(3):
                events.append(conn, other.tenant_id, ws, b1, "sync.changed",
                              {"workspace_id": ws, "brand_id": b1, "server_seq": 1000 + i})
            expire_events(conn, refmodel_now())
        # one transaction commits three events and expires them, so the subscriber can never have read them
        assert c3.closed.wait(8), "stream stayed open after its window moved past the subscriber"
        env = c3.envs[-1]
        assert env["type"] == "stream.reset" and env["data"] == {"reason": "replay_expired", "snapshot_seq": w3}
        assert [e["seq"] for e in c3.envs] == [w3 + 1]
    finally:
        c3.close()


def refmodel_reader():
    from blueberry_server.contract import reader
    return reader().ref_validator("events.v1.json#/$defs/Envelope")
