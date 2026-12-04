"""Official Instagram API (Instagram Login) client abstraction.

Host: graph.instagram.com/{version}. Every method maps 1:1 to an endpoint
listed in INSTAGRAM_CAPABILITY_MATRIX.md. Side-effecting methods surface
timeouts as ``ProviderError(TIMEOUT, ambiguous=True)`` so callers reconcile
instead of blindly retrying.
"""
from __future__ import annotations

from typing import Any

from . import API_VERSION_PIN
from .errors import ErrorCategory, ProviderError, classify
from .transport import Response, Transport, TransportConnectError, TransportTimeout

GRAPH_HOST = "https://graph.instagram.com"

MEDIA_FIELDS = "id,media_type,media_product_type,timestamp,caption,permalink,shortcode"
PROFILE_FIELDS = "user_id,username,account_type,name,profile_picture_url,followers_count,media_count"


class InstagramClient:
    def __init__(self, transport: Transport, access_token: str, version: str = API_VERSION_PIN,
                 host: str = GRAPH_HOST, timeout: float = 30.0) -> None:
        self._t = transport
        self._token = access_token
        self.version = version
        self.host = host
        self.timeout = timeout

    # ------------------------------------------------------------------ core
    def _call(self, method: str, path: str, params: dict[str, Any] | None = None,
              side_effect: bool = False) -> dict[str, Any]:
        url = f"{self.host}/{self.version}/{path.lstrip('/')}"
        p = dict(params or {})
        p["access_token"] = self._token
        try:
            r: Response = self._t.request(method, url, p, timeout=self.timeout)
        except TransportTimeout as e:
            raise ProviderError(ErrorCategory.TIMEOUT, "timeout", ambiguous=side_effect) from e
        except TransportConnectError as e:
            # not delivered: never ambiguous
            raise ProviderError(ErrorCategory.TRANSIENT, "connect error") from e
        if r.status >= 400 or "error" in r.body:
            err = classify(r.status, r.body)
            # a 5xx on a side-effecting call may have committed
            if side_effect and r.status >= 500:
                err.ambiguous = True
            raise err
        return r.body

    # --------------------------------------------------------------- account
    def me(self) -> dict[str, Any]:
        return self._call("GET", "me", {"fields": PROFILE_FIELDS})

    def publishing_limit(self, ig_user_id: str) -> dict[str, Any]:
        return self._call("GET", f"{ig_user_id}/content_publishing_limit",
                          {"fields": "config,quota_usage"})

    # ------------------------------------------------------------ publishing
    def create_container(self, ig_user_id: str, **params: Any) -> str:
        """POST /{ig-user-id}/media. Returns container id.

        Creating a container has no externally visible effect, so a timeout here
        is safe to retry (an orphan container simply expires after 24h).
        """
        body = self._call("POST", f"{ig_user_id}/media", params, side_effect=False)
        return str(body["id"])

    def container_status(self, container_id: str) -> str:
        body = self._call("GET", container_id, {"fields": "status_code,status"})
        return str(body.get("status_code", "UNKNOWN"))

    def publish_container(self, ig_user_id: str, container_id: str) -> str:
        """POST /{ig-user-id}/media_publish. Returns IG media id. SIDE EFFECT."""
        body = self._call("POST", f"{ig_user_id}/media_publish",
                          {"creation_id": container_id}, side_effect=True)
        return str(body["id"])

    def get_media(self, media_id: str) -> dict[str, Any]:
        return self._call("GET", media_id, {"fields": MEDIA_FIELDS})

    def list_recent_media(self, ig_user_id: str, limit: int = 25) -> list[dict[str, Any]]:
        body = self._call("GET", f"{ig_user_id}/media", {"fields": MEDIA_FIELDS, "limit": limit})
        return list(body.get("data", []))

    def list_stories(self, ig_user_id: str) -> list[dict[str, Any]]:
        body = self._call("GET", f"{ig_user_id}/stories", {"fields": MEDIA_FIELDS})
        return list(body.get("data", []))

    # -------------------------------------------------------------- comments
    def list_comments(self, media_id: str, after: str | None = None) -> dict[str, Any]:
        return self._call("GET", f"{media_id}/comments",
                          {"fields": "id,text,timestamp,from,username,parent_id,hidden",
                           "after": after})

    def comment_on_media(self, media_id: str, message: str) -> str:
        return str(self._call("POST", f"{media_id}/comments", {"message": message},
                              side_effect=True)["id"])

    def reply_to_comment(self, comment_id: str, message: str) -> str:
        return str(self._call("POST", f"{comment_id}/replies", {"message": message},
                              side_effect=True)["id"])

    def set_comment_hidden(self, comment_id: str, hidden: bool) -> bool:
        return bool(self._call("POST", comment_id, {"hide": "true" if hidden else "false"},
                               side_effect=True).get("success"))

    def delete_comment(self, comment_id: str) -> bool:
        return bool(self._call("DELETE", comment_id, side_effect=True).get("success"))

    # ------------------------------------------------------------- messaging
    def send_message(self, ig_user_id: str, recipient_igsid: str, message: dict[str, Any],
                     tag: str | None = None) -> dict[str, Any]:
        p: dict[str, Any] = {"recipient": {"id": recipient_igsid}, "message": message}
        if tag:
            p["messaging_type"] = "MESSAGE_TAG"
            p["tag"] = tag
        return self._call("POST", f"{ig_user_id}/messages", p, side_effect=True)

    def send_private_reply(self, ig_user_id: str, comment_id: str, text: str) -> dict[str, Any]:
        return self._call("POST", f"{ig_user_id}/messages",
                          {"recipient": {"comment_id": comment_id}, "message": {"text": text}},
                          side_effect=True)

    def user_profile(self, igsid: str) -> dict[str, Any]:
        """Messaging User Profile API. Available only for users who messaged the account."""
        return self._call("GET", igsid, {"fields": "name,username,profile_pic,follower_count,"
                                                   "is_user_follow_business,is_business_follow_user"})

    def conversations(self, ig_user_id: str, after: str | None = None) -> dict[str, Any]:
        return self._call("GET", f"{ig_user_id}/conversations",
                          {"platform": "instagram", "fields": "id,updated_time", "after": after})

    # -------------------------------------------------------------- insights
    def media_insights(self, media_id: str, metrics: list[str]) -> dict[str, Any]:
        return self._call("GET", f"{media_id}/insights", {"metric": ",".join(metrics)})

    def account_insights(self, ig_user_id: str, metrics: list[str], period: str = "day",
                         metric_type: str | None = "total_value",
                         since: int | None = None, until: int | None = None) -> dict[str, Any]:
        return self._call("GET", f"{ig_user_id}/insights",
                          {"metric": ",".join(metrics), "period": period,
                           "metric_type": metric_type, "since": since, "until": until})
