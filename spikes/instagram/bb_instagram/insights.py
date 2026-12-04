"""Insights normalisation.

Contract: every requested metric yields exactly one ``MetricObservation`` whose
``status`` distinguishes:

* AVAILABLE        provider returned a numeric value (0 is a real zero)
* NOT_RETURNED     request succeeded but the metric was absent/empty dataset
* UNSUPPORTED      metric not defined for this media product type / login path
* DEPRECATED       metric removed by Meta (never requested; never fabricated)
* NOT_PERMITTED    missing permission / insufficient followers / not enough viewers
* PENDING          too early (provider delay up to 48h); value may change
* ERROR            request failed; see error

``value`` is None for every status except AVAILABLE.
"""
from __future__ import annotations

from dataclasses import dataclass
from typing import Any, Literal

from .client import InstagramClient
from .errors import ErrorCategory, ProviderError

Status = Literal["AVAILABLE", "NOT_RETURNED", "UNSUPPORTED", "DEPRECATED", "NOT_PERMITTED", "PENDING", "ERROR"]

# Media metrics by media_product_type for Instagram Login (official media insights reference,
# retrieved 2026-12-04). facebook_views / crossposted_views / link_clicks / total_* excluded:
# FB Login only or cross-posting specific.
MEDIA_METRICS: dict[str, set[str]] = {
    "FEED": {"views", "reach", "likes", "comments", "shares", "saved", "total_interactions",
             "follows", "profile_visits", "profile_activity", "reposts"},
    "REELS": {"views", "reach", "likes", "comments", "shares", "saved", "total_interactions",
              "ig_reels_avg_watch_time", "ig_reels_video_view_total_time", "reels_skip_rate", "reposts"},
    "STORY": {"views", "reach", "shares", "total_interactions", "follows", "profile_visits",
              "profile_activity", "navigation", "replies"},
}
DEPRECATED = {"impressions", "plays", "video_views", "clips_replays_count",
              "ig_reels_aggregated_all_plays_count", "taps_forward", "taps_back", "exits"}
ACCOUNT_METRICS = {"views", "reach", "accounts_engaged", "total_interactions", "likes", "comments",
                   "shares", "saves", "replies", "reposts", "follows_and_unfollows", "profile_links_taps",
                   "follower_demographics", "engaged_audience_demographics"}
UNITS = {"ig_reels_avg_watch_time": "ms", "ig_reels_video_view_total_time": "ms", "reels_skip_rate": "percent"}
FRESHNESS_DELAY = 48 * 3600


@dataclass(frozen=True)
class MetricObservation:
    subject: str           # ig media id or ig user id
    metric: str
    status: Status
    value: float | int | None
    unit: str
    period: str
    fetched_at: float
    api_version: str
    provisional: bool      # True if within the provider delay window
    note: str = ""


def fetch_media_insights(c: InstagramClient, media_id: str, product_type: str, metrics: list[str],
                         published_at: float, now: float) -> list[MetricObservation]:
    supported = MEDIA_METRICS.get(product_type, set())
    out: dict[str, MetricObservation] = {}
    ask: list[str] = []
    provisional = now - published_at < FRESHNESS_DELAY

    def obs(m: str, st: Status, v: Any = None, note: str = "") -> MetricObservation:
        return MetricObservation(media_id, m, st, v, UNITS.get(m, "count"), "lifetime", now, c.version,
                                 provisional, note)

    for m in metrics:
        if m in DEPRECATED:
            out[m] = obs(m, "DEPRECATED", note="removed by Meta; not requested")
        elif m not in supported:
            out[m] = obs(m, "UNSUPPORTED", note=f"not defined for {product_type}")
        else:
            ask.append(m)
    if ask:
        try:
            body = c.media_insights(media_id, ask)
            got = {d["name"]: d for d in body.get("data", [])}
            for m in ask:
                d = got.get(m)
                vals = (d or {}).get("values") or []
                if d is None or not vals or vals[0].get("value") is None:
                    out[m] = obs(m, "PENDING" if provisional else "NOT_RETURNED")
                else:
                    v = vals[0]["value"]
                    out[m] = obs(m, "AVAILABLE", v) if isinstance(v, (int, float)) else \
                        obs(m, "AVAILABLE", None, note="breakdown/object value stored raw")
        except ProviderError as e:
            st: Status = "NOT_PERMITTED" if e.category == ErrorCategory.PERMISSION else "ERROR"
            for m in ask:
                out[m] = obs(m, st, note=str(e)[:200])
    return [out[m] for m in metrics]


def engagement_rate(obs: list[MetricObservation]) -> tuple[float | None, str]:
    """total_interactions / reach, only when both AVAILABLE and reach > 0."""
    d = {o.metric: o for o in obs}
    ti, r = d.get("total_interactions"), d.get("reach")
    if not ti or not r or ti.status != "AVAILABLE" or r.status != "AVAILABLE":
        return None, "insufficient_data"
    if not r.value:
        return None, "zero_reach"
    return float(ti.value) / float(r.value), "ok"
