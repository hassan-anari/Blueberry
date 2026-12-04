"""Measure assembled-context sizes for each tool using fixtures (deterministic).

Measured quantity: characters and *estimated* tokens of the exact prompt the
orchestrator builds. Token counts use the heuristic in persian.estimate_tokens
(NOT a vendor tokenizer). Output-token figures come from the mock reference
outputs and are likewise estimates. Writes evidence/context_measurements.json.
"""
import json
import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT)); sys.path.insert(0, str(ROOT / "tests"))
from conftest import Env, load  # noqa: E402
from blueberry_intel.context import UntrustedItem  # noqa: E402
from blueberry_intel.persian import estimate_tokens  # noqa: E402
from blueberry_intel.providers import ToolCall  # noqa: E402


def main():
    env = Env(); m = load("mock_outputs.json")
    refs = [UntrustedItem(source_type="user_reference", source_ref=f"ref-{i}", retrieved_at="2026-12-04",
                          text="کپشن مرجع: نکته‌ای درباره دم‌آوری قهوه در خانه با وسایل ساده و ارزان. " * 3)
            for i in range(5)]
    env.primary.script("ideas.generate", m["ideas_3"]).script("script.create", m["script_good"]) \
        .script("caption.prepare", m["caption"]).script("location.analyze", m["assessment"]) \
        .script("ideas.generate", m["ideas_13"])
    runs = [("ideas.generate(3) +5 refs", ToolCall("generate_ideas", {"count": 3}), refs),
            ("script.create", ToolCall("create_or_revise_script", {"content_id": "c-001", "target_seconds": 30}), []),
            ("caption.prepare", ToolCall("prepare_caption", {"content_id": "c-001"}), []),
            ("location.analyze (text part only)", ToolCall("analyze_location", {"location_id": "loc-corner",
             "image_refs": ["loc-corner.jpg"], "consent_id": "c"}), []),
            ("create_30_day_plan (13 slots)", ToolCall("create_30_day_plan", {"start": "2026-12-05"}), [])]
    out = []
    for name, call, unt in runs:
        n0 = len(env.primary.calls)
        r = env.agent.execute(env.owner_a, "b-narenj", call, untrusted=unt)
        reqs = env.primary.calls[n0:]
        out.append({"run": name, "status": r.status, "model_calls": len(reqs),
                    "prompt_chars": sum(len(q.user) for q in reqs),
                    "est_input_tokens": sum(estimate_tokens(q.user) for q in reqs),
                    "est_output_tokens": estimate_tokens(json.dumps(r.output, ensure_ascii=False)) if r.output else 0})
    p = ROOT / "evidence" / "context_measurements.json"
    p.write_text(json.dumps({"method": "heuristic token estimate (Perso-Arabic 2.5 chars/token, other 4); not vendor tokenizer",
                             "runs": out}, ensure_ascii=False, indent=1), encoding="utf-8")
    print(json.dumps(out, ensure_ascii=False, indent=1))


if __name__ == "__main__":
    main()
