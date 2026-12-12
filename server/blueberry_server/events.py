"""Event append (transactional, gap-free per stream identity) and the durable outbox (SPEC §5.2-5.4).

`append` runs inside the caller's domain transaction: the event rows, the change they describe and an outbox wake-up
row commit together or not at all. The outbox relay later publishes the wake-up to Redis (at least once); SSE
subscribers also poll PostgreSQL, so a lost wake-up only adds latency, never loses an event."""
from __future__ import annotations

import json

from . import db
from .problems import ts, utcnow

WAKE_CHANNEL = "bb:stream-wake"


def stream_id(workspace_id: str, brand_id: str | None = None) -> str:
    return f"scope:{workspace_id}" + (f":{brand_id}" if brand_id else "")


def append(conn, tenant_id, workspace_id, event_brand_id, etype: str, data: dict, must_understand: bool = False) -> None:
    now = utcnow()
    db.exec_(conn, "SELECT bb_append_event(:t, :w, :b, :ty, CAST(:d AS jsonb), :mu, :at)",
             t=str(tenant_id), w=str(workspace_id), b=str(event_brand_id) if event_brand_id else None, ty=etype,
             d=json.dumps(data), mu=must_understand, at=now)
    outbox(conn, "stream.wake", {"workspace_id": str(workspace_id)})


def outbox(conn, topic: str, payload: dict) -> None:
    db.exec_(conn, "INSERT INTO outbox (topic, payload, created_at) VALUES (:t, CAST(:p AS jsonb), :c)",
             t=topic, p=json.dumps(payload), c=utcnow())


def envelope(row) -> dict:
    env = {"schema_version": 1, "stream": row["stream"], "seq": int(row["seq"]), "type": row["type"],
           "created_at": ts(row["created_at"]), "data": row["data"]}
    if row["must_understand"]:
        env["must_understand"] = True
    return env
