# Blueberry — Phase 01B Feasibility Report: Instagram API and Social Automation

Revision 0.1.0-01B | 2026-12-04 | DRAFT FOR OWNER REVIEW
Base: `main` @ `04964720fe5229d01b0efa18bfacb961a6421e05` | Branch: `feasibility/phase01-b-instagram`
Owner gates: G02, G03, G04, G05, G06; publication/automation idempotency, upload and reconciliation parts of G12.

## 0. Executive summary

1. **Technically feasible, commercially blocked.** Every P0 Instagram capability in the inventory (connect, publish image/reel/carousel/story, schedule while desktop is off, comments, comment-to-DM, keyword DMs, inbox, account/media insights) maps to a documented official operation on the **Instagram API with Instagram Login**. None has been exercised live.
2. **The dominant blocker is legal eligibility, not engineering.** Meta's Commercial Terms (which cover "developing apps") say parties located in US-embargoed countries may not engage in commercial activity on Meta Products unless authorised by applicable law; Advanced Access requires Business Verification of a registered legal entity, and Meta publishes no eligible-country list. A commercial Blueberry operated by an Iran-located entity is **high-risk / likely not permissible without legal authorisation**. This is an inference from official text, **not legal advice**; G02 cannot close without counsel and an eligible operating entity. See §7.
3. **Recommended path: Instagram API with Instagram Login** (`graph.instagram.com`), Graph API **v25.0** pinned (available until 2028-07-29). Unified Login is Meta's recommendation for new integrations and is tracked as ADR-B02 for re-evaluation before Phase 07 freeze.
4. **Unsupported on the selected path:** scheduled deletion of published media (DELETE is Facebook-Login only), edit-after-publish, story stickers/links/polls, location/people/hashtag search, comment likes, retention curves. Fallbacks are defined; nothing is reported as successful when it is not.
5. **Conditional on user interaction:** follow-status checks (only after the user messaged / tapped an ice breaker or menu), private replies (one per comment, 7 days), DMs (24 h window), marketing re-engagement (UNCONFIRMED on Instagram Login).
6. **Prototype:** isolated adapter + deterministic harness in `spikes/instagram/` — OAuth/state, encrypted token store, client, signed webhook receiver with dedupe, resumable upload, publishing state machine with crash-safe reconciliation, automation evaluator + idempotent executor, insights normalisation, mock Graph API with fault injection, gated live harness. **105 deterministic tests pass locally**; CI evidence is attached to the Draft PR. Live checks: **NOT RUN** (no Meta app, test account, public HTTPS endpoint or permissions).

## 1. Evidence base

| Evidence | Where | Level |
|---|---|---|
| Meta official docs (35+ pages) | `evidence/META_INSTAGRAM_API_RESEARCH.md` (source index S1–S48) | Documentation, retrieved 2026-12-04 |
| NovinHub public audit | `evidence/NOVINHUB_PUBLIC_AUDIT.md` | Documented (public), no account |
| Capability matrix | `INSTAGRAM_CAPABILITY_MATRIX.{md,json}` (generated, CI-checked) | Per feature |
| Deterministic tests | `spikes/instagram/tests/` | Mock provider; proves Blueberry logic only |
| Live validation | `spikes/instagram/live/live_check.py` | NOT RUN |

Documentation does not close live gates. Mock tests do not establish platform permissions. Where Meta's own pages conflict, both values are recorded and the safer one is implemented.

## 2. Integration path comparison and recommendation

| Criterion | Instagram Login | Facebook Login (Page-linked) | Unified Login |
|---|---|---|---|
| Host | graph.instagram.com | graph.facebook.com | graph.facebook.com |
| User logs in with | Instagram | Facebook | Instagram or Facebook |
| Facebook Page | not required | **required** | not required |
| Business portfolio | not required | depends | **required** |
| Token | Instagram user token, 60 d, refreshable | FB user/Page token | Business Integration System User token |
| Publish / comments / messaging / insights | ✓ / ✓ / ✓ / ✓ | ✓ / ✓ / ✓ (Messenger Platform) / ✓ | ✓ / ✓ / ✓ / ✓ |
| Delete media, resumable upload, hashtag search, product tags, story_insights webhook | ✗ | ✓ | ✓ (per overview; delete UNCONFIRMED) |
| Meta positioning | supported, no end date | existing integrations | **recommended for new integrations; new features ship only here** |
| Known issues | — | Page friction for creators | temporary messaging-webhook limitation when Page not shared |

**Recommendation: Instagram API with Instagram Login as the primary V1 path.** Reasons:
1. Blueberry's primary persona is a Persian-speaking solo creator or small business. Requiring a Facebook Page (FB Login) or a Meta business portfolio (Unified Login) adds account-setup friction and, for users who cannot easily hold Meta business assets, may be impossible.
2. It covers every P0 capability in the inventory. Its gaps (media deletion, hashtag search, product tags, resumable upload) map to P1/P2 items or other agents' gates, and have fallbacks.
3. Tokens are simple (60-day refresh) and the API surface is stable; Instagram Login has no announced end date.
4. Media is pulled from a server-hosted signed URL, which Blueberry needs anyway for offline scheduling, so resumable `rupload` is not required.

Conditions on this recommendation: (a) ADR-B02 re-evaluates Unified Login before Phase 07 once G02 is resolved, because new features ship only there; (b) the adapter keeps host/token type behind `InstagramClient` so a second path can be added without domain changes; (c) an app cannot use both Facebook Login and Instagram Login (App Review page), so the choice must be made once per Meta app.

**Version pin: Graph API v25.0** — newest version with a published end date (2028-07-29), covering all 2027 build and operation. v27.0 (latest, 2026-11-04) and v26.0 have no published end date yet. Most Instagram Platform changes apply to all versions, so the pin mainly controls deprecations. Re-pin when v27's end date is published.

## 3. Access, review and accounts

- **Standard Access** (default) works only for people with a role on the Meta app — sufficient for development, owner's own accounts and tester accounts.
- **Advanced Access** is required to serve any other Instagram account: App Review per permission (screencast, at least one successful call, privacy policy, data-deletion URL, test credentials) **and Business Verification**, and the app in **Live mode**. Webhooks for app users require Live mode; `comments`/`live_comments` webhooks need Advanced Access and a **public** account.
- **Accounts:** professional accounts only (Business or Creator). Personal accounts are rejected. Creator publishing is implied by current docs but **UNCONFIRMED** — live test required.
- **Messaging prerequisite:** the Instagram account must enable *Settings → Messages and story replies → Message controls → Connected Tools → Allow access to messages*; otherwise calls fail with `(#200)`.
- **Permissions (Instagram Login):** `instagram_business_basic`, `instagram_business_content_publish` (App Review page spells it `_publishing` — conflict; OAuth uses `_publish`), `instagram_business_manage_comments`, `instagram_business_manage_messages`, `instagram_business_manage_insights`, Human Agent feature.

## 4. Publishing and scheduling (G03, G12)

| Item | Finding | Prototype |
|---|---|---|
| Image | `POST /{ig}/media image_url` → `POST /{ig}/media_publish`; JPEG only, ≤8 MB, 4:5–1.91:1 | ✓ |
| Reel | `media_type=REELS video_url`, poll `status_code` (≤1/min, ≤5 min), 3 s–15 min, ≤300 MB | ✓ |
| Carousel | children `is_carousel_item=true`, parent `CAROUSEL`; docs say ≤20, error 2207028 says 2–10 → **implement 2–10** | ✓ |
| Story | `media_type=STORIES`; video 3–60 s ≤100 MB; **no stickers** (link/poll/location) | ✓ |
| Caption / hashtags | ≤2200 chars, ≤30 hashtags, ≤20 @tags; not on carousel children | ✓ validation |
| Cover | Reels only: `cover_url` (JPEG ≤8 MB) or `thumb_offset` ms | ✓ validation |
| Alt text / AI label | `alt_text` ≤1000 (images), `is_ai_generated` (2026-06-22) | proposed new reqs |
| Native scheduling | **None.** Blueberry schedules; containers expire after 24 h so they are created ≤15 min before the slot | ✓ |
| Quota | Conflict: 50 vs 100 posts / 24 h; 400 containers / 24 h → read `content_publishing_limit.config.quota_total` at runtime | ✓ |
| Final media storage | Meta "cURLs" a public URL → server object store + HMAC-signed expiring URL; purge after publish/TTL | ✓ |
| Resumable desktop→server upload | Offset-acknowledged chunks, fsync-before-ack, sha256 must equal approved hash, idempotent session per (revision, hash) | ✓ |
| Cancel / reschedule | CAS transitions only before dispatch; refused while publish in flight; reschedule = re-approval | ✓ |
| Repeated publication | Deterministic occurrence ids; each occurrence approved; identical reposts risk spam enforcement (2207051) | ✓ |
| First comment | `POST /{media}/comments` (feed/reels only); SENDING marker + comment-list reconciliation prevents duplicates | ✓ |
| Scheduled deletion | **UNSUPPORTED** on Instagram Login → manual reminder task; never claims deletion | ✓ |
| Token expiry/revocation | No grant → BLOCKED without calls; 190 mid-flow → BLOCKED/RECONCILING; reconnect resumes | ✓ |

### Duplicate-publication prevention (core G12 result)

Instagram offers no client idempotency key. The design uses the **container id as the idempotency handle**:

1. Persist `PUBLISHING` + container id **before** calling `media_publish`.
2. Any timeout, 5xx, crash, lapsed lease, unknown error or auth error during publish → `RECONCILING`, never a blind retry.
3. Reconcile with `GET /{container}?fields=status_code`:
   `FINISHED` → not committed → publish the **same** container;
   `PUBLISHED` → find media by caption + media type + time window; unique match → `PUBLISHED`, else `UNKNOWN` for human review;
   `EXPIRED` → containers expire only when unpublished → recreate (after a defensive media match);
   `ERROR` → `FAILED`.
4. `UNKNOWN` is terminal for automation; only an explicit human resolution moves it.

Deterministic tests cover timeout before/after commit, 5xx after commit, crash after container creation, crash before the publish call, crash after the provider committed but before the DB commit, a brand-new worker taking over, edited captions making matching impossible (→ UNKNOWN), expired containers, rate limits, quota exhaustion, transient errors, invalid media and missing permissions. In every case `len(media) == 1`.

Residual risk (live validation required): Meta's behaviour when publishing an already-published container is assumed to be an error (mock assumption); `live_check.py` includes a `republish_same_container` check. Matching by caption fails if the user edits the caption in Instagram within the reconciliation window — handled as `UNKNOWN`, not as success.

## 5. Comments, messaging and automation (G04, G05)

### Achievable inside Blueberry (no Instagram call)
Rule scope/matching, Persian normalisation (Arabic Yeh/Kaf, ZWNJ, tatweel, digits), priorities, versioning, simulator, human handoff pause, opt-out handling, caps, audit, form state machines, lead storage/export, tags, assignment, notes, search over cached data, notification dedupe.

### Requires an official Instagram operation
| Capability | Official constraint | Result |
|---|---|---|
| Comment retrieval / public reply / hide / delete | `GET /{media}/comments` (≤50/page), `POST /{comment}/replies`, `POST /{comment}?hide=`, `DELETE /{comment}`; not on Live | CONDITIONAL |
| Comment-to-DM | `POST /{ig}/messages {recipient:{comment_id}}`: **one** private reply per comment, within **7 days** (Live: only during broadcast); follow-ups only after user replies, within 24 h; 750 private replies/h | CONDITIONAL |
| Incoming DMs / keyword replies | user-initiated only; **24 h** window (7 d after click-to-Direct ad); 100 sends/s text, 10/s media | CONDITIONAL |
| Human replies after window | `HUMAN_AGENT` tag, 7 days, human only, needs App Review — **never used by automation** | CONDITIONAL |
| Follow-status conditions | User Profile API `is_user_follow_business` only after the user messaged or tapped an ice breaker / menu. **A comment alone gives no consent → UNKNOWN.** Comment-to-DM follow-gates therefore cannot be enforced before the user replies. UNKNOWN is never treated as "not following". | CONDITIONAL |
| Reminders / marketing opt-in | In-window follow-ups only. Messenger marketing messages deprecated 2026-02-10; Instagram availability on Instagram Login **UNCONFIRMED** | BLOCKED (out-of-window) |
| FAQ / menu / quick replies / buttons / templates | ice breakers ≤4; persistent menu; quick replies ≤13 (≤20 chars, no phone/email); button template 1–3; generic template ≤10 cards; several not rendered on desktop | CONDITIONAL |
| Product showcase | generic template built from Blueberry's own product facts; Meta catalog/product tags unavailable on Instagram Login | CONDITIONAL |
| Unified inbox / history | Conversations API 2 req/s; **details only for the 20 most recent messages** per conversation; inactive request threads (30 d) hidden | CONDITIONAL (history marked partial) |
| Webhooks | verify token handshake; `X-Hub-Signature-256` HMAC-SHA256 over raw body; retries up to 36 h; dedupe mandatory; app must be Live | Prototype ✓ |

Abuse prevention encoded: echo/self events ignored; per-user and per-rule caps (Blueberry numbers, not Meta's — the widely cited "200 DMs/hour" is **not** on any official page); kill switch; opt-out keywords (FA/EN); bot disclosure where legally required; ambiguous sends are recorded `UNKNOWN` and **never auto-resent** (a duplicate DM to a real person is worse than a missed one).

## 6. Insights (G06)

- Media metrics (Instagram Login): `views`, `reach`, `likes`, `comments`, `shares`, `saved`, `total_interactions`, `follows`, `profile_visits`, `profile_activity`, `reposts`; Reels add `ig_reels_avg_watch_time`, `ig_reels_video_view_total_time` (ms), `reels_skip_rate`; Stories add `navigation`, `replies` (0 for EU/Japan creators), metrics only for 24 h and error when <5 viewers.
- Account metrics: `views`, `reach`, `accounts_engaged`, `total_interactions`, `likes`, `comments`, `shares`, `saves`, `replies`, `reposts`, `follows_and_unfollows`, `profile_links_taps`, demographics (≥100 followers, top 45). `follower_count`/`online_followers` **UNCONFIRMED** in current metric tables.
- Deprecated, never requested: `impressions`, `plays`, `video_views`, `clips_replays_count`, `ig_reels_aggregated_all_plays_count`.
- Freshness: up to **48 h** delay; stored **2 years**; organic only; no album-children insights; no insights webhooks on Instagram Login.
- **No retention curve** is available — only averages/totals/skip rate. BB-ANL-007 is partial; Blueberry must not display retention curves.
- Normalised contract (`MetricObservation`): `AVAILABLE` (0 is a real zero) vs `NOT_RETURNED` vs `UNSUPPORTED` vs `DEPRECATED` vs `NOT_PERMITTED` vs `PENDING` (within 48 h) vs `ERROR`; `value` is null unless AVAILABLE; snapshots immutable with `fetched_at` and `api_version`.
- ID linkage: `content_id` → `content_revision_id` → `publication.id` → `container_id` → `ig_media_id` (+ permalink, product type). See API_CONTRACTS.md §6.

## 7. Regional, legal and commercial eligibility (G02 — BLOCKER)

Facts (official pages, 2026-12-04): Platform Terms incorporate the Meta Commercial Terms; Commercial Terms define commercial purposes to include developing apps and bar commercial activity by parties located in US-embargoed countries unless authorised by applicable law, and anyone on the SDN list; Meta ToS bars anyone prohibited by law from receiving Meta products; Business Verification requires a registered legal entity and some businesses are shown "Ineligible for verification"; no country eligibility list is published. NovinHub's own FAQ says a VPN is needed to add accounts.

Implications for the owner: (1) a commercial launch needs counsel's opinion on the operating entity's jurisdiction and sanctions exposure; (2) Business Verification must succeed for an eligible entity before any non-tester can connect; (3) servers that call Meta and host the OAuth callback/webhook must be lawfully located and reachable by Meta (valid public TLS certificate); (4) Blueberry must never advise users to circumvent regional restrictions. Agent B will not proceed with any circumvention.

## 8. Feature status summary (from the capability matrix)

- **Live-verified: 0.**
- **VERIFIED_PROTOTYPE_INTERNAL (21)** — Blueberry-side logic proven by deterministic tests, no provider dependency: BB-SOC-003, SOC-004, SOC-007, PUB-006, PUB-013, PUB-014, PUB-015, AUTO-004, AUTO-005, AUTO-016, AUTO-017, AUTO-018, AUTO-019, AUTO-020, AUTO-021, INBOX-011, ANL-003, ANL-005, ANL-014, MEDIA-017, AGT-008.
- **CONDITIONAL (30)** — documented official operation; live validation pending and G02 open: BB-SOC-001, SOC-002, SOC-005, SOC-006, PUB-001, PUB-002, PUB-003, PUB-004, PUB-007, PUB-008, PUB-010, PUB-011, PUB-017, AUTO-001, AUTO-002, AUTO-003, AUTO-007, AUTO-008, AUTO-009, AUTO-010, AUTO-011, AUTO-012, INBOX-001, INBOX-002, INBOX-003, INBOX-004, INBOX-005, ANL-001, ANL-002, ANL-007 (partial).
- **UNSUPPORTED (1)** — BB-PUB-012 timed deletion (manual reminder fallback).
- **BLOCKED (1)** — BB-AUTO-015 out-of-window reminders / marketing opt-in (UNCONFIRMED capability).
- **DESIGN_ONLY (27)** — internal features with contracts but no 01B prototype (see matrix).
- **OUT_OF_SCOPE_AGENT_B (6)** — BB-DISC-002/003 (G01), SUB-016, FUT-010..012.
- **Externally blocked overall:** every CONDITIONAL row is additionally blocked for commercial use by G02.

## 9. Prototype and test evidence

`spikes/instagram/` (Python 3.12, matches proposed FastAPI backend; SQLite stands in for PostgreSQL in the spike):

| Module | Purpose |
|---|---|
| `config.py` | env-only secrets, `Secret` wrapper, log redaction, env-var names |
| `oauth.py`, `tokens.py` | signed expiring single-use `state`; code→short→long-lived exchange; refresh policy; Fernet-encrypted, tenant-keyed token store |
| `client.py`, `transport.py`, `errors.py` | official endpoints only; timeout → `ambiguous`; Graph error taxonomy |
| `webhooks.py` | handshake, HMAC verification, normalisation, durable dedupe inbox, dead-letter, FastAPI receiver |
| `upload.py` | resumable upload + signed media URLs |
| `publishing.py` | approval binding, validation, durable scheduler, leases, reconciliation, recurrence, first comment, deletion fallback |
| `automation.py`, `executor.py` | normalisation, matching, eligibility, idempotent execution, simulator |
| `insights.py` | metric availability and normalised observations |
| `mock_provider.py` | deterministic fake Graph API with fault injection |
| `live/live_check.py` | gated live harness: read-only by default; publish/DM only with explicit flags and allowlisted test ids |
| `tools/capability_matrix.py` | single source for the matrix; CI checks sync and that every SOC/PUB/AUTO/INBOX/ANL id is covered |

Local run (2026-12-04): `105 passed`. CI: `.github/workflows/phase01-b-instagram.yml` (no network, no secrets; live job only via manual dispatch into a protected `instagram-live` environment). Results are reported in the Draft PR.

## 10. Live validation status

| Case | Status | Unblock |
|---|---|---|
| OAuth with real professional test account | BLOCKED | Meta app + Instagram tester + HTTPS redirect (APP_REVIEW_AND_SETUP_GUIDE §2–4) |
| Publish image/reel/carousel/story to test account | NOT RUN | test account + `BB_IG_LIVE_PUBLISH=1` + owner approval |
| Re-publish same container rejected | NOT RUN | as above |
| Creator-account publishing | NOT RUN | Creator test account |
| Comment webhook, private reply, public reply | BLOCKED | Live-mode app + public HTTPS webhook + Advanced Access for comments webhooks |
| Incoming DM, window enforcement, follow fields | BLOCKED | "Allow access to messages" on test account + consenting tester |
| Ice breakers / menu / templates rendering | NOT RUN | test account + mobile device |
| Account/media insights per media type | NOT RUN | test account with ≥100 followers for demographics |
| Carousel >10 items, quota_total value | NOT RUN | test account |
| Marketing messages on Instagram Login | BLOCKED | Meta documentation/partner access |
| Commercial eligibility | BLOCKED | Legal counsel + Business Verification |

## 11. Recommendations and next steps (end of Phase 01; no Phase 02 work started)

1. Owner obtains legal advice on G02 eligibility and decides the operating entity/jurisdiction before any further Meta setup for commercial use.
2. If permitted: create the Meta app and test assets per the setup guide; run `live_check.py` read-only, then publish/DM checks on test accounts only; record outcomes in GATE_REGISTER.md.
3. Decide ADR-B01..B08 (ADR_PROPOSALS.md); in particular primary path (B01/B02) and UNKNOWN-resolution UX (B04).
4. Approve inventory changes proposed in NOVINHUB_FEATURE_RECONCILIATION.md (rejected unofficial capabilities, new P0 "Allow access to messages" guidance, alt text, AI label).
5. Authorise (or decline) a NovinHub trial/paid account for account-level verification.
