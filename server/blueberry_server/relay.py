"""Durable outbox relay: publishes committed outbox rows at least once.

stream.wake -> Redis PUBLISH (SSE wake-up hint; subscribers also poll PostgreSQL, so a lost hint adds latency only).
job.dispatch -> Celery task `blueberry.run_jobs` (a hint as well: jobs are claimed from PostgreSQL by lease)."""
from __future__ import annotations

import datetime as dt
import json
import logging

from . import db
from .problems import utcnow

log = logging.getLogger("blueberry.relay")


def relay_once(publish_wake=None, dispatch_job=None, batch: int = 100) -> int:
    publish_wake = publish_wake or _redis_publish
    dispatch_job = dispatch_job or _celery_dispatch
    n = 0
    with db.system() as conn:
        rows = db.all_(conn, """SELECT id, topic, payload FROM outbox WHERE published_at IS NULL
                                ORDER BY id LIMIT :n FOR UPDATE SKIP LOCKED""", n=batch)
        for r in rows:
            try:
                if r["topic"] == "stream.wake":
                    publish_wake(r["payload"])
                else:
                    dispatch_job(r["payload"])
                db.exec_(conn, "UPDATE outbox SET published_at=:t, attempts=attempts+1 WHERE id=:i", t=utcnow(), i=r["id"])
                n += 1
            except Exception as exc:  # noqa: BLE001
                log.warning("outbox publish failed: %s", type(exc).__name__)
                db.exec_(conn, "UPDATE outbox SET attempts=attempts+1 WHERE id=:i", i=r["id"])
        db.exec_(conn, "DELETE FROM outbox WHERE published_at < :t", t=utcnow() - dt.timedelta(days=1))
    return n


def _redis_publish(payload: dict) -> None:
    import redis
    from .config import settings
    from .events import WAKE_CHANNEL
    redis.Redis.from_url(settings().redis_url, socket_timeout=2).publish(WAKE_CHANNEL, json.dumps(payload))


def _celery_dispatch(payload: dict) -> None:
    from .celery_app import app
    app.send_task("blueberry.run_jobs", kwargs={"hint": payload.get("job_id")})
