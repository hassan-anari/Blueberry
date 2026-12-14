"""Shared helpers of the independent suite (no reviewed code is modified)."""
from __future__ import annotations

import re

from sqlalchemy import text

from agent_helpers import Agent  # author helper: HTTP client wrappers only (send/run/messages/events)
from helpers import new_id, op_create

FACTS_LINE = re.compile(r"- approved_facts: (.*)")


class Crash(BaseException):
    """Simulates a worker process dying: a BaseException escapes Worker.execute and jobs.run_once without any failure
    bookkeeping (both only catch Exception), leaving the job leased and the run exactly as the crash left them."""


def setup(ag: Agent, brands: int = 1):
    u, ws, bids = ag.setup(brands=brands)
    return u, ws, bids


def expire_job_lease(owner_engine, run_id: str) -> None:
    with owner_engine.begin() as c:
        c.execute(text("UPDATE jobs SET lease_until = now() - interval '1 second', run_after = now() - interval '1 second' "
                       "WHERE payload->>'run_id' = :r"), {"r": run_id})


def job_of(owner_engine, run_id: str) -> dict:
    with owner_engine.begin() as c:
        return dict(c.execute(text("SELECT state, attempt, max_attempts FROM jobs WHERE payload->>'run_id' = :r"),
                              {"r": run_id}).mappings().one())


def run_row(owner_engine, run_id: str) -> dict:
    with owner_engine.begin() as c:
        return dict(c.execute(text("SELECT * FROM agent_runs WHERE id = :r"), {"r": run_id}).mappings().one())


def output_text(ag, u, cid, branch) -> str:
    msgs = ag.messages(u, cid, branch=branch)
    out = msgs[-1]
    assert out["role"] == "assistant", out
    return "".join(b["payload"].get("text", "") for b in out["blocks"] if b["kind"] == "markdown")


def approved_facts_seen(reply: str) -> set[str]:
    m = FACTS_LINE.search(reply)
    assert m, reply
    return set() if m.group(1).strip() == "none" else {x.strip() for x in m.group(1).split(",")}


def content_item(api, u, ws, b, title="ریل آزمایشی") -> tuple[str, dict]:
    from helpers import content
    cid = new_id()
    data = content(title)
    r = api.push(u, ws, b, [op_create("content_item", cid, data)])
    assert r.status_code == 200 and r.json()["results"][0]["status"] == "accepted", r.text
    return cid, data


def head(owner_engine, kind: str, eid: str) -> dict:
    with owner_engine.begin() as c:
        return dict(c.execute(text("SELECT rev, sha256, data, deleted_at FROM entity_heads WHERE kind=:k AND id=:i"),
                              {"k": kind, "i": eid}).mappings().one())
