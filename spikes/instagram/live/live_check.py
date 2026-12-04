#!/usr/bin/env python3
"""Gated live validation against the REAL Instagram API (owner-run only).

Never runs in ordinary CI. Every check prints PASS / FAIL / BLOCKED / NOT RUN.

  BB_IG_LIVE=1                 required for any network call (read-only checks)
  BB_IG_TEST_USER_ID           professional TEST account id (allowlist)
  BB_IG_TEST_ACCESS_TOKEN      long-lived token for that account (secret store only)
  BB_IG_API_VERSION            optional, defaults to the pinned version
  BB_IG_LIVE_PUBLISH=1         additionally publishes ONE image to the test account
  BB_IG_TEST_IMAGE_URL         public HTTPS JPEG used by the publish check
  BB_IG_LIVE_MESSAGE=1         additionally sends ONE DM to BB_IG_TEST_RECIPIENT_IGSID
  BB_IG_TEST_RECIPIENT_IGSID   IGSID of a consenting tester who messaged the account <24h ago

Usage:  python live/live_check.py [--json out.json]
Tokens are never printed. Output contains ids and statuses only.
"""
from __future__ import annotations

import json
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

from bb_instagram import API_VERSION_PIN  # noqa: E402
from bb_instagram.client import InstagramClient  # noqa: E402
from bb_instagram.errors import ProviderError  # noqa: E402
from bb_instagram.insights import MEDIA_METRICS, fetch_media_insights  # noqa: E402
from bb_instagram.transport import UrllibTransport  # noqa: E402

results: list[dict] = []


def rec(check: str, status: str, detail: str = "", feature_ids: str = "") -> None:
    results.append({"check": check, "status": status, "detail": detail[:300], "features": feature_ids,
                    "at": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime())})
    print(f"{status:8} {check}  {detail[:160]}")


def main() -> int:
    env = os.environ
    if env.get("BB_IG_LIVE") != "1":
        rec("all", "NOT RUN", "BB_IG_LIVE!=1 (live validation is opt-in)")
        return finish()
    uid, tok = env.get("BB_IG_TEST_USER_ID"), env.get("BB_IG_TEST_ACCESS_TOKEN")
    if not uid or not tok:
        rec("all", "BLOCKED", "BB_IG_TEST_USER_ID / BB_IG_TEST_ACCESS_TOKEN not provided")
        return finish()
    c = InstagramClient(UrllibTransport(), tok, env.get("BB_IG_API_VERSION", API_VERSION_PIN))

    try:
        me = c.me()
        ok = str(me.get("user_id") or me.get("id")) == uid
        rec("me/account_type", "PASS" if ok else "FAIL",
            f"account_type={me.get('account_type')} id_match={ok}", "BB-SOC-001,BB-SOC-002")
        if not ok:
            rec("allowlist", "FAIL", "token account != BB_IG_TEST_USER_ID; aborting")
            return finish()
    except ProviderError as e:
        rec("me/account_type", "FAIL", str(e), "BB-SOC-001")
        return finish()

    try:
        lim = c.publishing_limit(uid)
        rec("content_publishing_limit", "PASS", json.dumps(lim.get("data", []))[:200], "BB-PUB-010")
    except ProviderError as e:
        rec("content_publishing_limit", "FAIL", str(e), "BB-PUB-010")

    media = []
    try:
        media = c.list_recent_media(uid, limit=5)
        rec("list_media", "PASS", f"{len(media)} items", "BB-PUB-017")
    except ProviderError as e:
        rec("list_media", "FAIL", str(e), "BB-PUB-017")

    for m in media[:3]:
        pt = m.get("media_product_type") or ("REELS" if m.get("media_type") == "VIDEO" else "FEED")
        try:
            obs = fetch_media_insights(c, m["id"], pt, sorted(MEDIA_METRICS.get(pt, set())),
                                       published_at=0, now=time.time())
            rec(f"media_insights[{pt}]", "PASS",
                ", ".join(f"{o.metric}:{o.status}" for o in obs), "BB-ANL-002,BB-ANL-007")
        except ProviderError as e:
            rec(f"media_insights[{pt}]", "FAIL", str(e), "BB-ANL-002")
        try:
            cm = c.list_comments(m["id"])
            rec("list_comments", "PASS", f"{len(cm.get('data', []))} comments", "BB-INBOX-001")
        except ProviderError as e:
            rec("list_comments", "FAIL", str(e), "BB-INBOX-001")
        break

    try:
        ai = c.account_insights(uid, ["reach", "views", "accounts_engaged", "total_interactions"])
        rec("account_insights", "PASS", ",".join(d.get("name", "") for d in ai.get("data", [])), "BB-ANL-001")
    except ProviderError as e:
        rec("account_insights", "FAIL", str(e), "BB-ANL-001")

    try:
        conv = c.conversations(uid)
        rec("conversations", "PASS", f"{len(conv.get('data', []))} conversations", "BB-INBOX-002")
    except ProviderError as e:
        rec("conversations", "FAIL", str(e), "BB-INBOX-002")

    if env.get("BB_IG_LIVE_PUBLISH") == "1" and env.get("BB_IG_TEST_IMAGE_URL"):
        try:
            cid = c.create_container(uid, image_url=env["BB_IG_TEST_IMAGE_URL"],
                                     caption=f"Blueberry Phase 01B live test {int(time.time())}")
            for _ in range(10):
                if c.container_status(cid) == "FINISHED":
                    break
                time.sleep(6)
            mid = c.publish_container(uid, cid)
            st_after = c.container_status(cid)
            rec("publish_image", "PASS", f"media_id={mid} container_status_after={st_after}", "BB-PUB-001")
            try:
                c.publish_container(uid, cid)
                rec("republish_same_container", "FAIL", "second publish of same container succeeded",
                    "BB-PUB-017")
            except ProviderError as e:
                rec("republish_same_container", "PASS", f"rejected as expected: {e}", "BB-PUB-017")
        except ProviderError as e:
            rec("publish_image", "FAIL", str(e), "BB-PUB-001")
    else:
        rec("publish_image", "NOT RUN", "BB_IG_LIVE_PUBLISH!=1 or no BB_IG_TEST_IMAGE_URL", "BB-PUB-001")

    rcpt = env.get("BB_IG_TEST_RECIPIENT_IGSID")
    if env.get("BB_IG_LIVE_MESSAGE") == "1" and rcpt:
        try:
            r = c.send_message(uid, rcpt, {"text": "Blueberry Phase 01B live test (tester only)"})
            rec("send_dm_tester", "PASS", f"message_id={r.get('message_id')}", "BB-INBOX-003,BB-AUTO-003")
            prof = c.user_profile(rcpt)
            rec("user_profile_follow_fields", "PASS",
                f"has_is_user_follow_business={'is_user_follow_business' in prof}", "BB-AUTO-011")
        except ProviderError as e:
            rec("send_dm_tester", "FAIL", str(e), "BB-INBOX-003")
    else:
        rec("send_dm_tester", "NOT RUN", "BB_IG_LIVE_MESSAGE!=1 or no allowlisted tester", "BB-INBOX-003")
    return finish()


def finish() -> int:
    out = None
    if "--json" in sys.argv:
        out = sys.argv[sys.argv.index("--json") + 1]
        with open(out, "w") as f:
            json.dump({"api_version": os.environ.get("BB_IG_API_VERSION", API_VERSION_PIN),
                       "results": results}, f, indent=2)
    return 1 if any(r["status"] == "FAIL" for r in results) else 0


if __name__ == "__main__":
    sys.exit(main())
