"""Idempotent execution of automation decisions.

An action key is inserted (UNIQUE) with state SENDING before the provider call.
A duplicate webhook produces the same key and is skipped. An ambiguous send
(timeout/5xx) is recorded as UNKNOWN and never auto-resent: messaging has no
provider-side idempotency key and a duplicate DM to a real person is worse than
a missed one.
"""
from __future__ import annotations

import sqlite3

from .automation import Decision, Event
from .client import InstagramClient
from .clock import Clock
from .errors import ProviderError

SCHEMA = """CREATE TABLE IF NOT EXISTS automation_action(
  idem_key TEXT PRIMARY KEY, rule_id TEXT, rule_version INTEGER, event_key TEXT, action TEXT,
  state TEXT NOT NULL, provider_ref TEXT, reason TEXT, at REAL)"""


class Executor:
    def __init__(self, conn: sqlite3.Connection, clock: Clock, dry_run: bool = False) -> None:
        self.db, self.clock, self.dry_run = conn, clock, dry_run
        self.db.execute(SCHEMA)

    def _claim(self, key: str, d: Decision, ev: Event, action: str, state: str, reason: str) -> bool:
        cur = self.db.execute("INSERT OR IGNORE INTO automation_action VALUES(?,?,?,?,?,?,NULL,?,?)",
                              (key, d.rule_id, d.rule_version, ev.dedupe_key, action, state, reason,
                               self.clock.now()))
        self.db.commit()
        return cur.rowcount == 1

    def _set(self, key: str, state: str, ref: str | None = None, reason: str | None = None) -> None:
        self.db.execute("UPDATE automation_action SET state=?, provider_ref=COALESCE(?, provider_ref), "
                        "reason=COALESCE(?, reason) WHERE idem_key=?", (state, ref, reason, key))
        self.db.commit()

    def execute(self, c: InstagramClient | None, ig_user_id: str, ev: Event, d: Decision,
                texts: dict[str, str]) -> list[tuple[str, str]]:
        """Returns [(action, outcome)]. outcome in SENT|SIMULATED|SUPPRESSED|DUPLICATE|FAILED|UNKNOWN."""
        res: list[tuple[str, str]] = []
        if not d.matched or d.suppressed:
            return res
        for a in d.actions:
            if not a.allowed:
                if self._claim(a.idempotency_key, d, ev, a.action, "SUPPRESSED", a.reason):
                    res.append((a.action, "SUPPRESSED"))
                else:
                    res.append((a.action, "DUPLICATE"))
                continue
            if not self._claim(a.idempotency_key, d, ev, a.action, "SENDING", a.reason):
                res.append((a.action, "DUPLICATE"))
                continue
            if self.dry_run or c is None:
                self._set(a.idempotency_key, "SIMULATED")
                res.append((a.action, "SIMULATED"))
                continue
            try:
                text = texts[a.action]
                if a.action == "private_reply":
                    r = c.send_private_reply(ig_user_id, ev.comment_id or "", text)
                    ref = r.get("message_id")
                elif a.action == "public_reply":
                    ref = c.reply_to_comment(ev.comment_id or "", text)
                else:
                    r = c.send_message(ig_user_id, ev.actor_id or "", {"text": text})
                    ref = r.get("message_id")
                self._set(a.idempotency_key, "SENT", str(ref))
                res.append((a.action, "SENT"))
            except ProviderError as e:
                st = "UNKNOWN" if (e.ambiguous or e.category.value == "TIMEOUT") else "FAILED"
                self._set(a.idempotency_key, st, reason=str(e)[:200])
                res.append((a.action, st))
        return res
