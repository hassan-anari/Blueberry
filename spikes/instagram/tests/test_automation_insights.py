import json
import os

import pytest

from bb_instagram.automation import (Context, Event, Rule, Tri, evaluate, follow_status_from_profile,
                                     is_opt_out, matches, normalize, reminder_allowed)
from bb_instagram.executor import Executor
from bb_instagram.insights import engagement_rate, fetch_media_insights
from bb_instagram.mock_provider import Fault
from bb_instagram.webhooks import WebhookInbox, normalize as wh_normalize

from .conftest import FIXTURES

ACCT = "17841400000000001"
ALL = frozenset({"instagram_business_basic", "instagram_business_manage_comments",
                 "instagram_business_manage_messages"})


def ev(kind="comment", text="قیمت؟", at=0.0, **kw):
    d = dict(dedupe_key=f"{kind}:1", account_id=ACCT, actor_id="555", text=text, occurred_at=at,
             media_id="m1", comment_id="c1" if kind == "comment" else None)
    d.update(kw)
    return Event(kind, **d)


def rule(**kw):
    d = dict(id="r1", version=1, trigger="comment", keywords=["قیمت"], mode="word",
             actions=["private_reply", "public_reply"])
    d.update(kw)
    return Rule(**d)


# ------------------------------------------------------------------ normalisation (BB-AUTO-005)
@pytest.mark.parametrize("a,b", [
    ("قيمت", "قیمت"),             # Arabic yeh
    ("كتاب", "کتاب"),             # Arabic kaf
    ("می\u200cخواهم", "می خواهم"),  # ZWNJ half-space
    ("قیـــمت", "قیمت"),          # tatweel
    ("۱۲۳", "123"),
    ("PRICE!!", "price"),
])
def test_normalize(a, b):
    assert normalize(a) == normalize(b)


def test_match_modes():
    assert matches("قيمت چنده؟", ["قیمت"], "word") == "قیمت"
    assert matches("قیمتش", ["قیمت"], "word") is None
    assert matches("قیمتش", ["قیمت"], "contains") == "قیمت"
    assert matches("قیمت", ["قیمت"], "exact") and not matches("قیمت لطفا", ["قیمت"], "exact")


def test_priority_conflict_resolution():
    r1, r2 = rule(id="b", priority=5), rule(id="a", priority=5)
    d = evaluate(ev(at=0), [r1, r2], Context(now=10, scopes=ALL), ACCT)
    assert d.rule_id == "a"


# ------------------------------------------------------------------ private replies / windows
def test_comment_to_dm_allowed_within_7_days():
    d = evaluate(ev(at=0), [rule()], Context(now=6 * 86400, scopes=ALL), ACCT)
    assert [a.allowed for a in d.actions] == [True, True]


def test_private_reply_window_expired():
    d = evaluate(ev(at=0), [rule()], Context(now=7 * 86400 + 1, scopes=ALL), ACCT)
    assert d.actions[0].reason == "private_reply_window_expired"


def test_only_one_private_reply_per_comment():
    d = evaluate(ev(), [rule()], Context(now=1, private_reply_sent_for_comment=True, scopes=ALL), ACCT)
    assert d.actions[0].reason == "private_reply_already_sent"


def test_live_comment_only_during_broadcast():
    e = ev(kind="live_comment", is_live=True, live_active=False, comment_id="c9")
    d = evaluate(e, [rule()], Context(now=1, scopes=ALL), ACCT)
    assert d.actions[0].reason == "live_broadcast_ended"


def test_dm_requires_user_initiated_window():
    r = rule(trigger="message", actions=["dm"])
    m = ev(kind="message", text="سلام قیمت")
    assert evaluate(m, [r], Context(now=10, scopes=ALL), ACCT).actions[0].reason == "no_user_initiated_conversation"
    assert evaluate(m, [r], Context(now=10, last_user_message_at=0, scopes=ALL), ACCT).actions[0].allowed
    assert not evaluate(m, [r], Context(now=86401, last_user_message_at=0, scopes=ALL), ACCT).actions[0].allowed
    assert evaluate(m, [r], Context(now=86401, last_user_message_at=0, ctd_ad_referral=True, scopes=ALL),
                    ACCT).actions[0].allowed


def test_missing_scope_suppresses():
    d = evaluate(ev(), [rule()], Context(now=1, scopes=frozenset()), ACCT)
    assert all(not a.allowed and a.reason.startswith("missing_scope") for a in d.actions)


# ------------------------------------------------------------------ follow status
def test_follow_unknown_is_never_not_following():
    assert follow_status_from_profile(None) == Tri.UNKNOWN
    assert follow_status_from_profile({"username": "x"}) == Tri.UNKNOWN
    assert follow_status_from_profile({"is_user_follow_business": False}) == Tri.FALSE
    r = rule(require_follow=True)
    d = evaluate(ev(), [r], Context(now=1, follow_status=Tri.UNKNOWN, scopes=ALL), ACCT)
    assert d.suppressed == "follow_status_unknown"
    d = evaluate(ev(), [r], Context(now=1, follow_status=Tri.FALSE, scopes=ALL), ACCT)
    assert d.suppressed == "not_following"
    d = evaluate(ev(), [r], Context(now=1, follow_status=Tri.TRUE, scopes=ALL), ACCT)
    assert d.suppressed is None


def test_user_profile_requires_prior_message(graph, client):
    # A commenter who never messaged: profile API is not available -> UNKNOWN, not FALSE
    with pytest.raises(Exception):
        client.user_profile("999")
    graph.user_messaged("999")
    assert follow_status_from_profile(client.user_profile("999")) == Tri.UNKNOWN
    graph.follows["999"] = True
    assert follow_status_from_profile(client.user_profile("999")) == Tri.TRUE


# ------------------------------------------------------------------ safety
@pytest.mark.parametrize("ctxkw,reason", [
    ({"opted_out": True}, "opted_out"), ({"handoff_paused": True}, "human_handoff_active"),
    ({"kill_switch": True}, "kill_switch"), ({"sends_to_user_24h": 1}, "per_user_cap"),
    ({"rule_sends_last_hour": 200}, "per_rule_cap")])
def test_safety_suppression(ctxkw, reason):
    d = evaluate(ev(), [rule()], Context(now=1, scopes=ALL, **ctxkw), ACCT)
    assert d.suppressed == reason and not d.actions


def test_self_and_echo_ignored():
    assert evaluate(ev(actor_id=ACCT), [rule()], Context(now=1, scopes=ALL), ACCT).suppressed == "self_or_echo_event"
    assert evaluate(ev(kind="echo"), [rule()], Context(now=1, scopes=ALL), ACCT).suppressed == "self_or_echo_event"


def test_opt_out_keywords_and_reminders():
    assert is_opt_out("لغو") and is_opt_out("STOP") and not is_opt_out("لغو نکنید لطفا")
    assert reminder_allowed(100, 0, False) == (True, "inside_standard_window")
    assert reminder_allowed(90000, 0, False)[0] is False
    assert reminder_allowed(100, 0, True)[0] is False


# ------------------------------------------------------------------ idempotent execution end-to-end
def test_duplicate_webhook_sends_one_private_reply(db, clock, graph, client):
    media_id = "18000000000000101"
    graph.media[media_id] = {"id": media_id, "caption": "", "media_type": "IMAGE",
                             "media_product_type": "FEED", "timestamp": clock.now()}
    cid = graph.add_comment(media_id, "قیمت لطفا", "232323232")
    body = json.load(open(os.path.join(FIXTURES, "webhooks", "comment.json")))
    body["entry"][0]["changes"][0]["value"]["id"] = cid
    inbox, ex = WebhookInbox(db), Executor(db, clock)
    results = []
    for _ in range(3):   # Meta redelivers
        for ne in wh_normalize(body):
            inbox.ingest([ne])
            e = Event("comment", ne.dedupe_key, ne.account_id, ne.actor_id, ne.text or "", clock.now(),
                      ne.media_id, ne.object_id)
            d = evaluate(e, [rule()], Context(now=clock.now(), scopes=ALL), ACCT)
            results.append(ex.execute(client, ACCT, e, d, {"private_reply": "قیمت‌ها در دایرکت ✅",
                                                           "public_reply": "دایرکت را ببینید"}))
    assert results[0] == [("private_reply", "SENT"), ("public_reply", "SENT")]
    assert results[1] == results[2] == [("private_reply", "DUPLICATE"), ("public_reply", "DUPLICATE")]
    assert len(graph.sent_messages) == 1
    assert len([c for c in graph.comments.values() if c["parent_id"] == cid]) == 1


def test_ambiguous_send_is_unknown_not_resent(db, clock, graph, client):
    graph.add_fault(Fault("POST", r"\d+/messages", "timeout_after"))
    graph.user_messaged("555")
    e = ev(kind="message", text="قیمت", at=clock.now(), dedupe_key="message:mid1")
    r = rule(trigger="message", actions=["dm"])
    d = evaluate(e, [r], Context(now=clock.now(), last_user_message_at=clock.now(), scopes=ALL), ACCT)
    ex = Executor(db, clock)
    assert ex.execute(client, ACCT, e, d, {"dm": "x"}) == [("dm", "UNKNOWN")]
    assert ex.execute(client, ACCT, e, d, {"dm": "x"}) == [("dm", "DUPLICATE")]
    assert len(graph.sent_messages) == 1


def test_simulator_mode_sends_nothing(db, clock, graph, client):
    ex = Executor(db, clock, dry_run=True)
    d = evaluate(ev(), [rule()], Context(now=1, scopes=ALL), ACCT)
    assert ex.execute(client, ACCT, ev(), d, {"private_reply": "a", "public_reply": "b"}) == \
        [("private_reply", "SIMULATED"), ("public_reply", "SIMULATED")]
    assert not graph.sent_messages


def test_provider_enforces_window_even_if_evaluator_wrong(graph, client):
    # defense in depth: provider (mock) rejects out-of-window send with a POLICY/PERMISSION error
    from bb_instagram.errors import ProviderError
    with pytest.raises(ProviderError):
        client.send_message(ACCT, "nobody", {"text": "hi"})


# ------------------------------------------------------------------ insights
def _media(graph, clock, product, seed):
    mid = graph.nid()
    graph.media[mid] = {"id": mid, "media_type": "VIDEO", "media_product_type": product,
                        "timestamp": clock.now(), "caption": "", "seed_metrics": seed}
    return mid


def test_insights_zero_vs_missing_vs_unsupported(graph, client, clock):
    mid = _media(graph, clock, "FEED", {"likes": 0, "reach": 120, "total_interactions": 6})
    obs = fetch_media_insights(client, mid, "FEED",
                               ["likes", "reach", "total_interactions", "ig_reels_avg_watch_time",
                                "impressions"], published_at=clock.now() - 3 * 86400, now=clock.now())
    d = {o.metric: o for o in obs}
    assert d["likes"].status == "AVAILABLE" and d["likes"].value == 0
    assert d["ig_reels_avg_watch_time"].status == "UNSUPPORTED" and d["ig_reels_avg_watch_time"].value is None
    assert d["impressions"].status == "DEPRECATED"
    assert not any(c[2].get("metric", "").count("impressions") for c in graph.calls)
    rate, why = engagement_rate(obs)
    assert why == "ok" and rate == pytest.approx(0.05)


def test_reels_watch_time_units(graph, client, clock):
    mid = _media(graph, clock, "REELS", {"ig_reels_avg_watch_time": 4200})
    o = fetch_media_insights(client, mid, "REELS", ["ig_reels_avg_watch_time"], clock.now() - 3 * 86400,
                             clock.now())[0]
    assert o.status == "AVAILABLE" and o.unit == "ms" and not o.provisional


def test_insights_pending_and_not_permitted(graph, client, clock):
    mid = _media(graph, clock, "FEED", {})
    o = fetch_media_insights(client, mid, "FEED", ["reach"], clock.now() - 3600, clock.now())[0]
    assert o.provisional
    graph.scopes.discard("instagram_business_manage_insights")
    o = fetch_media_insights(client, mid, "FEED", ["reach"], clock.now() - 3600, clock.now())[0]
    assert o.status == "NOT_PERMITTED" and o.value is None


def test_engagement_rate_never_invents():
    from bb_instagram.insights import MetricObservation
    mk = lambda m, s, v: MetricObservation("x", m, s, v, "count", "lifetime", 0, "v25.0", False)
    assert engagement_rate([mk("reach", "AVAILABLE", 0), mk("total_interactions", "AVAILABLE", 0)]) == \
        (None, "zero_reach")
    assert engagement_rate([mk("reach", "NOT_RETURNED", None), mk("total_interactions", "AVAILABLE", 3)]) == \
        (None, "insufficient_data")
