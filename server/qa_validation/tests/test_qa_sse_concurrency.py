"""PH03-E02 — SSE sequence continuity and watermark under concurrent writers (live server, real HTTP/SSE).

Several clients push to two brands of one workspace concurrently while one subscriber holds scope:<ws> and another
holds scope:<ws>:<b1>. Every frame each subscriber receives must be gap-free and start right after its watermark, equal
the committed stream content exactly (no loss, no duplicates, no foreign brand), and a mid-stream reconnect with
Last-Event-ID must resume with no gap."""
from __future__ import annotations

import concurrent.futures
import time

from sqlalchemy import text

from helpers import content, new_id, op_create

import test_sse_recovery_fixtures as T


def _drain(conn, target, timeout=15):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline and not (conn.envs and conn.envs[-1]["seq"] >= target):
        time.sleep(0.02)
    return list(conn.envs)


def _committed(owner_engine, stream):
    with owner_engine.begin() as c:
        return [(r[0], r[1]) for r in c.execute(text("SELECT seq, type FROM events WHERE stream=:s ORDER BY seq"),
                                                {"s": stream})]


def test_concurrent_writers_gap_free_and_exact(api, http, base_url, owner_engine):
    u = api.user()
    ws, (b1, b2) = api.setup_workspace(u, brands=2)
    writers = [api.session(u, new_id()) for _ in range(4)]
    s_ws, s_b1 = f"scope:{ws}", f"scope:{ws}:{b1}"
    c_ws = T._Conn(base_url, u, {"workspace_id": ws}, None)
    c_b1 = T._Conn(base_url, u, {"workspace_id": ws, "brand_id": b1}, None)
    w_ws, w_b1 = int(c_ws.resp.headers["blueberry-event-seq"]), int(c_b1.resp.headers["blueberry-event-seq"])

    def write(i):
        wr = writers[i % 4]
        b = b1 if i % 2 else b2
        r = api.push(wr, ws, b, [op_create("content_item", new_id(), content(f"c{i}"))], device=wr.device_id)
        assert r.status_code == 200 and r.json()["results"][0]["status"] == "accepted", r.text
        return b

    try:
        with concurrent.futures.ThreadPoolExecutor(8) as ex:
            list(ex.map(write, range(40)))
        for conn, stream, w in ((c_ws, s_ws, w_ws), (c_b1, s_b1, w_b1)):
            committed = [x for x in _committed(owner_engine, stream) if x[0] > w]
            got = _drain(conn, committed[-1][0])
            assert [(e["seq"], e["type"]) for e in got] == committed, stream       # exact, gap-free, in order
            assert got[0]["seq"] == w + 1
            assert all(e["stream"] == stream for e in got)
        b1_frames = [e for e in c_b1.envs if e["type"] == "sync.changed"]
        assert b1_frames and all(e["data"].get("brand_id") in (b1, None) for e in b1_frames)
        # mid-stream reconnect with Last-Event-ID resumes with no gap
        mid = c_ws.envs[len(c_ws.envs) // 2]["seq"]
        c_ws.close()
        c2 = T._Conn(base_url, u, {"workspace_id": ws}, mid)
        assert "blueberry-event-seq" not in c2.resp.headers
        with concurrent.futures.ThreadPoolExecutor(4) as ex:
            list(ex.map(write, range(40, 48)))
        committed = [x for x in _committed(owner_engine, s_ws) if x[0] > mid]
        got = _drain(c2, committed[-1][0])
        assert [(e["seq"], e["type"]) for e in got] == committed
        c2.close()
    finally:
        c_ws.close()
        c_b1.close()
