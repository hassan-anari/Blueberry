"""PH03-E02 — SSE: the skipped `reset-no-loop` scenario with a legitimate synthetic fixture, and reset semantics.

* No production trigger is added. The persisted `stream.reset` is injected as TEST DATA through the database owner
  role into exactly one stream identity (the subscribed one), with the next gap-free seq under the stream_heads row
  lock: the same shape `refmodel.ScopeHub.reset` produces. Everything else is the live server (real HTTP/SSE, real
  writes, HTTP snapshots) with the contract's reference client as the deterministic consumer, exactly as the author's
  fixture runner does.
* Server behaviour (what this proves): a persisted reset is stored and served in sequence like any event, replayed
  verbatim inside the window, gap-free, and never re-emitted on its own; the no-loop property itself is CLIENT
  behaviour (apply the reset, advance `last`, recover WITHOUT Last-Event-ID). Desktop §5.3 acceptance needs the native
  client and is NOT claimed here."""
from __future__ import annotations

import json
import time

import pytest
from sqlalchemy import text

from blueberry_server import config, db, events
from blueberry_server.routes import events as events_route
from helpers import new_id, op_create

import test_sse_recovery_fixtures as T            # the author's live hub / transport (unchanged)

refmodel = T.refmodel
SC = next(s for s in T.FIXTURES if s["name"] == "reset-no-loop")


class QAHub(T.LiveHub):
    def reset(self, stream: str, reason: str = "permission_changed") -> int:
        with self.owner.begin() as c:
            head = c.execute(text("SELECT last_seq, tenant_id FROM stream_heads WHERE stream=:s FOR UPDATE"),
                             {"s": stream}).mappings().one()
            seq = int(head["last_seq"]) + 1
            c.execute(text("UPDATE stream_heads SET last_seq=:q WHERE stream=:s"), {"q": seq, "s": stream})
            c.execute(text("""INSERT INTO events (stream, seq, tenant_id, event_brand_id, type, created_at, data)
                              VALUES (:s, :q, :t, NULL, 'stream.reset', now(), CAST(:d AS jsonb))"""),
                      {"s": stream, "q": seq, "t": head["tenant_id"],
                       "d": json.dumps({"reason": reason, "snapshot_seq": seq - 1})})
        return seq


def _world(api):
    u = api.user()
    ws, brands = SC["workspace_id"], SC["brands"]
    _, r = api.link(u, ws)
    assert r.status_code == 201, r.text
    ops = [op_create("workspace", ws, {"name": "Personal"})]
    ops += [op_create("brand", b, {"name": f"Brand {i}", "locale": "fa", "archived_at": None}) for i, b in enumerate(brands)]
    assert api.push(u, ws, None, ops).status_code == 200
    return u, ws, brands


def test_reset_no_loop_fixture_with_persisted_reset(api, http, base_url, owner_engine):
    u, ws, brands = _world(api)
    hub = QAHub(api, http, base_url, owner_engine, u, ws, brands)
    cl = refmodel.RecoveringScopeClient(T._contract(), hub, SC["subscribe_brand"],
                                        buffer_max=config.limit("sse.recovery_buffer_max_events"),
                                        attempts_max=config.limit("sse.recovery_attempts_max"))
    reset_seq = None
    try:
        for st in SC["script"]:
            if "server" in st:
                if st["server"] == "change":
                    hub.change(st["entity"], st["brand"])
                elif st["server"] == "reset":
                    reset_seq = hub.reset(hub.sid(SC["subscribe_brand"]))
                else:
                    raise AssertionError(st)
            else:
                getattr(cl, st["client"])()
        ex = SC["expect"]
        assert cl.consistent() == ex["consistent"]
        assert (cl.result, cl.mode, cl.recoveries) == (ex["result"], ex["mode"], ex["recoveries"])
        assert cl.applied.count(reset_seq) == 1                     # applied once, never redelivered
        assert cl.last > reset_seq
        # server: gap-free on every stream; the reset is a stored, ordinary member of its stream
        with owner_engine.begin() as c:
            rows = c.execute(text("""SELECT e.stream, e.seq, e.type FROM events e JOIN stream_heads h ON h.stream=e.stream
                                     WHERE h.workspace_id=:w ORDER BY e.stream, e.seq"""), {"w": ws}).all()
        by = {}
        for s_, q, ty in rows:
            by.setdefault(s_, []).append((q, ty))
        for s_, lst in by.items():
            qs = [q for q, _ in lst]
            assert qs == list(range(qs[0], qs[0] + len(qs))), s_
        resets = [(s_, q) for s_, lst in by.items() for q, ty in lst if ty == "stream.reset"]
        assert resets == [(hub.sid(None), reset_seq)]                 # only the injected one, never re-emitted
    finally:
        hub.close()


def test_persisted_reset_replay_window_semantics(api, http, base_url, owner_engine):
    """Server side of the no-loop rule: Last-Event-ID before the reset replays it (verbatim, once) — a client that
    re-requests what it advanced past would loop; Last-Event-ID at the reset never returns it; no Last-Event-ID starts
    after the watermark."""
    u, ws, brands = _world(api)
    hub = QAHub(api, http, base_url, owner_engine, u, ws, brands)
    sid = hub.sid(None)
    before = hub.head(sid)
    rs = hub.reset(sid)
    hub.change(new_id(), brands[0])
    after = hub.head(sid)
    try:
        c1 = T._Conn(base_url, u, {"workspace_id": ws}, before)
        envs = _drain(c1, after)
        assert [e["seq"] for e in envs] == list(range(before + 1, after + 1))
        assert [e["type"] for e in envs].count("stream.reset") == 1 and envs[0]["seq"] == rs
        c1.close()
        c2 = T._Conn(base_url, u, {"workspace_id": ws}, rs)
        envs = _drain(c2, after)
        assert envs and all(e["type"] != "stream.reset" for e in envs) and envs[0]["seq"] == rs + 1
        c2.close()
        c3 = T._Conn(base_url, u, {"workspace_id": ws}, None)
        assert int(c3.resp.headers["blueberry-event-seq"]) == after
        time.sleep(0.3)
        assert c3.envs == []
        c3.close()
    finally:
        hub.close()


def _drain(conn, until_seq, timeout=5):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline and not (conn.envs and conn.envs[-1]["seq"] >= until_seq):
        time.sleep(0.02)
    return list(conn.envs)


def test_terminal_reset_seq_can_alias_a_persisted_event(api, http, base_url, owner_engine, monkeypatch):
    """Observation QA-O3 (Low, contract/desktop obligation): the terminal NON-persisted reset takes seq cursor+1 on
    its connection. If a real event commits between the last fetch and the reset, both carry the same seq on the same
    stream identity. A §5.4-compliant client recovers WITHOUT Last-Event-ID and loses nothing; a client that resumed
    with Last-Event-ID = the reset's seq would silently skip the real event (shown below)."""
    lim = dict(config.limits())
    lim["sse.heartbeat_interval_s"] = 1
    monkeypatch.setattr(config, "limits", lambda: lim)
    u = api.user()
    ws, (b,) = api.setup_workspace(u)
    other = api.session(u, new_id())
    real_lapsed = events_route._lapsed

    def lapsed_after_a_commit(authorization, workspace_id, brand_id):
        with db.scoped(u.account_id) as conn:          # a real change commits right before the authority check
            events.append(conn, u.tenant_id, ws, None, "sync.changed",
                          {"workspace_id": ws, "brand_id": None, "server_seq": 999})
        assert http.post("/auth/logout", headers=u.h).status_code == 204
        monkeypatch.setattr(events_route, "_lapsed", real_lapsed)
        return real_lapsed(authorization, workspace_id, brand_id)

    monkeypatch.setattr(events_route, "_lapsed", lapsed_after_a_commit)
    c = T._Conn(base_url, u, {"workspace_id": ws}, None)
    w = int(c.resp.headers["blueberry-event-seq"])
    assert c.closed.wait(8)
    reset = c.envs[-1]
    assert reset["type"] == "stream.reset" and reset["data"]["reason"] == "logout" and reset["seq"] == w + 1
    c.close()
    with owner_engine.begin() as cx:
        persisted = cx.execute(text("SELECT type FROM events WHERE stream=:s AND seq=:q"),
                               {"s": events.stream_id(ws, None), "q": w + 1}).scalar()
    assert persisted == "sync.changed"                     # same (stream, seq) as the reset frame
    lost = T._Conn(base_url, other, {"workspace_id": ws}, w + 1)   # non-compliant resume
    time.sleep(0.4)
    assert lost.resp.status_code == 200 and all(e["seq"] != w + 1 for e in lost.envs)
    lost.close()
