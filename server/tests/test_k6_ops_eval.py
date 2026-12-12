"""K6: operator kill-switch CLI (owner role, audited, redacted) and the evaluation harness (CI-safe modes; live
modes refuse without every owner gate)."""
from __future__ import annotations

import json
import os
import subprocess
import sys

from sqlalchemy import text

SERVER = os.path.dirname(os.path.dirname(__file__))


def _run(*args):
    return subprocess.run([sys.executable, *args], cwd=SERVER, capture_output=True, text=True, timeout=60)


def test_operator_cli_kill_switch(owner_engine, http, api):
    try:
        r = _run("-m", "blueberry_server.cli", "agent-provider", "disable", "mock", "incident drill")
        assert r.returncode == 0, r.stderr
        out = json.loads(r.stdout)
        assert out["runtime_controls"][0]["target"] == "mock" and out["runtime_controls"][0]["enabled"] is False
        assert "key" not in r.stdout.lower() or "openrouter_api_key" not in r.stdout.lower()
        assert http.get("/capabilities").json()["features"]["agent"] == "blocked"
        r = _run("-m", "blueberry_server.cli", "agent-provider", "enable", "mock")
        assert json.loads(r.stdout)["runtime_controls"][0]["revision"] == 2
        assert http.get("/capabilities").json()["features"]["agent"] == "enabled"
        with owner_engine.begin() as c:
            n = c.execute(text("SELECT count(*) FROM audit_log WHERE action LIKE 'agent.provider.%'")).scalar()
        assert n == 2
    finally:
        with owner_engine.begin() as c:
            c.execute(text("DELETE FROM agent_provider_controls"))


def test_eval_harness_modes():
    r = _run("scripts/agent_eval.py", "--mode", "checker")
    assert r.returncode == 0 and json.loads(r.stdout)["checker_valid"] is True
    r = _run("scripts/agent_eval.py", "--mode", "plumbing")
    assert r.returncode == 0 and json.loads(r.stdout)["ok"] is True
    r = _run("scripts/agent_eval.py", "--mode", "smoke", "--confirm-synthetic-only")
    rep = json.loads(r.stdout)
    assert r.returncode == 2 and rep["status"] == "REFUSED" and rep["missing_gates"]
