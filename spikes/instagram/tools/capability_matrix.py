#!/usr/bin/env python3
"""Single source of truth for the Instagram capability matrix.

Generates docs/phase01/agent-b/INSTAGRAM_CAPABILITY_MATRIX.json and .md.
Run:  python tools/capability_matrix.py  (from spikes/instagram)
A test asserts every relevant Phase 00 feature id is covered and the
generated files are up to date.
"""
from __future__ import annotations

import json
import os
import sys

RETRIEVED = "2026-12-04"
API = "v25.0"
H = "https://graph.instagram.com/v25.0"

U = {  # evidence URLs (official Meta docs, retrieved 2026-12-04)
    "overview": "https://developers.facebook.com/docs/instagram-platform/overview/",
    "login": "https://developers.facebook.com/docs/instagram-platform/instagram-api-with-instagram-login/business-login",
    "publish": "https://developers.facebook.com/docs/instagram-platform/content-publishing",
    "media_ref": "https://developers.facebook.com/docs/instagram-platform/instagram-graph-api/reference/ig-user/media",
    "media_node": "https://developers.facebook.com/docs/instagram-platform/reference/instagram-media",
    "limit": "https://developers.facebook.com/docs/instagram-platform/instagram-graph-api/reference/ig-user/content_publishing_limit",
    "comments": "https://developers.facebook.com/docs/instagram-platform/comment-moderation",
    "comment_ref": "https://developers.facebook.com/documentation/instagram-platform/instagram-graph-api/reference/ig-comment",
    "media_comments": "https://developers.facebook.com/documentation/instagram-platform/instagram-graph-api/reference/ig-media/comments",
    "messaging": "https://developers.facebook.com/docs/instagram-platform/instagram-api-with-instagram-login/messaging-api",
    "private": "https://developers.facebook.com/docs/instagram-platform/private-replies",
    "profile": "https://developers.facebook.com/docs/instagram-platform/instagram-api-with-instagram-login/messaging-api/user-profile",
    "webhooks": "https://developers.facebook.com/documentation/instagram-platform/webhooks/setup",
    "wh_fields": "https://developers.facebook.com/documentation/instagram-platform/webhooks/fields",
    "media_ins": "https://developers.facebook.com/docs/instagram-platform/reference/instagram-media/insights",
    "user_ins": "https://developers.facebook.com/docs/instagram-platform/api-reference/instagram-user/insights",
    "rate": "https://developers.facebook.com/docs/graph-api/overview/rate-limiting",
    "errors": "https://developers.facebook.com/docs/instagram-platform/instagram-graph-api/reference/error-codes",
    "review": "https://developers.facebook.com/documentation/instagram-platform/app-review",
    "access": "https://developers.facebook.com/documentation/development/graph-api/overview/access-levels",
    "bv": "https://developers.facebook.com/documentation/development/release/business-verification",
    "changelog": "https://developers.facebook.com/docs/instagram-platform/changelog/",
    "graph_changelog": "https://developers.facebook.com/docs/graph-api/changelog/",
    "human_agent": "https://developers.facebook.com/documentation/development/features-reference/human-agent",
    "devpolicy": "https://developers.facebook.com/devpolicy/",
    "commercial": "https://www.facebook.com/legal/commercial_terms",
    "unified": "https://developers.facebook.com/documentation/instagram-platform/instagram-api-with-unified-login",
    "conversations": "https://developers.facebook.com/documentation/instagram-platform/instagram-api-with-instagram-login/conversations-api",
    "deletion": "https://developers.facebook.com/documentation/development/create-an-app/app-dashboard/data-deletion-callback",
    "icebreakers": "https://developers.facebook.com/documentation/instagram-platform/instagram-api-with-instagram-login/messaging-api/ice-breakers",
    "menu": "https://developers.facebook.com/documentation/instagram-platform/instagram-api-with-instagram-login/messaging-api/persistent-menu",
    "templates": "https://developers.facebook.com/documentation/instagram-platform/instagram-api-with-instagram-login/messaging-api/generic-template",
    "quick": "https://developers.facebook.com/documentation/instagram-platform/instagram-api-with-instagram-login/messaging-api/quick-replies",
    "terms": "https://developers.facebook.com/terms/",
    "button": "https://developers.facebook.com/documentation/instagram-platform/instagram-api-with-instagram-login/messaging-api/button-template",
    "connected_tools": "https://developers.facebook.com/documentation/business-messaging/instagram-messaging/get-started",
    "marketing": "https://developers.facebook.com/docs/messenger-platform/marketing-messages/",
}

P_BASIC = "instagram_business_basic"
P_PUB = "instagram_business_content_publish"
P_COM = "instagram_business_manage_comments"
P_MSG = "instagram_business_manage_messages"
P_INS = "instagram_business_manage_insights"

ELIG = "Instagram professional account (Business or Creator); Creator publishing UNCONFIRMED until live test"
REVIEW_ADV = ("Standard Access suffices for accounts with a role on the app; serving other users needs "
              "Advanced Access = App Review + Business Verification + Live mode")
REGION = ("Meta Commercial Terms bar commercial activity by parties located in US-embargoed countries unless "
          "authorized by law; operating entity jurisdiction must be cleared by counsel (G02 blocker)")
DEPS = "Meta app (Instagram Login), public HTTPS domain, server secret store"
LIVE_BLOCKED = "DOC_CONFIRMED + MOCK_TESTED; LIVE NOT RUN (no app/test account)"

# status buckets
VERIFIED_INTERNAL = "VERIFIED_PROTOTYPE_INTERNAL"   # no provider dependency; deterministic tests pass
CONDITIONAL = "CONDITIONAL"                         # documented official op; live validation pending
UNSUPPORTED = "UNSUPPORTED"                         # no official op on selected path
BLOCKED = "BLOCKED"                                 # feasibility undeterminable from docs / external blocker
OUT = "OUT_OF_SCOPE_AGENT_B"                        # owned by another agent/gate; noted only
DESIGN = "DESIGN_ONLY"                              # internal Blueberry feature, contract designed, not prototyped


def f(fid, title, cls, endpoint="—", method="—", perm="—", elig="—", review="—", limits="—",
      region="—", deps="—", feas="", ev=(), status="", fallback="—", tests="", notes=""):
    return dict(feature_id=fid, title=title, classification=cls, endpoint=endpoint, method=method,
                permission=perm, account_eligibility=elig, app_review=review, rate_limits_policy=limits,
                regional=region, dependencies=deps, feasibility=feas, evidence=[U[e] for e in ev],
                retrieved=RETRIEVED, verification_status=status, fallback=fallback, prototype_tests=tests,
                notes=notes)


def official(fid, title, endpoint, method, perm, limits, ev, feas, fallback, tests="", notes="",
             cls=CONDITIONAL, status=LIVE_BLOCKED, elig=ELIG, review=REVIEW_ADV):
    return f(fid, title, cls, endpoint, method, perm, elig, review, limits, REGION, DEPS, feas, ev, status,
             fallback, tests, notes)


def internal(fid, title, feas, tests="", cls=VERIFIED_INTERNAL, notes="", fallback="—", deps="Blueberry backend"):
    return f(fid, title, cls, "Blueberry internal", "—", "—", "n/a", "n/a", "—", "—", deps, feas, (),
             "PROTOTYPE TESTS PASS (mock); no live dependency" if cls == VERIFIED_INTERNAL else
             "Contract designed; not prototyped in 01B", fallback, tests, notes)


MATRIX = [
    # ---------------------------------------------------------------- SOC
    official("BB-SOC-001", "Official Instagram OAuth",
             "https://www.instagram.com/oauth/authorize ; POST https://api.instagram.com/oauth/access_token ; "
             "GET /access_token?grant_type=ig_exchange_token", "GET/POST", P_BASIC,
             "code valid 1h single use; short-lived token 1h; long-lived 60d",
             ("login", "overview"), "HIGH technically; commercial use blocked by G02 eligibility",
             "Disable online integrations; manual export", "tests/test_foundation.py::test_exchange_and_refresh, "
             "test_state_roundtrip_and_replay"),
    official("BB-SOC-002", "Capability and scope negotiation", "GET /me?fields=user_id,username,account_type ; "
             "token 'permissions' from code exchange", "GET", P_BASIC, "BUC 4800×impressions/24h",
             ("login", "overview"), "HIGH: granted scopes returned at code exchange; account_type via /me",
             "Disable operations lacking scope", "tests/test_foundation.py::test_missing_scopes"),
    internal("BB-SOC-003", "Token storage and renewal",
             "Fernet-encrypted store; refresh when ≥24h old and within horizon; expired -> reconnect",
             "test_token_store_encrypts_and_revokes, test_exchange_and_refresh, test_expired_token_cannot_refresh",
             notes="Refresh endpoint GET /refresh_access_token?grant_type=ig_refresh_token is official; live NOT RUN"),
    internal("BB-SOC-004", "Disconnect and revocation",
             "Revoked grant -> dependent publications BLOCKED; no calls made; reconnect resumes safely",
             "test_revoked_token_blocks_then_reconnect, test_expired_token_mid_flow_blocks",
             notes="Deauthorize callback URL configured in App Dashboard; Instagram-Login payload format UNCONFIRMED"),
    official("BB-SOC-005", "Webhook verification", "GET/POST {BB_PUBLIC_BASE_URL}/webhooks/instagram ; "
             "POST /{ig-id}/subscribed_apps", "GET/POST", f"{P_BASIC} + field-specific scopes",
             "Meta retries up to 36h; batches ≤1000; app must be Live; comments webhooks need Advanced Access "
             "and public account", ("webhooks", "wh_fields"),
             "HIGH: X-Hub-Signature-256 HMAC-SHA256 over raw body; dedupe persisted",
             "Polling of comments/conversations at bounded cadence",
             "test_signature_valid_invalid_and_tampered, test_duplicate_delivery_dedup, test_fastapi_receiver",
             notes="Which secret signs on Instagram Login (Instagram app secret assumed) UNCONFIRMED"),
    official("BB-SOC-006", "Multiple Instagram accounts", "per-account OAuth grant; all calls on /{ig-user-id}",
             "—", P_BASIC, "BUC limit is per app–account pair", ("overview", "rate"),
             "HIGH: tokens are per account; tenant key on every grant", "—",
             "test_token_store_encrypts_and_revokes (tenant isolation)"),
    internal("BB-SOC-007", "Rate limits and error mapping",
             "Codes 4/17/32/341/613/80002 -> backoff; 190 -> reauth; 2207051/2207050 -> no auto-retry",
             "test_classify, test_rate_limited_backs_off, test_daily_quota_exhausted_defers",
             notes="X-Business-Use-Case-Usage header parsing designed (API_CONTRACTS.md), not prototyped"),
    internal("BB-SOC-008", "Platform capability placeholders", "No OAuth/clients exist for YouTube/TikTok in spike",
             cls=DESIGN),
    # ---------------------------------------------------------------- PUB
    official("BB-PUB-001", "Instagram image publishing", f"POST {H}/{{ig-user-id}}/media (image_url) ; "
             "POST /{ig-user-id}/media_publish", "POST", P_PUB,
             "JPEG only ≤8MB, 4:5–1.91:1; posts/24h CONFLICT 50 vs 100 (read quota_total); 400 containers/24h",
             ("publish", "media_ref", "limit"), "HIGH",
             "Manual export + caption copy (BB-PUB-016)", "test_image_publishes_once_and_links_ids"),
    official("BB-PUB-002", "Instagram Reel publishing", "POST /{ig-user-id}/media media_type=REELS video_url ; "
             "GET /{container}?fields=status_code ; POST media_publish", "POST/GET", P_PUB,
             "3s–15min, ≤300MB, H.264/HEVC, AAC; poll ≤1/min ≤5min; container EXPIRED after 24h",
             ("publish", "media_ref"), "HIGH", "Manual export", "test_reel_waits_for_processing, "
             "test_expired_container_is_recreated",
             notes="Resumable rupload upload is Facebook-Login only; Instagram Login pulls from public URL"),
    official("BB-PUB-003", "Instagram carousel publishing", "POST /media is_carousel_item=true (×N) ; "
             "POST /media media_type=CAROUSEL children=... ; POST media_publish", "POST", P_PUB,
             "Item count CONFLICT: docs 20 vs error 2207028 '2–10'; implement 2–10; counts as one post",
             ("publish", "media_ref", "errors"), "HIGH (2–10)", "Publish items individually or manual",
             "test_carousel, test_validation_rules", status="DOC_CONFLICT (max items) + MOCK_TESTED; LIVE NOT RUN"),
    official("BB-PUB-004", "Instagram Stories publishing", "POST /media media_type=STORIES ; POST media_publish",
             "POST", P_PUB, "image JPEG ≤8MB; video 3–60s ≤100MB; NO stickers (link/poll/location)",
             ("publish", "media_ref"), "MEDIUM: no interactive stickers via API", "Manual story posting reminder",
             "test_story"),
    internal("BB-PUB-005", "Draft and preview", "Spec persisted as DRAFT; preview labelled approximate (UI, Phase 07)",
             "test_edit_invalidates_approval", cls=DESIGN),
    internal("BB-PUB-006", "Caption editor and AI suggestions",
             "Validation: ≤2200 chars, ≤30 hashtags, ≤20 @mentions (official limits)", "test_validation_rules"),
    official("BB-PUB-007", "Cover image selection", "POST /media cover_url (JPEG ≤8MB) or thumb_offset (ms)",
             "POST", P_PUB, "Reels only; carousel/feed video cover not supported", ("media_ref",),
             "MEDIUM: reels only; grid-crop placement not controllable", "Show unsupported placements",
             "test_validation_rules"),
    official("BB-PUB-008", "First comment scheduling", "POST /{ig-media-id}/comments message=...", "POST",
             f"{P_COM}", "Feed/Reels only (not stories, not live)", ("media_comments", "comments"),
             "HIGH for feed/reels", "Manual comment reminder", "test_first_comment_once_even_if_ambiguous",
             notes="Duplicate-prevention: SENDING marker + list-comments reconciliation before retry"),
    internal("BB-PUB-009", "Publication time and timezone",
             "UTC instant + IANA zone stored; DST conflict handling designed (API_CONTRACTS.md)", cls=DESIGN),
    official("BB-PUB-010", "Server-side scheduler", "No native scheduling API; Blueberry scheduler + "
             "GET /{ig-user-id}/content_publishing_limit", "GET/POST", P_PUB,
             "Apps that schedule must enforce the publishing limit themselves", ("publish", "limit"),
             "HIGH: container created ≤15 min before slot; publish while desktop offline",
             "Manual publishing", "test_not_published_before_scheduled_time, test_not_ready_without_durable_asset"),
    official("BB-PUB-011", "Recurring posts", "Same as PUB-001..004 per occurrence", "POST", P_PUB,
             "Each occurrence counts against quota; repeated identical content risks spam enforcement (2207051)",
             ("publish", "devpolicy", "errors"), "MEDIUM: technically possible; policy risk for identical reposts",
             "Require caption/media variation + manual approval per series", "test_recurring_series_is_deterministic"),
    f("BB-PUB-012", "Timed deletion", UNSUPPORTED, "DELETE /{ig-media-id} (Facebook Login only, "
      "instagram_manage_contents)", "DELETE", "instagram_manage_contents (FB Login)", ELIG, REVIEW_ADV,
      "unsupported types -> 2207073", REGION, DEPS,
      "UNSUPPORTED on Instagram Login (selected path); available only on Facebook Login path since 2025-12-03",
      ("media_node", "changelog"), "DOC_CONFIRMED unsupported on selected path", "Manual delete reminder task; "
      "never claim deletion", "test_scheduled_delete_is_manual_reminder_only",
      notes="Re-evaluate if ADR-B02 selects Unified/Facebook Login"),
    internal("BB-PUB-013", "Publication queue and calendar",
             "State machine exposes DRAFT..PUBLISHED/FAILED/UNKNOWN + event history", "test_published_but_unmatchable_goes_unknown"),
    internal("BB-PUB-014", "Reschedule and cancel", "CAS transitions only before dispatch; in-flight refused",
             "test_cancel_before_dispatch, test_cannot_cancel_while_publish_in_flight, "
             "test_reschedule_requires_reapproval_and_moves_time"),
    internal("BB-PUB-015", "Publication readiness checks",
             "Approval hash binds account+asset hashes+caption+schedule; durable asset required",
             "test_not_ready_without_durable_asset, test_edit_invalidates_approval"),
    internal("BB-PUB-016", "Manual publishing fallback", "Export + caption copy; manual completion needs remote ref",
             cls=DESIGN),
    official("BB-PUB-017", "Post-publication reconciliation", "GET /{container}?fields=status_code ; "
             "GET /{ig-user-id}/media?fields=id,caption,timestamp,media_type ; GET /{ig-user-id}/stories",
             "GET", P_BASIC, "BUC limit", ("publish", "media_ref"),
             "HIGH: container status PUBLISHED/FINISHED/EXPIRED disambiguates; caption+time match; else UNKNOWN",
             "Human resolution of UNKNOWN", "test_timeout_after_commit_never_duplicates, test_crash_points_never_duplicate, "
             "test_fresh_worker_after_crash", notes="Re-publish of a PUBLISHED container rejected: mock assumption, "
             "live check 'republish_same_container' pending"),
    # ---------------------------------------------------------------- AUTO
    official("BB-AUTO-001", "Keyword-triggered comment-to-DM", "webhook field comments ; "
             "POST /{ig-id}/messages recipient.comment_id", "POST", f"{P_COM} + {P_MSG}",
             "ONE private reply per comment within 7 days (Live: during broadcast); 750 private replies/hour "
             "(posts/reels); 'Allow access to messages' toggle required", ("private", "messaging", "wh_fields", "connected_tools"),
             "HIGH", "Public reply asking user to DM", "test_duplicate_webhook_sends_one_private_reply, "
             "test_only_one_private_reply_per_comment, test_private_reply_window_expired"),
    official("BB-AUTO-002", "Public comment auto-reply", "POST /{ig-comment-id}/replies", "POST", P_COM,
             "Spam enforcement on repetitive replies; not on live comments", ("comments", "comment_ref", "devpolicy"),
             "HIGH; vary reply text", "Manual reply", "test_duplicate_webhook_sends_one_private_reply"),
    official("BB-AUTO-003", "Incoming DM keyword response", "webhook field messages ; POST /{ig-id}/messages",
             "POST", P_MSG, "24h standard window (7d after click-to-Direct ad); 100 sends/s text; bot disclosure "
             "where required", ("messaging", "devpolicy"), "HIGH", "Notify human",
             "test_dm_requires_user_initiated_window"),
    internal("BB-AUTO-004", "Rule scope and matching modes", "exact/contains/word; per-post scope; deterministic "
             "priority then id", "test_match_modes, test_priority_conflict_resolution"),
    internal("BB-AUTO-005", "Persian keyword normalization", "NFKC, Arabic->Persian letters, digits, ZWNJ, "
             "tatweel, diacritics; original logged", "test_normalize"),
    internal("BB-AUTO-006", "Response library", "Versioned templates (contract only)", cls=DESIGN),
    official("BB-AUTO-007", "Rich replies and buttons", "POST /{ig-id}/messages attachment/template/quick_replies",
             "POST", P_MSG, "text ≤1000 bytes; ≤10 images; audio/video/PDF ≤25MB; button template 1–3 buttons; "
             "generic ≤10 cards; quick replies ≤13 (≤20 chars); templates/quick replies not shown on desktop",
             ("messaging", "templates", "button", "quick"), "HIGH for documented types", "Plain text + link",
             notes="Not prototyped beyond text; live NOT RUN"),
    official("BB-AUTO-008", "FAQ / icebreakers", "POST /{ig-id}/messenger_profile ice_breakers platform=instagram",
             "POST", P_MSG, "≤4 questions; not on desktop", ("icebreakers",), "HIGH", "Disable menu entry"),
    official("BB-AUTO-009", "Persistent menu", "POST /{ig-id}/messenger_profile persistent_menu", "POST", P_MSG,
             "postback/web_url; not real-time; ~5 items best practice", ("menu",), "HIGH", "Disable"),
    official("BB-AUTO-010", "Product and service carousel", "POST /{ig-id}/messages generic template", "POST",
             P_MSG, "≤10 elements, ≤3 buttons each; not on desktop; no catalog/product tags on Instagram Login",
             ("templates", "overview"), "MEDIUM: cards from Blueberry's own product facts, not Meta catalog",
             "Link cards / text list"),
    official("BB-AUTO-011", "Conditional follow check", "GET /{IGSID}?fields=is_user_follow_business", "GET",
             P_MSG, "Available ONLY after user messaged or tapped ice breaker/menu; comment alone -> consent error",
             ("profile",), "CONDITIONAL: comment-to-DM follow-gate impossible before user replies; UNKNOWN != "
             "not following", "Ask-to-follow message without verification; treat UNKNOWN as unknown",
             "test_follow_unknown_is_never_not_following, test_user_profile_requires_prior_message",
             status="DOC_CONFIRMED (consent constraint) + MOCK_TESTED; LIVE NOT RUN"),
    official("BB-AUTO-012", "Form builder", "Conversation steps via messages/postbacks/quick replies", "POST", P_MSG,
             "Within 24h window; phone/email quick replies disabled on IG", ("messaging", "quick"),
             "MEDIUM: forms are Blueberry state machine over DMs; each step needs user reply",
             "Hosted web form link (Blueberry site)", notes="Blueberry-side logic; provider only carries messages"),
    internal("BB-AUTO-013", "Form response storage and export", "Consent metadata + CSV export", cls=DESIGN),
    internal("BB-AUTO-014", "Lead capture and deduplication", "Explicit user-supplied data only", cls=DESIGN),
    f("BB-AUTO-015", "Reminder and follow-up", BLOCKED, "POST /{ig-id}/messages (in window) ; marketing messages/"
      "opt-in UNCONFIRMED on Instagram Login", "POST", P_MSG, ELIG, REVIEW_ADV,
      "Outside 24h only via verified opt-in (unconfirmed); HUMAN_AGENT tag is human-only, never automation",
      REGION, DEPS, "In-window reminders feasible; out-of-window marketing re-engagement UNCONFIRMED",
      ("messaging", "human_agent", "devpolicy", "marketing"), "UNCONFIRMED (marketing messages after 2026-02-10 Messenger "
      "deprecation)", "Only in-window follow-ups", "test_opt_out_keywords_and_reminders"),
    internal("BB-AUTO-016", "Flow branching and actions", "Deterministic evaluator; no loops (contract)",
             "test_priority_conflict_resolution"),
    internal("BB-AUTO-017", "Test simulator", "Executor dry_run -> SIMULATED, zero sends", "test_simulator_mode_sends_nothing"),
    internal("BB-AUTO-018", "Rule activation and versioning", "Idempotency key includes rule version", "test_duplicate_webhook_sends_one_private_reply"),
    internal("BB-AUTO-019", "Human handoff and pause", "handoff_paused suppresses automation", "test_safety_suppression",
             notes="HUMAN_AGENT tag (7d) available for human replies; requires App Review"),
    internal("BB-AUTO-020", "Automation delivery audit", "automation_action table: rule, version, outcome, reason",
             "test_ambiguous_send_is_unknown_not_resent"),
    internal("BB-AUTO-021", "Anti-spam and loop safeguards", "Echo/self ignored; per-user and per-rule caps; "
             "kill switch; ambiguous sends never resent", "test_self_and_echo_ignored, test_safety_suppression"),
    # ---------------------------------------------------------------- INBOX
    official("BB-INBOX-001", "Unified Instagram inbox", "GET /{ig-id}/conversations?platform=instagram ; "
             "GET /{media}/comments ; webhooks", "GET", f"{P_MSG} + {P_COM}",
             "Conversations API 2 req/s; comments ≤50/page; requests-folder threads inactive 30d not returned",
             ("conversations", "comments"), "HIGH", "—", notes="Instagram only (no other networks in V1)"),
    official("BB-INBOX-002", "Conversation history", "GET /{conversation-id}?fields=messages", "GET", P_MSG,
             "Details only for 20 most recent messages per conversation", ("conversations",),
             "MEDIUM: older history inaccessible -> mark 'not available'", "Show history from webhook capture onward"),
    official("BB-INBOX-003", "Manual message replies", "POST /{ig-id}/messages (+HUMAN_AGENT tag ≤7d)", "POST",
             P_MSG, "24h window; HUMAN_AGENT needs App Review", ("messaging", "human_agent"), "HIGH", "Open IG app"),
    official("BB-INBOX-004", "Manual comment replies", "POST /{ig-comment-id}/replies", "POST", P_COM, "—",
             ("comments",), "HIGH", "Open IG app"),
    official("BB-INBOX-005", "Comment moderation", "POST /{ig-comment-id}?hide=true|false ; DELETE /{ig-comment-id}",
             "POST/DELETE", P_COM, "Not on live; owner comments always shown", ("comments", "comment_ref"),
             "HIGH", "Open IG app"),
    internal("BB-INBOX-006", "Unread and follow-up filters", "Local states only; never claims provider read status",
             cls=DESIGN, notes="messaging_seen webhook exists for read receipts from user"),
    internal("BB-INBOX-007", "Tags and categorization", "Blueberry-side", cls=DESIGN),
    internal("BB-INBOX-008", "Conversation assignment and notes", "Blueberry-side; notes never sent", cls=DESIGN),
    internal("BB-INBOX-009", "AI reply drafting", "Proposal only; send requires approval or configured rule", cls=DESIGN),
    internal("BB-INBOX-010", "Export conversations/comments", "Authorized fields; Platform Terms restrict data use",
             cls=DESIGN),
    internal("BB-INBOX-011", "Inbox notifications", "Notification keyed by webhook dedupe key", "test_duplicate_delivery_dedup"),
    internal("BB-INBOX-012", "Conversation search", "Cached messages only; show sync completeness", cls=DESIGN),
    # ---------------------------------------------------------------- ANL
    official("BB-ANL-001", "Account-level insights", "GET /{ig-user-id}/insights?metric=...&period=&metric_type=",
             "GET", P_INS, "Delay ≤48h; retention 2y; demographics top 45, ≥100 followers; follower_count/"
             "online_followers UNCONFIRMED", ("user_ins",), "HIGH for listed metrics", "Show available subset",
             notes="impressions deprecated; use views"),
    official("BB-ANL-002", "Media-level insights", "GET /{ig-media-id}/insights?metric=...", "GET", P_INS,
             "Delay ≤48h; organic only; no album-children insights; stories 24h only, <5 viewers -> error",
             ("media_ins",), "HIGH", "Show nulls", "test_insights_zero_vs_missing_vs_unsupported, "
             "test_insights_pending_and_not_permitted"),
    internal("BB-ANL-003", "Historical metric snapshots", "Immutable MetricObservation with fetched_at/api_version",
             "test_insights_zero_vs_missing_vs_unsupported"),
    internal("BB-ANL-004", "Dashboard and date ranges", "Empty != zero enforced by status field", cls=DESIGN),
    internal("BB-ANL-005", "Content metadata linkage", "publication row links content_id/revision -> container_id -> "
             "ig media id", "test_image_publishes_once_and_links_ids"),
    internal("BB-ANL-006", "Age-normalized comparisons", "Contract only", cls=DESIGN),
    official("BB-ANL-007", "Retention and watch-time metrics", "GET /{reel-id}/insights?metric=ig_reels_avg_watch_time,"
             "ig_reels_video_view_total_time,reels_skip_rate", "GET", P_INS,
             "Reels only; NO retention curve / per-second retention via API", ("media_ins",),
             "PARTIAL: averages/total/skip rate only; retention curves UNSUPPORTED", "Never fabricate retention",
             "test_reels_watch_time_units", cls=CONDITIONAL),
    internal("BB-ANL-008", "Conversion attribution", "Keyword/form outcomes linked to media id; no sales inference",
             cls=DESIGN),
    internal("BB-ANL-009", "Content pillar and format report", "Contract only", cls=DESIGN),
    internal("BB-ANL-010", "Periodic AI performance review", "Out of 01B scope beyond data contract", cls=DESIGN),
    internal("BB-ANL-011", "Adaptive content plan proposal", "Out of 01B scope", cls=DESIGN),
    internal("BB-ANL-012", "Experiment tracking", "Out of 01B scope", cls=DESIGN),
    internal("BB-ANL-013", "Export reports", "Out of 01B scope", cls=DESIGN),
    internal("BB-ANL-014", "Metrics quality and audit", "DEPRECATED/PENDING/NOT_PERMITTED states",
             "test_insights_pending_and_not_permitted, test_engagement_rate_never_invents"),
    # ---------------------------------------------------------------- cross-module
    internal("BB-CORE-016", "Platform capability registry", "Scope-based capability negotiation (SOC-002)", cls=DESIGN),
    internal("BB-MEDIA-017", "Resumable upload of final export", "Chunk offsets, fsync-before-ack, sha256 == "
             "approved hash, idempotent session", "test_resumable_upload_with_interruption, "
             "test_partial_write_tail_discarded, test_hash_mismatch_never_durable"),
    internal("BB-ACC-005", "Role-scoped publishing approval", "approve(pid, approver) recorded; role check is Phase 02",
             cls=DESIGN),
    internal("BB-ACC-011", "Account deletion and retention", "Revoke grants + data deletion callback (signed_request)",
             cls=DESIGN, notes="Meta data deletion callback is mandatory for App Review"),
    internal("BB-AGT-008", "Tool permissions and approval", "Publishing requires approval hash; agent cannot bypass",
             "test_edit_invalidates_approval"),
    f("BB-DISC-002", "Instagram viral-video search at scale", OUT, notes="G01 (other agent). Hashtag search is not "
      "available on Instagram Login; Business Discovery on Instagram Login UNCONFIRMED.", ev=("overview",),
      status="Not assessed by agent B"),
    f("BB-DISC-003", "Competitor watchlist", OUT, "GET /{ig-user-id}?fields=business_discovery.username(...)",
      notes="Business Discovery documented under Facebook Login; Instagram Login support UNCONFIRMED",
      ev=("overview", "rate"), status="Not assessed by agent B"),
    internal("BB-SUB-016", "Position and safe area", "UI concern; no API (agent A / Phase 06)", cls=OUT),
    internal("BB-SUB-024", "Caption and hashtag generation", "Output must pass PUB-006 validation", cls=DESIGN),
    internal("BB-PLAN-007", "Solar Hijri and Gregorian calendar", "Scheduling stores UTC + IANA; display only",
             cls=DESIGN),
    internal("BB-ACC-003", "Multiple brand workspaces", "Grants keyed by workspace_id", "test_token_store_encrypts_and_revokes",
             cls=DESIGN),
    f("BB-FUT-010", "YouTube publishing and analytics", OUT, notes="Disabled in V1"),
    f("BB-FUT-011", "TikTok publishing and analytics", OUT, notes="Disabled in V1"),
    f("BB-FUT-012", "Other social networks", OUT, notes="NovinHub Telegram/Rubika/Bale/Eitaa/LinkedIn features "
      "are not V1 scope"),
]

REQUIRED_MODULES = ("SOC", "PUB", "AUTO", "INBOX", "ANL")


def render_md(rows):
    order = [VERIFIED_INTERNAL, CONDITIONAL, UNSUPPORTED, BLOCKED, DESIGN, OUT]
    lines = ["# Instagram Capability Matrix — Phase 01B", "",
             f"Generated from `spikes/instagram/tools/capability_matrix.py`. API path: **Instagram API with "
             f"Instagram Login**, host `graph.instagram.com`, pinned **{API}**. Evidence retrieved {RETRIEVED}.",
             "", "**No feature is LIVE-verified.** No Meta app, test account or public HTTPS endpoint was "
             "available; every official-API row is documentation + mock evidence only.", "",
             "Classifications: `VERIFIED_PROTOTYPE_INTERNAL` (Blueberry-side logic proven by deterministic tests; "
             "not production), `CONDITIONAL` (documented official operation; live validation pending), "
             "`UNSUPPORTED` (no official operation on the selected path), `BLOCKED` (feasibility cannot be "
             "determined from official docs), `DESIGN_ONLY`, `OUT_OF_SCOPE_AGENT_B`.", "",
             "Common to every CONDITIONAL row — account eligibility: " + ELIG + ". App Review: " + REVIEW_ADV +
             ". Regional: " + REGION + ".", ""]
    counts = {k: sum(1 for r in rows if r["classification"] == k) for k in order}
    lines += ["| Classification | Count |", "|---|---:|"] + [f"| {k} | {v} |" for k, v in counts.items()] + [""]
    for k in order:
        sel = [r for r in rows if r["classification"] == k]
        if not sel:
            continue
        lines += [f"## {k}", "", "| Feature | Endpoint / method | Permission | Limits & policy | Feasibility | "
                  "Status | Fallback | Evidence | Tests |", "|---|---|---|---|---|---|---|---|---|"]
        for r in sel:
            ev = " ".join(f"[{i + 1}]({u})" for i, u in enumerate(r["evidence"])) or "—"
            cell = lambda s: str(s).replace("|", "\\|")
            lines.append("| " + " | ".join(cell(x) for x in (
                f"{r['feature_id']} {r['title']}", f"{r['endpoint']} ({r['method']})", r["permission"],
                r["rate_limits_policy"], r["feasibility"] + (f" — {r['notes']}" if r["notes"] else ""),
                r["verification_status"], r["fallback"], ev, r["prototype_tests"] or "—")) + " |")
        lines.append("")
    return "\n".join(lines) + "\n"


def build(out_dir):
    doc = {"generated_by": "spikes/instagram/tools/capability_matrix.py", "api_path": "instagram_login",
           "host": "graph.instagram.com", "api_version": API, "retrieved": RETRIEVED,
           "live_verified_count": 0, "features": MATRIX}
    js = json.dumps(doc, ensure_ascii=False, indent=2) + "\n"
    md = render_md(MATRIX)
    return js, md


if __name__ == "__main__":
    here = os.path.dirname(os.path.abspath(__file__))
    out = os.path.normpath(os.path.join(here, "..", "..", "..", "docs", "phase01", "agent-b"))
    js, md = build(out)
    if "--check" in sys.argv:
        ok = open(os.path.join(out, "INSTAGRAM_CAPABILITY_MATRIX.json")).read() == js and \
            open(os.path.join(out, "INSTAGRAM_CAPABILITY_MATRIX.md")).read() == md
        sys.exit(0 if ok else 1)
    os.makedirs(out, exist_ok=True)
    open(os.path.join(out, "INSTAGRAM_CAPABILITY_MATRIX.json"), "w").write(js)
    open(os.path.join(out, "INSTAGRAM_CAPABILITY_MATRIX.md"), "w").write(md)
    print(f"wrote {len(MATRIX)} rows")
