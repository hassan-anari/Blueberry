"""Publishing state machine, durable scheduler and reconciliation.

Key properties (tested in tests/test_publishing.py):

* Approval binds account + exact asset hashes + caption + options + schedule.
  Any change to those invalidates approval.
* A publication is only QUEUED once its final asset(s) are durably stored on
  the server (desktop may be offline at publish time).
* The ``media_publish`` call is preceded by a durable ``PUBLISHING`` record that
  holds the container id. After a crash or ambiguous response the worker NEVER
  calls ``media_publish`` again blindly; it goes through RECONCILING, which
  inspects the container status:
    - FINISHED  -> publish was not committed; safe to publish the SAME container
    - PUBLISHED -> find the media id (caption + time window match); if exactly one
                   match -> PUBLISHED, otherwise UNKNOWN (human review)
    - EXPIRED   -> containers expire only if never published -> recreate
    - ERROR     -> FAILED
* A single container can be published at most once, so reusing the same
  container id is a natural idempotency key at the provider.
* Cancel/reschedule are compare-and-set transitions allowed only before dispatch.
* Recurring publication expands into deterministic occurrence ids; re-expansion
  cannot create duplicates.
"""
from __future__ import annotations

import hashlib
import json
import sqlite3
import uuid
from dataclasses import dataclass, field
from typing import Any, Callable

from .client import InstagramClient
from .clock import Clock
from .errors import ErrorCategory, ProviderError

# --------------------------------------------------------------------------- states
DRAFT = "DRAFT"
APPROVED = "APPROVED"
NOT_READY = "NOT_READY"              # approved but final asset not durable on server
QUEUED = "QUEUED"
PROCESSING = "PROCESSING"            # container(s) created, provider processing
READY_TO_PUBLISH = "READY_TO_PUBLISH"
PUBLISHING = "PUBLISHING"            # media_publish may be in flight
RECONCILING = "RECONCILING"
PUBLISHED = "PUBLISHED"
UNKNOWN = "UNKNOWN"                  # cannot determine; needs human review, never auto-retried
FAILED = "FAILED"
CANCELLED = "CANCELLED"
BLOCKED = "BLOCKED"                  # auth revoked/expired, missing permission

PRE_DISPATCH = {DRAFT, APPROVED, NOT_READY, QUEUED, PROCESSING, READY_TO_PUBLISH, BLOCKED}
TERMINAL = {PUBLISHED, FAILED, CANCELLED}

ALLOWED = {
    DRAFT: {APPROVED, CANCELLED},
    APPROVED: {NOT_READY, QUEUED, DRAFT, CANCELLED},
    NOT_READY: {QUEUED, DRAFT, CANCELLED, FAILED},
    QUEUED: {PROCESSING, READY_TO_PUBLISH, BLOCKED, FAILED, CANCELLED, DRAFT, QUEUED},
    PROCESSING: {READY_TO_PUBLISH, PROCESSING, QUEUED, FAILED, BLOCKED, CANCELLED, DRAFT},
    READY_TO_PUBLISH: {PUBLISHING, READY_TO_PUBLISH, QUEUED, BLOCKED, CANCELLED, DRAFT, RECONCILING},
    PUBLISHING: {PUBLISHED, RECONCILING, FAILED, READY_TO_PUBLISH, BLOCKED},
    RECONCILING: {PUBLISHED, READY_TO_PUBLISH, QUEUED, UNKNOWN, FAILED, RECONCILING, BLOCKED},
    BLOCKED: {QUEUED, RECONCILING, CANCELLED, DRAFT},
    UNKNOWN: {PUBLISHED, FAILED},   # only via explicit human resolution
    PUBLISHED: set(), FAILED: set(), CANCELLED: set(),
}

KINDS = {"IMAGE", "REEL", "CAROUSEL", "STORY_IMAGE", "STORY_VIDEO"}
CONTAINER_LEAD = 15 * 60          # create containers this long before scheduled time
CONTAINER_MAX_AGE = 23 * 3600     # never publish a container older than this (24h TTL)
LEASE = 120
MAX_RECONCILE = 5
MAX_PROCESSING_POLLS = 10


class TransitionError(RuntimeError):
    pass


@dataclass
class MediaItem:
    sha256: str
    kind: str        # "image" | "video"
    ext: str         # jpg | mp4


@dataclass
class PublicationSpec:
    workspace_id: str
    content_id: str
    content_revision_id: str
    ig_user_id: str
    kind: str
    media: list[MediaItem]
    caption: str
    scheduled_at: float
    timezone: str
    options: dict[str, Any] = field(default_factory=dict)   # cover_url/thumb_offset/share_to_feed/alt_text...
    first_comment: str | None = None


def approval_hash(spec: PublicationSpec) -> str:
    doc = {"acct": spec.ig_user_id, "kind": spec.kind, "media": [m.sha256 for m in spec.media],
           "caption": spec.caption, "at": spec.scheduled_at, "tz": spec.timezone,
           "opts": spec.options, "fc": spec.first_comment, "rev": spec.content_revision_id}
    return hashlib.sha256(json.dumps(doc, sort_keys=True).encode()).hexdigest()


# --------------------------------------------------------------------------- validation
MAX_CAPTION = 2200
MAX_HASHTAGS = 30
MAX_MENTIONS = 20


def validate(spec: PublicationSpec, carousel_max: int = 10) -> list[str]:
    """Pre-flight validation against documented limits (not a substitute for live tests)."""
    errs: list[str] = []
    if spec.kind not in KINDS:
        errs.append("unsupported kind")
    if len(spec.caption) > MAX_CAPTION:
        errs.append("caption exceeds 2200 characters")
    import re
    if len(re.findall(r"(?<!\w)#\w", spec.caption)) > MAX_HASHTAGS:
        errs.append("more than 30 hashtags")
    if len(re.findall(r"(?<!\w)@[\w.]+", spec.caption)) > MAX_MENTIONS:
        errs.append("more than 20 @mentions")
    n = len(spec.media)
    if spec.kind == "CAROUSEL":
        if not 2 <= n <= carousel_max:
            errs.append(f"carousel needs 2..{carousel_max} items")
    elif n != 1:
        errs.append("exactly one media item required")
    for m in spec.media:
        if m.kind == "image" and m.ext.lower() not in ("jpg", "jpeg"):
            errs.append("images must be JPEG")
        if m.kind == "video" and m.ext.lower() not in ("mp4", "mov"):
            errs.append("video must be MP4/MOV")
    if spec.kind in ("IMAGE", "STORY_IMAGE") and spec.media and spec.media[0].kind != "image":
        errs.append("image publication requires an image")
    if spec.kind in ("REEL", "STORY_VIDEO") and spec.media and spec.media[0].kind != "video":
        errs.append("video publication requires a video")
    if spec.kind.startswith("STORY") and spec.first_comment:
        errs.append("first comment is not applicable to stories")
    if "cover_url" in spec.options and spec.kind != "REEL":
        errs.append("cover_url only applies to reels")
    return errs


# --------------------------------------------------------------------------- store
SCHEMA = """
CREATE TABLE IF NOT EXISTS publication(
  id TEXT PRIMARY KEY, workspace_id TEXT NOT NULL, content_id TEXT NOT NULL, content_revision_id TEXT,
  series_id TEXT, occurrence_key TEXT, ig_user_id TEXT NOT NULL, kind TEXT NOT NULL, spec TEXT NOT NULL,
  approval_hash TEXT, approved_by TEXT, scheduled_at REAL NOT NULL, state TEXT NOT NULL,
  container_id TEXT, container_created_at REAL, child_containers TEXT, media_id TEXT, permalink TEXT,
  publish_started_at REAL, published_at REAL, attempts INTEGER NOT NULL DEFAULT 0,
  reconcile_attempts INTEGER NOT NULL DEFAULT 0, polls INTEGER NOT NULL DEFAULT 0,
  next_attempt_at REAL, lease_until REAL, last_error TEXT, version INTEGER NOT NULL DEFAULT 0,
  first_comment_state TEXT, first_comment_id TEXT,
  UNIQUE(series_id, occurrence_key));
CREATE TABLE IF NOT EXISTS publication_event(
  seq INTEGER PRIMARY KEY AUTOINCREMENT, publication_id TEXT, at REAL, from_state TEXT, to_state TEXT,
  detail TEXT);
CREATE TABLE IF NOT EXISTS manual_task(
  id INTEGER PRIMARY KEY AUTOINCREMENT, publication_id TEXT, kind TEXT, due_at REAL, note TEXT);
"""


class PublicationStore:
    def __init__(self, conn: sqlite3.Connection, clock: Clock) -> None:
        self.db, self.clock = conn, clock
        self.db.executescript(SCHEMA)

    def create(self, spec: PublicationSpec, series_id: str | None = None,
               occurrence_key: str | None = None) -> str:
        errs = validate(spec)
        if errs:
            raise ValueError("; ".join(errs))
        pid = str(uuid.uuid5(uuid.NAMESPACE_URL, f"{series_id}/{occurrence_key}")) if series_id \
            else str(uuid.uuid4())
        cur = self.db.execute("""INSERT OR IGNORE INTO publication(id, workspace_id, content_id,
            content_revision_id, series_id, occurrence_key, ig_user_id, kind, spec, scheduled_at, state)
            VALUES(?,?,?,?,?,?,?,?,?,?,?)""",
                              (pid, spec.workspace_id, spec.content_id, spec.content_revision_id, series_id,
                               occurrence_key, spec.ig_user_id, spec.kind, _dump(spec), spec.scheduled_at, DRAFT))
        self.db.commit()
        if cur.rowcount:
            self._event(pid, None, DRAFT, "created")
        return pid

    def get(self, pid: str) -> sqlite3.Row:
        cur = self.db.cursor()
        cur.row_factory = sqlite3.Row
        r = cur.execute("SELECT * FROM publication WHERE id=?", (pid,)).fetchone()
        if r is None:
            raise KeyError(pid)
        return r

    def spec(self, pid: str) -> PublicationSpec:
        return _load(self.get(pid)["spec"])

    def _event(self, pid: str, a: str | None, b: str, detail: str = "") -> None:
        self.db.execute("INSERT INTO publication_event(publication_id, at, from_state, to_state, detail) "
                        "VALUES(?,?,?,?,?)", (pid, self.clock.now(), a, b, detail[:500]))
        self.db.commit()

    def transition(self, pid: str, expected: set[str] | str, to: str, detail: str = "", **cols: Any) -> None:
        """Atomic compare-and-set state transition."""
        exp = {expected} if isinstance(expected, str) else set(expected)
        row = self.get(pid)
        cur_state = row["state"]
        if cur_state not in exp:
            raise TransitionError(f"{pid}: state {cur_state} not in {sorted(exp)}")
        if to not in ALLOWED[cur_state]:
            raise TransitionError(f"illegal transition {cur_state} -> {to}")
        sets = ", ".join([f"{k}=?" for k in cols] + ["state=?", "version=version+1"])
        n = self.db.execute(f"UPDATE publication SET {sets} WHERE id=? AND state=? AND version=?",
                            (*cols.values(), to, pid, cur_state, row["version"])).rowcount
        self.db.commit()
        if n != 1:
            raise TransitionError("concurrent modification")
        self._event(pid, cur_state, to, detail)

    # ------------------------------------------------------------ user commands
    def approve(self, pid: str, approver: str) -> None:
        spec = self.spec(pid)
        self.transition(pid, DRAFT, APPROVED, f"approved by {approver}",
                        approval_hash=approval_hash(spec), approved_by=approver)

    def edit(self, pid: str, **changes: Any) -> None:
        """Editing any bound field invalidates approval (returns to DRAFT)."""
        row = self.get(pid)
        if row["state"] not in PRE_DISPATCH:
            raise TransitionError(f"cannot edit in {row['state']}")
        spec = self.spec(pid)
        for k, v in changes.items():
            setattr(spec, k, v)
        errs = validate(spec)
        if errs:
            raise ValueError("; ".join(errs))
        if row["state"] != DRAFT:
            self.transition(pid, row["state"], DRAFT, "edited: approval invalidated", spec=_dump(spec),
                            scheduled_at=spec.scheduled_at, approval_hash=None, approved_by=None,
                            container_id=None, child_containers=None)
        else:
            self.db.execute("UPDATE publication SET spec=?, scheduled_at=? WHERE id=?",
                            (_dump(spec), spec.scheduled_at, pid))
            self.db.commit()

    def cancel(self, pid: str, actor: str) -> None:
        row = self.get(pid)
        if row["state"] not in PRE_DISPATCH:
            raise TransitionError(f"cannot cancel in {row['state']} (dispatch may have happened)")
        if row["lease_until"] and row["lease_until"] > self.clock.now():
            raise TransitionError("worker holds lease; retry cancel shortly")
        self.transition(pid, PRE_DISPATCH, CANCELLED, f"cancelled by {actor}")

    def reschedule(self, pid: str, new_at: float, approver: str) -> None:
        """Reschedule = edit + re-approval by an authorised approver, atomically before dispatch."""
        row = self.get(pid)
        if row["state"] not in PRE_DISPATCH:
            raise TransitionError(f"cannot reschedule in {row['state']}")
        if row["lease_until"] and row["lease_until"] > self.clock.now():
            raise TransitionError("worker holds lease; retry shortly")
        self.edit(pid, scheduled_at=new_at)
        self.approve(pid, approver)

    def mark_asset_durable(self, pid: str, is_durable: Callable[[str], bool]) -> str:
        row = self.get(pid)
        spec = self.spec(pid)
        if row["approval_hash"] != approval_hash(spec):
            raise TransitionError("approval does not match current spec")
        ok = all(is_durable(m.sha256) for m in spec.media)
        to = QUEUED if ok else NOT_READY
        if row["state"] == to:
            return to
        self.transition(pid, {APPROVED, NOT_READY}, to, "asset durable" if ok else "asset missing")
        return to

    def resolve_unknown(self, pid: str, actor: str, media_id: str | None) -> None:
        if media_id:
            self.transition(pid, UNKNOWN, PUBLISHED, f"resolved by {actor}", media_id=media_id)
        else:
            self.transition(pid, UNKNOWN, FAILED, f"resolved as not published by {actor}")

    def events(self, pid: str) -> list[tuple[str | None, str, str]]:
        return [(r[0], r[1], r[2]) for r in self.db.execute(
            "SELECT from_state, to_state, detail FROM publication_event WHERE publication_id=? ORDER BY seq",
            (pid,))]


def _dump(spec: PublicationSpec) -> str:
    d = dict(spec.__dict__)
    d["media"] = [m.__dict__ for m in spec.media]
    return json.dumps(d, sort_keys=True)


def _load(s: str) -> PublicationSpec:
    d = json.loads(s)
    d["media"] = [MediaItem(**m) for m in d["media"]]
    return PublicationSpec(**d)


# --------------------------------------------------------------------------- recurring
def expand_series(store: PublicationStore, series_id: str, base: PublicationSpec, start: float,
                  every_seconds: float, count: int, approver: str) -> list[str]:
    """Explicit repeat rule -> separate approved occurrences with deterministic ids."""
    ids = []
    for i in range(count):
        at = start + i * every_seconds
        spec = PublicationSpec(**{**base.__dict__, "scheduled_at": at})
        pid = store.create(spec, series_id=series_id, occurrence_key=f"{int(at)}")
        if store.get(pid)["state"] == DRAFT:
            store.approve(pid, approver)
        ids.append(pid)
    return ids


# --------------------------------------------------------------------------- worker
class Crash(Exception):
    """Raised by test crash hooks to simulate abrupt process termination."""


TokenLookup = Callable[[str, str], str | None]   # (workspace_id, ig_user_id) -> access token or None
MediaUrl = Callable[[MediaItem], str]           # signed public URL for Meta to fetch


class PublishWorker:
    def __init__(self, store: PublicationStore, client_factory: Callable[[str], InstagramClient],
                 tokens: TokenLookup, media_url: MediaUrl, clock: Clock,
                 crash_hook: Callable[[str], None] | None = None,
                 delete_supported: bool = False) -> None:
        self.s, self.cf, self.tokens, self.media_url, self.clock = store, client_factory, tokens, media_url, clock
        self.crash = crash_hook or (lambda point: None)
        self.delete_supported = delete_supported

    # ------------------------------------------------------------ scheduling loop
    def due(self) -> list[str]:
        now = self.clock.now()
        rows = self.s.db.execute(
            """SELECT id FROM publication WHERE
               ((state IN ('QUEUED','PROCESSING','READY_TO_PUBLISH') AND scheduled_at - ? <= ?)
                OR state='RECONCILING'
                OR (state='PUBLISHING' AND (lease_until IS NULL OR lease_until < ?)))
               AND (next_attempt_at IS NULL OR next_attempt_at <= ?)
               AND (lease_until IS NULL OR lease_until < ?)
               ORDER BY scheduled_at""", (CONTAINER_LEAD, now, now, now, now)).fetchall()
        return [r[0] for r in rows]

    def run_once(self) -> None:
        for pid in self.due():
            self.step(pid)

    def _lease(self, pid: str) -> bool:
        now = self.clock.now()
        n = self.s.db.execute("UPDATE publication SET lease_until=? WHERE id=? AND "
                              "(lease_until IS NULL OR lease_until < ?)", (now + LEASE, pid, now)).rowcount
        self.s.db.commit()
        return n == 1

    def _release(self, pid: str) -> None:
        self.s.db.execute("UPDATE publication SET lease_until=NULL WHERE id=?", (pid,))
        self.s.db.commit()

    def _backoff(self, pid: str, seconds: float, err: str) -> None:
        self.s.db.execute("UPDATE publication SET next_attempt_at=?, last_error=?, attempts=attempts+1 "
                          "WHERE id=?", (self.clock.now() + seconds, err[:300], pid))
        self.s.db.commit()

    def step(self, pid: str) -> str:
        row = self.s.get(pid)
        # Crash recovery: a PUBLISHING row whose lease lapsed means a worker died mid-call.
        if row["state"] == PUBLISHING:
            self.s.transition(pid, PUBLISHING, RECONCILING, "lease expired during publish: reconcile")
            row = self.s.get(pid)
        if not self._lease(pid):
            return row["state"]
        try:
            token = self.tokens(row["workspace_id"], row["ig_user_id"])
            if token is None:
                to = RECONCILING if row["state"] == RECONCILING else BLOCKED
                if to == BLOCKED:
                    self.s.transition(pid, row["state"], BLOCKED, "no active grant (revoked/disconnected)")
                return self.s.get(pid)["state"]
            client = self.cf(token)
            st = row["state"]
            if st == QUEUED:
                self._create_containers(pid, client)
            elif st == PROCESSING:
                self._poll(pid, client)
            elif st == READY_TO_PUBLISH:
                self._publish(pid, client)
            elif st == RECONCILING:
                self._reconcile(pid, client)
            return self.s.get(pid)["state"]
        except ProviderError as e:
            self._on_error(pid, e)
            return self.s.get(pid)["state"]
        finally:
            # On a simulated crash the lease is NOT released (as with a real dead process).
            if self.s.get(pid)["state"] != PUBLISHING:
                self._release(pid)

    def _on_error(self, pid: str, e: ProviderError) -> None:
        st = self.s.get(pid)["state"]
        if e.category in (ErrorCategory.AUTH_EXPIRED, ErrorCategory.AUTH_REVOKED, ErrorCategory.PERMISSION):
            target = BLOCKED if st != PUBLISHING else RECONCILING
            self.s.transition(pid, st, target, f"auth/permission: {e}")
        elif e.retryable or e.category == ErrorCategory.TIMEOUT:
            self._backoff(pid, 60 * (2 ** min(self.s.get(pid)["attempts"], 6)), str(e))
        elif e.category == ErrorCategory.PUBLISH_LIMIT:
            self._backoff(pid, 3600, str(e))
        elif e.category == ErrorCategory.CONTAINER_EXPIRED and st in (READY_TO_PUBLISH, PROCESSING):
            self.s.transition(pid, st, QUEUED, "container expired: recreate", container_id=None,
                              child_containers=None)
        elif st in (QUEUED, PROCESSING, READY_TO_PUBLISH):
            self.s.transition(pid, st, FAILED, f"provider error: {e}", last_error=str(e))
        else:
            self._backoff(pid, 300, str(e))

    # ------------------------------------------------------------ steps
    def _params(self, spec: PublicationSpec, item: MediaItem, child: bool) -> dict[str, Any]:
        url = self.media_url(item)
        p: dict[str, Any] = {}
        if item.kind == "image":
            p["image_url"] = url
        else:
            p["video_url"] = url
        if child:
            p["is_carousel_item"] = "true"
            if item.kind == "video":
                p["media_type"] = "VIDEO"
            return p
        if spec.kind == "REEL":
            p["media_type"] = "REELS"
            for k in ("cover_url", "thumb_offset", "share_to_feed", "audio_name"):
                if k in spec.options:
                    p[k] = spec.options[k]
        elif spec.kind.startswith("STORY"):
            p["media_type"] = "STORIES"
        if not spec.kind.startswith("STORY"):
            p["caption"] = spec.caption
        if "alt_text" in spec.options and item.kind == "image":
            p["alt_text"] = spec.options["alt_text"]
        return p

    def _create_containers(self, pid: str, c: InstagramClient) -> None:
        spec = self.s.spec(pid)
        row = self.s.get(pid)
        if row["approval_hash"] != approval_hash(spec):
            self.s.transition(pid, QUEUED, DRAFT, "approval mismatch")
            return
        if spec.kind == "CAROUSEL":
            kids = [c.create_container(spec.ig_user_id, **self._params(spec, m, True)) for m in spec.media]
            cid = c.create_container(spec.ig_user_id, media_type="CAROUSEL", children=",".join(kids),
                                     caption=spec.caption)
            self.s.transition(pid, QUEUED, PROCESSING, "carousel containers created", container_id=cid,
                              child_containers=json.dumps(kids), container_created_at=self.clock.now(), polls=0)
        else:
            cid = c.create_container(spec.ig_user_id, **self._params(spec, spec.media[0], False))
            self.s.transition(pid, QUEUED, PROCESSING, "container created", container_id=cid,
                              container_created_at=self.clock.now(), polls=0)
        self.crash("after_container_created")
        self._poll(pid, c)

    def _poll(self, pid: str, c: InstagramClient) -> None:
        row = self.s.get(pid)
        status = c.container_status(row["container_id"])
        if status == "FINISHED":
            self.s.transition(pid, PROCESSING, READY_TO_PUBLISH, "container finished")
            if self.s.get(pid)["scheduled_at"] <= self.clock.now():
                self._publish(pid, c)
        elif status == "IN_PROGRESS":
            polls = row["polls"] + 1
            if polls > MAX_PROCESSING_POLLS:
                self.s.transition(pid, PROCESSING, FAILED, "processing timeout")
            else:
                self.s.db.execute("UPDATE publication SET polls=?, next_attempt_at=? WHERE id=?",
                                  (polls, self.clock.now() + 60, pid))
                self.s.db.commit()
        elif status == "EXPIRED":
            self.s.transition(pid, PROCESSING, QUEUED, "container expired: recreate", container_id=None)
        else:  # ERROR or unexpected
            self.s.transition(pid, PROCESSING, FAILED, f"container status {status}")

    def _publish(self, pid: str, c: InstagramClient) -> None:
        row = self.s.get(pid)
        if row["scheduled_at"] > self.clock.now():
            return
        if self.clock.now() - (row["container_created_at"] or 0) > CONTAINER_MAX_AGE:
            self.s.transition(pid, READY_TO_PUBLISH, QUEUED, "container too old: recreate", container_id=None)
            return
        lim = c.publishing_limit(row["ig_user_id"]).get("data", [{}])[0]
        total = (lim.get("config") or {}).get("quota_total")
        if total is not None and lim.get("quota_usage", 0) >= total:
            self._backoff(pid, 3600, "publishing quota exhausted")
            return
        # Durable intent BEFORE the side effect.
        self.s.transition(pid, READY_TO_PUBLISH, PUBLISHING, "publish dispatched",
                          publish_started_at=self.clock.now())
        self.crash("before_publish_call")
        try:
            media_id = c.publish_container(row["ig_user_id"], row["container_id"])
        except ProviderError as e:
            if e.ambiguous or e.category in (ErrorCategory.TIMEOUT, ErrorCategory.UNKNOWN,
                                             ErrorCategory.NOT_FOUND):
                self.s.transition(pid, PUBLISHING, RECONCILING, f"ambiguous publish: {e}")
            elif e.category == ErrorCategory.MEDIA_NOT_READY:
                self.s.transition(pid, PUBLISHING, READY_TO_PUBLISH, "not ready (definite, not committed)")
                self._backoff(pid, 60, str(e))
            elif e.category == ErrorCategory.CONTAINER_EXPIRED:
                self.s.transition(pid, PUBLISHING, RECONCILING, "container expired at publish: reconcile")
            elif e.category in (ErrorCategory.RATE_LIMIT, ErrorCategory.PUBLISH_LIMIT,
                                ErrorCategory.TRANSIENT) and not e.ambiguous:
                self.s.transition(pid, PUBLISHING, READY_TO_PUBLISH, f"definite non-commit: {e}")
                self._backoff(pid, 300 if e.category != ErrorCategory.PUBLISH_LIMIT else 3600, str(e))
            elif e.category in (ErrorCategory.AUTH_EXPIRED, ErrorCategory.AUTH_REVOKED,
                                ErrorCategory.PERMISSION):
                self.s.transition(pid, PUBLISHING, RECONCILING, f"auth error during publish: {e}")
            else:
                self.s.transition(pid, PUBLISHING, FAILED, f"publish rejected: {e}", last_error=str(e))
            return
        self.crash("after_publish_before_commit")
        self._mark_published(pid, c, media_id, "publish confirmed")

    def _mark_published(self, pid: str, c: InstagramClient, media_id: str, detail: str) -> None:
        st = self.s.get(pid)["state"]
        self.s.transition(pid, st, PUBLISHED, detail, media_id=media_id, published_at=self.clock.now())
        self._post_publish(pid, c)

    def _post_publish(self, pid: str, c: InstagramClient) -> None:
        row = self.s.get(pid)
        spec = self.s.spec(pid)
        if spec.first_comment and row["first_comment_state"] in (None, "SENDING"):
            if row["first_comment_state"] == "SENDING":
                # previous attempt ambiguous: look for our comment before retrying
                found = [x for x in c.list_comments(row["media_id"]).get("data", [])
                         if x.get("text") == spec.first_comment and
                         ((x.get("from") or {}).get("id") == spec.ig_user_id)]
                if found:
                    self._fc(pid, "SENT", found[0]["id"])
                    return
            self._fc(pid, "SENDING", None)
            try:
                cid = c.comment_on_media(row["media_id"], spec.first_comment)
                self._fc(pid, "SENT", cid)
            except ProviderError as e:
                if not e.ambiguous and e.category != ErrorCategory.TIMEOUT:
                    self._fc(pid, "FAILED", None)
        if spec.options.get("delete_after_seconds"):
            due = (row["published_at"] or self.clock.now()) + float(spec.options["delete_after_seconds"])
            if not self.delete_supported:
                self.s.db.execute("INSERT INTO manual_task(publication_id, kind, due_at, note) VALUES(?,?,?,?)",
                                  (pid, "MANUAL_DELETE_REMINDER", due,
                                   "Automatic deletion is not supported on the selected API path; "
                                   "delete manually in Instagram."))
                self.s.db.commit()

    def _fc(self, pid: str, state: str, cid: str | None) -> None:
        self.s.db.execute("UPDATE publication SET first_comment_state=?, first_comment_id=? WHERE id=?",
                          (state, cid, pid))
        self.s.db.commit()

    def _reconcile(self, pid: str, c: InstagramClient) -> None:
        row = self.s.get(pid)
        n = row["reconcile_attempts"] + 1
        self.s.db.execute("UPDATE publication SET reconcile_attempts=? WHERE id=?", (n, pid))
        self.s.db.commit()
        if not row["container_id"]:
            self.s.transition(pid, RECONCILING, QUEUED, "no container: never dispatched")
            return
        try:
            status = c.container_status(row["container_id"])
        except ProviderError as e:
            if n >= MAX_RECONCILE:
                self.s.transition(pid, RECONCILING, UNKNOWN, f"reconcile exhausted: {e}")
            else:
                self._backoff(pid, 60 * n, str(e))
            return
        if status == "FINISHED":
            self.s.transition(pid, RECONCILING, READY_TO_PUBLISH, "container unpublished: safe to retry same id")
            self._publish(pid, c)
        elif status == "PUBLISHED":
            mid = self._find_media(row, c)
            if mid:
                self._mark_published(pid, c, mid, "reconciled: container PUBLISHED, media matched")
            else:
                self.s.transition(pid, RECONCILING, UNKNOWN,
                                  "container PUBLISHED but media not uniquely matched: human review")
        elif status == "EXPIRED":
            mid = self._find_media(row, c)
            if mid:
                self._mark_published(pid, c, mid, "reconciled: matched media")
            else:
                self.s.transition(pid, RECONCILING, QUEUED, "container expired unpublished: recreate",
                                  container_id=None, child_containers=None)
        elif status == "IN_PROGRESS":
            self.s.transition(pid, RECONCILING, READY_TO_PUBLISH, "still processing")
            self._backoff(pid, 60, "processing")
        else:
            self.s.transition(pid, RECONCILING, FAILED, f"container status {status}")

    def _find_media(self, row: sqlite3.Row, c: InstagramClient) -> str | None:
        spec = _load(row["spec"])
        since = (row["publish_started_at"] or 0) - 300
        items = c.list_stories(spec.ig_user_id) if spec.kind.startswith("STORY") \
            else c.list_recent_media(spec.ig_user_id, limit=25)
        want_type = {"IMAGE": "IMAGE", "REEL": "VIDEO", "CAROUSEL": "CAROUSEL_ALBUM",
                     "STORY_IMAGE": "IMAGE", "STORY_VIDEO": "VIDEO"}[spec.kind]
        matches = [m for m in items
                   if _ts(m.get("timestamp")) >= since and m.get("media_type") == want_type
                   and (spec.kind.startswith("STORY") or (m.get("caption") or "") == spec.caption)]
        # stories have no caption: require a unique match within the window
        return str(matches[0]["id"]) if len(matches) == 1 else None


def _ts(v: Any) -> float:
    if isinstance(v, (int, float)):
        return float(v)
    if isinstance(v, str):
        from datetime import datetime
        try:
            return datetime.strptime(v, "%Y-%m-%dT%H:%M:%S%z").timestamp()
        except ValueError:
            return 0.0
    return 0.0
