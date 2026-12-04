"""Prototype tools. Generative steps go through the ModelRouter with a JSON schema;
deterministic steps (scheduling, constraint checks, diffs, timing) are plain code so
they are testable and never depend on model quality.
"""
from __future__ import annotations

import json
from dataclasses import dataclass, field
from datetime import date, timedelta
from typing import Literal, Optional

from pydantic import BaseModel, ConfigDict, Field, ValidationError

from ..analytics import PostPerformance, recommend
from ..context import UntrustedItem, assemble_context
from ..director import build_shooting_plan
from ..models import (APPROVED_OR_LATER, CalendarChange, CalendarProposal, Caption, ChangeOp,
                      ContentPlan, IdeasResult, LocationAssessment, PlanEntry, Principal,
                      Recommendation, Script, ShootingPlan)
from ..persian import estimate_speaking_seconds, has_arabic_variant_letters, persian_ratio
from ..providers.base import ImageInput, ModelRequest
from ..providers.router import ModelRouter
from ..store import ContentRepo, MemoryStore
from .registry import Sensitivity, ToolRegistry, ToolSpec

WEEKDAYS = ["mon", "tue", "wed", "thu", "fri", "sat", "sun"]


class OutputValidationError(ValueError):
    """Model output failed schema or business validation. Nothing was mutated."""


@dataclass
class ToolContext:
    principal: Principal
    brand_id: str
    memory: MemoryStore
    content: ContentRepo
    router: ModelRouter
    untrusted: list[UntrustedItem] = field(default_factory=list)
    usage: list[dict] = field(default_factory=list)
    provenance: list[str] = field(default_factory=list)


class In(BaseModel):
    model_config = ConfigDict(extra="forbid")


# ------------------------------------------------------------------ helpers
def _generate(ctx: ToolContext, task: str, request: str, out_model: type[BaseModel],
              images: Optional[list[ImageInput]] = None, max_tokens: int = 2000) -> BaseModel:
    pack = assemble_context(ctx.principal, ctx.brand_id, ctx.memory, ctx.content, request, ctx.untrusted)
    ctx.provenance.extend(pack.provenance())
    req = ModelRequest(task=task, system=pack.blocks[0].text, user=pack.render(),
                       json_schema=out_model.model_json_schema(), images=images or [],
                       max_output_tokens=max_tokens, workspace_id=ctx.principal.workspace_id)
    resp, cost = ctx.router.complete(req)
    ctx.usage.append({"task": task, "provider": resp.provider, "model": resp.model,
                      "in": resp.usage.input_tokens, "out": resp.usage.output_tokens,
                      "measured": resp.usage.measured, "mock": resp.is_mock, "cost_usd": cost,
                      "flagged_sources": pack.flagged_sources, "dropped": pack.dropped})
    try:
        data = json.loads(resp.text)
    except json.JSONDecodeError as e:
        raise OutputValidationError(f"{task}: model returned non-JSON ({e.msg})") from None
    try:
        return out_model.model_validate(data)
    except ValidationError as e:
        raise OutputValidationError(f"{task}: schema violation: {e.errors()[0]['msg']}") from None


def _check_prohibited(ctx: ToolContext, text: str) -> list[str]:
    prof = ctx.memory.get_profile(ctx.principal, ctx.brand_id)
    return [c for c in prof.prohibited_claims if c and c in text]


def _check_persian(text: str, lang: str) -> list[str]:
    issues = []
    if lang == "fa":
        if persian_ratio(text) < 0.8:
            issues.append("persian_ratio_below_0.8")
        if has_arabic_variant_letters(text):
            issues.append("arabic_kaf_or_yeh_used")
    return issues


# ------------------------------------------------------------------ 1. ideas
class IdeasIn(In):
    count: int = Field(ge=1, le=20)
    pillar: Optional[str] = None
    instructions: str = ""


def generate_ideas(ctx: ToolContext, a: IdeasIn) -> IdeasResult:
    out = _generate(ctx, "ideas.generate",
                    f"Propose {a.count} original Instagram content ideas"
                    + (f" for pillar {a.pillar}" if a.pillar else "") + f". {a.instructions}", IdeasResult)
    prof = ctx.memory.get_profile(ctx.principal, ctx.brand_id)
    pillars = {p.name for p in prof.pillars}
    allowed_refs = {u.source_ref for u in ctx.untrusted}
    for i in out.ideas:
        if i.pillar not in pillars:
            raise OutputValidationError(f"idea uses unknown pillar {i.pillar!r}")
        bad = [r for r in i.source_refs if r not in allowed_refs]
        if bad:
            raise OutputValidationError(f"idea cites sources not supplied in context: {bad}")
        if _check_prohibited(ctx, i.title + i.hook):
            raise OutputValidationError("idea contains a prohibited claim")
    if len(out.ideas) != a.count:
        raise OutputValidationError(f"expected {a.count} ideas, got {len(out.ideas)}")
    return out


# ------------------------------------------------------------------ 2. 30-day plan
class PlanIn(In):
    start: date
    days: int = Field(default=30, ge=7, le=31)


def _publishing_slots(prof, start: date, days: int) -> tuple[list[date], list[str]]:
    c = prof.constraints
    conflicts: list[str] = []
    allowed = [start + timedelta(d) for d in range(days)
               if WEEKDAYS[(start + timedelta(d)).weekday()] in c.publishing_days
               and (start + timedelta(d)) not in set(c.blocked_dates)]
    needed = round(c.posts_per_week * days / 7)
    if needed > len(allowed):
        conflicts.append(f"posts_per_week={c.posts_per_week} needs {needed} slots but only {len(allowed)} "
                         f"publishing days are available after blocked dates; plan reduced to {len(allowed)}")
        needed = len(allowed)
    if needed == 0:
        return [], conflicts + ["no publishing day available in window"]
    step = len(allowed) / needed
    return [allowed[int(i * step)] for i in range(needed)], conflicts


def _pillar_sequence(prof, n: int) -> list[str]:
    # Largest-remainder allocation, then interleave so pillars are spread out.
    raw = [(p.name, p.share * n) for p in prof.pillars]
    alloc = {name: int(x) for name, x in raw}
    for name, x in sorted(raw, key=lambda t: -(t[1] - int(t[1])))[: n - sum(alloc.values())]:
        alloc[name] += 1
    seq: list[str] = []
    counts = {k: 0 for k in alloc}
    for i in range(n):
        name = max(alloc, key=lambda k: (alloc[k] - counts[k]) / max(alloc[k], 1) if alloc[k] > counts[k] else -1)
        counts[name] += 1
        seq.append(name)
    return seq


def create_30_day_plan(ctx: ToolContext, a: PlanIn) -> ContentPlan:
    prof = ctx.memory.get_profile(ctx.principal, ctx.brand_id)
    slots, conflicts = _publishing_slots(prof, a.start, a.days)
    pillars = _pillar_sequence(prof, len(slots))
    # Approved/scheduled items inside the window are locked and keep their dates.
    locked = [i for i in ctx.content.list(ctx.principal, ctx.brand_id)
              if i.approved and i.planned_publish and a.start <= i.planned_publish < a.start + timedelta(a.days)]
    locked_days = {i.planned_publish for i in locked}
    all_ideas = []
    remaining = len(slots)
    while remaining > 0:  # tool contract caps a single ideas call at 20
        n = min(20, remaining)
        all_ideas.extend(generate_ideas(ctx, IdeasIn(count=n, instructions="One idea per slot; diverse formats.")).ideas)
        remaining -= n
    by_pillar: dict[str, list] = {}
    for idea in all_ideas:
        by_pillar.setdefault(idea.pillar, []).append(idea)
    entries: list[PlanEntry] = []
    filming_days = [d for d in prof.constraints.filming_days]
    for day, pillar in zip(slots, pillars):
        if day in locked_days:
            conflicts.append(f"{day}: slot already holds approved content; kept unchanged")
            continue
        pool = by_pillar.get(pillar) or [i for lst in by_pillar.values() for i in lst]
        idea = pool.pop(0) if pool else None
        if idea is None:
            conflicts.append(f"{day}: not enough ideas returned for pillar {pillar}")
            continue
        session = _filming_session_for(day, filming_days, prof.constraints.blocked_dates)
        entries.append(PlanEntry(day=day, title=idea.title, pillar=pillar, format=idea.format,
                                 objective=idea.objective, filming_session=session))
    assumptions = [f"timezone {prof.constraints.timezone}",
                   "filming session = latest allowed filming day at least 2 days before publication",
                   "idea quality depends on the live model; CI uses mock output"]
    return ContentPlan(start=a.start, days=a.days, entries=entries, conflicts=conflicts, assumptions=assumptions)


def _filming_session_for(pub: date, filming_days: list[str], blocked: list[date]) -> Optional[str]:
    for back in range(2, 10):
        d = pub - timedelta(back)
        if WEEKDAYS[d.weekday()] in filming_days and d not in set(blocked):
            return f"session-{d.isoformat()}"
    return None


# ------------------------------------------------------------------ 3. scripts
class ScriptIn(In):
    content_id: str
    target_seconds: int = Field(ge=5, le=180)
    language: Literal["fa", "en"] = "fa"
    revise_instruction: Optional[str] = None
    base_revision: Optional[int] = None
    words_per_minute: float = Field(default=130.0, gt=40, lt=300)


def create_or_revise_script(ctx: ToolContext, a: ScriptIn) -> Script:
    item = ctx.content.get(ctx.principal, a.content_id)
    if item.brand_id != ctx.brand_id:
        raise PermissionError("content belongs to another brand")
    task = "script.revise" if a.revise_instruction else "script.create"
    req = (f"Write a {a.language} Instagram Reel script for '{item.title}' ({item.format}, objective "
           f"{item.objective}), target {a.target_seconds}s. Sections: hook, body, cta.")
    if a.revise_instruction:
        req += f" Revise revision {a.base_revision}: {a.revise_instruction}"
    s = _generate(ctx, task, req, Script)
    full = " ".join(x.text for x in s.sections)
    est = estimate_speaking_seconds(full, a.words_per_minute)
    s = s.model_copy(update={"estimated_seconds": est, "content_id": a.content_id,
                             "revision": (a.base_revision or 0) + 1})
    if s.language != a.language:
        raise OutputValidationError("script language mismatch")
    if _check_prohibited(ctx, full):
        raise OutputValidationError("script contains a prohibited claim")
    issues = _check_persian(full, a.language)
    if issues:
        raise OutputValidationError(f"Persian quality gate failed: {issues}")
    if abs(est - a.target_seconds) > max(5, 0.25 * a.target_seconds):
        raise OutputValidationError(f"estimated {est}s deviates from target {a.target_seconds}s")
    return s


# ------------------------------------------------------------------ 4. scene/shot list
class ShotListIn(In):
    script: Script
    assessment: LocationAssessment


def generate_shot_list(ctx: ToolContext, a: ShotListIn) -> ShootingPlan:
    prof = ctx.memory.get_profile(ctx.principal, ctx.brand_id)
    return build_shooting_plan(prof, a.script, a.assessment)


# ------------------------------------------------------------------ 5. location analysis
class LocationIn(In):
    location_id: str
    image_refs: list[str] = Field(min_length=1, max_length=6)
    consent_id: str = Field(min_length=1)  # explicit consent to send these images to the AI provider
    notes: str = ""


def analyze_location(ctx: ToolContext, a: LocationIn) -> LocationAssessment:
    images = [ImageInput(ref=r, media_type="image/jpeg", consent_id=a.consent_id) for r in a.image_refs]
    out = _generate(ctx, "location.analyze",
                    f"Assess location {a.location_id} for filming. Mark each attribute observed/inferred/unknown. "
                    f"Never state dimensions, light levels or noise as observed. Notes: {a.notes}",
                    LocationAssessment, images=images)
    if set(out.image_refs) - set(a.image_refs):
        raise OutputValidationError("assessment references images that were not supplied")
    return out


# ------------------------------------------------------------------ 6. captions
class CaptionIn(In):
    content_id: str
    language: Literal["fa", "en"] = "fa"
    script: Optional[Script] = None


def prepare_caption(ctx: ToolContext, a: CaptionIn) -> Caption:
    item = ctx.content.get(ctx.principal, a.content_id)
    prof = ctx.memory.get_profile(ctx.principal, ctx.brand_id)
    c = _generate(ctx, "caption.prepare",
                  f"Write a {a.language} Instagram caption for '{item.title}'. Use one approved CTA.", Caption)
    if c.content_id != a.content_id:
        raise OutputValidationError("caption content_id mismatch")
    if prof.approved_ctas and c.cta not in prof.approved_ctas:
        raise OutputValidationError("caption CTA is not an approved CTA")
    if _check_prohibited(ctx, c.text):
        raise OutputValidationError("caption contains a prohibited claim")
    issues = _check_persian(c.text, a.language)
    if issues:
        raise OutputValidationError(f"Persian quality gate failed: {issues}")
    return c


# ------------------------------------------------------------------ 7. recommendations
class RecommendIn(In):
    posts: list[PostPerformance]
    goal: Literal["awareness", "engagement", "leads", "sales", "community"]
    as_of: date


class RecommendOut(BaseModel):
    recommendations: list[Recommendation]
    excluded: list[str]


def recommend_changes(ctx: ToolContext, a: RecommendIn) -> RecommendOut:
    recs, excluded = recommend(a.posts, a.goal, a.as_of)
    return RecommendOut(recommendations=recs, excluded=excluded)


# ------------------------------------------------------------------ 8. calendar proposals
class CalendarIn(In):
    changes: list[CalendarChange] = Field(min_length=1)
    base_plan_revision: int


def propose_calendar_changes(ctx: ToolContext, a: CalendarIn) -> CalendarProposal:
    current = ctx.content.revision(ctx.principal, ctx.brand_id)
    if a.base_plan_revision != current:
        raise OutputValidationError(f"stale plan revision {a.base_plan_revision} (current {current}); re-plan")
    touches = False
    for ch in a.changes:
        if ch.content_id:
            item = ctx.content.get(ctx.principal, ch.content_id)  # raises cross-tenant
            if item.brand_id != ctx.brand_id:
                raise PermissionError("change targets another brand")
            if item.approved or item.stage in APPROVED_OR_LATER:
                touches = True
        if ch.op in (ChangeOp.REMOVE, ChangeOp.REPLACE):
            touches = touches or bool(ch.content_id)
    pid = f"prop-{ctx.brand_id}-{current}-{len(a.changes)}"
    return CalendarProposal(proposal_id=pid, brand_id=ctx.brand_id, base_plan_revision=current,
                            changes=a.changes, touches_approved_content=touches, requires_approval=True)


def apply_calendar_proposal(ctx: ToolContext, a: CalendarProposal) -> CalendarProposal:
    """SENSITIVE: mutates the plan. Only reachable through the approval gateway."""
    if a.brand_id != ctx.brand_id:
        raise PermissionError("proposal belongs to another brand")
    current = ctx.content.revision(ctx.principal, ctx.brand_id)
    if a.base_plan_revision != current:
        raise OutputValidationError("stale proposal; plan changed since proposal")
    snapshot = {i.content_id: i.model_copy() for i in ctx.content.list(ctx.principal, ctx.brand_id)}
    try:
        for ch in a.changes:
            if ch.op == ChangeOp.MOVE and ch.content_id and ch.to_day:
                it = ctx.content.get(ctx.principal, ch.content_id)
                ctx.content.update(ctx.principal, it.model_copy(update={"planned_publish": ch.to_day}))
            elif ch.op == ChangeOp.REMOVE and ch.content_id:
                it = ctx.content.get(ctx.principal, ch.content_id)
                # Soft archive, never hard delete; reversible via snapshot.
                ctx.content.update(ctx.principal, it.model_copy(update={"planned_publish": None}))
    except Exception:
        for cid, it in snapshot.items():
            ctx.content.update(ctx.principal, it)
        raise
    ctx.content.bump_revision(ctx.principal, ctx.brand_id)
    return a


def _apply_needs_approval(ctx: ToolContext, a: BaseModel) -> bool:
    return True


def _calendar_needs_approval(ctx: ToolContext, a: BaseModel) -> bool:
    return False  # proposing never mutates


def build_registry() -> ToolRegistry:
    r = ToolRegistry()
    r.register(ToolSpec("generate_ideas", "Propose original content ideas", IdeasIn, IdeasResult,
                        "contributor", Sensitivity.PROPOSE, generate_ideas))
    r.register(ToolSpec("create_30_day_plan", "Propose a dated plan honoring constraints", PlanIn, ContentPlan,
                        "contributor", Sensitivity.PROPOSE, create_30_day_plan))
    r.register(ToolSpec("create_or_revise_script", "Draft or revise a script", ScriptIn, Script,
                        "contributor", Sensitivity.PROPOSE, create_or_revise_script))
    r.register(ToolSpec("generate_shot_list", "Scenes, shots, checklist, batch plan", ShotListIn, ShootingPlan,
                        "contributor", Sensitivity.PROPOSE, generate_shot_list))
    r.register(ToolSpec("analyze_location", "Assess user-supplied location images", LocationIn,
                        LocationAssessment, "contributor", Sensitivity.PROPOSE, analyze_location))
    r.register(ToolSpec("prepare_caption", "Draft publication caption", CaptionIn, Caption,
                        "contributor", Sensitivity.PROPOSE, prepare_caption))
    r.register(ToolSpec("recommend_changes", "Evidence-based content recommendations", RecommendIn,
                        RecommendOut, "viewer", Sensitivity.READ, recommend_changes))
    r.register(ToolSpec("propose_calendar_changes", "Create a calendar change proposal (no mutation)",
                        CalendarIn, CalendarProposal, "contributor", Sensitivity.PROPOSE,
                        propose_calendar_changes, _calendar_needs_approval))
    r.register(ToolSpec("apply_calendar_proposal", "Apply an approved calendar proposal",
                        CalendarProposal, CalendarProposal, "editor", Sensitivity.SENSITIVE,
                        apply_calendar_proposal, _apply_needs_approval, model_callable=False))
    return r
