"""Discovery adapter contract + transparent fallback (G01; BB-DISC-001..016).

No live provider is connected in Phase 01C. The contract makes every result carry
source, collection time, license basis and per-field availability so the UI can
never show an unknown metric as zero and never pool one tenant's API data into
another tenant's results (Meta Platform Terms: per-client data separation).
"""
from __future__ import annotations

import statistics
from datetime import datetime
from enum import Enum
from typing import Literal, Optional, Protocol

from pydantic import BaseModel, ConfigDict, Field

from .persian import normalize_for_match


class LegalBasis(str, Enum):
    USER_PROVIDED = "user_provided"              # user pasted link/notes (BB-DISC-009)
    OWN_ACCOUNT_OAUTH = "own_account_oauth"      # user's own connected professional account
    META_BUSINESS_DISCOVERY = "meta_business_discovery"  # public pro-account metadata via official API
    META_HASHTAG_SEARCH = "meta_hashtag_search"  # official; 30 unique hashtags / 7 days / IG user
    LICENSED_PROVIDER = "licensed_provider"      # contract permitting display to end users
    WEB_CITATION = "web_citation"                # authorized web research with citation


class Capability(str, Enum):
    KEYWORD_SEARCH = "keyword_search"
    HASHTAG_SEARCH = "hashtag_search"
    ACCOUNT_LOOKUP = "account_lookup"
    VIEWS = "views"
    ENGAGEMENT = "engagement"
    PUBLISHED_AT = "published_at"
    TRANSCRIPT = "transcript"


class DiscoveryItem(BaseModel):
    model_config = ConfigDict(extra="forbid")
    tenant_id: str
    item_ref: str                      # permalink or user-provided URL
    author_label: Optional[str] = None
    caption_excerpt: Optional[str] = None
    media_type: Optional[Literal["reel", "image", "carousel", "unknown"]] = "unknown"
    published_at: Optional[datetime] = None
    views: Optional[int] = Field(default=None, ge=0)
    likes: Optional[int] = Field(default=None, ge=0)
    comments: Optional[int] = Field(default=None, ge=0)
    collected_at: datetime
    basis: LegalBasis
    provider: str
    unavailable_fields: list[str] = []


class DiscoveryProvider(Protocol):
    name: str
    capabilities: frozenset[Capability]
    def search(self, tenant_id: str, query: str) -> list[DiscoveryItem]: ...


class ManualReferenceProvider:
    """Always-available fallback: user-entered references only."""
    name = "manual"
    capabilities = frozenset()

    def __init__(self) -> None:
        self._items: list[DiscoveryItem] = []

    def add(self, item: DiscoveryItem) -> None:
        if item.basis != LegalBasis.USER_PROVIDED:
            raise ValueError("manual provider accepts only user-provided references")
        missing = [f for f in ("views", "likes", "comments", "published_at") if getattr(item, f) is None]
        self._items.append(item.model_copy(update={"unavailable_fields": missing}))

    def search(self, tenant_id: str, query: str) -> list[DiscoveryItem]:
        q = normalize_for_match(query)
        return [i for i in self._items if i.tenant_id == tenant_id and q in normalize_for_match(
            " ".join(filter(None, [i.caption_excerpt, i.author_label, i.item_ref])))]


def hashtag_variants(tag: str) -> list[str]:
    """Persian hashtag variants to try within a limited official hashtag budget.
    Only the normalized form is spent by default; others are suggestions for the user."""
    t = tag.lstrip("#").strip()
    norm = normalize_for_match(t).replace(" ", "_")
    variants = [norm, t.replace("\u200c", "_"), t.replace("\u200c", "")]
    out: list[str] = []
    for v in variants:
        if v and v not in out:
            out.append(v)
    return out


class HashtagBudget:
    """Tracks Meta's documented limit: 30 unique hashtags per IG user per rolling 7 days."""
    LIMIT = 30
    WINDOW_DAYS = 7

    def __init__(self) -> None:
        self._used: dict[str, list[tuple[str, datetime]]] = {}

    def try_spend(self, ig_user_id: str, hashtag: str, now: datetime) -> bool:
        used = [(h, t) for h, t in self._used.get(ig_user_id, []) if (now - t).days < self.WINDOW_DAYS]
        if hashtag in {h for h, _ in used}:
            self._used[ig_user_id] = used
            return True
        if len(used) >= self.LIMIT:
            self._used[ig_user_id] = used
            return False
        used.append((hashtag, now))
        self._used[ig_user_id] = used
        return True


class OutlierResult(BaseModel):
    item_ref: str
    score: Optional[float]           # views / median(views of same author's baseline), None if not computable
    baseline_n: int
    reason: str


def outlier_scores(items: list[DiscoveryItem], min_baseline: int = 8) -> list[OutlierResult]:
    """Author-relative outlier score (BB-DISC-006). Documented formula:
        score = views(item) / median(views of the same author's OTHER reels in window)
    Only computed with >= min_baseline other reels with known views. Unknown stays unknown.
    """
    by_author: dict[str, list[DiscoveryItem]] = {}
    for i in items:
        if i.author_label:
            by_author.setdefault(i.author_label, []).append(i)
    out: list[OutlierResult] = []
    for i in items:
        if i.views is None:
            out.append(OutlierResult(item_ref=i.item_ref, score=None, baseline_n=0, reason="views unavailable"))
            continue
        peers = [p.views for p in by_author.get(i.author_label or "", [])
                 if p.item_ref != i.item_ref and p.views is not None and p.media_type == i.media_type]
        if len(peers) < min_baseline:
            out.append(OutlierResult(item_ref=i.item_ref, score=None, baseline_n=len(peers),
                                     reason=f"baseline {len(peers)} < {min_baseline}"))
            continue
        med = statistics.median(peers)
        out.append(OutlierResult(item_ref=i.item_ref, score=round(i.views / med, 2) if med else None,
                                 baseline_n=len(peers), reason="ok" if med else "zero median"))
    return out
