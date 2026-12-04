"""Deterministic in-memory fake of the official Instagram Graph API.

This is NOT evidence of platform behaviour. It encodes the documented
contract (see INSTAGRAM_CAPABILITY_MATRIX.md) so state machines and failure
handling can be tested without credentials. Fault injection lets tests
simulate timeouts before/after commit, 5xx, rate limits, expired containers.
"""
from __future__ import annotations

import itertools
import re
from dataclasses import dataclass, field
from typing import Any, Callable

from .clock import Clock, FakeClock
from .transport import Response, TransportTimeout

CONTAINER_TTL = 24 * 3600
PRIVATE_REPLY_WINDOW = 7 * 24 * 3600
STANDARD_WINDOW = 24 * 3600
HUMAN_AGENT_WINDOW = 7 * 24 * 3600
PUBLISH_LIMIT_24H = 50  # docs conflict 50 vs 100; clients must read quota_total at runtime


@dataclass
class Fault:
    method: str
    path_regex: str
    kind: str  # timeout_before | timeout_after | http_error | error_after
    status: int = 500
    body: dict[str, Any] = field(default_factory=lambda: {"error": {"code": 2, "message": "transient",
                                                                        "is_transient": True}})
    times: int = 1


def _err(status: int, code: int, msg: str, sub: int | None = None) -> Response:
    e: dict[str, Any] = {"code": code, "message": msg, "type": "OAuthException", "fbtrace_id": "MOCK"}
    if sub is not None:
        e["error_subcode"] = sub
    return Response(status, {"error": e}, {})


class MockGraph:
    def __init__(self, clock: Clock | None = None, ig_user_id: str = "17841400000000001",
                 token: str = "TEST_TOKEN", account_type: str = "BUSINESS",
                 processing_ticks: int = 2) -> None:
        self.clock = clock or FakeClock()
        self.ig_user_id = ig_user_id
        self.valid_tokens = {token}
        self.account_type = account_type
        self.processing_ticks = processing_ticks
        self.faults: list[Fault] = []
        self.calls: list[tuple[str, str, dict[str, Any]]] = []
        self._ids = itertools.count(18000000000000001)
        self.containers: dict[str, dict[str, Any]] = {}
        self.media: dict[str, dict[str, Any]] = {}
        self.comments: dict[str, dict[str, Any]] = {}
        self.sent_messages: list[dict[str, Any]] = []
        self.private_replied: set[str] = set()
        self.last_user_message_at: dict[str, float] = {}
        self.follows: dict[str, bool] = {}
        self.publish_times: list[float] = []
        self.scopes: set[str] = {
            "instagram_business_basic", "instagram_business_content_publish",
            "instagram_business_manage_comments", "instagram_business_manage_messages",
            "instagram_business_manage_insights",
        }

    # ------------------------------------------------------------ helpers
    def nid(self) -> str:
        return str(next(self._ids))

    def add_fault(self, f: Fault) -> None:
        self.faults.append(f)

    def add_comment(self, media_id: str, text: str, from_id: str, username: str = "tester") -> str:
        cid = self.nid()
        self.comments[cid] = {"id": cid, "media_id": media_id, "text": text, "from": {"id": from_id,
                              "username": username}, "timestamp": self.clock.now(), "hidden": False,
                              "parent_id": None}
        return cid

    def user_messaged(self, igsid: str) -> None:
        self.last_user_message_at[igsid] = self.clock.now()

    def _take_fault(self, method: str, path: str) -> Fault | None:
        for f in self.faults:
            if f.method == method and re.fullmatch(f.path_regex, path) and f.times > 0:
                f.times -= 1
                return f
        return None

    # ------------------------------------------------------------ entry
    def request(self, method: str, url: str, params: dict[str, Any] | None = None,
                headers: dict[str, str] | None = None, timeout: float = 30.0) -> Response:
        params = dict(params or {})
        m = re.match(r"https://graph\.instagram\.com/(v\d+\.\d+)/(.*)$", url)
        if not m:
            return _err(400, 100, "unknown host/version")
        path = m.group(2)
        safe = {k: v for k, v in params.items() if k != "access_token"}
        self.calls.append((method, path, safe))
        if params.get("access_token") not in self.valid_tokens:
            return _err(400, 190, "Error validating access token", 463)
        fault = self._take_fault(method, path)
        if fault and fault.kind == "timeout_before":
            raise TransportTimeout("injected timeout before commit")
        if fault and fault.kind == "http_error":
            return Response(fault.status, fault.body, {})
        resp = self._route(method, path, params)
        if fault and fault.kind == "timeout_after":
            raise TransportTimeout("injected timeout after commit")
        if fault and fault.kind == "error_after":
            return Response(fault.status, fault.body, {})
        return resp

    def _route(self, method: str, path: str, p: dict[str, Any]) -> Response:
        u = self.ig_user_id
        routes: list[tuple[str, str, Callable[..., Response]]] = [
            ("GET", r"me", self._me),
            ("GET", rf"{u}/content_publishing_limit", self._limit),
            ("POST", rf"{u}/media", self._create),
            ("POST", rf"{u}/media_publish", self._publish),
            ("GET", rf"{u}/media", self._list_media),
            ("POST", rf"{u}/messages", self._message),
            ("GET", rf"(\d+)/insights", self._media_insights),
            ("GET", rf"(\d+)/comments", self._list_comments),
            ("POST", rf"(\d+)/comments", self._comment),
            ("POST", rf"(\d+)/replies", self._reply),
            ("DELETE", rf"(\d+)", self._delete),
            ("POST", rf"(\d+)", self._hide),
            ("GET", rf"(\d+)", self._get_node),
        ]
        for meth, rx, fn in routes:
            mm = re.fullmatch(rx, path)
            if meth == method and mm:
                return fn(p, *mm.groups())
        return _err(400, 100, f"Unsupported {method} request: {path}")

    def _need(self, scope: str) -> Response | None:
        if scope not in self.scopes:
            return _err(403, 10, f"Application does not have permission ({scope})")
        return None

    # ------------------------------------------------------------ handlers
    def _me(self, p: dict[str, Any]) -> Response:
        return Response(200, {"user_id": self.ig_user_id, "id": self.ig_user_id,
                              "username": "bb_test", "account_type": self.account_type}, {})

    def _limit(self, p: dict[str, Any]) -> Response:
        cutoff = self.clock.now() - 24 * 3600
        used = len([t for t in self.publish_times if t >= cutoff])
        return Response(200, {"data": [{"quota_usage": used,
                                        "config": {"quota_total": PUBLISH_LIMIT_24H,
                                                   "quota_duration": 86400}}]}, {})

    def _create(self, p: dict[str, Any]) -> Response:
        if r := self._need("instagram_business_content_publish"):
            return r
        mt = p.get("media_type")
        is_child = str(p.get("is_carousel_item", "")).lower() == "true"
        if mt == "CAROUSEL":
            kids = [c for c in str(p.get("children", "")).split(",") if c]
            if not 2 <= len(kids) <= 10:
                return _err(400, 100, "carousel requires 2-10 children", 2207028)
            for k in kids:
                c = self.containers.get(k)
                if not c or not c["is_child"]:
                    return _err(400, 100, "invalid child container", 2207026)
        elif mt in ("REELS", "STORIES", "VIDEO") or p.get("video_url"):
            if not p.get("video_url") and not (mt == "STORIES" and p.get("image_url")):
                return _err(400, 100, "video_url required", 2207026)
        else:
            url = str(p.get("image_url", ""))
            if not url:
                return _err(400, 100, "image_url required", 2207026)
            if not url.lower().split("?")[0].endswith((".jpg", ".jpeg")):
                return _err(400, 36001, "Only JPEG images are supported", 2207005)
        cid = self.nid()
        is_video = bool(p.get("video_url"))
        self.containers[cid] = {
            "id": cid, "params": p, "created": self.clock.now(), "is_child": is_child,
            "ticks_left": self.processing_ticks if is_video else 0,
            "status": "IN_PROGRESS" if is_video else "FINISHED", "published_media": None,
        }
        return Response(200, {"id": cid}, {})

    def _container_status(self, c: dict[str, Any]) -> str:
        if c["status"] == "PUBLISHED":
            return "PUBLISHED"
        if self.clock.now() - c["created"] > CONTAINER_TTL:
            c["status"] = "EXPIRED"
            return "EXPIRED"
        if c["status"] == "IN_PROGRESS":
            if c["ticks_left"] <= 0:
                c["status"] = "FINISHED"
            else:
                c["ticks_left"] -= 1
        return c["status"]

    def _publish(self, p: dict[str, Any]) -> Response:
        if r := self._need("instagram_business_content_publish"):
            return r
        cid = str(p.get("creation_id"))
        c = self.containers.get(cid)
        if not c:
            return _err(400, 100, "invalid creation_id")
        st = self._container_status(c)
        if st == "PUBLISHED":
            return _err(400, 24, "media not found (container already published) [mock assumption, UNCONFIRMED]", 2207006)
        if st == "EXPIRED":
            return _err(400, 24, "container does not exist or expired", 2207008)
        if st != "FINISHED":
            return _err(400, 9007, "Media ID is not available", 2207027)
        cutoff = self.clock.now() - 24 * 3600
        if len([t for t in self.publish_times if t >= cutoff]) >= PUBLISH_LIMIT_24H:
            return _err(400, 9, "publishing limit reached", 2207042)
        mid = self.nid()
        mt = c["params"].get("media_type") or "IMAGE"
        product = {"REELS": "REELS", "STORIES": "STORY"}.get(mt, "FEED")
        self.media[mid] = {"id": mid, "caption": c["params"].get("caption", ""),
                           "media_type": "CAROUSEL_ALBUM" if mt == "CAROUSEL" else
                           ("VIDEO" if c["params"].get("video_url") else "IMAGE"),
                           "media_product_type": product, "timestamp": self.clock.now(),
                           "container": cid}
        c["status"] = "PUBLISHED"
        c["published_media"] = mid
        self.publish_times.append(self.clock.now())
        return Response(200, {"id": mid}, {})

    def _list_media(self, p: dict[str, Any]) -> Response:
        items = sorted((m for m in self.media.values() if m["media_product_type"] != "STORY"),
                       key=lambda m: -m["timestamp"])
        return Response(200, {"data": items[: int(p.get("limit", 25))]}, {})

    def _get_node(self, p: dict[str, Any], node: str) -> Response:
        if node in self.containers:
            c = self.containers[node]
            return Response(200, {"id": node, "status_code": self._container_status(c)}, {})
        if node in self.media:
            return Response(200, self.media[node], {})
        if node in self.last_user_message_at:  # user profile API
            fol = self.follows.get(node)
            body: dict[str, Any] = {"id": node, "username": f"user{node[-3:]}"}
            if fol is not None:
                body["is_user_follow_business"] = fol
            return Response(200, body, {})
        return _err(404, 100, "Object does not exist", 33)

    def _list_comments(self, p: dict[str, Any], media_id: str) -> Response:
        if r := self._need("instagram_business_manage_comments"):
            return r
        return Response(200, {"data": [c for c in self.comments.values() if c["media_id"] == media_id]}, {})

    def _comment(self, p: dict[str, Any], media_id: str) -> Response:
        if r := self._need("instagram_business_manage_comments"):
            return r
        if media_id not in self.media:
            return _err(404, 100, "Object does not exist", 33)
        cid = self.add_comment(media_id, str(p.get("message", "")), self.ig_user_id, "bb_test")
        return Response(200, {"id": cid}, {})

    def _reply(self, p: dict[str, Any], comment_id: str) -> Response:
        if r := self._need("instagram_business_manage_comments"):
            return r
        parent = self.comments.get(comment_id)
        if not parent:
            return _err(404, 100, "Object does not exist", 33)
        cid = self.add_comment(parent["media_id"], str(p.get("message", "")), self.ig_user_id, "bb_test")
        self.comments[cid]["parent_id"] = comment_id
        return Response(200, {"id": cid}, {})

    def _hide(self, p: dict[str, Any], node: str) -> Response:
        c = self.comments.get(node)
        if not c or "hide" not in p:
            return _err(400, 100, "Unsupported post request")
        c["hidden"] = str(p["hide"]).lower() == "true"
        return Response(200, {"success": True}, {})

    def _delete(self, p: dict[str, Any], node: str) -> Response:
        if node in self.comments:
            del self.comments[node]
            return Response(200, {"success": True}, {})
        # Media deletion is modelled as UNSUPPORTED unless verified live.
        return _err(400, 100, "Unsupported delete request")

    def _message(self, p: dict[str, Any]) -> Response:
        if r := self._need("instagram_business_manage_messages"):
            return r
        rec = p.get("recipient") or {}
        now = self.clock.now()
        if "comment_id" in rec:
            cid = rec["comment_id"]
            c = self.comments.get(cid)
            if not c:
                return _err(400, 100, "invalid comment")
            if cid in self.private_replied:
                return _err(400, 10, "private reply already sent", 2534023)
            if now - c["timestamp"] > PRIVATE_REPLY_WINDOW:
                return _err(400, 10, "outside private reply window", 2534022)
            self.private_replied.add(cid)
        else:
            igsid = rec.get("id")
            last = self.last_user_message_at.get(igsid)
            window = HUMAN_AGENT_WINDOW if p.get("tag") == "HUMAN_AGENT" else STANDARD_WINDOW
            if last is None or now - last > window:
                return _err(400, 10, "outside allowed messaging window", 2534022)
        mid = "m_" + self.nid()
        self.sent_messages.append({"mid": mid, "recipient": rec, "message": p.get("message"), "at": now})
        return Response(200, {"recipient_id": rec.get("id", "") or "", "message_id": mid}, {})

    def _media_insights(self, p: dict[str, Any], media_id: str) -> Response:
        if r := self._need("instagram_business_manage_insights"):
            return r
        m = self.media.get(media_id)
        if not m:
            return _err(404, 100, "Object does not exist", 33)
        supported = {
            "FEED": {"views", "reach", "likes", "comments", "shares", "saved", "total_interactions"},
            "REELS": {"views", "reach", "likes", "comments", "shares", "saved", "total_interactions",
                      "ig_reels_avg_watch_time", "ig_reels_video_view_total_time"},
            "STORY": {"views", "reach", "replies", "navigation", "shares", "total_interactions"},
        }[m["media_product_type"]]
        req = [x for x in str(p.get("metric", "")).split(",") if x]
        bad = [x for x in req if x not in supported]
        if bad:
            return _err(400, 100, f"metric[{bad[0]}] must be one of the following values: "
                        + ", ".join(sorted(supported)))
        seeded = m.get("seed_metrics", {})
        return Response(200, {"data": [{"name": x, "period": "lifetime",
                                        "values": [{"value": seeded.get(x, 0)}]} for x in req]}, {})
