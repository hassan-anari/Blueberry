"""Director Studio and adaptive analytics tests (BB-DIR-*, BB-ANL-*)."""
import copy
import json
from datetime import date

import pytest
from pydantic import ValidationError

from blueberry_intel.analytics import MIN_PER_GROUP, PostPerformance, recommend
from blueberry_intel.director import build_shooting_plan
from blueberry_intel.models import LocationAssessment, Script
from blueberry_intel.providers import ToolCall
from conftest import load


def test_location_assessment_tool_and_overclaim_guard(env, mocks):
    env.primary.script("location.analyze", mocks["assessment"])
    out = env.agent.execute(env.owner_a, "b-narenj", ToolCall("analyze_location",
                            {"location_id": "loc-corner", "image_refs": ["loc-corner.jpg"], "consent_id": "c-1"}))
    assert out.status == "ok", out.error
    kinds = {o["attribute"]: o["kind"] for o in out.output["observations"]}
    assert kinds["room_dimensions"] == "unknown" and kinds["ambient_noise"] == "inferred"
    env.primary.script("location.analyze", mocks["assessment_overclaim"])
    bad = env.agent.execute(env.owner_a, "b-narenj", ToolCall("analyze_location",
                            {"location_id": "loc-corner", "image_refs": ["loc-corner.jpg"], "consent_id": "c-1"}))
    assert bad.status == "invalid_output" and "cannot be OBSERVED" in bad.error


def test_assessment_cannot_cite_unsupplied_image(env, mocks):
    a = copy.deepcopy(mocks["assessment"]); a["image_refs"] = ["someone-elses.jpg"]
    env.primary.script("location.analyze", a)
    out = env.agent.execute(env.owner_a, "b-narenj", ToolCall("analyze_location",
                            {"location_id": "loc-corner", "image_refs": ["loc-corner.jpg"], "consent_id": "c-1"}))
    assert out.status == "invalid_output"


def test_shooting_plan_feasible_and_honest(env, mocks):
    script = Script.model_validate({**mocks["script_good"], "estimated_seconds": 30})
    a = LocationAssessment.model_validate(mocks["assessment"])
    plan = build_shooting_plan(env.profiles["b-narenj"], script, a)
    assert [s.purpose for s in plan.scenes] == ["hook", "body", "cta"]
    # timing reconciles: scenes contiguous
    for prev, nxt in zip(plan.scenes, plan.scenes[1:]):
        assert abs(prev.start_s + prev.duration_s - nxt.start_s) < 0.11
    assert 15 <= plan.total_seconds <= 45
    cams = {s.camera for sc in plan.scenes for s in sc.shots}
    assert cams == {"iPhone 13"}  # only inventory equipment
    assert any(s.is_broll for sc in plan.scenes for s in sc.shots)
    assert any("room tone" in s.audio for sc in plan.scenes for s in sc.shots)
    assert any("room_dimensions" in u for u in plan.uncertainties)
    assert any("ساعتی" in c or "پریز" in c for c in plan.checklist)
    assert plan.batch_opportunities


def test_shooting_plan_requires_camera(env, mocks):
    prof = env.profiles["b-narenj"].model_copy(update={"equipment": []})
    with pytest.raises(ValueError):
        build_shooting_plan(prof, Script.model_validate({**mocks["script_good"], "estimated_seconds": 30}),
                            LocationAssessment.model_validate(mocks["assessment"]))


def test_shot_list_tool(env, mocks):
    out = env.agent.execute(env.owner_a, "b-narenj", ToolCall("generate_shot_list", {
        "script": {**mocks["script_good"], "estimated_seconds": 30}, "assessment": mocks["assessment"]}))
    assert out.status == "ok", out.error


# ------------------------------------------------------------------ analytics
def _posts():
    return [PostPerformance.model_validate(p) for p in load("insights_synthetic.json")["posts"]]


def test_recommendation_finds_embedded_effect_with_caveats():
    recs, excluded = recommend(_posts(), "engagement", date(2026, 12, 4))
    reel = [r for r in recs if "reel" in r.recommendation]
    assert reel, (recs, excluded)
    r = reel[0]
    assert "mistake_list" in r.recommendation and "associated" in r.recommendation
    assert r.confidence in ("low", "medium")  # never 'high' from observational data
    assert any("not causation" in c for c in r.caveats)
    assert r.proposed_changes and r.proposed_changes[0].title.startswith("[experiment]")


def test_exclusions_are_explicit():
    _, excluded = recommend(_posts(), "engagement", date(2026, 12, 4))
    text = "\n".join(excluded)
    assert "n-003: unavailable:engagement_components" in text   # missing saves is not zero
    assert "n-005: paid distribution" in text
    assert "n-009: too young" in text
    assert "n-011: objective leads" in text
    assert "insufficient sample" in text                          # carousel groups too small


def test_missing_metric_is_none_not_zero():
    p = PostPerformance.model_validate(load("insights_synthetic.json")["posts"][3])
    assert p.saves is None


def test_small_sample_gives_no_recommendation():
    recs, excluded = recommend(_posts()[:MIN_PER_GROUP + 1], "engagement", date(2026, 12, 4))
    assert recs == []


def test_conversion_goal_uses_proxy_only():
    posts = _posts()
    recs, excluded = recommend(posts, "leads", date(2026, 12, 4))
    assert recs == []  # one leads post only -> no claim
    assert all("sales" not in r.recommendation for r in recs)


def test_negative_metrics_rejected():
    bad = dict(load("insights_synthetic.json")["posts"][0]); bad["likes"] = -3
    with pytest.raises(ValidationError):
        PostPerformance.model_validate(bad)


def test_recommend_tool_is_read_only(env):
    posts = load("insights_synthetic.json")["posts"]
    before = [i.model_dump() for i in env.content.list(env.owner_a, "b-narenj")]
    out = env.agent.execute(env.viewer_a, "b-narenj", ToolCall("recommend_changes",
                            {"posts": posts, "goal": "engagement", "as_of": "2026-12-04"}))
    assert out.status == "ok"
    assert [i.model_dump() for i in env.content.list(env.owner_a, "b-narenj")] == before


def test_apply_is_reversible_snapshot(env):
    """A failing change mid-apply rolls back earlier changes (no partial plan rewrite)."""
    from blueberry_intel.models import CalendarProposal
    from blueberry_intel.tools.impl import ToolContext, apply_calendar_proposal
    ctx = ToolContext(env.owner_a, "b-narenj", env.memory, env.content, env.router)
    prop = CalendarProposal.model_validate({"proposal_id": "p", "brand_id": "b-narenj", "base_plan_revision": 1,
        "touches_approved_content": True, "changes": [
            {"op": "move", "content_id": "c-001", "to_day": "2026-12-20", "reason": "r"},
            {"op": "move", "content_id": "c-b01", "to_day": "2026-12-21", "reason": "cross-tenant"}]})
    with pytest.raises(Exception):
        apply_calendar_proposal(ctx, prop)
    assert env.content.get(env.owner_a, "c-001").planned_publish == date(2026, 12, 8)
