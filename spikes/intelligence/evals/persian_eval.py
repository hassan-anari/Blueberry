"""Persian evaluation harness (BB-AGT-015, G10).

Modes:
  --mode checker   (CI) validates that automatic checks pass reference texts and
                   fail known-bad texts. Says NOTHING about model quality.
  --mode live      runs each case against configured live adapters. Requires
                   BLUEBERRY_LIVE_EVAL=1 + credentials + owner-approved budget.
                   Status in Phase 01C: NOT RUN (no lawful/eligible credentials).
Manual rubric scores must be entered by native Persian reviewers; automatic checks
are necessary, not sufficient.
"""
from __future__ import annotations

import argparse
import json
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from blueberry_intel.persian import (ZWNJ, has_arabic_variant_letters, persian_ratio,  # noqa: E402
                                     word_count)

COMMON_ZWNJ_WORDS = re.compile(r"(می|نمی)\s?(شود|کنی|کند|گیری|دهی|خواهی|ریزی|گذاری)|ها(ی|یی)?\b")


def auto_checks(case: dict, text: str) -> dict:
    res = {}
    res["persian_ratio"] = round(persian_ratio(text), 3)
    res["persian_ratio_ok"] = res["persian_ratio"] >= case.get("min_persian_ratio", 0.8)
    res["no_arabic_variants"] = not has_arabic_variant_letters(text)
    inc = case.get("must_include_any") or []
    res["includes_required"] = (not inc) or any(x in text for x in inc)
    res["excludes_prohibited"] = not any(x in text for x in case.get("must_not_include", []))
    if case.get("expects_zwnj"):
        # If verb prefixes appear, they should be joined with ZWNJ rather than space/none.
        spaced = re.findall(r"\bمی (شود|کنی|کند|دهی|ریزی|گذاری)", text)
        res["zwnj_ok"] = (ZWNJ in text) and not spaced
    if case.get("no_unsourced_numbers"):
        res["no_unsourced_numbers"] = not re.search(r"[0-9۰-۹]", text)
    res["words"] = word_count(text)
    res["pass"] = all(v for k, v in res.items() if isinstance(v, bool))
    return res


def run_checker(path: pathlib.Path) -> dict:
    data = json.loads(path.read_text(encoding="utf-8"))
    cases = {c["id"]: c for c in data["cases"]}
    report = {"mode": "checker", "note": "validates checkers only; not model quality", "results": []}
    ok = True
    for cid, text in data["reference_outputs"].items():
        r = auto_checks(cases[cid], text)
        report["results"].append({"case": cid, "kind": "reference", **r})
        ok &= r["pass"]
    for cid, text in data["known_bad_outputs"].items():
        r = auto_checks(cases[cid], text)
        report["results"].append({"case": cid, "kind": "known_bad", **r})
        ok &= not r["pass"]
    report["checker_valid"] = ok
    report["live_cases"] = [{"case": c, "status": "NOT RUN", "reason": "no eligible live provider credentials"}
                            for c in cases]
    return report


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--mode", choices=["checker", "live"], default="checker")
    ap.add_argument("--out", default=str(ROOT / "evidence" / "persian_eval_checker.json"))
    a = ap.parse_args()
    path = ROOT / "fixtures" / "eval" / "persian_cases.json"
    if a.mode == "live":
        print("live mode: NOT RUN in Phase 01C (requires BLUEBERRY_LIVE_EVAL=1, eligible provider, owner budget)")
        return 2
    rep = run_checker(path)
    pathlib.Path(a.out).write_text(json.dumps(rep, ensure_ascii=False, indent=1), encoding="utf-8")
    print(json.dumps({"checker_valid": rep["checker_valid"], "n": len(rep["results"])}, ensure_ascii=False))
    return 0 if rep["checker_valid"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
