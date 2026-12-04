# Meta Instagram Platform API — Engineering Feasibility Audit

Retrieval date: **2026-12-04**. Every fact below is from an official Meta page fetched in full on that date, cited by source ID (see the Source index at the bottom for exact URLs). Anything not confirmed on an official page is marked **UNCONFIRMED**. Where Meta's own pages disagree, both values are given and marked **CONFLICT**.

> Scope note: the brief asked for developers.facebook.com sources. The legal/eligibility facts in §10 also need Meta's Commercial Terms, Terms of Service and Business Help Center, which live on facebook.com. Those are official Meta pages and are cited as such.

---

## 0. Executive summary (key decisions)

| Topic | Finding | Source |
|---|---|---|
| Latest Graph API | **v27.0** (introduced Nov 4, 2026; sunset TBD) | S1 |
| Recommended pin | **v25.0**: the newest version with a published end date (Jul 29, 2028), so it covers all of 2027. Move to v27.0 once Meta publishes its end date. v24.0 runs until Feb 18, 2028. | S1 |
| **New: three Instagram API setups** | Meta now lists **Unified Login** (graph.facebook.com, Instagram *or* Facebook login, no Page needed, business portfolio required) as **"recommended for new integrations"**. **New Instagram API features ship only on Unified Login.** Instagram Login keeps working, with no end date announced. | S3, S20, S21 |
| Instagram Login host | `graph.instagram.com`; no Facebook Page needed; `instagram_business_*` scopes | S3, S4 |
| Instagram Login does NOT support | Hashtag search, product tagging, partnership ads, `DELETE` media, resumable (rupload) upload, story_insights webhook, insights webhooks, `media_product_type`/`collaborators`/total_* fields | S3, S5, S8, S10, S13 |
| Publishing cap | **CONFLICT**: 100 posts/24h (guide) vs 50 (`content_publishing_limit` reference and carousel section). Read `config.quota_total` at runtime. | S5, S19 |
| Carousel size | **CONFLICT**: up to 20 items (guide and reference) vs error 2207028 text "no more than 10" | S5, S6, S16 |
| Native scheduling | Not offered. Meta tells apps that schedule posts to enforce the publishing limit themselves. | S5 |
| Delete media | `DELETE /{ig-media-id}` exists (added Dec 3, 2025) but **Facebook Login only**, and needs `instagram_manage_contents` | S2, S8 |
| Tokens (IG Login) | Code is valid 1h and works once; short-lived token lasts 1h; long-lived lasts 60 days; refresh once the token is ≥24h old and still valid | S4 |
| DM window | 24h standard window (up to 7 days after a click-to-Direct ad); HUMAN_AGENT tag = 7 days | S3, S9, S24 |
| Private replies | 1 per comment, within 7 days (Live: only during the broadcast) | S11 |
| Messaging rate limits | Send API 100 calls/s per IG account (text, links, reactions, stickers), 10/s (audio/video); private replies 750/hour on posts and reels; Conversations API 2/s | S3, S15 |
| Platform rate limit | 4800 × impressions per 24h per app–user pair (BUC); error **80002** | S15 |
| Sanctions / Iran | Commercial Terms bar commercial activity from US-embargoed countries without legal authorization. The ToS bars anyone prohibited by law. Meta's developer pages publish **no country list** for the Instagram API or Business Verification. | S27, S28, S26 |

---

## 1. Versions and changelogs

### 1.1 Graph API versions (S1, https://developers.facebook.com/docs/graph-api/changelog/)
"The latest Graph API version is: v27.0."

| Version | Introduced | Available until |
|---|---|---|
| v27.0 | November 4, 2026 | TBD |
| v26.0 | July 29, 2026 | TBD |
| v25.0 | February 18, 2026 | **July 29, 2028** |
| v24.0 | October 8, 2025 | February 18, 2028 |
| v23.0 | May 29, 2025 | October 8, 2027 |
| v22.0 | January 21, 2025 | May 20, 2027 |
| v21.0 | October 2, 2024 | January 21, 2027 |
| v20.0 | May 21, 2024 | September 24, 2026 (expired) |

- Marketing API v24.0 is available only until Oct 6, 2026 (already expired). Marketing API version auto-upgrade was released July 29, 2026 (S1). This matters only for the ads/partnership-ads paths.
- All Instagram Platform reference pages fetched show "latest version is: v27.0" and use v27.0 in their samples (S6, S8, S12, S13).

**Recommendation:** pin **v25.0** in config, because it has a published sunset of Jul 29, 2028 and so covers the whole 2027 build and operations window. Re-evaluate v27.0 when Meta publishes its "Available Until" date. Most Instagram Platform changelog entries are marked "Applies to all versions" (S2), so the version pin mainly controls deprecations, not feature access. The usual ~2-year version lifetime is a pattern in the S1 table; for v26 and v27 it is **UNCONFIRMED (TBD on page)**.

### 1.2 Instagram Platform changelog highlights (S2, https://developers.facebook.com/docs/instagram-platform/changelog/)
- **Jul 30, 2026:** `media_url` is now omitted for video with copyrighted or licensed audio, including on the app user's own media. Treat `media_url` as optional and fall back to `permalink`/`thumbnail_url`. Applies to graph.facebook.com and graph.instagram.com.
- **Jun 22, 2026:** `is_ai_generated` parameter on `POST /{ig-user-id}/media` (both login types). Story `link_clicks` metric (Facebook Login only).
- **Jun 1, 2026:** Instagram Audio API (Facebook Login only); `media_audio_type` field.
- **May 15, 2026:** oEmbed callable without an access token.
- **May 6, 2026:** multi-image DM sending is out of beta.
- **Apr 22, 2026:** `reposts_count`, `saved_count`, `shares_count` (FB Login); aggregated `total_likes/total_comments/total_views`; Collaborative Media API; partnership-ads label params; **Like Media and Comments API** (`POST/DELETE /{ig-user-id}/likes`, new `instagram_manage_engagement` permission).
- **Mar 13, 2026:** DM images can be sent by attachment ID.
- **Feb 6, 2026:** `enable_fb_login` OAuth param supported (default `true`). Note that the Jun 14, 2025 entry listed `enable_fb_login` and `force_authentication` as deprecated, so this is a reversal.
- **Dec 19, 2025:** PDF attachments in DMs.
- **Dec 3, 2025:** **`DELETE /{ig_media_id}`** (permission `instagram_manage_contents`); Trial Reels (`trial_params`); `reels_skip_rate`, `reposts`, `crossposted_views`, `facebook_views` metrics; collaboration invites.
- **Nov 10, 2025:** a professional account can message itself.
- **Sep 23, 2025:** sender actions (typing indicators, mark_seen).
- **Sep 10, 2025:** `message_edit` webhook.
- **Jun 14, 2025:** `force_reauth` parameter (recommended for mobile).
- **Mar 24, 2025:** `alt_text` for image posts (not reels or stories).
- **Jan 21, 2025:** Insights APIs available for Instagram Login. `views` metric added. **Deprecated in v22.0+ (all versions from Apr 21, 2025):** `impressions` (media and user), `plays`, `clips_replays_count`, `ig_reels_aggregated_all_plays_count`. v1.0 Instagram endpoints deprecated.
- **Dec 4, 2024:** Instagram Basic Display API deprecated; all requests return errors.
- **Oct 2, 2024 (v21+, all versions from Jan 8, 2025):** `video_views` removed. User metrics `email_contacts`, `get_direction_clicks`, `profile_views`, `text_message_clicks`, `website_clicks`, `phone_call_clicks` removed.
- **Sep 17, 2024:** new scope names `instagram_business_*`. Old `business_*` scopes deprecated Jan 27, 2025.
- **Jul 23, 2024:** launch of Instagram API with Instagram Login (graph.instagram.com, no Page).
- **Jun 28, 2022 / Nov 9, 2023:** REELS media_type; `VIDEO` media_type no longer supported for feed publishing (use REELS).
- **May 22, 2019 (historical):** Creator accounts supported, but at the time Content Publishing could not be used by Creators. **Current docs describe publishing for "Instagram professional accounts" (business and creator) (S3, S5).** Current Creator publishing support is therefore implied by those pages but not stated explicitly; treat it as **UNCONFIRMED** and test it.
- **Dec 3, 2019:** user insights only available for accounts with ≥100 followers.
- **May 1, 2018:** Business Verification required for Instagram Graph API (historical; see §3).

Related: Instagram Messaging changelog is at https://developers.facebook.com/documentation/business-messaging/instagram-messaging/changelog (linked from S2; not fully fetched).

---

## 2. API setups: Unified Login vs Instagram Login vs Facebook Login

Source: S3 (https://developers.facebook.com/docs/instagram-platform/overview/), S20, S21.

| Component | Unified Login | Instagram Login | Facebook Login (Page-linked) |
|---|---|---|---|
| Recommended use | **New integrations** | Existing Instagram Login integrations | Existing Page-linked integrations |
| App user logs in with | Instagram or Facebook | Instagram | Facebook |
| Authorization | Facebook Login for Business | Business Login for Instagram | Facebook Login for Business |
| Token | Business Integration System User token | Instagram User token | Facebook User or Page token |
| Host | `graph.facebook.com` | **`graph.instagram.com`** | **`graph.facebook.com`** |
| Primary object | IG professional account ID | IG professional account ID or `/me` | FB Page ID or `/me` |
| Facebook Page | Not required | Not required | **Required** |
| Business portfolio | Required | Not required | Depends on config |
| Permissions | `instagram_*` + FB Login for Business perms | `instagram_business_*` | `instagram_*` + Page perms |
| Comment moderation | ✓ | ✓ | ✓ |
| Content publishing | ✓ | ✓ | ✓ |
| Hashtag search | ✓ | **✗** | ✓ |
| Insights | ✓ | ✓ | ✓ |
| Mentions | ✓ | ✓ | ✓ |
| Messaging | ✓ | ✓ | ✓ via Messenger Platform |
| Product tagging | ✓ | **✗** | ✓ |
| Partnership ads | ✓ | **✗** | ✓ |

- **Account types:** Instagram **professional** accounts (business or creator). Personal accounts are not supported (S3, S8). `/me?fields=account_type` returns `Business` or `Media_Creator` (S18). The Unified Login error for personal accounts reads "(#10) Access is denied because the instagram account type is not business or creator." (S22).
- **Business Discovery:** the overview's rate-limit section links Business Discovery under the Facebook Login docs (S3). Business Discovery for Instagram Login is not listed in the capability table: **UNCONFIRMED** for Instagram Login.
- **Facebook Login only (field level):** `media_product_type`, `collaborators` edge, `boost_*`, `reposts_count`, `saved_count`, `shares_count`, `total_*`, and `/ordered_comments` (S8, S14). Collaborator tags and partnership-ads labels at publish time are listed as "Facebook Login for Business only" or "Facebook Login only" (S3, S5). Note that the `collaborators` *publishing* parameter appears in the generic media reference (S6) without a login restriction, while S3 says Collaborators are Facebook Login only: **CONFLICT/UNCONFIRMED** for Instagram Login.
- **Resumable upload (`upload_type=resumable`, rupload.facebook.com)** is "Only for apps that have implemented Facebook Login for Business". Content-publishing host for Instagram Login is graph.instagram.com only (S5).
- **Unified Login specifics (S20, S21, S22, S23):** Meta says "New Instagram API features are released only for this setup." Existing Instagram Login integrations "will continue to work. There is no end date yet." Requirements: app owned by a business portfolio, a configuration under "API setup with Unified login", Advanced Access plus Live mode for non-role clients. The token's expiry is chosen in the configuration and managed via the BISU Token Management API (S23). Known **temporary limitation**: messaging webhooks may not arrive if the client shared the IG account but not its linked FB Page (workaround: a second configuration requesting the Page with `pages_show_list`) (S12w).
- An app can use either Facebook Login or Instagram Login, but not both (App Review page, S17).

---

## 3. Permissions, access levels, App Review, Business Verification, modes, roles

### 3.1 Permission families (S3, S17, S18, S20p)
- **Instagram Login:** `instagram_business_basic`, `instagram_business_content_publish`, `instagram_business_manage_comments`, `instagram_business_manage_messages`, `instagram_business_manage_insights`, plus the **Human Agent** feature (S3, S18).
  - **Naming CONFLICT:** the App Review page (S17) lists `instagram_business_content_publishing`, but the OAuth scope and overview use `instagram_business_content_publish` (S4, S3). Use the `_publish` form in the `scope` parameter.
- **Facebook Login:** `instagram_basic`, `instagram_content_publish`, `instagram_manage_comments`, `instagram_manage_insights`, `instagram_manage_messages`, `pages_show_list`, `pages_read_engagement`, plus Human Agent and Instagram Public Content Access (hashtag search) (S3). App Review also lists `ads_management`, `business_management`, `catalog_management`, `instagram_branded_content_*`, `instagram_manage_events`, `instagram_manage_upcoming_events`, `instagram_shopping_tag_products` (S17). New since late 2025: `instagram_manage_contents` (delete media) and `instagram_manage_engagement` (likes) (S2, S3).
- Webhook fields on the Facebook Login path also need `pages_manage_metadata`, `pages_read_engagement`, `pages_show_list` (S12f).
- Page-role mapping: Content and Full control tasks can grant `instagram_content_publish`; Messages grants `instagram_manage_messages`; Community Activity grants `instagram_manage_comments`; Insights grants `instagram_manage_insights` (S3).
- Where the app user's Page role comes via Business Manager, Facebook Login endpoints may also need `ads_management`/`ads_read` (S5, S6, S8).
- Migration mapping: `instagram_business_basic` → `instagram_basic`, etc. (S20p, S17).

### 3.2 Access levels (S3, S25)
- **Standard Access:** the default; works only for people with a role on the app. Sufficient if the app serves only accounts you own or manage.
- **Advanced Access:** needed to serve accounts you don't own or manage, and users without a role on the app. **Requires App Review and Business Verification.**
- Apps with Advanced Access must complete the annual **Data Use Checkup** (S25).
- Dropping a permission from Advanced back to Standard deactivates it for all non-role users (S25).

### 3.3 App Review (S17, https://developers.facebook.com/documentation/instagram-platform/app-review)
- Not required for "only for a business I own or manage" (Standard Access). **Required** for Tech Providers serving multiple businesses.
- A submission needs: an app that can be loaded and tested externally, a visible login button, step-by-step use-case details, a screencast per permission, at least 1 successful API call per permission, a 1024×1024 icon, a privacy policy URL, a category, and a business email.
- "**Web or mobile Web is the only platform that currently supports Instagram API with Instagram Login.**"
- Apps migrated from Facebook Login to Instagram Login may be auto-granted the matching Advanced Access.
- Private apps can request approval only for `instagram_basic` and `instagram_manage_comments` (S3).

### 3.4 Business Verification (S26, https://developers.facebook.com/documentation/development/release/business-verification)
- Since Feb 1, 2023, Advanced Access requires Business Verification. Until it is done, users from other Businesses cannot grant permissions and features are inactive.
- Not needed if every user has a role on the app.
- Verification is completed in Business Manager. The Help Center (S29) says the business must be a registered legal entity with an official phone or address, and that some businesses see "**Ineligible for verification**" in Security Center. **No eligible-country list is published on either page: UNCONFIRMED.**
- Publishing an app requires connecting it to a verified business (S18c, Create-an-app Step 2).

### 3.5 App modes and roles (S30, S31)
- **Development mode:** permissions and features work only for role users, and data generated is visible only to role users. **Live mode:** anyone can be asked, but only for permissions approved via App Review. Webhooks for app users require the app to be Live (S12w).
- **Roles:** Administrator, Developer, Tester, Analytics User, Authorized App Tester. Up to 500 admins. Up to 50 testers for most apps, or 500 analytics users plus testers combined if linked to a verified Business. A developer can hold dev/admin roles on at most **15 apps** not connected to a verified business (S18c).
- **Instagram testers:** in "API setup with Instagram login" you add Instagram accounts (they **must be public**) to generate test tokens. Messaging testers need a role on the app, must grant all permissions, and must have a role on the IG professional account (S18c, S9).

---

## 4. OAuth and token lifecycle: Business Login for Instagram (S4)
URL: https://developers.facebook.com/docs/instagram-platform/instagram-api-with-instagram-login/business-login

1. **Authorize:** `GET https://www.instagram.com/oauth/authorize?client_id={IG_APP_ID}&redirect_uri=...&response_type=code&scope=instagram_business_basic,instagram_business_content_publish,instagram_business_manage_comments,instagram_business_manage_messages[,instagram_business_manage_insights]&state=...`
   - Optional parameters: `force_reauth=true` (recommended), `enable_fb_login` (default true), `state` for CSRF.
   - `client_id` is the **Instagram App ID**, not the Meta App ID.
   - The code is valid **1 hour**, usable **once**. Strip the trailing `#_` from the redirect.
   - On denial the redirect carries `error=access_denied&error_reason=user_denied`.
2. **Short-lived token:** `POST https://api.instagram.com/oauth/access_token` (form: `client_id`, `client_secret`, `grant_type=authorization_code`, `redirect_uri`, `code`). Returns `access_token`, `user_id`, `permissions`. The token is valid **1 hour** (S3, S18).
3. **Long-lived token:** `GET https://graph.instagram.com/access_token?grant_type=ig_exchange_token&client_secret=...&access_token={short}`. Valid **60 days** (`expires_in` ≈ 5183944). Must be called **server-side**.
4. **Refresh:** `GET https://graph.instagram.com/refresh_access_token?grant_type=ig_refresh_token&access_token={long}`. Allowed if the token is **≥24h old**, **still valid**, and the user granted **`instagram_business_basic`**. Each refresh extends it another 60 days. "Tokens that have not been refreshed in 60 days will expire and can no longer be refreshed."
- Tokens generated in the App Dashboard are long-lived (60 days) (S18).
- **Deauthorize and data deletion:** the App Dashboard Business login settings take a **Deauthorize callback URL** and a **Data deletion request URL** (S18c, Step 9).
  - Generic data-deletion callback (S32): HTTPS POST with `signed_request` (HMAC-SHA256 with the app secret). It must start deletion and return `{ url, confirmation_code }`. Meta also emails ID lists every 21 days, and files expire after 60 days.
  - The payload for the **Instagram-Login-specific** deauthorize callback is **UNCONFIRMED** (no dedicated page fetched).
- Platform Terms §3.d / §4 (S27-PT): you must give users an easy way to request deletion and delete promptly, and the privacy policy URL must be public and non-geoblocked.

---

## 5. Content publishing (S5, S6, S8, S19, S16)

**Flow:** `POST /{ig-user-id}/media` (create container) → [video: poll status] → `POST /{ig-user-id}/media_publish?creation_id={container}` → returns IG Media ID.

**Container parameters (S6):**
- `image_url` (JPEG; required for images)
- `video_url` (required for video and reels)
- `media_type` = `CAROUSEL` | `REELS` | `STORIES` (the guide also mentions `VIDEO` for carousel video items)
- `is_carousel_item=true`
- `children` (comma-separated container IDs)
- `caption` (≤2200 chars, ≤30 hashtags, ≤20 @tags; not on carousel children)
- `alt_text` (≤1000 chars, images only)
- `cover_url` (reels; overrides `thumb_offset`)
- `thumb_offset` (ms)
- `share_to_feed` (reels)
- `collaborators` (≤3 usernames; feed image, reels, carousels; not stories)
- `location_id` (a Page ID with location data; not on carousel children)
- `user_tags` (`[{username,x,y}]`; stories supported since Jul 9, 2025)
- `product_tags` (≤5; FB Login plus catalog permissions)
- `audio_name` (reels)
- `trial_params` (`{graduation_strategy: MANUAL|SS_PERFORMANCE}`)
- `is_ai_generated`
- `branded_content_sponsor_ids` (≤2) / `is_paid_partnership` (FB Login only)
- `poll_attachment`, `is_comment_prompt_used` (FB Login only)
- `upload_type=resumable`

**Resumable upload (Facebook Login / Unified only):** create the container with `upload_type=resumable`; the response includes a `uri`. Then `POST https://rupload.facebook.com/ig-api-upload/{version}/{container-id}` with headers `Authorization: OAuth {token}`, `offset: 0`, `file_size: N` and a binary body, or the header `file_url: {url}` for hosted files (S5, S6).

**Status:** `GET /{container-id}?fields=status_code` returns `EXPIRED` (not published within 24h), `ERROR`, `FINISHED`, `IN_PROGRESS`, or `PUBLISHED`. Meta recommends polling once per minute for no more than 5 minutes (S5). Video upload is asynchronous: a container ID does not guarantee success (S6).

**Limits:**
- **CONFLICT:** "100 API-published posts within a 24-hour moving period. Carousels count as a single post" (S5 Rate Limit section), but the same page's carousel section says "Accounts are limited to 50 published posts within a 24-hour period", and the `content_publishing_limit` reference says `quota_total` is "currently `50`", `quota_duration` 86400 (S19). **Engineering:** query `GET /{ig-user-id}/content_publishing_limit?fields=quota_usage,config` and use the returned `quota_total`.
- 400 containers per account per rolling 24h. Containers expire after 24h (S6).
- Error 9 / 2207042 is returned when the daily publish limit is hit (S16).
- JPEG is the only image format (MPO/JPS not supported). Shopping tags and filters are not supported (S5).
- Media must be on a publicly reachable URL ("We cURL media") (S5).
- If the Page has Page Publishing Authorization (PPA) or 2FA requirements, they must be completed (S5, S6).

**Media specs (S6):**
- *Images:* JPEG, ≤8 MB, aspect ratio 4:5 to 1.91:1, width 320–1440 (scaled), sRGB.
- *Reels:* MOV/MP4, moov atom at the front, no edit lists. HEVC/H.264, progressive, closed GOP, 4:2:0. AAC ≤48kHz mono/stereo at 128 kbps. 23–60 fps. Max 1920 px wide. Aspect 0.01:1–10:1 (9:16 recommended). VBR ≤25 Mbps. **3 s–15 min**, **≤300 MB**. Cover: JPEG ≤8 MB.
- *Story images:* JPEG ≤8 MB, 9:16 recommended.
- *Story video:* same codecs as reels; aspect 0.1:1–10:1; **3–60 s**; **≤100 MB**. Stories expire after 24h. **Stickers (link, poll, location) are not supported.** Mentions without a sticker are supported.
- *Carousel:* **CONFLICT:** up to **20** images/videos (S5, S6) vs error 2207028 "at least 2 ... no more than 10" (S16). Implement the 2–10 range until verified in testing; 20 is **UNCONFIRMED in practice**. Reels cannot be carousel items. All carousel images are cropped to the first image's ratio (default 1:1).
- Stories publishing: supported via `media_type=STORIES` for professional accounts (S5, S6).

**Scheduling:** no native scheduling parameter exists on the create or publish endpoints (S5, S6). Meta advises apps that "allow app users to schedule posts to be published in the future" to enforce the publishing limit themselves (S5). Containers expire after 24h, so scheduling has to happen in your own system, with the container created close to publish time.

**Delete:** `DELETE /{ig-media-id}` is supported **only on Instagram API with Facebook Login** (graph.facebook.com) with `instagram_basic` + `instagram_manage_contents`. It covers non-ad posts, stories, reels and whole carousels (not individual children). Unsupported media types return error subcode 2207073 (S8, S2). The `IG User Media` edge says "Deleting: not supported" (S6), which refers to the edge, not the node.

**First comment:** `POST /{ig-media-id}/comments?message=...` creates a comment on media (not on live video) (S14c). Permissions follow comment moderation (§6).

**Update media:** `POST /{ig-media-id}?comment_enabled=true|false` only toggles comments; captions cannot be edited via this endpoint (S8).

---

## 6. Comments and mentions (S13, S14, S14c, S12f)
- Endpoints:
  - `GET /{ig-media-id}/comments` (top-level only; ≤50 per query; no timestamp filter)
  - `GET /{ig-media-id}/ordered_comments` (FB Login only)
  - `GET|POST /{ig-comment-id}/replies` (`message=`)
  - `POST /{ig-comment-id}?hide=true|false` (owner comments are always shown; not on live)
  - `DELETE /{ig-comment-id}` (only the media owner can delete; not on live)
  - `POST /{ig-media-id}?comment_enabled=` (S13, S14, S14c, S8)
- Permissions: IG Login `instagram_business_basic` + `instagram_business_manage_comments`. FB Login `instagram_basic` + `instagram_manage_comments` + `pages_read_engagement` (S13).
- Webhooks: `comments` and `live_comments` (both need **Advanced Access**; the media-owning account must be **public**; live comment webhooks stop when the broadcast ends) (S12w). On Instagram Login, **`mentions` arrive inside the `comments` notification**; on FB Login, `mentions` is a separate field (S12f).
- Live video comments can only be read during the broadcast (S14).
- Meta strongly recommends webhooks over polling (S13).

---

## 7. Messaging

### 7.1 Endpoints and basics (S9, https://developers.facebook.com/docs/instagram-platform/instagram-api-with-instagram-login/messaging-api)
- Instagram Login: `POST https://graph.instagram.com/{version}/{ig-id}/messages` (or `/me/messages`) with `recipient:{id:IGSID}` and `message:{...}`. Permissions: `instagram_business_basic` + `instagram_business_manage_messages`.
- Facebook Login: the Messenger Platform's Instagram Messaging API, `POST /{PAGE_ID}/messages` with IGSID (S3, S34). Needs `instagram_basic`, `instagram_manage_messages`, `pages_manage_metadata`, `pages_show_list`, `business_management` (S34).
- Conversations are user-initiated only. Your app can reply within the standard window (S9).

### 7.2 Windows and tags
- **Standard window: 24 hours.** If the user's first message follows a Click-to-Instagram-Direct ad, the window can last **up to 7 days** (S3, S9, S35 Developer Policies).
- **HUMAN_AGENT tag:** a separate 7-day window "since the last message or in-thread action from the user". Human support only. Requires App Review and Business Verification. Auto-added when `instagram_business_manage_messages` is requested (S24, S18c).
- Message Tags and utility messages must not carry promotional content (S35).
- Apps using Instagram Messaging must provide a human-agent escalation path (S34, S36).

### 7.3 Private replies (S11)
- `POST /{ig-id}/messages` with `recipient:{comment_id}`.
- **One message** per commenter, **within 7 days** of the comment. Instagram Live: only during the broadcast.
- Follow-ups are allowed only if the user responds, and must be sent within 24h of that response.
- The reply goes to the user's Inbox if they follow the account, otherwise to Requests.

### 7.4 Message types (S9 and feature pages)
- **Text:** UTF-8, ≤1000 bytes.
- **Image:** png/jpeg ≤8 MB; up to 10 per message; by URL or attachment_id.
- **Audio:** aac/m4a/wav/mp4 ≤25 MB.
- **Video:** mp4/ogg/avi/mov/webm ≤25 MB.
- **File:** PDF ≤25 MB.
- **Sticker:** `like_heart`.
- **Reactions:** `sender_action: react|unreact`.
- **Shared own post:** `MEDIA_SHARE`.
- **Reply to a specific message:** `reply_to.mid`.
- **Generic template (S37):** ≤10 elements, title/subtitle ≤80 chars, ≤3 buttons per element (`postback`/`web_url`); not on desktop.
- **Button template (S38):** text ≤640 chars, 1–3 buttons.
- **Quick replies (S39):** ≤13, text only, ≤20 chars; phone and email quick replies disabled on IG; not on desktop.
- **Ice breakers (S40):** ≤4 questions via `POST /{ig-id}/messenger_profile` (`platform=instagram`, locale support); not on desktop.
- **Persistent menu (S41):** `/messenger_profile`, postback/web_url buttons; not real-time; "limit your menu to 5 items" (best practice).
- **Sender actions:** typing_on, typing_off, mark_seen (S2).
- **Group messaging is not supported** (S9).

### 7.5 Conversations API (S42)
- `GET /{ig-id}/conversations?platform=instagram[&user_id=IGSID]` → `GET /{conversation-id}?fields=messages` → `GET /{message-id}?fields=id,created_time,from,to,message`.
- **Details only for the 20 most recent messages** per conversation.
- Requests-folder conversations inactive for 30 days are not returned.

### 7.6 User Profile API (S10)
- `GET /{IGSID}?fields=name,username,profile_pic,follower_count,is_user_follow_business,is_business_follow_user,is_verified_user`.
- **Consent:** profile access is set only when the user **messages** the account or taps an **ice breaker or persistent menu** item. A comment alone is not enough and returns the error "User consent is required to access user profile."
- Blocked users cannot be read. `profile_pic` URLs expire within days.

### 7.7 Marketing messages / opt-in (recurring notifications)
- The legacy Messenger "Marketing Messages (also known as Recurring Notifications)" page covers Facebook Pages and Instagram Professional accounts.
  - It says this "on Messenger will be deprecated on February 10, 2026". Since Sep 1, 2025, access is limited to existing partners, and the cooldown is one send per 48h.
  - Opt-in requests go through `POST /{PAGE-ID}/messages` (Page-linked path). For IG, up to 10 opt-in titles per user per 7 days, sub-limit 5 per day (S43).
- The Instagram Messaging landing page advertises a "Marketing Messages API ... on the Instagram Messaging" (S44), but its detail page did not render on fetch.
- **Whether marketing messages or opt-ins are available on the Instagram Login (graph.instagram.com) path is UNCONFIRMED.** The `messaging_optins` webhook does exist for Instagram Login (S12f, S9). **Current IG availability after the Feb 10, 2026 Messenger deprecation is UNCONFIRMED.**

### 7.8 Webhooks (S12w setup, S12f fields)
- **Instagram Login fields:** `comments`, `live_comments`, `message_echoes`, `message_reactions`, `messages`, `messaging_handover`, `messaging_optins`, `messaging_postbacks`, `messaging_referral`, `messaging_seen`, `standby`; `mentions` arrives inside `comments`.
  - **`story_insights` is NOT available on Instagram Login** (FB Login only, needs `instagram_manage_insights`). Media Insights says "Insights webhook for Instagram API with Instagram Login is not supported" (S13i).
  - `message_edit` exists (S2).
- **Verification handshake:** `GET` with `hub.mode=subscribe`, `hub.challenge`, `hub.verify_token`. Check the token, then echo `hub.challenge`. A valid TLS certificate is required (no self-signed).
- **Signature:** `X-Hub-Signature-256: sha256={HMAC-SHA256(payload, APP_SECRET)}`. On the Instagram Login path, use the Instagram app secret (**UNCONFIRMED** which secret; the setup page says "App Secret").
- **Delivery:** respond `200` fast; batches hold up to 1000 updates. On failure Meta retries immediately, then with decreasing frequency for up to **36 hours**, after which the event is dropped. Deduplicate. There is no history store. "Messenger event notifications" frequency differs (see Messenger docs).
- Optional **mTLS** (CA `meta-outbound-api-ca-2025-12.pem`, CN `client.webhooks.fbclientcerts.com`).
- The app must be **Live**. `comments`/`live_comments` need Advanced Access. The account owning the media must be public. Fields cannot be chosen per account.
- Enable per account: `POST https://graph.instagram.com/{version}/{ig-id}/subscribed_apps?subscribed_fields=...` (IG Login) or `POST /{page-id}/subscribed_apps` (FB Login).
- `story_insights` holds only the first 24h of metrics.

### 7.9 Rate limits for messaging (S3, S15)
- Instagram Login path (S3/S15 "Messaging Rate Limits"):
  - Send API: **100 calls/s per IG account** for text, links, reactions, stickers; **10/s** for audio/video.
  - Private replies: **750/hour** for posts and reels; **100/s** for Live comments.
  - Conversations API: **2/s**.
- The Messenger API for Instagram (FB Login) section of S15 lists Send at **300/s** for text (CONFLICT across sections; it depends on the path).
- "Your app may be rate limited if too many messages are being sent to a single thread" (S15).
- The commonly cited "**200 automated DMs per hour**" figure does **not** appear on any official page fetched: **UNCONFIRMED**.

### 7.10 Automation policy and account setting
- **Connected tools toggle (S45):** "In order to manage Instagram messages via API, Instagram professional accounts will need to enable the connected tools toggle ... Instagram Settings > Messages and story replies > Message controls > Connected Tools > toggle **Allow Access to Messages**." When it is off, error `(#200) The account owner has disabled access to Instagram Direct Messaging Outside of Instagram App.` (S22). In Unified Login, clients logging in with Instagram are prompted to turn it on; clients logging in with Facebook must turn it on in the app (S21).
- **Bot disclosure** where required by law (California and German users called out); recommended everywhere (S3, S9).
- **Developer Policies** (S35, last updated Dec 1, 2026):
  - Spam includes "creating bots ... at very high frequencies".
  - No Message Tags or utility messages for promotions.
  - Obtain legally sufficient opt-in for messaging, and honour opt-out immediately.
  - Excessive negative feedback can lead to the experience being "feature limited, paused, rate-limited or removed".
  - Instagram Platform §6: don't use the platform "to simply display User Content, import or backup content, or manage Instagram relationships, without our prior permission."
  - "Obtain consent from people before publishing content or taking any other action on their behalf."
- Creator accounts on the Messenger path must make a Conversations API call before receiving webhooks (S34).

---

## 8. Insights

### 8.1 Media insights: `GET /{ig-media-id}/insights?metric=...` (S13i)
- Permissions: IG Login `instagram_business_basic` + `instagram_business_manage_insights`. FB Login `instagram_basic` + `instagram_manage_insights` + `pages_read_engagement`.
- **Current metrics** (product types in parentheses):
  - `comments` (FEED, REELS)
  - `crossposted_views` (REELS)
  - `facebook_views` (FEED, REELS, STORY)
  - `follows` (FEED, STORY)
  - `ig_reels_avg_watch_time` (REELS)
  - `ig_reels_video_view_total_time` (REELS)
  - `likes` (FEED, REELS)
  - `link_clicks` (STORY; FB Login only per S2)
  - `navigation` (STORY; breakdown `story_navigation_action_type`: TAP_FORWARD, TAP_BACK, TAP_EXIT, SWIPE_FORWARD)
  - `profile_activity` (FEED, STORY; breakdown `action_type`)
  - `profile_visits` (FEED, STORY)
  - `reach` (FEED, REELS, STORY)
  - `reels_skip_rate` (REELS)
  - `replies` (STORY; 0 for EU and Japan creators)
  - `reposts`
  - `saved` (FEED, REELS)
  - `shares` (FEED, REELS, STORY)
  - `total_interactions`
  - `views` (FEED, REELS, STORY)
  - `total_comments`, `total_likes`, `total_views` (FB Login only)
- **Deprecated:** `impressions` (only for media created before Jul 2, 2024), `plays`, `clips_replays_count`, `ig_reels_aggregated_all_plays_count` (v22+, all versions from Apr 21, 2025), `video_views` (v21+, all from Jan 8, 2025), older carousel and story metrics (Dec 2023) (S2).
- Periods: `day`, `week`, `days_28`, `month`, `lifetime`, `total_over_range`. The response notes period is effectively `lifetime` for media.
- **Limits:**
  - Delayed up to **48h**.
  - Stored up to **2 years**.
  - Organic only, except the `total_*` metrics.
  - No insights for album children.
  - Story metrics available **24h** only; use the `story_insights` webhook (FB Login only).
  - Story metrics with fewer than 5 viewers return error 10 "Not enough viewers".
  - Empty dataset (not 0) when data is unavailable.
  - Requesting a breakdown on an incompatible metric returns an unknown error.

### 8.2 Account insights: `GET /{ig-user-id}/insights?metric=&period=&metric_type=&timeframe=&breakdown=&since=&until=` (S13u)
- Same permissions as media insights.
- **Current metrics:**
  - `accounts_engaged`
  - `comments` (bd `media_product_type`)
  - `engaged_audience_demographics` (lifetime; timeframe `this_week`/`this_month` [older timeframes removed v20+]; bd age/city/country/gender; needs ≥100 engagements)
  - `follows_and_unfollows` (bd `follow_type`; ≥100 followers)
  - `follower_demographics` (≥100 followers)
  - `likes`
  - `profile_links_taps` (bd `contact_button_type`)
  - `reach` (bd media_product_type, follow_type; total_value or time_series)
  - `replies`
  - `reposts`
  - `saves`
  - `shares`
  - `total_interactions`
  - `views` (bd `follower_type`, `media_product_type`)
- `impressions` is deprecated.
- **`follower_count` and `online_followers`:** the Limitations section still says they are "not available on accounts with fewer than 100 followers" and that "online_followers ... only available for the last 30 days", but **neither appears in the current metrics table**. Their availability on v25/v27 is **UNCONFIRMED** (test before relying on them). Historical note: `follower_count` returns at most 30 days (S2, Nov 10, 2020).
- Demographics return the top 45 values only. Without `since`/`until` the window is the last 24h. Delay up to 48h.
- User fields (IG Login): `followers_count`, `follows_count`, `media_count`, `account_type`, etc. (S18).

---

## 9. Rate limits, errors, policies

### 9.1 Rate limits (S15, https://developers.facebook.com/docs/graph-api/overview/rate-limiting; S3)
- **Instagram Platform (BUC):** `Calls within 24 hours = 4800 * Number of Impressions`, per app and app-user pair, rolling 24h, excluding messaging. "Impressions" means the number of times the account's content entered a person's screen in the last 24h.
- Business Discovery and Hashtag Search use **Platform rate limits**: 200 × users per hour for app tokens; user-token limits are undisclosed.
- **Header:** `X-Business-Use-Case-Usage` (JSON keyed by business object ID: `type` [`instagram`], `call_count`, `total_cputime`, `total_time`, `estimated_time_to_regain_access` in minutes). Platform limits use the `X-App-Usage` header.
- **Instagram BUC throttle error: code `80002`.**
- Hashtag search: max **30 unique hashtags per IG account per rolling 7 days**. From **Feb 16, 2027**, `top_media` is capped at 200 results per query (S46).

### 9.2 Error codes (S15, S16, S47)
- **Throttling:**
  - `4`: app rate limit.
  - `17`: user rate limit.
  - `32`: Pages API user/app limit.
  - `613`: custom rate limit (subcode 1996 = inconsistent request volume).
  - `80002`: Instagram BUC.
  - `341`: application limit reached.
  - `368`: temporarily blocked for policy violations.
- **Auth:**
  - `190`: access token expired or invalid (subcodes 458 app not installed, 459 checkpointed, 460 password changed, 463 expired, 464 unconfirmed, 467 invalid, 492 invalid session).
  - `102`: API session.
  - `10`: permission denied.
  - `200–299`: API permission.
  - `3`: capability.
- **Publishing (code/subcode):**
  - -2/2207003: download timeout.
  - -2/2207020: media expired, re-create.
  - -1/2207001: server error.
  - -1/2207032: create failed.
  - -1/2207053: unknown upload error.
  - 1/2207057: bad thumb_offset.
  - 4/2207051: **suspected spam; activity restricted**.
  - **9/2207042: daily publishing limit reached**.
  - 24/2207006: media not found.
  - 24/2207008: container does not exist or expired (retry 1–2× within 30 s–2 min).
  - 25/2207050: account restricted/checkpointed.
  - 100/2207023: unknown media type.
  - 100/2207028: carousel size.
  - 100/2207035–2207037: product tags.
  - 100/2207040: too many @tags (20).
  - 352/2207026: unsupported video format.
  - 9004/2207052: media not fetchable from URI.
  - **9007/2207027: media not ready, check status**.
  - 36000/2207004: image >8 MiB.
  - 36001/2207005: image format.
  - 36003/2207009: aspect ratio.
  - 36004/2207010: caption too long.
  - Delete: -1/2207073: media type not supported.

### 9.3 Platform Terms and Developer Policies relevant to automation
- **Platform Terms (S27-PT, last updated Feb 3, 2026):**
  - Prohibited practices include selling or licensing Platform Data, building profiles without consent, surveillance, and eligibility determinations.
  - Delete data on request or when no longer needed.
  - Maintain a public, non-geoblocked privacy policy.
  - Don't collect Meta login credentials.
  - Meta may audit; access to unused APIs or permissions can be suspended after **28 days** of non-use.
- **Developer Policies (S35):** see §7.10 for spam, bots, consent, opt-out, Message Tag misuse, negative-feedback enforcement, and Instagram §6.
- **Meta ToS §3.2 (S28):** no automated data collection without permission; no spam.

---

## 10. Regional and legal eligibility (sanctions, Iran)

Facts as stated on official pages:

1. **Platform Terms (S27-PT):** no country list and no explicit sanctions clause. Section 1.b incorporates the Meta Terms of Service, the Instagram Terms of Use, and the **Meta Commercial Terms**.
2. **Meta Commercial Terms (S27, https://www.facebook.com/legal/commercial_terms; effective Mar 6, 2024):** "Business or commercial purposes include ... developing apps". The terms state: "if you are located in a country that is subject to embargo under the laws of the United States (or under similar laws applicable to you) you may not engage in commercial activities on the Meta Products unless authorized by applicable laws. If you are on the U.S. Treasury Department's list of Specially Designated Nationals (or an equivalent list), you may not engage in commercial or business activities on the Meta Products ... You also may not access or use the Meta Products if you are prohibited from receiving products, services, or software under applicable law." The page notes that a preview of updated Commercial Terms exists. One search snippet showed an update effective Nov 20, 2026, and another said the updates were "on hold"; the current version was not confirmed beyond the fetched text. Treat the update status as **UNCONFIRMED**.
3. **Meta Terms of Service §3.1 (S28, effective Jan 1, 2025):** you cannot use Facebook if "You are prohibited from receiving our products, services, or software under applicable laws."
4. **Iran named explicitly:** only in the **Research Platform Addendum** (S48, research use only, not applicable to commercial apps): "not located in Cuba, Iran, North Korea, Syria or Crimea".
5. **Business Verification (S26, S29):**
   - Required for Advanced Access.
   - The business must be a registered legal entity with an official phone or address.
   - Some businesses are shown "Ineligible for verification".
   - **No list of eligible or ineligible countries is published on these pages: UNCONFIRMED** whether an Iran-registered entity can verify.
6. **Developer account eligibility:** registration requirements per country (e.g., phone verification for sanctioned regions) were not found on an official page: **UNCONFIRMED.**
7. **Inference (not a Meta statement):** Iran is subject to comprehensive US sanctions, so under the Commercial Terms clause a developer or business located in Iran may not use Meta Products, including developing apps, for commercial purposes "unless authorized by applicable laws". That makes a production integration operated from Iran (Advanced Access, Business Verification, Tech Provider) **legally high-risk or likely not permissible without specific legal authorization**. Get legal counsel; this audit is not legal advice.

---

## 11. Recommended path for the feasibility report
- **If serving only your own or managed accounts** (Standard Access, no App Review): Instagram API with Instagram Login on `graph.instagram.com` is the simplest choice (no Page, 60-day refreshable tokens). Its gaps: no hashtag search, product tags, partnership ads, media deletion, resumable upload, or story_insights webhook.
- **If building a multi-tenant SaaS (Tech Provider) from scratch:** Meta's guidance is **Unified Login** (graph.facebook.com, `instagram_*` perms, BISU tokens, business portfolio required), because new features ship only there. It needs Advanced Access via App Review, Business Verification, and Live mode. Note the temporary messaging-webhook limitation.
- **Pin Graph API v25.0** (sunset Jul 29, 2028); plan a v27+ upgrade when its sunset is published.
- Design for: container polling, the 24h container expiry, reading `content_publishing_limit` at runtime (50 vs 100 conflict), the 2–10 carousel range (20 unverified), JPEG-only images, `media_url` possibly missing, insights delays up to 48h, webhook deduplication and 36h retries, the "Allow access to messages" toggle, the 24h/7d messaging windows, and one private reply per comment.
- **Blocking risk:** §10 sanctions and Business Verification eligibility for the operating entity's jurisdiction.

---

## Source index (all fetched 2026-12-04)
- S1 Graph API changelog: https://developers.facebook.com/docs/graph-api/changelog/
- S2 Instagram Platform changelog: https://developers.facebook.com/docs/instagram-platform/changelog/
- S3 Instagram Platform overview: https://developers.facebook.com/docs/instagram-platform/overview/
- S4 Business Login for Instagram: https://developers.facebook.com/docs/instagram-platform/instagram-api-with-instagram-login/business-login
- S5 Content Publishing guide: https://developers.facebook.com/docs/instagram-platform/content-publishing
- S6 IG User Media reference: https://developers.facebook.com/docs/instagram-platform/instagram-graph-api/reference/ig-user/media
- S8 IG Media reference (incl. DELETE): https://developers.facebook.com/docs/instagram-platform/reference/instagram-media
- S9 Messaging API (Instagram Login): https://developers.facebook.com/docs/instagram-platform/instagram-api-with-instagram-login/messaging-api
- S10 User Profile API: https://developers.facebook.com/docs/instagram-platform/instagram-api-with-instagram-login/messaging-api/user-profile
- S11 Private Replies: https://developers.facebook.com/docs/instagram-platform/private-replies
- S12w Webhooks setup: https://developers.facebook.com/documentation/instagram-platform/webhooks/setup (overview: https://developers.facebook.com/docs/instagram-platform/webhooks)
- S12f Webhook fields matrix: https://developers.facebook.com/documentation/instagram-platform/webhooks/fields
- S13 Comment Moderation: https://developers.facebook.com/docs/instagram-platform/comment-moderation
- S13i Media Insights: https://developers.facebook.com/docs/instagram-platform/reference/instagram-media/insights
- S13u Account Insights: https://developers.facebook.com/docs/instagram-platform/api-reference/instagram-user/insights
- S14 IG Comment reference: https://developers.facebook.com/documentation/instagram-platform/instagram-graph-api/reference/ig-comment
- S14c IG Media Comments edge: https://developers.facebook.com/documentation/instagram-platform/instagram-graph-api/reference/ig-media/comments
- S15 Rate limits: https://developers.facebook.com/docs/graph-api/overview/rate-limiting
- S16 Instagram error codes: https://developers.facebook.com/docs/instagram-platform/instagram-graph-api/reference/error-codes
- S17 App Review for Instagram API: https://developers.facebook.com/documentation/instagram-platform/app-review
- S18 Get started (Instagram Login): https://developers.facebook.com/documentation/instagram-platform/instagram-api-with-instagram-login/get-started
- S18c Create an Instagram app: https://developers.facebook.com/documentation/instagram-platform/create-an-instagram-app
- S19 content_publishing_limit: https://developers.facebook.com/docs/instagram-platform/instagram-graph-api/reference/ig-user/content_publishing_limit
- S20 Unified Login overview: https://developers.facebook.com/documentation/instagram-platform/instagram-api-with-unified-login
- S20p Unified Login permissions: https://developers.facebook.com/documentation/instagram-platform/instagram-api-with-unified-login/permissions
- S21 Migration guide (to Unified Login): https://developers.facebook.com/documentation/instagram-platform/instagram-api-with-instagram-login/migration-guide
- S22 Unified Login eligibility and troubleshooting: https://developers.facebook.com/documentation/instagram-platform/instagram-api-with-unified-login/eligibility-and-troubleshooting
- S23 Unified Login authentication: https://developers.facebook.com/documentation/instagram-platform/instagram-api-with-unified-login/authentication
- S24 Human Agent feature: https://developers.facebook.com/documentation/development/features-reference/human-agent
- S25 Access Levels: https://developers.facebook.com/documentation/development/graph-api/overview/access-levels
- S26 Business Verification (dev docs): https://developers.facebook.com/documentation/development/release/business-verification
- S27-PT Meta Platform Terms: https://developers.facebook.com/terms/
- S27 Meta Commercial Terms: https://www.facebook.com/legal/commercial_terms
- S28 Meta Terms of Service: https://www.facebook.com/legal/terms
- S29 About Business Verification (Help Center): https://www.facebook.com/business/help/1095661473946872
- S30 App Modes: https://developers.facebook.com/documentation/development/build-and-test/app-modes
- S31 App Roles: https://developers.facebook.com/documentation/development/build-and-test/app-roles
- S32 Data Deletion Callback: https://developers.facebook.com/documentation/development/create-an-app/app-dashboard/data-deletion-callback
- S34 Instagram Messaging (Messenger Platform) overview: https://developers.facebook.com/documentation/business-messaging/instagram-messaging/overview
- S35 Developer Policies (last updated Dec 1, 2026): https://developers.facebook.com/devpolicy/
- S36 Human Agent Escalation: https://developers.facebook.com/documentation/business-messaging/instagram-messaging/features/human-agent-escalation
- S37 Generic template: https://developers.facebook.com/documentation/instagram-platform/instagram-api-with-instagram-login/messaging-api/generic-template
- S38 Button template: https://developers.facebook.com/documentation/instagram-platform/instagram-api-with-instagram-login/messaging-api/button-template
- S39 Quick replies: https://developers.facebook.com/documentation/instagram-platform/instagram-api-with-instagram-login/messaging-api/quick-replies
- S40 Ice breakers: https://developers.facebook.com/documentation/instagram-platform/instagram-api-with-instagram-login/messaging-api/ice-breakers
- S41 Persistent menu: https://developers.facebook.com/documentation/instagram-platform/instagram-api-with-instagram-login/messaging-api/persistent-menu
- S42 Conversations API: https://developers.facebook.com/documentation/instagram-platform/instagram-api-with-instagram-login/conversations-api
- S43 Marketing Messages (Messenger, legacy): https://developers.facebook.com/docs/messenger-platform/marketing-messages/
- S44 Instagram Messaging landing: https://developers.facebook.com/documentation/business-messaging/instagram-messaging
- S45 Get started with Instagram Messaging (connected tools toggle): https://developers.facebook.com/documentation/business-messaging/instagram-messaging/get-started
- S46 Hashtag Search: https://developers.facebook.com/documentation/instagram-platform/instagram-api-with-facebook-login/hashtag-search
- S47 Graph API error handling: https://developers.facebook.com/docs/graph-api/guides/error-handling
- S48 Research Platform Addendum: https://developers.facebook.com/terms/facebook_research_platform_terms_addendum/

## UNCONFIRMED / open items checklist
- End dates for v26.0 and v27.0 (TBD on S1).
- Real carousel maximum (10 vs 20) and daily publishing quota (50 vs 100). Verify via `content_publishing_limit` and testing.
- Whether Business Discovery and the `collaborators` publishing parameter work on Instagram Login.
- Current Creator-account publishing support (implied by "professional accounts", not stated explicitly).
- `follower_count` / `online_followers` availability on current versions.
- Marketing messages / opt-in availability on Instagram (especially the Instagram Login path) after Messenger's Feb 10, 2026 deprecation.
- Any "200 automated DMs/hour" limit (not on any official page fetched).
- Which secret signs webhooks on the Instagram Login path, and the Instagram deauthorize callback payload format.
- Whether the updated Meta Commercial Terms are in effect.
- Business Verification country eligibility and developer-registration rules for sanctioned jurisdictions (e.g., Iran).
