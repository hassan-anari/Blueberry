"""Adaptive strategy logic (BB-ANL-005/006/009/010/011/012, BB-AGT-010/012).

Principles encoded here:
* Metrics are Optional: None means NOT AVAILABLE, never zero.
* Posts are compared only within the same media type, at a fixed observation
  window (age-normalized), and only when they have reached that window.
* Goal decides the primary metric (engagement vs conversion-oriented).
* Below a minimum sample per group, no recommendation is made.
* Comparisons use medians and a bootstrap-free robust interval (median +/- MAD)
  and are described as associations, never causes.
* Output is a PROPOSAL; plan revision requires explicit approval elsewhere.
"""
from __future__ import annotations

import statistics
from datetime import date, datetime, timedelta
from typing import Literal, Optional

from pydantic import BaseModel, ConfigDict, Field

from .models import CalendarChange, ChangeOp, Recommendation

OBSERVATION_DAYS = 7         # compare metrics captured at ~day 7 after publication
MIN_PER_GROUP = 4            # minimum posts per group before any comparison
MIN_RELATIVE_LIFT = 0.25     # ignore differences smaller than 25% of baseline


class PostPerformance(BaseModel):
    model_config = ConfigDict(extra="forbid")
    content_id: str
    media_type: Literal["reel", "image", "carousel", "story"]
    objective: Literal["awareness", "engagement", "leads", "sales", "community"]
    pillar: str
    hook_type: str
    format: str
    published_at: datetime
    snapshot_at: datetime
    reach: Optional[int] = Field(default=None, ge=0)
    views: Optional[int] = Field(default=None, ge=0)
    likes: Optional[int] = Field(default=None, ge=0)
    comments: Optional[int] = Field(default=None, ge=0)
    shares: Optional[int] = Field(default=None, ge=0)
    saves: Optional[int] = Field(default=None, ge=0)
    keyword_dms: Optional[int] = Field(default=None, ge=0)   # comment-to-DM keyword triggers
    form_leads: Optional[int] = Field(default=None, ge=0)
    paid: Optional[bool] = None  # None = unknown whether boosted


def age_days(p: PostPerformance) -> float:
    return (p.snapshot_at - p.published_at).total_seconds() / 86400


def primary_metric(goal: str, p: PostPerformance) -> tuple[Optional[float], str]:
    """Return (value, name). Rates use reach as denominator; None when unavailable."""
    if p.reach in (None, 0):
        return None, "unavailable:reach"
    if goal in ("awareness",):
        return (p.views / p.reach if p.views is not None else None), "views_per_reach"
    if goal in ("engagement", "community"):
        parts = [p.likes, p.comments, p.shares, p.saves]
        if any(x is None for x in parts):
            return None, "unavailable:engagement_components"
        return sum(parts) / p.reach, "engagement_rate"
    # leads / sales -> conversion-oriented proxy, never claimed as sales
    if p.keyword_dms is None and p.form_leads is None:
        return None, "unavailable:conversion_proxy"
    return ((p.keyword_dms or 0) + (p.form_leads or 0)) / p.reach, "conversion_proxy_per_reach"


def _mad(xs: list[float]) -> float:
    m = statistics.median(xs)
    return statistics.median([abs(x - m) for x in xs]) if xs else 0.0


def recommend(posts: list[PostPerformance], goal: str, as_of: date,
              dimension: Literal["hook_type", "format", "pillar"] = "hook_type"
              ) -> tuple[list[Recommendation], list[str]]:
    excluded: list[str] = []
    eligible: list[tuple[PostPerformance, float]] = []
    metric_name = None
    for p in posts:
        if p.objective != goal and not (goal in ("leads", "sales") and p.objective in ("leads", "sales")):
            excluded.append(f"{p.content_id}: objective {p.objective} != goal {goal}")
            continue
        if age_days(p) < OBSERVATION_DAYS:
            excluded.append(f"{p.content_id}: too young ({age_days(p):.1f}d < {OBSERVATION_DAYS}d window)")
            continue
        if age_days(p) > OBSERVATION_DAYS + 3:
            excluded.append(f"{p.content_id}: snapshot outside window (age {age_days(p):.1f}d); need day-{OBSERVATION_DAYS} snapshot")
            continue
        if p.paid is True:
            excluded.append(f"{p.content_id}: paid distribution; not comparable with organic")
            continue
        v, name = primary_metric(goal, p)
        if v is None:
            excluded.append(f"{p.content_id}: {name}")
            continue
        metric_name = name
        eligible.append((p, v))

    recs: list[Recommendation] = []
    by_type: dict[str, list[tuple[PostPerformance, float]]] = {}
    for p, v in eligible:
        by_type.setdefault(p.media_type, []).append((p, v))

    for media_type, rows in sorted(by_type.items()):
        groups: dict[str, list[float]] = {}
        for p, v in rows:
            groups.setdefault(getattr(p, dimension), []).append(v)
        big = {k: v for k, v in groups.items() if len(v) >= MIN_PER_GROUP}
        small = {k: len(v) for k, v in groups.items() if len(v) < MIN_PER_GROUP}
        for k, n in sorted(small.items()):
            excluded.append(f"{media_type}/{dimension}={k}: n={n} < {MIN_PER_GROUP}, insufficient sample")
        if len(big) < 2:
            continue
        baseline_vals = [v for _, v in rows]
        base = statistics.median(baseline_vals)
        ranked = sorted(big.items(), key=lambda kv: statistics.median(kv[1]), reverse=True)
        best_k, best_v = ranked[0]
        worst_k, worst_v = ranked[-1]
        best_m, worst_m = statistics.median(best_v), statistics.median(worst_v)
        if base <= 0 or (best_m - worst_m) / base < MIN_RELATIVE_LIFT:
            recs.append(Recommendation(
                recommendation=f"No change: {dimension} groups for {media_type} perform similarly on {metric_name}.",
                evidence=[f"{k}: median={statistics.median(v):.4f}, n={len(v)}" for k, v in ranked],
                confidence="low", sample_size=len(rows),
                caveats=["difference below practical threshold", "observational data; not causal"]))
            continue
        overlap = (best_m - _mad(best_v)) <= (worst_m + _mad(worst_v))
        n_total = len(best_v) + len(worst_v)
        confidence = "low" if overlap or n_total < 12 else "medium"  # never 'high' from observational data
        recs.append(Recommendation(
            recommendation=(f"Test more '{best_k}' {dimension} on {media_type} content; it is associated with "
                            f"higher {metric_name} than '{worst_k}' in this account's recent posts."),
            evidence=[f"{k}: median={statistics.median(v):.4f} (MAD {_mad(v):.4f}), n={len(v)}" for k, v in ranked],
            confidence=confidence, sample_size=len(rows),
            caveats=["association, not causation: topic, timing and audience mix were not controlled",
                     f"compared at day-{OBSERVATION_DAYS} snapshots, organic posts only",
                     "ranges overlap; treat as hypothesis" if overlap else "ranges do not overlap at ±1 MAD",
                     "recommend a planned comparison (experiment) before changing strategy"],
            proposed_changes=[CalendarChange(op=ChangeOp.ADD, title=f"[experiment] {best_k} {media_type}",
                                             to_day=as_of + timedelta(days=7),
                                             reason=f"Test hypothesis: {best_k} > {worst_k} on {metric_name}")]))
    return recs, excluded
