#!/usr/bin/env python3
"""PH04-AB-M1: golden local-action vectors shared by the server and the desktop bridge.

Generates tests/fixtures/agent_bridge/local_action_golden.json from the SERVER's own canonicalisation
(blueberry_server.contract.sha256_of via agent.local_actions.request_digest and the catalogue digest rule), so
the desktop test (tests/ui/agent/test_bridge.c) proves byte-for-byte digest agreement with the server and the
server test (server/tests/test_m1_bridge_golden.py) proves the file is still what the server computes.
usage: bridge_golden.py [--check]   (run from the repository root; needs the server requirements)"""
import json, sys, pathlib
ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "server"))
from blueberry_server.contract import sha256_of  # noqa: E402
from blueberry_server.agent.local_actions import request_digest  # noqa: E402

OUT = ROOT / "tests/fixtures/agent_bridge/local_action_golden.json"
A, R, C = "44444444-4444-4444-8444-444444444444", "55555555-5555-4555-8555-555555555555", "66666666-6666-4666-8666-666666666666"
SCOPE = {"workspace_id": "22222222-2222-4222-8222-222222222222", "brand_id": "33333333-3333-4333-8333-333333333333"}
ACC, DEV = "77777777-7777-4777-8777-777777777777", "88888888-8888-4888-8888-888888888888"


def catalogue(ops):
    body = {"catalogue_version": "core-1.0.0", "policy_version": "m1.1",
            "ops": [{"op": o, "op_version": 1, "state": s, "reason": r} for o, s, r in ops]}
    return dict(body, digest=sha256_of(body))


CAT_M1 = catalogue([("ui.navigate", "ready", None),
                    ("director.render_preview", "not_installed", "module_not_installed"),
                    ("asr.transcribe", "not_installed", "module_not_installed"),
                    ("subtitle.draft_from_media", "not_installed", "module_not_installed"),
                    ("render.export", "not_installed", "module_not_installed")])
CAT_NAV_OFF = catalogue([("ui.navigate", "unavailable", "navigation_unavailable"),
                         ("director.render_preview", "not_installed", "module_not_installed"),
                         ("asr.transcribe", "not_installed", "module_not_installed"),
                         ("subtitle.draft_from_media", "not_installed", "module_not_installed"),
                         ("render.export", "not_installed", "module_not_installed")])


def req(name, args, expires="2026-12-10T10:05:00Z", inputs=(), action=A, op="ui.navigate", policy="m1.1"):
    r = {"action_id": action, "run_id": R, "conversation_id": C, "scope": SCOPE, "account_id": ACC, "device_id": DEV,
         "op": op, "op_version": 1, "args": args, "inputs": list(inputs),
         "catalogue_digest": CAT_M1["digest"], "policy_version": policy, "requires_confirmation": "confirm",
         "expires_at": expires}
    r["digest"] = request_digest(r)
    return {"name": name, "request": r}


def build():
    vec = [
        req("contract_example_plan04", {"route_id": "PLAN-04", "params": {"id": "9c8b7a6d-5e4f-4d3c-8b2a-1f0e9d8c7b6a"},
                                        "focus_anchor": None}),
        req("settings_no_params", {"route_id": "SET-01", "params": {}, "focus_anchor": None}),
        req("persian_anchor_and_rev", {"route_id": "SUB-02", "params": {"id": "9c8b7a6d-5e4f-4d3c-8b2a-1f0e9d8c7b6a",
                                                                       "rev": 7, "panel": "زیرنویس"},
                                       "focus_anchor": "بخش‌ها/€"}),
        req("fractional_expiry_and_inputs", {"route_id": "PLAN-04", "params": {}, "focus_anchor": None},
            expires="2026-12-10T10:05:00.250Z",
            inputs=[{"content_id": "9c8b7a6d-5e4f-4d3c-8b2a-1f0e9d8c7b6a", "rev": 3}],
            action="44444444-4444-4444-8444-444444444445"),
        # gate refusal vectors (valid digests; the desktop must refuse them for the stated reason)
        req("refuse_policy_old", {"route_id": "SET-02", "params": {}, "focus_anchor": None}, policy="m1.0",
            action="44444444-4444-4444-8444-444444444446"),
        req("refuse_engine_op", {"media_id": "9c8b7a6d-5e4f-4d3c-8b2a-1f0e9d8c7b6a"}, op="asr.transcribe",
            action="44444444-4444-4444-8444-444444444447"),
        req("refuse_bad_route", {"route_id": "plan-4", "params": {}, "focus_anchor": None},
            action="44444444-4444-4444-8444-444444444448"),
        req("available_set02", {"route_id": "SET-02", "params": {}, "focus_anchor": None},
            action="44444444-4444-4444-8444-444444444449"),
    ]
    return {"schema": "blueberry.agent_bridge.golden.v1",
            "generated_by": "tools/agent/bridge_golden.py (server canonicalisation)",
            "catalogues": {"m1_default": CAT_M1, "m1_navigation_unavailable": CAT_NAV_OFF},
            "requests": vec}


if __name__ == "__main__":
    text = json.dumps(build(), ensure_ascii=False, indent=1) + "\n"
    if "--check" in sys.argv:
        ok = OUT.read_text(encoding="utf-8") == text
        print("golden up to date" if ok else "golden STALE")
        sys.exit(0 if ok else 1)
    OUT.parent.mkdir(parents=True, exist_ok=True)
    OUT.write_text(text, encoding="utf-8")
    print(OUT)
