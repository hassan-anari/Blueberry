"""Automation rule matching and eligibility evaluation.

The evaluator is a pure function: (event, rule, context) -> Decision.
It never sends anything. Execution happens elsewhere, after the decision is
persisted with an idempotency key derived from (rule version, event dedupe key,
action index), so replayed webhooks cannot cause duplicate sends.

Policy encoded (official docs, retrieved 2026-12-04; see capability matrix):
* Private reply: one per comment, within 7 days of the comment (Live: during broadcast).
* Standard messaging window: 24h since the user's last message (7d after a CTD ad referral).
* HUMAN_AGENT tag: 7 days, human-sent only; automation may NOT use it.
* User profile (incl. follow status) is only available after the user messaged
  the account or tapped an ice breaker / persistent menu item. Missing data
  -> follow status UNKNOWN. UNKNOWN never counts as "not following".
* Opt-out, human handoff, per-user and per-rule caps, and self/echo events
  always suppress.
"""
from __future__ import annotations

import hashlib
import re
import unicodedata
from dataclasses import dataclass, field
from enum import Enum
from typing import Literal

PRIVATE_REPLY_WINDOW = 7 * 24 * 3600
STANDARD_WINDOW = 24 * 3600
CTD_AD_WINDOW = 7 * 24 * 3600

# ------------------------------------------------------------------ normalisation
_ARABIC_TO_PERSIAN = str.maketrans({
    "\u064a": "\u06cc",  # Arabic Yeh -> Farsi Yeh
    "\u0649": "\u06cc",  # Alef Maksura -> Farsi Yeh
    "\u0643": "\u06a9",  # Arabic Kaf -> Keheh
    "\u0629": "\u0647",  # Teh Marbuta -> Heh
    "\u0623": "\u0627", "\u0625": "\u0627", "\u0622": "\u0627",  # Alef variants -> Alef (match only)
})
_DIGITS = str.maketrans("۰۱۲۳۴۵۶۷۸۹٠١٢٣٤٥٦٧٨٩", "01234567890123456789")
_DIACRITICS = re.compile(r"[\u064b-\u065f\u0670\u0640]")  # harakat + tatweel
_ZW = re.compile(r"[\u200c\u200d\u200e\u200f\u00a0\ufeff]")


def normalize(text: str) -> str:
    """Matching key only. The original text is always logged unchanged (BB-AUTO-005)."""
    t = unicodedata.normalize("NFKC", text or "")
    t = t.translate(_ARABIC_TO_PERSIAN).translate(_DIGITS)
    t = _DIACRITICS.sub("", t)
    t = _ZW.sub(" ", t)              # half-space (ZWNJ) and friends -> space
    t = t.casefold()
    t = re.sub(r"[^\w\s]", " ", t)
    return re.sub(r"\s+", " ", t).strip()


MatchMode = Literal["exact", "contains", "word"]


def matches(text: str, keywords: list[str], mode: MatchMode) -> str | None:
    n = normalize(text)
    for kw in keywords:
        k = normalize(kw)
        if not k:
            continue
        if mode == "exact" and n == k:
            return kw
        if mode == "contains" and k in n:
            return kw
        if mode == "word" and re.search(rf"(?:^|\s){re.escape(k)}(?:\s|$)", n):
            return kw
    return None


# ------------------------------------------------------------------ model
class Tri(str, Enum):
    TRUE = "TRUE"
    FALSE = "FALSE"
    UNKNOWN = "UNKNOWN"


@dataclass
class Rule:
    id: str
    version: int
    trigger: Literal["comment", "message", "postback"]
    keywords: list[str]
    mode: MatchMode = "contains"
    priority: int = 100
    media_ids: list[str] | None = None          # None = all posts of the account
    actions: list[str] = field(default_factory=lambda: ["private_reply"])  # private_reply|public_reply|dm
    require_follow: bool = False
    on_follow_unknown: Literal["suppress", "ask_to_follow", "proceed"] = "suppress"
    per_user_cap_24h: int = 1
    per_rule_cap_hour: int = 200                # Blueberry's own conservative cap (not a Meta number)
    active: bool = True


@dataclass
class Event:
    kind: Literal["comment", "live_comment", "message", "postback", "echo"]
    dedupe_key: str
    account_id: str
    actor_id: str | None
    text: str
    occurred_at: float
    media_id: str | None = None
    comment_id: str | None = None
    is_live: bool = False
    live_active: bool = False


@dataclass
class Context:
    now: float
    last_user_message_at: float | None = None
    ctd_ad_referral: bool = False
    private_reply_sent_for_comment: bool = False
    follow_status: Tri = Tri.UNKNOWN
    opted_out: bool = False
    handoff_paused: bool = False
    sends_to_user_24h: int = 0
    rule_sends_last_hour: int = 0
    kill_switch: bool = False
    scopes: frozenset[str] = frozenset()


@dataclass
class ActionDecision:
    action: str
    allowed: bool
    reason: str
    idempotency_key: str
    channel: str | None = None   # "private_reply" | "standard_window" | "public_comment"


@dataclass
class Decision:
    matched: bool
    rule_id: str | None
    rule_version: int | None
    keyword: str | None
    actions: list[ActionDecision]
    suppressed: str | None = None


def idem(rule: Rule, ev: Event, i: int, action: str) -> str:
    return hashlib.sha256(f"{rule.id}:{rule.version}:{ev.dedupe_key}:{i}:{action}".encode()).hexdigest()[:32]


def select_rule(ev: Event, rules: list[Rule]) -> tuple[Rule, str] | None:
    """Deterministic conflict resolution: lowest priority number, then rule id."""
    cands = []
    trig = "comment" if ev.kind in ("comment", "live_comment") else ev.kind
    for r in rules:
        if not r.active or r.trigger != trig:
            continue
        if r.media_ids is not None and ev.media_id not in r.media_ids:
            continue
        kw = matches(ev.text, r.keywords, r.mode)
        if kw is not None:
            cands.append((r.priority, r.id, r, kw))
    if not cands:
        return None
    cands.sort(key=lambda x: (x[0], x[1]))
    return cands[0][2], cands[0][3]


def evaluate(ev: Event, rules: list[Rule], ctx: Context, own_account_id: str) -> Decision:
    if ev.kind == "echo" or ev.actor_id == own_account_id:
        return Decision(False, None, None, None, [], "self_or_echo_event")
    sel = select_rule(ev, rules)
    if sel is None:
        return Decision(False, None, None, None, [], "no_rule_matched")
    rule, kw = sel
    base = Decision(True, rule.id, rule.version, kw, [])
    for reason, cond in (("kill_switch", ctx.kill_switch), ("opted_out", ctx.opted_out),
                         ("human_handoff_active", ctx.handoff_paused),
                         ("per_user_cap", ctx.sends_to_user_24h >= rule.per_user_cap_24h),
                         ("per_rule_cap", ctx.rule_sends_last_hour >= rule.per_rule_cap_hour)):
        if cond:
            base.suppressed = reason
            return base
    if rule.require_follow:
        if ctx.follow_status == Tri.FALSE:
            base.suppressed = "not_following"
            return base
        if ctx.follow_status == Tri.UNKNOWN and rule.on_follow_unknown == "suppress":
            base.suppressed = "follow_status_unknown"
            return base
    for i, a in enumerate(rule.actions):
        base.actions.append(_eligible(a, i, ev, rule, ctx))
    return base


def _eligible(a: str, i: int, ev: Event, rule: Rule, ctx: Context) -> ActionDecision:
    k = idem(rule, ev, i, a)
    if a == "public_reply":
        if ev.kind not in ("comment", "live_comment") or not ev.comment_id:
            return ActionDecision(a, False, "public_reply_requires_comment", k)
        if "instagram_business_manage_comments" not in ctx.scopes:
            return ActionDecision(a, False, "missing_scope:instagram_business_manage_comments", k)
        if ev.is_live:
            return ActionDecision(a, False, "live_comment_reply_unsupported", k)
        return ActionDecision(a, True, "ok", k, "public_comment")
    if "instagram_business_manage_messages" not in ctx.scopes:
        return ActionDecision(a, False, "missing_scope:instagram_business_manage_messages", k)
    if a == "private_reply":
        if ev.kind not in ("comment", "live_comment") or not ev.comment_id:
            return ActionDecision(a, False, "private_reply_requires_comment", k)
        if ctx.private_reply_sent_for_comment:
            return ActionDecision(a, False, "private_reply_already_sent", k)
        if ev.is_live and not ev.live_active:
            return ActionDecision(a, False, "live_broadcast_ended", k)
        if not ev.is_live and ctx.now - ev.occurred_at > PRIVATE_REPLY_WINDOW:
            return ActionDecision(a, False, "private_reply_window_expired", k)
        return ActionDecision(a, True, "ok", k, "private_reply")
    if a == "dm":
        last = ctx.last_user_message_at
        window = CTD_AD_WINDOW if ctx.ctd_ad_referral else STANDARD_WINDOW
        if last is None:
            return ActionDecision(a, False, "no_user_initiated_conversation", k)
        if ctx.now - last > window:
            return ActionDecision(a, False, "outside_messaging_window", k)
        return ActionDecision(a, True, "ok", k, "standard_window")
    return ActionDecision(a, False, "unsupported_action", k)


def follow_status_from_profile(profile: dict | None) -> Tri:
    """Map User Profile API response to a tri-state. Absent field -> UNKNOWN (never FALSE)."""
    if not profile or "is_user_follow_business" not in profile:
        return Tri.UNKNOWN
    v = profile["is_user_follow_business"]
    if v is True:
        return Tri.TRUE
    if v is False:
        return Tri.FALSE
    return Tri.UNKNOWN


# ------------------------------------------------------------------ reminders / follow-ups
def reminder_allowed(now: float, last_user_message_at: float | None, opted_out: bool,
                     marketing_optin_verified: bool = False) -> tuple[bool, str]:
    """Automated follow-up/reminder: only inside the standard window.

    Marketing-message opt-in on the Instagram Login path is UNCONFIRMED, so it is
    never assumed; ``marketing_optin_verified`` must stay False until a live test
    proves the capability.
    """
    if opted_out:
        return False, "opted_out"
    if last_user_message_at is not None and now - last_user_message_at <= STANDARD_WINDOW:
        return True, "inside_standard_window"
    if marketing_optin_verified:
        return True, "marketing_optin"
    return False, "outside_window_no_verified_optin"


OPT_OUT_KEYWORDS = ["stop", "unsubscribe", "لغو", "توقف", "لغو عضویت"]


def is_opt_out(text: str) -> bool:
    return matches(text, OPT_OUT_KEYWORDS, "exact") is not None
