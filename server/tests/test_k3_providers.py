"""K3: provider gateway, zero-spend admission, routing modes, kill switch, durable quotas and usage accounting,
OpenRouter adapter against a local fake endpoint (no credentials, no internet, no live provider call)."""
from __future__ import annotations

import http.server
import json
import threading

import pytest
from sqlalchemy import text

from agent_helpers import Agent
from blueberry_server import db
from blueberry_server.agent.providers import config as pconf, openrouter
from blueberry_server.agent.providers.base import ImageInput, ModelMessage, ModelRequest, ProviderError
from blueberry_server.agent.settings import agent_settings
from helpers import assert_problem, assert_schema


@pytest.fixture
def ag(api, http):
    return Agent(api, http)


def _req(**kw):
    return ModelRequest(task="chat", messages=[ModelMessage("user", "x")], max_output_tokens=512, **kw)


ZERO = {d: "0" for d in pconf.PRICE_DIMENSIONS}


def _cand(model):
    return next(c for m in ("fast", "auto", "advanced") for c in _all() if c.model == model)


def _all():
    cfg = pconf.config()
    return [pconf.Candidate(pid, p["kind"], m, spec) for pid, p in cfg["providers"].items()
            for m, spec in p["models"].items()]


def test_zero_spend_admission_fails_closed(monkeypatch):
    mock = _cand("mock-primary")
    assert pconf.admit(mock, _req(), killed=set()) is None
    priced = pconf.Candidate("mock", "mock", "mock-primary", {**mock.spec, "pricing": {**ZERO, "completion": "0.000001"}})
    assert pconf.admit(priced, _req(), killed=set()) == "pricing_not_zero_or_unknown"
    missing = pconf.Candidate("mock", "mock", "mock-primary", {**mock.spec, "pricing": {"prompt": "0"}})
    assert pconf.admit(missing, _req(), killed=set()) == "pricing_not_zero_or_unknown"
    unknown = pconf.Candidate("mock", "mock", "mock-primary", {**mock.spec, "pricing": None})
    assert pconf.admit(unknown, _req(), killed=set()) == "pricing_not_zero_or_unknown"
    garbage = pconf.Candidate("mock", "mock", "mock-primary", {**mock.spec, "pricing": {**ZERO, "image": "free"}})
    assert pconf.admit(garbage, _req(), killed=set()) == "pricing_not_zero_or_unknown"
    extra = pconf.Candidate("mock", "mock", "mock-primary", {**mock.spec, "pricing": {**ZERO, "audio": "0.5"}})
    assert pconf.admit(extra, _req(), killed=set()) == "pricing_not_zero_or_unknown"
    # capability, parameters, data class, consent, kill switch
    sec = _cand("mock-secondary")
    img = ImageInput("o", "image/png", b"x", "0" * 64, "consent")
    assert pconf.admit(sec, _req(images=[img]), killed=set()) == "capability_unsupported"
    assert pconf.admit(mock, _req(images=[ImageInput("o", "image/png", b"x", "0" * 64, "")]),
                       killed=set()) == "consent_missing"
    assert pconf.admit(mock, _req(), killed={"mock"}) == "kill_switch"
    assert pconf.admit(mock, _req(), killed={"mock/mock-primary"}) == "kill_switch"
    big = _req()
    big.max_output_tokens = 999999
    assert pconf.admit(mock, big, killed=set()) == "output_bound_exceeded"


def test_openrouter_candidates_are_never_admitted_by_default(monkeypatch):
    for m in ("nvidia/nemotron-3.5-super-vl:free", "google/gemma-4-31b-it:free", "google/gemma-4-26b-a4b-it:free"):
        c = _cand(m)
        assert pconf.admit(c, _req(data_class="synthetic"), killed=set(), live_pricing=ZERO) in (
            "provider_disabled", "model_disabled")
    # even with the dev profile and live calls allowed: pending admission, real user data and missing key all refuse
    s = agent_settings()
    monkeypatch.setattr(s, "provider_profile", "openrouter-dev")
    monkeypatch.setattr(s, "allow_live_provider", True)
    c = _cand("nvidia/nemotron-3.5-super-vl:free")
    assert pconf.admit(c, _req(data_class="synthetic"), killed=set(), live_pricing=ZERO) == "not_admitted"
    monkeypatch.setattr(s, "eval_admitted_models", "nvidia/nemotron-3.5-super-vl:free")
    assert pconf.admit(c, _req(data_class="user_content"), killed=set(), live_pricing=ZERO) == "not_admitted"
    assert pconf.admit(c, _req(data_class="synthetic"), killed=set(), live_pricing=ZERO) == "live_provider_not_allowed"
    from pydantic import SecretStr
    monkeypatch.setattr(s, "openrouter_api_key", SecretStr("sk-test-not-real"))
    assert pconf.admit(c, _req(data_class="synthetic"), killed=set(), live_pricing=ZERO) is None
    assert pconf.admit(c, _req(data_class="synthetic"), killed=set(), live_pricing=None) == \
        "pricing_not_zero_or_unknown"
    assert pconf.admit(c, _req(data_class="synthetic"), killed=set(),
                       live_pricing={**ZERO, "request": "0.01"}) == "pricing_not_zero_or_unknown"
    # the optional 26B candidate stays disabled pending admission
    assert pconf.admit(_cand("google/gemma-4-26b-a4b-it:free"), _req(data_class="synthetic"), killed=set(),
                       live_pricing=ZERO) == "model_disabled"
    # no paid model id and no auto router exist in the configuration
    for cand in _all():
        if cand.kind == "openrouter":
            assert cand.model.endswith(":free") and "auto" not in cand.model


def test_modes_are_config_driven():
    assert [c.model for c in pconf.candidates("fast")] == ["mock-secondary", "mock-primary"]
    assert [c.model for c in pconf.candidates("auto")] == ["mock-primary", "mock-secondary"]
    assert [c.model for c in pconf.candidates("advanced")] == ["mock-primary"]


def test_kill_switch_routes_around_and_blocks(ag, http, owner_engine):
    u, ws, (b,) = ag.setup()
    c = ag.conversation(u, ws, b)
    try:
        with owner_engine.begin() as conn:
            conn.execute(text("""INSERT INTO agent_provider_controls (target, enabled, reason, changed_by, changed_at)
                                 VALUES ('mock/mock-primary', false, 'test', 'operator', now())"""))
        s = ag.send_ok(u, c["id"], "ks\n#mock:chars=10")
        ag.work()
        assert ag.run(u, s["run_id"])["model_route"]["route_id"].endswith("mock/mock-secondary")
        with owner_engine.begin() as conn:
            conn.execute(text("""INSERT INTO agent_provider_controls (target, enabled, reason, changed_by, changed_at)
                                 VALUES ('mock', false, 'test', 'operator', now())"""))
        assert http.get("/capabilities").json()["features"]["agent"] == "blocked"
        assert http.get("/agent/capabilities", headers=u.h).json()["state"] == "blocked"
        s2 = ag.send_ok(u, c["id"], "ks2")
        ag.work()
        run = ag.run(u, s2["run_id"])
        assert run["state"] == "failed" and run["error"]["code"] == "capability_unavailable"
    finally:
        with owner_engine.begin() as conn:
            conn.execute(text("DELETE FROM agent_provider_controls"))
    assert http.get("/capabilities").json()["features"]["agent"] == "enabled"


def test_app_role_cannot_flip_the_kill_switch(ag):
    u, ws, (b,) = ag.setup()
    with pytest.raises(Exception):
        with db.scoped(u.account_id) as conn:
            db.exec_(conn, "INSERT INTO agent_provider_controls VALUES ('mock', true, 1, 'x', 'x', now())")


def test_run_quota_is_durable_and_concurrency_safe(ag, http, monkeypatch):
    import concurrent.futures
    u, ws, (b,) = ag.setup()
    c = ag.conversation(u, ws, b)
    monkeypatch.setitem(pconf.config()["quotas"], "agent_runs_daily", 3)
    convs = [ag.conversation(u, ws, b)["id"] for _ in range(6)]

    def go(cid):
        return ag.send(u, cid, "q", generate=True).status_code
    with concurrent.futures.ThreadPoolExecutor(6) as ex:
        codes = list(ex.map(go, convs))
    assert sorted(codes) == [202, 202, 202, 429, 429, 429]
    body = assert_problem(ag.send(u, c["id"], "more"), "quota_exceeded", 429)
    assert body["retry_after_s"] > 0
    # storing a message without generation and reading/exporting history is never blocked by quota
    assert ag.send(u, c["id"], "note", generate=False).status_code == 202
    caps = assert_schema("getAgentCapabilities", http.get("/agent/capabilities", headers=u.h), 200)
    q = {x["name"]: x for x in caps["quotas"]}
    assert q["agent_runs_daily"]["used"] == 3 and q["agent_runs_daily"]["limit"] == 3
    assert caps["paid_fallback"] is False


def test_token_reservations_settle_and_unknown_is_held(ag, http):
    u, ws, (b,) = ag.setup()
    c = ag.conversation(u, ws, b)
    s = ag.send_ok(u, c["id"], "measured\n#mock:chars=40")
    ag.work()
    s2 = ag.send_ok(u, c["id"], "unknown usage\n#mock:chars=40\n#mock:usage=unknown")
    ag.work()
    run2 = ag.run(u, s2["run_id"])
    assert run2["usage"]["cost_state"] == "unknown" and run2["usage"]["cost_micro_usd"] is None
    assert run2["usage"]["input_tokens"] is None                                  # unknown, never zero
    with db.scoped(u.account_id) as conn:
        rows = {r["run_id"]: r for r in db.all_(conn, "SELECT run_id::text, state, amount, settled FROM "
                                                      "agent_usage_reservations WHERE name='agent_tokens_monthly'")}
        ctr = db.one(conn, "SELECT used, reserved FROM agent_quota_counters WHERE name='agent_tokens_monthly'")
    assert rows[s["run_id"]]["state"] == "settled" and rows[s["run_id"]]["settled"] > 0
    assert rows[s2["run_id"]]["state"] == "held_unknown"
    assert int(ctr["reserved"]) == int(rows[s2["run_id"]]["amount"])               # still counted
    s3 = ag.send_ok(u, c["id"], "estimated\n#mock:chars=10\n#mock:usage=estimated")
    ag.work()
    assert ag.run(u, s3["run_id"])["usage"]["cost_state"] == "estimated"
    assert ag.run(u, s3["run_id"])["usage"]["measured"] is False


def test_token_quota_refuses_before_dispatch(ag, http, monkeypatch):
    u, ws, (b,) = ag.setup()
    c = ag.conversation(u, ws, b)
    monkeypatch.setitem(pconf.config()["quotas"], "agent_tokens_monthly", 100)
    s = ag.send_ok(u, c["id"], "too big for the token quota")
    ag.work()
    run = ag.run(u, s["run_id"])
    assert run["state"] == "failed"
    with db.scoped(u.account_id) as conn:
        assert db.one(conn, "SELECT count(*) AS n FROM agent_provider_attempts WHERE run_id=:r",
                      r=s["run_id"])["n"] == 0


# ------------------------------------------------------------------ OpenRouter adapter vs a local fake endpoint
class _Fake(http.server.BaseHTTPRequestHandler):
    script: list = []
    seen: list = []

    def log_message(self, *a):
        pass

    def do_GET(self):
        self.seen.append(("GET", self.path, dict(self.headers), None))
        body = json.dumps({"data": [{"id": "nvidia/nemotron-3.5-super-vl:free",
                                     "pricing": {"prompt": "0", "completion": "0", "request": "0", "image": "0",
                                                 "web_search": "0", "internal_reasoning": "0"}},
                                    {"id": "google/gemma-4-31b-it:free", "pricing": {"prompt": "0"}}]}).encode()
        self.send_response(200)
        self.send_header("content-type", "application/json")
        self.send_header("content-length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def do_POST(self):
        n = int(self.headers["content-length"])
        self.seen.append(("POST", self.path, dict(self.headers), json.loads(self.rfile.read(n))))
        status, frames, hdrs = self.script.pop(0)
        self.send_response(status)
        for k, v in hdrs.items():
            self.send_header(k, v)
        self.send_header("content-type", "text/event-stream")
        self.end_headers()
        for f in frames:
            self.wfile.write(f.encode())
            self.wfile.flush()


@pytest.fixture
def fake_openrouter(monkeypatch):
    srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), _Fake)
    t = threading.Thread(target=srv.serve_forever, daemon=True)
    t.start()
    from pydantic import SecretStr
    s = agent_settings()
    monkeypatch.setattr(s, "openrouter_base_url", f"http://127.0.0.1:{srv.server_address[1]}/api/v1")
    monkeypatch.setattr(s, "openrouter_api_key", SecretStr("sk-fake-test-key"))
    _Fake.script, _Fake.seen = [], []
    yield _Fake
    srv.shutdown()


def _sse(*objs):
    return [f"data: {json.dumps(o)}\n\n" for o in objs] + ["data: [DONE]\n\n"]


def test_openrouter_adapter_stream_tools_usage_and_guards(fake_openrouter):
    fake_openrouter.script.append((200, [": keep-alive\n\n"] + _sse(
        {"choices": [{"delta": {"content": "سلام "}}]},
        {"choices": [{"delta": {"content": "دنیا"}}]},
        {"choices": [{"delta": {"tool_calls": [{"index": 0, "id": "c1", "function": {"name": "memory.search",
                                                                                    "arguments": "{\"query\":"}}]}}]},
        {"choices": [{"delta": {"tool_calls": [{"index": 0, "function": {"arguments": "\"x\"}"}}]},
                      "finish_reason": "tool_calls"}]},
        {"choices": [], "usage": {"prompt_tokens": 12, "completion_tokens": 7, "cost": 0}, "provider": "Upstream"}),
        {}))
    a = openrouter.OpenRouterAdapter("nvidia/nemotron-3.5-super-vl:free", 10)
    req = ModelRequest(task="tool_workflow", messages=[ModelMessage("system", "p"), ModelMessage("user", "hi")],
                       tools=[{"name": "memory.search", "description": "d", "parameters": {"type": "object"}}],
                       max_output_tokens=100, data_class="synthetic")
    evs = list(a.stream(req, lambda: False))
    kinds = [type(e).__name__ for e in evs]
    assert kinds == ["TextDelta", "TextDelta", "ToolCallRequest", "UsageReport", "Finish"]
    assert evs[2].arguments == {"query": "x"} and evs[3].cost_state == "zero" and evs[3].measured
    method, path, headers, body = fake_openrouter.seen[-1]
    assert path == "/api/v1/chat/completions" and headers["Authorization"] == "Bearer sk-fake-test-key"
    assert body["model"] == "nvidia/nemotron-3.5-super-vl:free" and body["stream"] is True
    assert body["provider"] == {"allow_fallbacks": False, "require_parameters": True,
                                "max_price": {"prompt": 0, "completion": 0, "request": 0, "image": 0}}
    assert "models" not in body and "plugins" not in body and "transforms" not in body
    assert body["usage"] == {"include": True}


def test_openrouter_errors_are_classified_and_sanitised(fake_openrouter):
    a = openrouter.OpenRouterAdapter("nvidia/nemotron-3.5-super-vl:free", 10)
    req = ModelRequest(task="chat", messages=[ModelMessage("user", "x")], data_class="synthetic")
    for status, cls in ((429, "rate_limited"), (402, "quota"), (503, "unavailable"), (413, "context_too_large")):
        fake_openrouter.script.append((status, ["{\"error\":{\"message\":\"upstream secret detail\"}}"],
                                       {"retry-after": "17"}))
        with pytest.raises(ProviderError) as e:
            list(a.stream(req, lambda: False))
        assert e.value.cls == cls and "secret" not in str(e.value)
        if cls == "rate_limited":
            assert e.value.retry_after_s == 17 and e.value.retryable
        if cls == "quota":
            assert not e.value.retryable                      # never buys credits / never falls back to paid
    # an error after visible output is marked partial
    fake_openrouter.script.append((200, _sse({"choices": [{"delta": {"content": "a"}}]},
                                             {"error": {"code": 502, "message": "x"}}), {}))
    with pytest.raises(ProviderError) as e:
        list(a.stream(req, lambda: False))
    assert e.value.effect == "partial_output"
    # cancellation stops reading
    fake_openrouter.script.append((200, _sse(*[{"choices": [{"delta": {"content": "z"}}]}] * 50), {}))
    evs = list(a.stream(req, lambda: True))
    assert type(evs[-1]).__name__ == "Finish" and evs[-1].reason == "cancelled"
    # missing usage is unknown, not zero
    fake_openrouter.script.append((200, _sse({"choices": [{"delta": {"content": "z"}, "finish_reason": "stop"}]}), {}))
    evs = list(a.stream(req, lambda: False))
    u = [e for e in evs if type(e).__name__ == "UsageReport"][0]
    assert u.cost_state == "unknown" and u.cost_micro_usd is None


def test_openrouter_live_pricing_fails_closed(fake_openrouter):
    p = openrouter.live_pricing("nvidia/nemotron-3.5-super-vl:free")
    assert pconf.zero_priced(p)
    partial = openrouter.live_pricing("google/gemma-4-31b-it:free")
    assert not pconf.zero_priced(partial)                       # omitted dimensions are unknown
    assert openrouter.live_pricing("not/listed:free") is None


def test_no_provider_credentials_in_repository():
    import pathlib
    import re
    root = pathlib.Path(__file__).resolve().parents[2]
    pat = re.compile(r"sk-or-v1-[0-9a-f]{20,}|OPENROUTER_API_KEY\s*=\s*\S{8,}")
    for p in list((root / "server").rglob("*.py")) + list((root / "server").rglob("*.json")) + \
            list((root / ".github").rglob("*.yml")):
        assert not pat.search(p.read_text(encoding="utf-8", errors="ignore")), p
