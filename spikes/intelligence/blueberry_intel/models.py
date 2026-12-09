"""Typed domain contracts for the Phase 01C agent spike.

These are explicit, versioned contracts that mock domain services implement.
They are NOT the production Workspace/Instagram modules (owned elsewhere).
"""
from __future__ import annotations

from datetime import date, datetime
from enum import Enum
from typing import Literal, Optional

from pydantic import BaseModel, ConfigDict, Field, field_validator, model_validator

CONTRACT_VERSION = "phase01c.v1"


class Strict(BaseModel):
    model_config = ConfigDict(extra="forbid", frozen=False, str_strip_whitespace=True)


# ---------------------------------------------------------------- identity / tenancy
class Principal(Strict):
    user_id: str
    tenant_id: str
    workspace_id: str
    role: Literal["owner", "editor", "contributor", "viewer"]


ROLE_RANK = {"viewer": 0, "contributor": 1, "editor": 2, "owner": 3}


# ---------------------------------------------------------------- memory with provenance
class FactSource(str, Enum):
    USER_STATED = "user_stated"
    USER_APPROVED_INFERENCE = "user_approved_inference"
    WEBSITE = "website"
    AGENT_INFERENCE = "agent_inference"  # never used for grounding until approved
    IMPORTED = "imported"


class FactStatus(str, Enum):
    PROPOSED = "proposed"
    APPROVED = "approved"
    DISABLED = "disabled"
    DELETED = "deleted"


class BrandFact(Strict):
    fact_id: str
    tenant_id: str
    workspace_id: str
    brand_id: str
    key: str
    value: str
    source: FactSource
    source_ref: Optional[str] = None  # URL, message id, document id
    status: FactStatus = FactStatus.PROPOSED
    revision: int = 1
    created_at: datetime
    updated_at: datetime


class Goal(Strict):
    rank: int = Field(ge=1)
    description: str
    kpi: str
    target_date: Optional[date] = None


class Persona(Strict):
    name: str
    needs: list[str]
    objections: list[str] = []
    geography: Optional[str] = None


class Equipment(Strict):
    item: str
    kind: Literal["camera", "phone", "microphone", "light", "tripod", "gimbal", "other"]
    quantity: int = Field(default=1, ge=1)


class ProductionConstraints(Strict):
    filming_days: list[Literal["sat", "sun", "mon", "tue", "wed", "thu", "fri"]]
    publishing_days: list[Literal["sat", "sun", "mon", "tue", "wed", "thu", "fri"]]
    posts_per_week: int = Field(ge=1, le=21)
    max_filming_minutes_per_session: int = Field(ge=10, le=600)
    monthly_budget_irr: Optional[int] = Field(default=None, ge=0)
    blocked_dates: list[date] = []
    crew: list[str] = []
    timezone: str = "Asia/Tehran"


class ContentPillar(Strict):
    name: str
    share: float = Field(gt=0, le=1)


class BrandProfile(Strict):
    tenant_id: str
    workspace_id: str
    brand_id: str
    name: str
    language: Literal["fa", "en", "fa-en"] = "fa"
    field: str
    offering: str
    voice: list[str]
    prohibited_claims: list[str] = []
    approved_ctas: list[str] = []
    goals: list[Goal]
    personas: list[Persona]
    pillars: list[ContentPillar]
    equipment: list[Equipment] = []
    constraints: ProductionConstraints

    @model_validator(mode="after")
    def _pillars_sum(self) -> "BrandProfile":
        s = round(sum(p.share for p in self.pillars), 3)
        if self.pillars and abs(s - 1.0) > 0.01:
            raise ValueError(f"pillar shares must sum to 1.0 (got {s})")
        return self


# ---------------------------------------------------------------- content
class ContentStage(str, Enum):
    IDEA = "IDEA"
    BRIEF = "BRIEF"
    SCRIPT_DRAFT = "SCRIPT_DRAFT"
    SCRIPT_APPROVED = "SCRIPT_APPROVED"
    READY_TO_FILM = "READY_TO_FILM"
    FILMED = "FILMED"
    SUBTITLE_REVIEW = "SUBTITLE_REVIEW"
    READY_TO_PUBLISH = "READY_TO_PUBLISH"
    SCHEDULED = "SCHEDULED"
    PUBLISHED = "PUBLISHED"
    REVIEWED = "REVIEWED"


APPROVED_OR_LATER = {
    ContentStage.SCRIPT_APPROVED, ContentStage.READY_TO_FILM, ContentStage.FILMED,
    ContentStage.SUBTITLE_REVIEW, ContentStage.READY_TO_PUBLISH, ContentStage.SCHEDULED,
    ContentStage.PUBLISHED, ContentStage.REVIEWED,
}


class ContentItem(Strict):
    content_id: str
    tenant_id: str
    workspace_id: str
    brand_id: str
    title: str
    pillar: str
    format: str
    objective: Literal["awareness", "engagement", "leads", "sales", "community"]
    stage: ContentStage
    planned_publish: Optional[date] = None
    published_at: Optional[datetime] = None
    media_type: Literal["reel", "image", "carousel", "story"] = "reel"
    hook_type: Optional[str] = None
    approved: bool = False


# ---------------------------------------------------------------- tool outputs (typed, validated)
class Idea(Strict):
    title: str = Field(min_length=3, max_length=140)
    pillar: str
    format: str
    hook: str = Field(min_length=3, max_length=200)
    objective: Literal["awareness", "engagement", "leads", "sales", "community"]
    rationale: str
    source_refs: list[str] = []  # provenance; empty means original/no external source


class IdeasResult(Strict):
    ideas: list[Idea] = Field(min_length=1, max_length=20)


class PlanEntry(Strict):
    day: date
    title: str
    pillar: str
    format: str
    objective: Literal["awareness", "engagement", "leads", "sales", "community"]
    filming_session: Optional[str] = None


class ContentPlan(Strict):
    start: date
    days: int = Field(ge=7, le=31)
    entries: list[PlanEntry]
    conflicts: list[str] = []
    assumptions: list[str] = []

    @model_validator(mode="after")
    def _within_window(self) -> "ContentPlan":
        for e in self.entries:
            delta = (e.day - self.start).days
            if delta < 0 or delta >= self.days:
                raise ValueError(f"entry {e.title!r} on {e.day} outside plan window")
        return self


class ScriptSection(Strict):
    kind: Literal["hook", "body", "cta"]
    text: str = Field(min_length=1)


class Script(Strict):
    content_id: str
    language: Literal["fa", "en"]
    target_seconds: int = Field(ge=5, le=180)
    sections: list[ScriptSection] = Field(min_length=2)
    estimated_seconds: float
    claims_needing_verification: list[str] = []
    revision: int = 1

    @field_validator("sections")
    @classmethod
    def _has_hook_and_cta(cls, v: list[ScriptSection]) -> list[ScriptSection]:
        kinds = [s.kind for s in v]
        if kinds[0] != "hook":
            raise ValueError("script must start with a hook")
        if "cta" not in kinds:
            raise ValueError("script must contain a CTA section")
        return v


class Shot(Strict):
    shot_id: str
    framing: Literal["extreme_close", "close", "medium", "wide", "overhead", "pov", "insert"]
    angle: str
    movement: Literal["static", "pan", "tilt", "push_in", "pull_out", "handheld", "gimbal"]
    camera: str  # must reference available equipment
    audio: str
    lighting: str
    is_broll: bool = False


class Scene(Strict):
    scene_id: str
    purpose: str
    dialogue: str
    start_s: float = Field(ge=0)
    duration_s: float = Field(gt=0)
    location_id: Optional[str] = None
    shots: list[Shot] = Field(min_length=1)


class ObservationKind(str, Enum):
    OBSERVED = "observed"   # visible in the supplied image
    INFERRED = "inferred"   # plausible but not verifiable from image
    UNKNOWN = "unknown"     # must be measured/confirmed by user


class LocationObservation(Strict):
    attribute: str
    value: str
    kind: ObservationKind
    confidence: float = Field(ge=0, le=1)
    evidence: str  # what in the image supports it, or why it is unknown


class LocationAssessment(Strict):
    location_id: str
    image_refs: list[str]
    observations: list[LocationObservation]
    questions_for_user: list[str]
    suitable_for: list[str]
    risks: list[str]

    @model_validator(mode="after")
    def _no_overclaim(self) -> "LocationAssessment":
        forbidden = ("dimension", "lux", "decibel", "noise_level", "square_meter", "ceiling_height")
        for o in self.observations:
            if any(f in o.attribute for f in forbidden) and o.kind == ObservationKind.OBSERVED:
                raise ValueError(f"{o.attribute} cannot be OBSERVED from an image; mark inferred/unknown")
        return self


class ShootingPlan(Strict):
    content_id: str
    location_id: str
    scenes: list[Scene]
    checklist: list[str]
    batch_opportunities: list[str]
    assumptions: list[str]
    uncertainties: list[str]
    total_seconds: float


class Caption(Strict):
    content_id: str
    language: Literal["fa", "en"]
    text: str = Field(min_length=1, max_length=2200)  # Instagram caption limit
    hashtags: list[str] = Field(max_length=30)  # Instagram hashtag limit per post
    cta: str

    @field_validator("hashtags")
    @classmethod
    def _hashtag_shape(cls, v: list[str]) -> list[str]:
        for h in v:
            if not h.startswith("#") or " " in h:
                raise ValueError(f"invalid hashtag {h!r}")
        return v


class ChangeOp(str, Enum):
    ADD = "add"
    MOVE = "move"
    REPLACE = "replace"
    REMOVE = "remove"


class CalendarChange(Strict):
    op: ChangeOp
    content_id: Optional[str] = None
    from_day: Optional[date] = None
    to_day: Optional[date] = None
    title: Optional[str] = None
    reason: str


class CalendarProposal(Strict):
    proposal_id: str
    brand_id: str
    base_plan_revision: int
    changes: list[CalendarChange]
    touches_approved_content: bool
    requires_approval: bool = True


class Recommendation(Strict):
    recommendation: str
    evidence: list[str]
    confidence: Literal["low", "medium", "high"]
    sample_size: int
    caveats: list[str]
    proposed_changes: list[CalendarChange] = []
