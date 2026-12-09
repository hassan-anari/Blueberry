"""Durable quotas and usage reservations (PROVIDER_OPERATIONS.md "Admission, usage and fallback"; agent.v1.json
QuotaState). PostgreSQL row locks serialise concurrent reservations: the limit can never be exceeded by a race.

* agent_runs_daily: charged when a run is created (send/edit/regenerate/retry) -> 429 quota_exceeded otherwise.
* agent_tokens_monthly: before every provider attempt the worst case (estimated input + max output) is reserved;
  afterwards the measured (or estimated) amount is settled and the remainder released. Unknown usage keeps the
  whole reservation `held_unknown` (counted as reserved), so unknown is never treated as zero.
Quota never blocks reading or exporting owned data."""
from __future__ import annotations

import datetime as dt

from .. import db
from ..problems import ApiError, ts, utcnow
from .core import new_id
from .providers.config import config

NAMES = ("agent_runs_daily", "agent_tokens_monthly", "attachments_daily")


def _period(name: str, now: dt.datetime) -> tuple[dt.datetime, dt.datetime]:
    if name.endswith("_daily"):
        start = now.replace(hour=0, minute=0, second=0, microsecond=0)
        return start, start + dt.timedelta(days=1)
    start = now.replace(day=1, hour=0, minute=0, second=0, microsecond=0)
    nxt = (start + dt.timedelta(days=32)).replace(day=1)
    return start, nxt


def _counter(conn, account_id: str, name: str, now: dt.datetime | None = None):
    now = now or utcnow()
    start, end = _period(name, now)
    db.exec_(conn, """INSERT INTO agent_quota_counters (account_id, name, period_start, resets_at, quota_limit)
                      VALUES (:a, :n, :s, :e, :l) ON CONFLICT DO NOTHING""",
             a=account_id, n=name, s=start, e=end, l=int(config()["quotas"][name]))
    return db.one(conn, "SELECT * FROM agent_quota_counters WHERE account_id=:a AND name=:n AND period_start=:s "
                        "FOR UPDATE", a=account_id, n=name, s=start)


def reserve(conn, account_id: str, name: str, amount: int, *, run_id=None, attempt_id=None) -> str:
    c = _counter(conn, account_id, name)
    if int(c["used"]) + int(c["reserved"]) + amount > int(c["quota_limit"]):
        raise ApiError("quota_exceeded", retry_after_s=max(1, int((c["resets_at"] - utcnow()).total_seconds())))
    rid = new_id()
    now = utcnow()
    db.exec_(conn, "UPDATE agent_quota_counters SET reserved = reserved + :x WHERE account_id=:a AND name=:n AND "
                   "period_start=:s", x=amount, a=account_id, n=name, s=c["period_start"])
    db.exec_(conn, """INSERT INTO agent_usage_reservations (id, account_id, name, period_start, run_id, attempt_id, amount,
                          state, created_at, updated_at) VALUES (:i, :a, :n, :s, :r, :at, :x, 'reserved', :t, :t)""",
             i=rid, a=account_id, n=name, s=c["period_start"], r=run_id, at=attempt_id, x=amount, t=now)
    return rid


def settle(conn, reservation_id: str, actual: int | None) -> None:
    """actual None = unknown: the reservation stays held (counted), state held_unknown."""
    r = db.one(conn, "SELECT * FROM agent_usage_reservations WHERE id=:i FOR UPDATE", i=reservation_id)
    if r is None or r["state"] != "reserved":
        return
    c = _counter(conn, str(r["account_id"]), r["name"], r["period_start"])
    if actual is None:
        db.exec_(conn, "UPDATE agent_usage_reservations SET state='held_unknown', updated_at=:t WHERE id=:i",
                 t=utcnow(), i=reservation_id)
        return
    db.exec_(conn, """UPDATE agent_quota_counters SET reserved = GREATEST(0, reserved - :x), used = used + :u
                      WHERE account_id=:a AND name=:n AND period_start=:s""",
             x=int(r["amount"]), u=int(actual), a=r["account_id"], n=r["name"], s=c["period_start"])
    db.exec_(conn, "UPDATE agent_usage_reservations SET state='settled', settled=:u, updated_at=:t WHERE id=:i",
             u=int(actual), t=utcnow(), i=reservation_id)


def release(conn, reservation_id: str) -> None:
    settle(conn, reservation_id, 0)
    db.exec_(conn, "UPDATE agent_usage_reservations SET state='released' WHERE id=:i AND settled=0", i=reservation_id)


def precheck_run(account_id: str) -> None:
    """Read-only early answer (with Retry-After) before an idempotent request starts; the authoritative, locked check is
    charge_run inside the request's transaction."""
    from .core import tx
    with tx(account_id) as conn:
        c = _counter(conn, account_id, "agent_runs_daily")
        if int(c["used"]) + int(c["reserved"]) + 1 > int(c["quota_limit"]):
            raise ApiError("quota_exceeded", retry_after_s=max(1, int((c["resets_at"] - utcnow()).total_seconds())))


def charge_run(conn, account_id: str) -> None:
    rid = reserve(conn, account_id, "agent_runs_daily", 1)
    settle(conn, rid, 1)


def states(conn, account_id: str) -> list[dict]:
    out = []
    for name in NAMES:
        c = _counter(conn, account_id, name)
        out.append({"name": name, "limit": int(c["quota_limit"]), "used": int(c["used"]),
                    "reserved": int(c["reserved"]), "resets_at": ts(c["resets_at"])})
    return out
