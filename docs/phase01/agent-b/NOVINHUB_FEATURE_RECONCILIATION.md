# NovinHub ↔ Blueberry Feature Reconciliation (Phase 01B)

Revision 0.1.0-01B | Retrieved 2026-12-04 | Public sources only

## Method and evidence level

- Sources: NovinHub public pages (`/`, `/features`, `/publish`, `/automation`, `/inbox`, `/comments`, `/prices`, `/faq`, `/integrations`, `/teammate`, `/analyze`, `/rubika`, `/bale`, `/eitaa`, `/telegram-automation`), the public developer reference `https://novinhub.com/developers/` (page footer "last updated 16 Aban 1405" ≈ 2026-11-07) and NovinHub blog posts. Full capture with per-row URLs and quotes: [`evidence/NOVINHUB_PUBLIC_AUDIT.md`](evidence/NOVINHUB_PUBLIC_AUDIT.md).
- **No account was created, no login, no purchase, no private resource accessed.** Every NovinHub capability below is **DOCUMENTED (public)**. **None is VERIFIED** against a real NovinHub account. Account-level verification needs an owner-authorised trial or paid account (see GATE_REGISTER.md, G-NH).
- A NovinHub claim is **not** evidence that the official Instagram API supports it. The "Official API" column comes from Meta's documentation (see INSTAGRAM_CAPABILITY_MATRIX.md).

## Plans (as published, thousand Toman)

| Plan | Monthly | Annual | Pages/channels | Automation accounts | Auto-replies/mo | Teammates | Storage |
|---|---|---|---|---|---|---|---|
| Basic | 999 | 9,999 | 5 | 1 | 10,000 | 0 | 2 GB |
| Professional | 2,499 | 24,990 | 10 | 1 | unlimited | 1 | 4 GB |
| Advanced | 6,999 | 69,990 | 25 | 3 | unlimited | 3 | 10 GB |

Plan restrictions relevant to parity: Basic publishing is labelled "main" vs "full" with no definition; API quota is only shown for Advanced (20,000 requests/month); automation requires a paid plan; scheduled posts stop when a subscription lapses. Custom plans by ticket.

## Connection model (relevant to G02)

| Finding | Source | Blueberry implication |
|---|---|---|
| Current marketing: official API, no password | `/`, `/automation`, 2026-11-20 blog | Parity target is official-only (matches Blueberry constraint). |
| 2023 blog: Business account + Facebook Page required | `/blog/review-account` | NovinHub appears to use the Facebook-Login path. Blueberry's recommended Instagram Login path needs **no Page** and supports Creator accounts (publishing for Creators UNCONFIRMED). |
| 2022 blog: an **unofficial "simulator" connection with username+password** existed for stories | `/blog/what-is-an-api/` | Historical NovinHub story behaviour is not a valid parity baseline. Blueberry never collects passwords. |
| FAQ: VPN needed when adding accounts | `/faq` | Confirms Iranian network access to Meta is restricted; Blueberry's server-side OAuth callback and API calls must run on infrastructure that can lawfully reach Meta (G02/G13). |
| API account object has `login_required` / `relogin_reason`; FAQ says re-enter credentials after password change | `/developers/`, `/faq` | Not stated to apply to Instagram today. Blueberry models reconnection via OAuth only (BB-SOC-004). |

## Reconciliation against Phase 00 Instagram-related requirements

Legend — **Official API**: `YES` documented official operation on Instagram Login; `PARTIAL`; `NO` not available on Instagram Login; `INTERNAL` Blueberry-side logic, no Instagram call; `UNCONFIRMED`.
**Blueberry status** mirrors INSTAGRAM_CAPABILITY_MATRIX classification.

| Blueberry ID | NovinHub capability (public) | NovinHub source | NovinHub IG applicability | Official API (Instagram Login) | Blueberry status / decision |
|---|---|---|---|---|---|
| BB-SOC-001 | Connect Instagram via OAuth, no password | `/developers/` account-connect; `/automation` | IG | YES | CONDITIONAL (G02) |
| BB-SOC-006 | Multiple pages per plan (5/10/25) | `/prices` | All networks | YES | CONDITIONAL |
| BB-SOC-005 | Webhooks (message_created, comment_created, autoform_completed, leed_created, revalidate) | `/developers/` | NovinHub's own webhooks | YES (Meta webhooks) | CONDITIONAL |
| BB-PUB-001 | Scheduled image post | `/publish` | IG | YES | CONDITIONAL |
| BB-PUB-002 | Reels with cover, audio name, user tags, share-to-feed, thumbnail second | `/developers/` InstagramOfficial params | IG | YES (cover_url, thumb_offset, audio_name, share_to_feed, user_tags) | CONDITIONAL |
| BB-PUB-003 | Album / carousel | `/developers/` type=album | IG | YES (2–10 implemented; docs say 20, conflict) | CONDITIONAL |
| BB-PUB-004 | Story publishing & scheduling | `/developers/` changelog; 2021/2026 blogs | IG (2022: via unofficial login) | YES, **no stickers/links/polls** | CONDITIONAL |
| BB-PUB-007 | Reels cover image | `/developers/` | IG | YES (reels only) | CONDITIONAL |
| BB-PUB-008 | First comment (posts only) | `/developers/`; 2023-08-21 blog | IG posts; **not stories** | YES (`POST /{media}/comments`) | CONDITIONAL |
| BB-PUB-010 | Server-side scheduling, Persian calendar | `/publish`, `/` | All | INTERNAL (no native scheduling API) | CONDITIONAL |
| BB-PUB-011 | Recurring posts | `/`, `/publish`, `/rubika` | **IG unclear**; no API parameter | INTERNAL + policy risk (spam 2207051) | CONDITIONAL with variation/approval |
| BB-PUB-012 | Auto-delete after publish (≤47 h) | `/publish`, `/prices`, `/developers/` | **IG unclear** (Rubika explicit) | **NO** on Instagram Login (DELETE media is Facebook-Login only, since 2025-12-03) | UNSUPPORTED → manual reminder |
| BB-PUB-013/014 | Team publish queue, retry, cancel, drafts | `/publish`, `/developers/` | All | INTERNAL | VERIFIED_PROTOTYPE_INTERNAL |
| — (new) | **Edit after publish** (caption/media) | `/developers/` `POST /post/:id/edit` | IG + Telegram | **NO** (only `comment_enabled` toggle) | NOT ADOPTED; candidate requirement rejected for IG |
| — (new) | Location tags, people search (`pk`), similar-hashtag search | `/developers/` search endpoints | IG implied | **NO** official equivalent on Instagram Login (`user_tags` takes usernames; `location_id` needs a Page id; hashtag search FB-Login only) | NOT ADOPTED; `user_tags` by username only |
| BB-AUTO-001 | Comment-to-DM incl. Live comments | `/automation` | IG | YES — one private reply / comment / 7 days; Live only during broadcast | CONDITIONAL |
| BB-AUTO-002 | Public reply after DM ("comment in comment") | `/automation` | IG | YES | CONDITIONAL |
| BB-AUTO-003 | Keyword DM auto-reply | `/automation` | IG, TG, FB | YES (24h window) | CONDITIONAL |
| BB-AUTO-004 | Per-post / next-post-only rules; AND/OR/ANY, EQUAL/INCLUDE | `/automation`, `/developers/` | IG | INTERNAL | VERIFIED_PROTOTYPE_INTERNAL (next-post scope = DESIGN) |
| BB-AUTO-007 | Image, long voice (15 vs 20 min — **conflict**), buttons, quick replies | `/automation`, `/developers/` | IG, TG | PARTIAL: audio ≤25 MB; buttons 1–3; quick replies ≤13 | CONDITIONAL |
| BB-AUTO-008 | FAQ (max 4) | `/automation`, `/developers/` | IG | YES (ice breakers ≤4) | CONDITIONAL |
| BB-AUTO-009 | Persistent menu (message/link/form) | `/automation` | IG | YES | CONDITIONAL |
| BB-AUTO-010 | Product showcase slider | `/automation` | IG | YES via generic template (≤10 cards); no Meta catalog on Instagram Login | CONDITIONAL |
| BB-AUTO-011 | Follow-gate (`is_user_follow_business`) | `/automation`, `/developers/` social-user | IG | CONDITIONAL — profile only after user messaged/tapped ice breaker or menu | CONDITIONAL; UNKNOWN ≠ not following |
| BB-AUTO-012/013 | DM forms + Excel export | `/automation` | IG, TG | INTERNAL over messages (24h window) | CONDITIONAL / DESIGN |
| — (new) | Phone OTP in forms via Iranian SMS gateways | `/integrations` | Forms | INTERNAL (third-party SMS, G13) | Proposed new requirement (owner decision) |
| — (new) | CRM push (Didar, Asanito) | `/integrations` | Forms/leads | INTERNAL | Proposed V2 candidate |
| BB-AUTO-014 | Phone-number lead export | `/automation`, `/developers/` leeds | IG | INTERNAL | DESIGN |
| BB-AUTO-015 | Reminder messages after N hours | `/automation`, `/developers/` | IG, TG, FB | PARTIAL: in-window only; marketing opt-in UNCONFIRMED | BLOCKED (out-of-window) |
| — (new) | Auto-like incoming DMs | `/developers/` `react_to_direct` | IG | YES (`sender_action: react`) | Proposed P2 addition |
| BB-INBOX-001 | Shared DM inbox (FB, IG, X) and comment inbox (IG, FB, LI) | `/inbox`, `/comments` | Multi-network | YES for IG only | CONDITIONAL (IG only in V1) |
| BB-INBOX-004/005 | Reply, like, tag, delete comments | `/developers/` | **like: IG unclear** | reply/hide/delete YES; **comment like: not in Instagram Login comment API** (a newer `instagram_manage_engagement` likes API exists on Facebook Login only, UNCONFIRMED scope) | CONDITIONAL; no comment-like |
| BB-INBOX-007 | Labels on comments/conversations/posts | `/`, `/developers/` | All | INTERNAL | DESIGN |
| BB-INBOX-010 | Comment Excel export / giveaway draw | `/comments`, `/faq` | IG | INTERNAL | DESIGN (Platform Terms data-use limits apply) |
| BB-ACC-004/006 | Teammates with per-account restrictions | `/teammate`, `/prices` | All | INTERNAL | Out of 01B scope |
| BB-ANL-001/002 | Reports: engagement, follower growth, views, comparison, export | `/analyze` | **per-network coverage not stated**; no API | YES for listed metrics; follower_count UNCONFIRMED | CONDITIONAL |
| BB-ANL-007 | (not advertised) retention | — | — | PARTIAL (avg watch time, total time, skip rate; no retention curve) | CONDITIONAL |
| BB-PLAN-007/008 | Jalali calendar with occasions | `/`, `/prices` | All | INTERNAL | Out of 01B scope |
| BB-SUB-024 / AGT | AI caption/reply assistant | `/ai-assistant` | All | INTERNAL | Out of 01B scope |
| BB-FUT-012 | Telegram, Rubika, Bale, Eitaa, LinkedIn, X, Facebook, etc. | network pages | non-Instagram | n/a | Not V1 (Instagram only) |

## Features NovinHub advertises that apply to other platforms only (or IG-unclear)

- Telegram: glass buttons, pinning, signatures, forced channel-membership gate, Telegram smart reply.
- Rubika/Bale/Eitaa/Gap/Soroush: publishing, signatures, pin, polls, auto-delete, recurring. No inbox/automation claimed.
- LinkedIn: publishing + comment inbox. X/Facebook: DM inbox. YouTube/TikTok/Aparat/Pinterest/Tumblr: publishing options.
- Auto-delete and recurring posts: Instagram applicability not stated.

## Gaps in the Phase 00 inventory (proposed, owner approval required)

| Proposal | Reason | Suggested priority |
|---|---|---|
| Explicit "Not supported on Instagram" entries for edit-after-publish, location search, people search by `pk`, hashtag search, comment like | Prevent parity creep toward unofficial capabilities | Record as rejected scope |
| BB-AUTO-0xx Auto-react (like) to incoming DM | Official `sender_action: react` exists | P2 |
| BB-AUTO-0xx Phone verification in forms (SMS OTP) | NovinHub parity; third-party SMS provider + consent | P2, G13 |
| BB-AUTO-0xx "Next post only" rule scope | NovinHub `next_post` | P1 (internal) |
| BB-SOC-0xx "Allow access to messages" toggle detection and guidance | Messaging fails with #200 when off | P0 |
| BB-PUB-0xx Alt text for images | Official `alt_text` (≤1000 chars) | P1 |
| BB-PUB-0xx AI-generated label | Official `is_ai_generated` param (2026-06-22) | P1 (policy) |

## Ambiguities to resolve with an authorised NovinHub account

1. Whether any credential-based Instagram path remains (password FAQ vs official-only marketing).
2. Whether NovinHub uses Facebook Login (Page required) or Instagram Login today; Creator account support.
3. Whether auto-delete, edit-after-publish and recurring apply to Instagram, and what actually happens on Instagram.
4. Voice-note limit (15 vs 20 min) and whether it maps to Meta's 25 MB audio limit.
5. What Basic "main" publishing excludes; API availability on Basic/Professional.
6. Analytics metric list per network, freshness and history window.
7. Follow-gate behaviour for commenters who have not messaged (Meta consent rule implies UNKNOWN).
