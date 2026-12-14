"""Celery application: bounded transient queue for worker wake-ups and periodic maintenance.

Celery is never the record. Tasks are acked late and are idempotent; the durable job state is in PostgreSQL and is
claimed by lease (jobs.run_once), so a lost or duplicated Celery message is harmless."""
from celery import Celery

from .config import settings

app = Celery("blueberry", broker=settings().celery_broker_url or settings().redis_url)
app.conf.update(
    task_acks_late=True,
    task_reject_on_worker_lost=True,
    worker_prefetch_multiplier=1,
    task_default_queue="blueberry",
    broker_connection_retry_on_startup=True,
    task_time_limit=900,
    beat_schedule={
        "relay-outbox": {"task": "blueberry.relay_outbox", "schedule": 2.0},
        "run-due-jobs": {"task": "blueberry.run_jobs", "schedule": 15.0},
        "retention-sweep": {"task": "blueberry.sweep", "schedule": 3600.0},
    },
)


@app.task(name="blueberry.run_jobs")
def run_jobs(hint=None):
    from . import jobs
    jobs.load_handlers()
    return jobs.run_until_idle(50)


@app.task(name="blueberry.relay_outbox")
def relay_outbox():
    from .relay import relay_once
    return relay_once()


@app.task(name="blueberry.sweep")
def sweep():
    from .lifecycle import sweep as _sweep
    return _sweep()
