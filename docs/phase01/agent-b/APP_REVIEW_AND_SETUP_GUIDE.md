# Instagram App Review and Setup Guide (owner checklist) — Phase 01B

Revision 0.1.0-01B | 2026-12-04 | Based on official Meta docs retrieved 2026-12-04 (URLs in `evidence/META_INSTAGRAM_API_RESEARCH.md`).

> **Never paste secrets into chat, issues, PR comments or the repository.** Secrets go only into the server secret store or the protected GitHub environment `instagram-live`.
> **Step 0 is a hard gate.** Do not create commercial Meta assets until counsel has cleared eligibility.

## 0. Legal and eligibility (G02 blocker)
- [ ] Obtain legal advice on Meta Commercial Terms (embargoed-country clause), Meta ToS §3.1 and applicable sanctions law for the **operating entity and its location**. (https://www.facebook.com/legal/commercial_terms, https://developers.facebook.com/terms/)
- [ ] Decide the operating legal entity (registered, with official address/phone) that will own the Meta app and complete **Business Verification**. Meta publishes no eligible-country list; some businesses are shown "Ineligible for verification".
- [ ] Decide hosting jurisdiction for the API server, OAuth callback and webhook receiver (must be lawfully operated and reachable by Meta with a valid public TLS certificate).
- [ ] Confirm the team will not use VPN-based or other circumvention of regional restrictions for production operations.

## 1. Developer account and Meta app
- [ ] Meta developer account for the owner (2FA on). A developer can hold roles on at most 15 apps not connected to a verified business.
- [ ] Create a Meta app (type Business) → add product **Instagram** → **API setup with Instagram login** (Business Login for Instagram). Note: an app can use Facebook Login *or* Instagram Login for the Instagram API, not both.
- [ ] Record the **Instagram App ID** (used as OAuth `client_id`, not the Meta App ID) and **Instagram App Secret** → secret store.
- [ ] Connect the app to the verified business portfolio (required to publish the app / go Live).
- [ ] App settings: category, 1024×1024 icon, business contact e-mail, **public, non-geoblocked privacy policy URL**, terms URL.

## 2. Professional test account(s) and roles
- [ ] Create at least two Instagram **professional** test accounts: one **Business**, one **Creator** (needed to confirm Creator publishing). Accounts used in "API setup with Instagram login" testers must be **public**.
- [ ] On each: Settings → Messages and story replies → Message controls → Connected Tools → **Allow access to messages = ON**.
- [ ] Add each as an **Instagram tester** in the app dashboard and accept the invite in Instagram.
- [ ] Add a separate consenting human tester account to send DMs/comments (needs an app role for messaging tests).
- [ ] For insights demographics tests, one account should have ≥100 followers (Meta restriction).
- [ ] Roles: owner = Administrator; agents/CI never hold personal credentials; testers = Instagram Tester / Tester role.

## 3. Domain, HTTPS and URLs
- [ ] Public domain with valid CA-signed TLS (self-signed certificates are rejected for webhooks).
- [ ] OAuth redirect URI (exact match), e.g. `https://<domain>/oauth/instagram/callback` → set `BB_IG_REDIRECT_URI`.
- [ ] Webhook callback `https://<domain>/webhooks/instagram` with a random verify token.
- [ ] **Deauthorize callback URL** and **Data deletion request URL** (signed_request HMAC-SHA256 with app secret; return `{url, confirmation_code}`).
- [ ] Media host for signed, expiring JPEG/MP4 URLs reachable by Meta (Meta fetches media from a public URL).

## 4. Webhooks
- [ ] Subscribe fields: `comments`, `live_comments`, `messages`, `messaging_postbacks`, `messaging_seen`, `message_reactions`, `messaging_referral`, `message_echoes`, `messaging_optins` (mentions arrive inside `comments` on Instagram Login).
- [ ] Per account: `POST https://graph.instagram.com/v25.0/{ig-id}/subscribed_apps?subscribed_fields=...`.
- [ ] Note: webhooks for app users require the app in **Live** mode; `comments`/`live_comments` require **Advanced Access** and a public account.
- [ ] Optional mTLS (Meta outbound CA) — decide in ADR-B06.

## 5. Permissions and App Review
Request only what the V1 scope uses:

| Permission / feature | Blueberry use | Demo in screencast |
|---|---|---|
| `instagram_business_basic` | connect, profile, media list, reconciliation | login + account shown |
| `instagram_business_content_publish` | image/reel/carousel/story publishing | schedule → published post on test account |
| `instagram_business_manage_comments` | comment inbox, replies, hide/delete, first comment | reply + hide from Blueberry |
| `instagram_business_manage_messages` | inbox, keyword DMs, comment private replies, ice breakers/menu | DM round trip + comment-to-DM |
| `instagram_business_manage_insights` | analytics | insights screen |
| Human Agent feature | human replies up to 7 days | agent reply outside 24 h with tag |

Submission requirements: externally loadable app (web/mobile-web is the only platform supported for Instagram Login), visible login button, step-by-step instructions, one screencast per permission, **≥1 successful API call per permission** before submission, test credentials for reviewers, privacy policy and data-deletion URL. Advanced Access additionally requires **Business Verification**; afterwards the annual Data Use Checkup applies; unused permissions may be suspended after 28 days of non-use.

Expected outcome: Standard Access (testers only) is achievable without review; **serving real customers needs Advanced Access**.

## 6. Environment variables (names only — values in secret store)

| Name | Secret | Purpose |
|---|---|---|
| `BB_IG_APP_ID` | no | Instagram App ID |
| `BB_IG_APP_SECRET` | **yes** | Instagram App Secret (token exchange, webhook signature) |
| `BB_IG_REDIRECT_URI` | no | exact OAuth redirect (https) |
| `BB_IG_WEBHOOK_VERIFY_TOKEN` | **yes** | webhook handshake token |
| `BB_IG_API_VERSION` | no | default `v25.0` |
| `BB_TOKEN_ENCRYPTION_KEY` | **yes** | Fernet key for token encryption at rest (production: KMS-wrapped) |
| `BB_OAUTH_STATE_KEY` | **yes** | HMAC key for OAuth `state` |
| `BB_MEDIA_URL_KEY` | **yes** | HMAC key for signed media URLs |
| `BB_PUBLIC_BASE_URL` | no | public https base for webhooks/media |
| `BB_IG_LIVE` | no | `1` enables read-only live checks (owner only) |
| `BB_IG_LIVE_PUBLISH` | no | `1` allows one test publish |
| `BB_IG_LIVE_MESSAGE` | no | `1` allows one DM to the allowlisted tester |
| `BB_IG_TEST_USER_ID` | no | test professional account id (allowlist) |
| `BB_IG_TEST_ACCESS_TOKEN` | **yes** | long-lived token for the test account |
| `BB_IG_TEST_RECIPIENT_IGSID` | no | consenting tester IGSID |
| `BB_IG_TEST_IMAGE_URL` | no | public JPEG for the publish check |

GitHub: create environment **`instagram-live`** with required reviewer = owner; add `BB_IG_TEST_USER_ID` and `BB_IG_TEST_ACCESS_TOKEN` as environment secrets. The workflow's live job runs only on manual dispatch with `live=true`, and keeps publish/DM disabled.

## 7. Running live validation (owner)
```
cd spikes/instagram
python -m pip install -r requirements-dev.txt
BB_IG_LIVE=1 BB_IG_TEST_USER_ID=... BB_IG_TEST_ACCESS_TOKEN=... python live/live_check.py --json live.json
# optional, test account only:
BB_IG_LIVE_PUBLISH=1 BB_IG_TEST_IMAGE_URL=https://.../test.jpg  ...
BB_IG_LIVE_MESSAGE=1 BB_IG_TEST_RECIPIENT_IGSID=...  ...
```
Attach `live.json` (contains ids and statuses, no tokens) to the PR or GATE_REGISTER.

## 8. Expected owner approvals and external blockers
| Item | Owner action | Blocking |
|---|---|---|
| Legal eligibility | counsel opinion | G02, commercial launch |
| Business Verification | submit documents | Advanced Access |
| Domain + TLS + hosting | provision | OAuth, webhooks, media URLs |
| Test accounts | create, enable message access, add as testers | all live tests |
| Live publish/DM | explicit approval per run | G03/G04 evidence |
| App Review | record screencasts after Phase 07 build | commercial release |
| NovinHub account | authorise trial/paid account (optional) | account-level parity verification |
| ADR decisions | approve/reject ADR-B01..B08 | Phase 02 contracts |
