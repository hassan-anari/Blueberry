"""PH04-AB-M1 R2: the golden local-action vectors the desktop bridge test checks (tests/ui/agent/test_bridge.c) are
exactly what the server computes: request digests (complete identity, EXECUTION_PROTOCOL §12.4) and capability
snapshot digests. A server canonicalisation change makes this fail until the shared file is regenerated with
tools/agent/bridge_golden.py and the desktop test agrees again. No database needed."""
import json
import pathlib

from blueberry_server.agent import local_actions
from blueberry_server.contract import sha256_of

ROOT = pathlib.Path(__file__).resolve().parents[2]
GOLDEN = ROOT / "tests/fixtures/agent_bridge/local_action_golden.json"


def _golden():
    return json.loads(GOLDEN.read_text(encoding="utf-8"))


def test_request_digests_match_server():
    g = _golden()
    assert len(g["requests"]) >= 8
    for v in g["requests"]:
        r = v["request"]
        assert r["digest"] == local_actions.request_digest(r), v["name"]


def test_identity_covers_every_bound_member():
    r = dict(_golden()["requests"][0]["request"])
    base = local_actions.request_digest(r)
    for k, alt in (("account_id", "77777777-7777-4777-8777-777777777778"),
                   ("device_id", "88888888-8888-4888-8888-888888888889"),
                   ("scope", {"workspace_id": r["scope"]["workspace_id"], "brand_id": "33333333-3333-4333-8333-333333333334"}),
                   ("expires_at", "2026-12-10T10:05:01Z"), ("policy_version", "m1.0"), ("op_version", 2),
                   ("inputs", [{"content_id": "9c8b7a6d-5e4f-4d3c-8b2a-1f0e9d8c7b6a", "rev": 1}])):
        assert local_actions.request_digest(dict(r, **{k: alt})) != base, k
    # presentation-only members are outside the identity
    assert local_actions.request_digest(dict(r, conversation_id="66666666-6666-4666-8666-666666666667")) == base


def test_catalogue_digests_match_server():
    for name, c in _golden()["catalogues"].items():
        body = {k: c[k] for k in ("catalogue_version", "policy_version", "ops")}
        assert c["digest"] == sha256_of(body), name
        assert c["policy_version"] == local_actions.POLICY_VERSION


def test_golden_file_is_current():
    import importlib.util
    spec = importlib.util.spec_from_file_location("bridge_golden", ROOT / "tools/agent/bridge_golden.py")
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    assert json.dumps(m.build(), ensure_ascii=False, indent=1) + "\n" == GOLDEN.read_text(encoding="utf-8")
