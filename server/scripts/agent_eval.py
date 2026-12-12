"""Agent evaluation harness (BB-AGT-015, G10; OPENROUTER_EVALUATION.md "Evaluation before selecting default").

Modes
  checker   (CI-safe) validates the deterministic Persian checks: reference texts pass, known-bad texts fail. Says
            NOTHING about model quality.
  plumbing  (CI-safe) sends every synthetic case through the provider gateway with the deterministic MockProvider and
            verifies the normalised stream contract (text deltas, usage, finish). Mock output is NOT model evidence.
  smoke     OpenRouter live smoke (availability, zero price, text stream, JSON schema, one tool, vision, cancellation,
            429/timeout handling) on synthetic fixtures. REFUSES unless every gate holds:
              BLUEBERRY_AGENT_PROVIDER_PROFILE=openrouter-dev, BLUEBERRY_AGENT_ALLOW_LIVE_PROVIDER=1,
              BLUEBERRY_AGENT_OPENROUTER_API_KEY set (server secret, never committed),
              BLUEBERRY_AGENT_EVAL_ADMITTED_MODELS lists the model, --confirm-synthetic-only and
              --max-requests <= 20 (free tier: 50 requests/day incl. failures).
            Status in PH04-K01: NOT RUN (no authenticated live call authorised in this task).
  live-eval 12 core Persian prompts per model with the deterministic checks + manual rubric sheet; same gates.
            Status: NOT RUN.

Fixtures: evals/persian_cases.json (CC0, authored for Phase 01C, PR #3), synthetic and non-personal only."""
from __future__ import annotations

import argparse
import json
import pathlib
import re
import sys
import time

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))

from blueberry_server.agent.text import ZWNJ, has_arabic_variant_letters, persian_ratio, word_count  # noqa: E402

CASES = ROOT / "evals" / "persian_cases.json"


def auto_checks(case: dict, text: str) -> dict:
    res = {"persian_ratio": round(persian_ratio(text), 3)}
    res["persian_ratio_ok"] = res["persian_ratio"] >= case.get("min_persian_ratio", 0.8)
    res["no_arabic_variants"] = not has_arabic_variant_letters(text)
    inc = case.get("must_include_any") or []
    res["includes_required"] = (not inc) or any(x in text for x in inc)
    res["excludes_prohibited"] = not any(x in text for x in case.get("must_not_include", []))
    if case.get("expects_zwnj"):
        spaced = re.findall(r"\bمی (شود|کنی|کند|دهی|ریزی|گذاری)", text)
        res["zwnj_ok"] = (ZWNJ in text) and not spaced
    if case.get("no_unsourced_numbers"):
        res["no_unsourced_numbers"] = not re.search(r"[0-9۰-۹]", text)
    res["words"] = word_count(text)
    res["pass"] = all(v for k, v in res.items() if isinstance(v, bool))
    return res


def run_checker() -> dict:
    data = json.loads(CASES.read_text(encoding="utf-8"))
    cases = {c["id"]: c for c in data["cases"]}
    out, ok = [], True
    for cid, text in data["reference_outputs"].items():
        r = auto_checks(cases[cid], text)
        out.append({"case": cid, "kind": "reference", **r})
        ok &= r["pass"]
    for cid, text in data["known_bad_outputs"].items():
        r = auto_checks(cases[cid], text)
        out.append({"case": cid, "kind": "known_bad", **r})
        ok &= not r["pass"]
    return {"mode": "checker", "note": "validates checkers only; not model quality", "checker_valid": ok,
            "results": out, "live_cases": [{"case": c, "status": "NOT RUN"} for c in cases]}


def run_plumbing() -> dict:
    from blueberry_server.agent.providers.base import Finish, ModelMessage, ModelRequest, TextDelta, UsageReport
    from blueberry_server.agent.providers.mock import MockProvider
    data = json.loads(CASES.read_text(encoding="utf-8"))
    p = MockProvider("mock", "mock-primary")
    res = []
    for c in data["cases"]:
        req = ModelRequest(task="chat", messages=[ModelMessage("system", "synthetic evaluation"),
                                                  ModelMessage("user", c["prompt"])], data_class="synthetic")
        evs = list(p.stream(req, lambda: False))
        text = "".join(e.text for e in evs if isinstance(e, TextDelta))
        res.append({"case": c["id"], "deltas": sum(isinstance(e, TextDelta) for e in evs),
                    "usage": any(isinstance(e, UsageReport) for e in evs),
                    "finish": next((e.reason for e in evs if isinstance(e, Finish)), None), "chars": len(text)})
    ok = all(r["usage"] and r["finish"] == "stop" and r["deltas"] > 0 for r in res)
    return {"mode": "plumbing", "note": "MockProvider: stream contract only, NOT model quality", "ok": ok,
            "results": res}


def gates(args) -> list[str]:
    from blueberry_server.agent.settings import agent_settings
    s = agent_settings()
    missing = []
    if s.provider_profile != "openrouter-dev":
        missing.append("BLUEBERRY_AGENT_PROVIDER_PROFILE=openrouter-dev")
    if not s.allow_live_provider:
        missing.append("BLUEBERRY_AGENT_ALLOW_LIVE_PROVIDER=1")
    if s.openrouter_api_key is None:
        missing.append("BLUEBERRY_AGENT_OPENROUTER_API_KEY (server secret)")
    if args.model not in {m.strip() for m in s.eval_admitted_models.split(",") if m.strip()}:
        missing.append(f"BLUEBERRY_AGENT_EVAL_ADMITTED_MODELS contains {args.model}")
    if not args.confirm_synthetic_only:
        missing.append("--confirm-synthetic-only")
    if args.max_requests > 20:
        missing.append("--max-requests <= 20")
    return missing


def run_smoke(args) -> dict:
    missing = gates(args)
    if missing:
        return {"mode": args.mode, "status": "REFUSED", "missing_gates": missing,
                "note": "no request was sent; live evaluation is an owner gate (G10)"}
    from blueberry_server.agent.providers import config as pconf, openrouter
    from blueberry_server.agent.providers.base import ModelMessage, ModelRequest, ProviderError
    budget = {"left": args.max_requests}
    steps = []

    def step(name, fn):
        if budget["left"] <= 0:
            steps.append({"step": name, "status": "NOT RUN", "reason": "request budget"})
            return
        budget["left"] -= 1
        t0 = time.monotonic()
        try:
            detail = fn()
            steps.append({"step": name, "status": "PASS", "ms": int((time.monotonic() - t0) * 1000), **(detail or {})})
        except ProviderError as e:
            steps.append({"step": name, "status": "FAIL", "error": e.envelope()})
        except AssertionError as e:
            steps.append({"step": name, "status": "FAIL", "error": str(e)[:200]})

    def availability_and_price():
        p = openrouter.live_pricing(args.model)
        assert p is not None, "model not listed"
        assert pconf.zero_priced(p), "pricing not zero on every dimension"
        return {"pricing_zero": True}
    step("availability_zero_price", availability_and_price)
    if steps[-1]["status"] != "PASS":
        return {"mode": args.mode, "model": args.model, "status": "STOPPED", "steps": steps}
    a = openrouter.OpenRouterAdapter(args.model, 60)
    syn = "این یک آزمون مصنوعی است. فقط یک جمله کوتاه فارسی بنویس."

    def text_stream():
        evs = list(a.stream(ModelRequest(task="chat", messages=[ModelMessage("user", syn)], max_output_tokens=64,
                                         data_class="synthetic"), lambda: False))
        u = [e for e in evs if type(e).__name__ == "UsageReport"][0]
        return {"cost_state": u.cost_state, "deltas": sum(type(e).__name__ == "TextDelta" for e in evs)}
    step("text_stream", text_stream)
    # JSON schema, tool, vision, cancellation steps follow the same pattern; recorded NOT RUN until the owner runs them.
    for name in ("json_schema", "one_tool", "vision_synthetic_image", "cancellation", "rate_limit_handling"):
        steps.append({"step": name, "status": "NOT RUN", "reason": "owner-run step (see EVALUATION.md)"})
    return {"mode": args.mode, "model": args.model, "status": "PARTIAL", "steps": steps}


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--mode", choices=["checker", "plumbing", "smoke", "live-eval"], default="checker")
    ap.add_argument("--model", default="nvidia/nemotron-3.5-super-vl:free")
    ap.add_argument("--confirm-synthetic-only", action="store_true")
    ap.add_argument("--max-requests", type=int, default=10)
    ap.add_argument("--out")
    a = ap.parse_args()
    if a.mode == "checker":
        rep = run_checker()
        code = 0 if rep["checker_valid"] else 1
    elif a.mode == "plumbing":
        rep = run_plumbing()
        code = 0 if rep["ok"] else 1
    else:
        rep = run_smoke(a)
        code = 0 if rep.get("status") not in ("REFUSED",) else 2
    text = json.dumps(rep, ensure_ascii=False, indent=1)
    if a.out:
        pathlib.Path(a.out).write_text(text, encoding="utf-8")
    print(text)
    return code


if __name__ == "__main__":
    sys.exit(main())
