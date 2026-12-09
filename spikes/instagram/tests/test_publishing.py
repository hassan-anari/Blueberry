"""Deterministic publishing tests: happy paths, provider errors, timeouts,
retries, expired containers, process termination, cancel/reschedule, recurrence."""
import pytest

from bb_instagram.client import InstagramClient
from bb_instagram.mock_provider import Fault
from bb_instagram import publishing as P
from bb_instagram.publishing import (Crash, MediaItem, PublicationSpec, PublicationStore, PublishWorker,
                                     TransitionError, expand_series, validate)

IMG = MediaItem("a" * 64, "image", "jpg")
VID = MediaItem("b" * 64, "video", "mp4")


def spec(clock, kind="IMAGE", media=None, caption="سلام #blueberry", at=None, **kw):
    return PublicationSpec("ws1", "content-1", "rev-1", "17841400000000001", kind, media or [IMG], caption,
                           at if at is not None else clock.now() + 3600, "Asia/Tehran", **kw)


class Env:
    def __init__(self, db, clock, graph, crash_at=None, token=True):
        self.store = PublicationStore(db, clock)
        self.graph, self.clock = graph, clock
        self.token = "TEST_TOKEN" if token else None
        self.crash_at = crash_at

        def hook(point):
            if self.crash_at == point:
                self.crash_at = None
                raise Crash(point)
        self.worker = PublishWorker(self.store, lambda t: InstagramClient(graph, t),
                                    lambda w, u: self.token,
                                    lambda m: f"https://media.example/{m.sha256}.{m.ext}", clock, hook)

    def ready(self, s):
        pid = self.store.create(s)
        self.store.approve(pid, "owner")
        assert self.store.mark_asset_durable(pid, lambda h: True) == P.QUEUED
        return pid

    def run_until(self, pid, states, max_steps=40, tick=300):
        for _ in range(max_steps):
            st = self.store.get(pid)["state"]
            if st in states:
                return st
            self.clock.advance(tick)
            try:
                self.worker.run_once()
            except Crash:
                pass
        return self.store.get(pid)["state"]


@pytest.fixture
def env(db, clock, graph):
    return Env(db, clock, graph)


def publishes(graph):
    return [c for c in graph.calls if c[1].endswith("media_publish")]


# ------------------------------------------------------------------ validation
def test_validation_rules(clock):
    assert validate(spec(clock, media=[MediaItem("x", "image", "png")]))
    assert validate(spec(clock, kind="CAROUSEL", media=[IMG]))
    assert validate(spec(clock, kind="CAROUSEL", media=[IMG] * 11))
    assert not validate(spec(clock, kind="CAROUSEL", media=[IMG, VID]))
    assert validate(spec(clock, caption="x" * 2201))
    assert validate(spec(clock, caption=" ".join(f"#t{i}" for i in range(31))))
    assert validate(spec(clock, kind="STORY_IMAGE", first_comment="hi"))
    assert validate(spec(clock, kind="IMAGE", options={"cover_url": "u"}))
    assert not validate(spec(clock, kind="REEL", media=[VID], options={"cover_url": "https://c/x.jpg"}))


# ------------------------------------------------------------------ happy paths
def test_image_publishes_once_and_links_ids(env, graph):
    pid = env.ready(spec(env.clock))
    assert env.run_until(pid, {P.PUBLISHED}) == P.PUBLISHED
    row = env.store.get(pid)
    assert row["media_id"] in graph.media and row["content_id"] == "content-1"
    assert graph.media[row["media_id"]]["caption"] == "سلام #blueberry"
    assert len(publishes(graph)) == 1


def test_not_published_before_scheduled_time(env, graph):
    pid = env.ready(spec(env.clock, at=env.clock.now() + 10 * 3600))
    env.worker.run_once()
    assert env.store.get(pid)["state"] == P.QUEUED and not graph.containers


def test_reel_waits_for_processing(env, graph):
    pid = env.ready(spec(env.clock, kind="REEL", media=[VID], options={"share_to_feed": "true"}))
    assert env.run_until(pid, {P.PUBLISHED}) == P.PUBLISHED
    params = [c[2] for c in graph.calls if c[1].endswith("/media") and c[0] == "POST"][0]
    assert params["media_type"] == "REELS" and "video_url" in params
    assert len(publishes(graph)) == 1


def test_carousel(env, graph):
    pid = env.ready(spec(env.clock, kind="CAROUSEL", media=[IMG, IMG, VID]))
    assert env.run_until(pid, {P.PUBLISHED}) == P.PUBLISHED
    assert graph.media[env.store.get(pid)["media_id"]]["media_type"] == "CAROUSEL_ALBUM"
    kids = [c for c in graph.calls if c[2].get("is_carousel_item") == "true"]
    assert len(kids) == 3


def test_story(env, graph):
    pid = env.ready(spec(env.clock, kind="STORY_IMAGE", caption=""))
    assert env.run_until(pid, {P.PUBLISHED}) == P.PUBLISHED
    p = [c[2] for c in graph.calls if c[1].endswith("/media") and c[0] == "POST"][0]
    assert p["media_type"] == "STORIES" and "caption" not in p


def test_provider_rejects_invalid_media(env, graph):
    s = spec(env.clock)
    pid = env.ready(s)
    env.worker.media_url = lambda m: "https://media.example/x.png"  # provider will reject non-JPEG
    assert env.run_until(pid, {P.FAILED, P.PUBLISHED}) == P.FAILED


# ------------------------------------------------------------------ readiness / approval
def test_not_ready_without_durable_asset(env):
    pid = env.store.create(spec(env.clock))
    env.store.approve(pid, "owner")
    assert env.store.mark_asset_durable(pid, lambda h: False) == P.NOT_READY
    env.clock.advance(7200)
    env.worker.run_once()
    assert env.store.get(pid)["state"] == P.NOT_READY


def test_edit_invalidates_approval(env):
    pid = env.ready(spec(env.clock))
    env.store.edit(pid, caption="changed")
    assert env.store.get(pid)["state"] == P.DRAFT and env.store.get(pid)["approval_hash"] is None
    with pytest.raises(TransitionError):
        env.store.mark_asset_durable(pid, lambda h: True)


def test_cannot_approve_twice_or_skip(env):
    pid = env.store.create(spec(env.clock))
    with pytest.raises(TransitionError):
        env.store.mark_asset_durable(pid, lambda h: True)


# ------------------------------------------------------------------ ambiguity / idempotency
def test_timeout_before_commit_reconciles_and_publishes_once(env, graph):
    graph.add_fault(Fault("POST", r"\d+/media_publish", "timeout_before"))
    pid = env.ready(spec(env.clock))
    assert env.run_until(pid, {P.PUBLISHED, P.UNKNOWN}) == P.PUBLISHED
    assert len(graph.media) == 1
    assert any("ambiguous" in d for _, _, d in env.store.events(pid))


def test_timeout_after_commit_never_duplicates(env, graph):
    graph.add_fault(Fault("POST", r"\d+/media_publish", "timeout_after"))
    pid = env.ready(spec(env.clock))
    assert env.run_until(pid, {P.PUBLISHED, P.UNKNOWN}) == P.PUBLISHED
    assert len(graph.media) == 1 and len(publishes(graph)) == 1
    assert any("reconciled" in d for _, _, d in env.store.events(pid))


def test_5xx_after_commit_is_ambiguous_not_retried_blindly(env, graph):
    graph.add_fault(Fault("POST", r"\d+/media_publish", "error_after", status=500))
    pid = env.ready(spec(env.clock))
    assert env.run_until(pid, {P.PUBLISHED, P.UNKNOWN}) == P.PUBLISHED
    assert len(graph.media) == 1


def test_published_but_unmatchable_goes_unknown(env, graph):
    graph.add_fault(Fault("POST", r"\d+/media_publish", "timeout_after"))
    pid = env.ready(spec(env.clock))
    env.run_until(pid, {P.RECONCILING})
    for m in graph.media.values():   # simulate caption edited in the IG app after publish
        m["caption"] = "edited by human"
    assert env.run_until(pid, {P.PUBLISHED, P.UNKNOWN}) == P.UNKNOWN
    assert len(graph.media) == 1
    env.store.resolve_unknown(pid, "owner", list(graph.media)[0])
    assert env.store.get(pid)["state"] == P.PUBLISHED


def test_transient_error_definite_then_retry(env, graph):
    graph.add_fault(Fault("POST", r"\d+/media_publish", "http_error", status=400,
                          body={"error": {"code": 2, "message": "temp", "is_transient": True}}))
    pid = env.ready(spec(env.clock))
    assert env.run_until(pid, {P.PUBLISHED}, max_steps=60) == P.PUBLISHED
    assert len(graph.media) == 1


def test_rate_limited_backs_off(env, graph):
    graph.add_fault(Fault("GET", r"\d+/content_publishing_limit", "http_error", status=400,
                          body={"error": {"code": 80002, "message": "BUC"}}, times=2))
    pid = env.ready(spec(env.clock))
    assert env.run_until(pid, {P.PUBLISHED}, max_steps=200) == P.PUBLISHED
    assert env.store.get(pid)["attempts"] >= 2


def test_daily_quota_exhausted_defers(env, graph):
    graph.publish_times = [env.clock.now()] * 50
    pid = env.ready(spec(env.clock))
    env.run_until(pid, {P.PUBLISHED}, max_steps=15)
    assert env.store.get(pid)["state"] == P.READY_TO_PUBLISH
    assert not publishes(graph)
    env.clock.advance(24 * 3600)
    assert env.run_until(pid, {P.PUBLISHED}, max_steps=80) == P.PUBLISHED


# ------------------------------------------------------------------ container expiry
def test_expired_container_is_recreated(env, graph):
    pid = env.ready(spec(env.clock, kind="REEL", media=[VID]))
    env.run_until(pid, {P.PROCESSING})
    env.clock.advance(25 * 3600)
    env.worker.run_once()
    assert env.run_until(pid, {P.PUBLISHED}) == P.PUBLISHED
    assert len([c for c in graph.calls if c[1].endswith("/media") and c[0] == "POST"]) == 2
    assert len(graph.media) == 1


def test_expired_at_publish_time_after_timeout(env, graph):
    graph.add_fault(Fault("POST", r"\d+/media_publish", "timeout_before"))
    pid = env.ready(spec(env.clock))
    env.run_until(pid, {P.RECONCILING})
    env.clock.advance(25 * 3600)   # container expires while we were unable to reconcile
    assert env.run_until(pid, {P.PUBLISHED, P.UNKNOWN}) == P.PUBLISHED
    assert len(graph.media) == 1


# ------------------------------------------------------------------ process termination
@pytest.mark.parametrize("point", ["after_container_created", "before_publish_call",
                                   "after_publish_before_commit"])
def test_crash_points_never_duplicate(db, clock, graph, point):
    e = Env(db, clock, graph, crash_at=point)
    pid = e.ready(spec(clock))
    assert e.run_until(pid, {P.PUBLISHED, P.UNKNOWN}, max_steps=40) == P.PUBLISHED
    assert len(graph.media) == 1


def test_fresh_worker_after_crash(db, clock, graph):
    e = Env(db, clock, graph, crash_at="after_publish_before_commit")
    pid = e.ready(spec(clock))
    clock.advance(3600)
    with pytest.raises(Crash):
        e.worker.run_once()
    assert e.store.get(pid)["state"] == P.PUBLISHING
    # a brand-new worker process (same DB) must not publish again
    e2 = Env.__new__(Env)
    e2.__dict__.update(e.__dict__)
    e2.worker = PublishWorker(e.store, lambda t: InstagramClient(graph, t), lambda w, u: "TEST_TOKEN",
                              lambda m: f"https://media.example/{m.sha256}.jpg", clock)
    assert e2.run_until(pid, {P.PUBLISHED, P.UNKNOWN}, tick=P.LEASE + 1) == P.PUBLISHED
    assert len(graph.media) == 1 and len(publishes(graph)) == 1


# ------------------------------------------------------------------ auth lifecycle
def test_revoked_token_blocks_then_reconnect(env, graph):
    env.token = None
    pid = env.ready(spec(env.clock))
    assert env.run_until(pid, {P.BLOCKED}) == P.BLOCKED
    assert not graph.containers
    env.token = "TEST_TOKEN"
    env.store.transition(pid, P.BLOCKED, P.QUEUED, "reconnected")
    assert env.run_until(pid, {P.PUBLISHED}) == P.PUBLISHED


def test_expired_token_mid_flow_blocks(env, graph):
    pid = env.ready(spec(env.clock))
    graph.valid_tokens = set()   # token invalidated at provider
    assert env.run_until(pid, {P.BLOCKED}) == P.BLOCKED
    graph.valid_tokens = {"TEST_TOKEN"}
    env.store.transition(pid, P.BLOCKED, P.QUEUED, "reconnected")
    assert env.run_until(pid, {P.PUBLISHED}) == P.PUBLISHED


def test_missing_permission_blocks(env, graph):
    graph.scopes.discard("instagram_business_content_publish")
    pid = env.ready(spec(env.clock))
    assert env.run_until(pid, {P.BLOCKED, P.FAILED}) == P.BLOCKED


# ------------------------------------------------------------------ cancel / reschedule
def test_cancel_before_dispatch(env, graph):
    pid = env.ready(spec(env.clock))
    env.store.cancel(pid, "owner")
    env.clock.advance(7200)
    env.worker.run_once()
    assert env.store.get(pid)["state"] == P.CANCELLED and not publishes(graph)


def test_cannot_cancel_after_publish(env):
    pid = env.ready(spec(env.clock))
    env.run_until(pid, {P.PUBLISHED})
    with pytest.raises(TransitionError):
        env.store.cancel(pid, "owner")


def test_cannot_cancel_while_publish_in_flight(db, clock, graph):
    e = Env(db, clock, graph, crash_at="before_publish_call")
    pid = e.ready(spec(clock))
    clock.advance(3600)
    with pytest.raises(Crash):
        e.worker.run_once()
    with pytest.raises(TransitionError):
        e.store.cancel(pid, "owner")


def test_reschedule_requires_reapproval_and_moves_time(env, graph):
    pid = env.ready(spec(env.clock))
    later = env.clock.now() + 5 * 3600
    env.store.reschedule(pid, later, "owner")
    assert env.store.get(pid)["state"] == P.APPROVED
    env.store.mark_asset_durable(pid, lambda h: True)
    env.clock.advance(3700)
    env.worker.run_once()
    assert env.store.get(pid)["state"] == P.QUEUED
    assert env.run_until(pid, {P.PUBLISHED}, max_steps=400) == P.PUBLISHED


# ------------------------------------------------------------------ recurrence / repeats
def test_recurring_series_is_deterministic(env, graph):
    base = spec(env.clock)
    a = expand_series(env.store, "series-1", base, env.clock.now() + 3600, 86400, 3, "owner")
    b = expand_series(env.store, "series-1", base, env.clock.now() + 3600, 86400, 3, "owner")
    assert a == b and len(set(a)) == 3
    n = env.store.db.execute("SELECT count(*) FROM publication WHERE series_id='series-1'").fetchone()[0]
    assert n == 3


# ------------------------------------------------------------------ first comment / deletion
def test_first_comment_once_even_if_ambiguous(env, graph):
    graph.add_fault(Fault("POST", r"\d+/comments", "timeout_after"))
    pid = env.ready(spec(env.clock, first_comment="لینک در بیو"))
    env.run_until(pid, {P.PUBLISHED})
    row = env.store.get(pid)
    assert row["first_comment_state"] == "SENDING"
    env.worker._post_publish(pid, InstagramClient(graph, "TEST_TOKEN"))
    row = env.store.get(pid)
    assert row["first_comment_state"] == "SENT"
    own = [c for c in graph.comments.values() if c["text"] == "لینک در بیو"]
    assert len(own) == 1


def test_scheduled_delete_is_manual_reminder_only(env, graph):
    pid = env.ready(spec(env.clock, options={"delete_after_seconds": 3600}))
    env.run_until(pid, {P.PUBLISHED})
    tasks = env.store.db.execute("SELECT kind FROM manual_task WHERE publication_id=?", (pid,)).fetchall()
    assert tasks == [("MANUAL_DELETE_REMINDER",)]
    assert not [c for c in graph.calls if c[0] == "DELETE"]
    assert env.store.get(pid)["state"] == P.PUBLISHED   # never claims deletion
