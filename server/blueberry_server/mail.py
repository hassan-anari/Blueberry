"""Outbound account mail (verification, recovery) — deterministic test delivery only.

Phase 03 has NO real email provider: no SMTP, no API, no network. With BLUEBERRY_MAIL_DELIVERY=capture the message
(purpose and single-use code) is written to dev_mail_capture so tests and a local developer can read it; with
'disabled' it is dropped. Selecting and authorising a real provider is a separate, gated decision."""
from __future__ import annotations

from . import db
from .config import settings
from .problems import utcnow


def deliver(conn, to_email: str, purpose: str, code: str, account_id: str | None) -> None:
    if settings().mail_delivery != "capture":
        return
    db.exec_(conn, """INSERT INTO dev_mail_capture (to_email, purpose, code, created_at, account_id)
                      VALUES (:e, :p, :c, :t, :a)""", e=to_email, p=purpose, c=code, t=utcnow(), a=account_id)


def consume(conn, purpose: str, code: str) -> None:
    db.exec_(conn, "DELETE FROM dev_mail_capture WHERE purpose=:p AND code=:c", p=purpose, c=code)
