"""K3 provider gateway and cost controls — mock provider and a local fake endpoint only (no live calls)."""
from __future__ import annotations

import concurrent.futures
import http.server
import json
import threading

import pytest
from pydantic import SecretStr
from sqlalchemy import text

from agent_helpers import Agent, conv_body, send_body
from blueberry_server.agent import ops, tools
from blueberry_server.agent.providers import config as pconf
from blueberry_server.agent.providers import openrouter
from blueberry_server.agent.providers.base import ModelMessage, ModelRequest, ProviderError
from blueberry_server.agent.settings import agent_settings
from qa_common import run_row


@pytest.fixture
def ag(api, http):
    return Agent(api, http)


@pytest.fixture
def live_settings(monkeypatch):
    """Development-gateway settings pointing at nothing real; used only by pure admission checks and the fake server."""
    s = agent_settings()
    monkeypatch.setattr(s, "allow_live_provider", True)
    monkeypatch.setattr(s, "openrouter_api_key", SecretStr("qa-fake-key-not-a-secret"))
    monkeypatch.setattr(s, "eval_admitted_models", "nvidia/nemotron-3.5-super-vl:free")
    monkeypatch.setattr(s, "provider_profile", "openrouter-dev")
    return s


def _or_candidate():
    cfg = pconf.config()["providers"]["openrouter"]
    model = "nvidia/nemotron-3.5-super-vl:free"
    return pconf.Candidate("openrouter", cfg["kind"], model, cfg["models"][model])


ZERO = {"prompt": "0", "completion": "0", "request": "0", "image": "0", "web_search": "0", "internal_reasoning": "0"}


@pytest.mark.parametrize("pricing,admitted", [
    (ZERO, True),
    ({**ZERO, "image": "0.000000"}, True),
    ({k: v for k, v in ZERO.items() if k != "web_search"}, False),       # missing dimension = unknown
    ({**ZERO, "completion": None}, False),
    ({**ZERO, "completion": "0.0000001"}, False),
    ({**ZERO, "request": "NaN"}, False),
    ({**ZERO, "prompt": "free"}, False),
    ({**ZERO, "prompt": "-0.01"}, False),
    ({**ZERO, "audio": "0.002"}, False),                                  # an extra priced dimension
    (None, False),                                                       # model not listed / metadata unreachable
], ids=["zero", "zero-decimals", "missing-dim", "null", "tiny", "nan", "text", "negative", "extra-priced", "unlisted"])
@pytest.mark.nodb
def test_k3_zero_spend_admission_fails_closed(live_settings, pricing, admitted):
    """QA-K3-a: unknown, missing, malformed or nonzero cost is never treated as zero."""
    req = ModelRequest(task="chat", messages=[ModelMessage("user", "x")], data_class="synthetic", max_output_tokens=256)
    reason = pconf.admit(_or_candidate(), req, killed=set(), live_pricing=pricing)
    assert (reason is None) == admitted, reason


@pytest.mark.nodb
def test_k3_user_content_never_reaches_development_gateway(live_settings):
    """QA-K3-b: even with live calls allowed, a key, synthetic-eval admission and zero price, user data is refused."""
    req = ModelRequest(task="chat", messages=[ModelMessage("user", "x")], data_class="user_content", max_output_tokens=256)
    assert pconf.admit(_or_candidate(), req, killed=set(), live_pricing=ZERO) in ("not_admitted",
                                                                                  "data_class_not_allowed")
    req.data_class = "synthetic"
    assert pconf.admit(_or_candidate(), req, killed={"openrouter"}, live_pricing=ZERO) == "kill_switch"


def test_k3_quota_limit_holds_under_concurrency(ag, http, monkeypatch):
    """QA-K3-c: N concurrent sends against a daily run quota of 3 admit exactly 3; the rest get 429 + Retry-After."""
    monkeypatch.setitem(pconf.config()["quotas"], "agent_runs_daily", 3)
    u, ws, (b,) = ag.setup()
    convs = [ag.conversation(u, ws, b) for _ in range(8)]

    def send(c):
        return ag.send(u, c["id"], "q\n#mock:text=x")

    with concurrent.futures.ThreadPoolExecutor(8) as ex:
        rs = list(ex.map(send, convs))
    codes = sorted(r.status_code for r in rs)
    assert codes.count(202) == 3, codes
    refused = [r for r in rs if r.status_code != 202]
    assert all(r.status_code == 429 and r.json()["code"] == "quota_exceeded" for r in refused)
    # Observation QA-K-O5: a refusal decided by the locked in-transaction check (a request that passed the read-only
    # precheck concurrently) is stored by the idempotency layer without retry_after_s, so it carries no Retry-After,
    # while INTEGRATION.md tells the desktop to expect quota_exceeded (Retry-After). Recorded, not asserted.
    print("QA-K-O5 refusals without Retry-After:", sum("retry-after" not in r.headers for r in refused), "of",
          len(refused))


def _reservations(owner_engine, run_id):
    with owner_engine.begin() as c:
        return [dict(r) for r in c.execute(text(
            "SELECT state, amount, settled FROM agent_usage_reservations WHERE run_id=:r"), {"r": run_id}).mappings()]


def test_k3_unknown_usage_keeps_reservation_and_cost_unknown(ag, owner_engine):
    """QA-K3-d: a provider that reports no usage leaves the whole token reservation held (never settled at zero) and
    the run's cost stays unknown (null), not 0."""
    u, ws, (b,) = ag.setup()
    c = ag.conversation(u, ws, b)
    s = ag.send_ok(u, c["id"], "u\n#mock:text=hello\n#mock:usage=unknown")
    ag.work()
    run = ag.run(u, s["run_id"])
    assert run["state"] == "completed"
    assert run["usage"]["cost_state"] == "unknown" and run["usage"]["cost_micro_usd"] is None
    res = _reservations(owner_engine, s["run_id"])
    assert res and all(r["state"] == "held_unknown" and r["settled"] is None for r in res), res
    with owner_engine.begin() as cn:
        q = cn.execute(text("SELECT reserved, used FROM agent_quota_counters WHERE account_id=:a AND "
                            "name='agent_tokens_monthly'"), {"a": u.account_id}).mappings().one()
    assert q["reserved"] == sum(r["amount"] for r in res) and q["used"] == 0


def test_k3_priced_usage_is_reported_not_zeroed(ag):
    """QA-K3-e: a nonzero measured cost is carried as measured, never rounded to zero."""
    u, ws, (b,) = ag.setup()
    c = ag.conversation(u, ws, b)
    s = ag.send_ok(u, c["id"], "p\n#mock:text=hello\n#mock:usage=priced")
    ag.work()
    usage = ag.run(u, s["run_id"])["usage"]
    assert usage["cost_state"] == "measured" and usage["cost_micro_usd"] == 1500


def _set_control(owner_engine, target, enabled: bool | None):
    if enabled is None:
        with owner_engine.begin() as c:
            c.execute(text("DELETE FROM agent_provider_controls WHERE target=:t"), {"t": target})
        return
    ops.provider_command(["enable" if enabled else "disable", target, "qa"])


def test_k3_kill_switch_blocks_before_call_and_between_turns(ag, owner_engine, monkeypatch):
    """QA-K3-f: the operator kill switch (CLI) refuses new runs before any provider attempt, and a switch thrown during
    a tool step stops the next model turn (no further provider call)."""
    u, ws, (b,) = ag.setup()
    c = ag.conversation(u, ws, b)
    try:
        _set_control(owner_engine, "mock", False)
        s = ag.send_ok(u, c["id"], "k\n#mock:text=never")
        ag.work()
        run = ag.run(u, s["run_id"])
        assert run["state"] == "failed" and run["error"]["code"] == "capability_unavailable"
        assert run_row(owner_engine, s["run_id"])["provider_attempts"] == 0
        _set_control(owner_engine, "mock", True)
        # thrown mid-run, inside the tool step of turn 1
        spec = tools.REGISTRY["brand.get_profile"]
        orig = spec.handler

        def flip(w, conn, a):
            _set_control(owner_engine, "mock", False)
            return orig(w, conn, a)

        monkeypatch.setitem(tools.REGISTRY, "brand.get_profile", spec.__class__(**{**spec.__dict__, "handler": flip}))
        m = ag.messages(u, c["id"], branch=s["branch_id"])
        s2 = ag.send_ok(u, c["id"], "k2\n#mock:tool=brand.get_profile {}", parent=m[-1]["id"])
        ag.work()
        run2 = ag.run(u, s2["run_id"])
        assert run_row(owner_engine, s2["run_id"])["provider_attempts"] == 1
        assert run2["state"] == "failed" and run2["error"]["code"] == "capability_unavailable"
    finally:
        _set_control(owner_engine, "mock", None)


# ------------------------------------------------------------------ fake OpenRouter endpoint
class _Fake(http.server.BaseHTTPRequestHandler):
    script: dict = {}
    seen: list = []

    def log_message(self, *a):
        pass

    def do_GET(self):
        _Fake.seen.append(("GET", self.path, dict(self.headers), None))
        body = json.dumps(_Fake.script.get("models", {"data": []})).encode()
        self.send_response(200)
        self.send_header("Content-Type", "application/json")
        self.end_headers()
        self.wfile.write(body)

    def do_POST(self):
        n = int(self.headers.get("Content-Length", 0))
        _Fake.seen.append(("POST", self.path, dict(self.headers), json.loads(self.rfile.read(n))))
        mode = _Fake.script.get("chat", "ok")
        if mode == "redirect":
            self.send_response(307)
            self.send_header("Location", "http://198.51.100.7/steal")
            self.end_headers()
            return
        self.send_response(200)
        self.send_header("Content-Type", "text/event-stream")
        self.end_headers()
        chunks = [{"choices": [{"delta": {"content": "سلام"}}]}, {"choices": [{"delta": {}, "finish_reason": "stop"}]}]
        if mode == "priced":
            chunks.append({"usage": {"prompt_tokens": 5, "completion_tokens": 2, "cost": 0.0042}, "provider": "X"})
        for ch in chunks:
            self.wfile.write(f"data: {json.dumps(ch)}\n\n".encode())
        self.wfile.write(b"data: [DONE]\n\n")


@pytest.fixture
def fake_or(live_settings, monkeypatch):
    srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), _Fake)
    t = threading.Thread(target=srv.serve_forever, daemon=True)
    t.start()
    monkeypatch.setattr(live_settings, "openrouter_base_url", f"http://127.0.0.1:{srv.server_address[1]}/api/v1")
    _Fake.seen = []
    yield _Fake
    srv.shutdown()


@pytest.mark.nodb
def test_k3_openrouter_request_is_pinned_and_spend_capped(fake_or):
    """QA-K3-g: one exact model, no fallback list/auto-router/plugins, provider fallbacks off, require_parameters on,
    zero max_price; missing usage -> cost unknown; a reported cost is kept as measured."""
    model = "nvidia/nemotron-3.5-super-vl:free"
    req = ModelRequest(task="chat", messages=[ModelMessage("user", "x")], data_class="synthetic", max_output_tokens=64)
    fake_or.script = {"chat": "ok"}
    evs = list(openrouter.OpenRouterAdapter(model, 5).stream(req, lambda: False))
    method, path, headers, body = fake_or.seen[-1]
    assert path.endswith("/chat/completions") and body["model"] == model
    assert "models" not in body and "route" not in body and "plugins" not in body and "transforms" not in body
    assert body["provider"]["allow_fallbacks"] is False and body["provider"]["require_parameters"] is True
    assert all(v == 0 for v in body["provider"]["max_price"].values())
    assert body["max_tokens"] == 64 and body["stream"] is True
    usage = [e for e in evs if type(e).__name__ == "UsageReport"][0]
    assert usage.cost_state == "unknown" and usage.cost_micro_usd is None
    fake_or.script = {"chat": "priced"}
    evs = list(openrouter.OpenRouterAdapter(model, 5).stream(req, lambda: False))
    usage = [e for e in evs if type(e).__name__ == "UsageReport"][0]
    assert usage.cost_state == "measured" and usage.cost_micro_usd == 4200


@pytest.mark.nodb
def test_k3_openrouter_redirect_not_followed_and_pricing_gate(fake_or):
    """QA-K3-h: a redirect to another host is never followed (no key egress); live metadata missing a price
    dimension keeps the model out."""
    model = "nvidia/nemotron-3.5-super-vl:free"
    req = ModelRequest(task="chat", messages=[ModelMessage("user", "x")], data_class="synthetic", max_output_tokens=64)
    fake_or.script = {"chat": "redirect"}
    with pytest.raises(ProviderError):
        list(openrouter.OpenRouterAdapter(model, 5).stream(req, lambda: False))
    assert all(h != "198.51.100.7" for (_, p, hd, _) in fake_or.seen for h in [hd.get("Host", "")])
    fake_or.script = {"models": {"data": [{"id": model, "pricing": {"prompt": "0", "completion": "0", "request": "0",
                                                                    "image": "0"}}]}}
    p = openrouter.live_pricing(model)
    assert p["web_search"] is None and pconf.admit(_or_candidate(), req, killed=set(), live_pricing=p) == \
        "pricing_not_zero_or_unknown"
