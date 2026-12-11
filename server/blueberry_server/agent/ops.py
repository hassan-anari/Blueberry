"""Operator-only provider controls and redacted diagnostics (PROVIDER_OPERATIONS.md "Minimal admin control plane").

No public or desktop route exists (the accepted contract defines none for Phase 04): the kill switch is changed only
with the operator CLI under the owner role, revision-incremented and audited, and every admission and every provider
call re-reads it. Output is redacted: provider ids, model ids, enabled state, revision, reason, change time; never a
secret, prompt or tenant datum."""
from __future__ import annotations

import json
import re

from sqlalchemy import create_engine, text

from ..config import settings
from ..problems import utcnow
from .providers.config import config, config_version

TARGET = re.compile(r"^[a-z][a-z0-9_-]{0,31}(/[A-Za-z0-9._:/-]{1,127})?$")


def provider_command(argv: list[str]) -> str:
    action = argv[0] if argv else "status"
    eng = create_engine(settings().migration_database_url, future=True)
    try:
        with eng.begin() as c:
            if action in ("disable", "enable"):
                target = argv[1]
                if not TARGET.match(target):
                    raise SystemExit("invalid target")
                reason = (" ".join(argv[2:]) or action)[:500]
                c.execute(text("""INSERT INTO agent_provider_controls (target, enabled, reason, changed_by, changed_at)
                                  VALUES (:t, :e, :r, 'operator-cli', :n)
                                  ON CONFLICT (target) DO UPDATE SET enabled=:e, reason=:r, changed_by='operator-cli',
                                      changed_at=:n, revision=agent_provider_controls.revision + 1"""),
                          {"t": target, "e": action == "enable", "r": reason, "n": utcnow()})
                c.execute(text("""INSERT INTO audit_log (at, action, target_kind, outcome)
                                  VALUES (:n, :a, 'provider_control', 'ok')"""),
                          {"n": utcnow(), "a": f"agent.provider.{action}"})
            rows = [dict(r._mapping) for r in c.execute(text(
                "SELECT target, enabled, revision, reason, changed_at FROM agent_provider_controls ORDER BY target"))]
    finally:
        eng.dispose()
    cfg = config()
    return json.dumps({"config_version": config_version(), "policy": cfg["policy"],
                       "providers": {pid: {"enabled": p["enabled"],
                                           "models": {m: {"enabled": s["enabled"], "admission": s["admission"]}
                                                      for m, s in p["models"].items()}}
                                     for pid, p in cfg["providers"].items()},
                       "runtime_controls": [{**r, "changed_at": r["changed_at"].isoformat()} for r in rows]},
                      ensure_ascii=False, indent=1)
