"""Write deterministic demo evidence: director shooting plan + adaptive recommendation.
Director input assessment is a MOCK vision output (human-authored from the CC0 image);
it demonstrates the deterministic planner, not model vision quality."""
import json
import pathlib
import sys
from datetime import date

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT)); sys.path.insert(0, str(ROOT / "tests"))
from conftest import Env, load  # noqa: E402
from blueberry_intel.analytics import PostPerformance, recommend  # noqa: E402
from blueberry_intel.director import build_shooting_plan  # noqa: E402
from blueberry_intel.models import LocationAssessment, Script  # noqa: E402

env = Env(); m = load("mock_outputs.json")
plan = build_shooting_plan(env.profiles["b-narenj"], Script.model_validate({**m["script_good"], "estimated_seconds": 30}),
                           LocationAssessment.model_validate(m["assessment"]))
posts = [PostPerformance.model_validate(p) for p in load("insights_synthetic.json")["posts"]]
recs, excluded = recommend(posts, "engagement", date(2026, 12, 4))
ev = ROOT / "evidence"
(ev / "director_demo.json").write_text(json.dumps(plan.model_dump(mode="json"), ensure_ascii=False, indent=1), encoding="utf-8")
(ev / "analytics_demo.json").write_text(json.dumps({"recommendations": [r.model_dump(mode="json") for r in recs],
    "excluded": excluded, "note": "synthetic fixture; effect embedded by construction"}, ensure_ascii=False, indent=1), encoding="utf-8")
print(json.dumps([r.model_dump(mode="json") for r in recs], ensure_ascii=False, indent=1)[:2500])
print(plan.total_seconds, len(plan.scenes), plan.uncertainties)
