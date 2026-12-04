# API Contracts — Instagram Integration (Phase 01B proposal)

Revision 0.1.0-01B | 2026-12-04 | Proposed contracts for Phase 02/07; prototype references in `spikes/instagram/`.
Conventions: JSON over HTTPS, UUID ids, `workspace_id` tenant key on every resource and enforced server-side, RFC 3339 UTC timestamps plus IANA zone where user-facing, `Idempotency-Key` header on every mutating request, ETag/`If-Match` for revisions, errors as `{error:{code, category, message, retryable, provider:{code, subcode, fbtrace_id}}}`.

## 1. Account connection (BB-SOC-001..006)

```
POST /v1/workspaces/{ws}/instagram/connect            -> 201 {authorization_url, expires_at}
GET  /oauth/instagram/callback?code&state             -> 302 to desktop deep link (no token ever sent to client)
GET  /v1/workspaces/{ws}/instagram/accounts           -> [{id, ig_user_id, username, account_type, status,
                                                            scopes[], capabilities{publish,comments,messages,insights},
                                                            token_expires_at, messages_access:"ENABLED|DISABLED|UNKNOWN"}]
DELETE /v1/workspaces/{ws}/instagram/accounts/{id}     -> 204 (revoke; dependent jobs -> BLOCKED)
POST /meta/deauthorize                                -> 200 (signed_request)
POST /meta/data-deletion                              -> 200 {url, confirmation_code}
```
`status`: `ACTIVE | EXPIRING (≤10 d) | RECONNECT_REQUIRED | REVOKED`. Capabilities derive from granted scopes (never assumed). State parameter: HMAC-signed `{workspace, user, ts, nonce}`, TTL 10 min, single use.

## 2. Upload (BB-MEDIA-017)

```
POST /v1/workspaces/{ws}/uploads {content_revision_id, sha256, size, media_kind, ext}
     -> 201|200 {session_id, acknowledged, chunk_max:8388608, state}          # idempotent on (revision, sha256)
PUT  /v1/uploads/{session_id}   Content-Range: bytes {off}-{end}/{size}       -> 200 {acknowledged}
     409 {expected_offset} on gap; duplicate ranges return current ack
GET  /v1/uploads/{session_id}                                                 -> {acknowledged, state}
POST /v1/uploads/{session_id}/finalize                                        -> 200 {object_key}|422 HASH_MISMATCH
```
Server acknowledges only fsync'd contiguous bytes. Finalize verifies sha256 equals the declared (approved) hash. Objects: private bucket, served to Meta only by `GET /media/{object_key}.{ext}?exp&sig` (HMAC, ≤2 h), purged after publication + 24 h or on cancel.

## 3. Publication (BB-PUB-*)

```
POST /v1/workspaces/{ws}/publications
{ content_id, content_revision_id, instagram_account_id,
  kind: "IMAGE|REEL|CAROUSEL|STORY_IMAGE|STORY_VIDEO",
  media: [{sha256, kind:"image|video", ext}],
  caption, scheduled_at:"2027-01-10T08:30:00Z", timezone:"Asia/Tehran",
  options: {cover_url?, thumb_offset_ms?, share_to_feed?, alt_text?, is_ai_generated?, user_tags?[{username,x,y}],
            delete_after_seconds?},
  first_comment? }
-> 201 {id, state:"DRAFT", validation:[...]}

POST /v1/publications/{id}/approve      If-Match   -> {state:"APPROVED", approval_hash}
POST /v1/publications/{id}/ready        (server checks durable assets) -> {state:"QUEUED"|"NOT_READY"}
PATCH /v1/publications/{id}             If-Match   -> any bound change returns state to DRAFT
POST /v1/publications/{id}/cancel                  -> 200 | 409 {state} if dispatched/in flight
POST /v1/publications/{id}/reschedule {scheduled_at} -> re-approval in one transaction; 409 if dispatched
POST /v1/publications/{id}/resolve {media_id|null}   -> only from UNKNOWN (audited human action)
GET  /v1/publications/{id}  -> {state, events[], container_id?, ig_media_id?, permalink?, first_comment_state,
                                 manual_tasks[], last_error?}
POST /v1/workspaces/{ws}/publication-series {base, start, every_seconds, count} -> occurrences[] (deterministic ids)
```

States: `DRAFT → APPROVED → (NOT_READY) → QUEUED → PROCESSING → READY_TO_PUBLISH → PUBLISHING → PUBLISHED`, side states `RECONCILING`, `UNKNOWN`, `BLOCKED`, `FAILED`, `CANCELLED`. `approval_hash = sha256(account, kind, media hashes, caption, scheduled_at, timezone, options, first_comment, revision)`.

Worker contract: lease 120 s; container created ≤15 min before slot and never published if older than 23 h; `content_publishing_limit` checked before publish; `PUBLISHING` persisted before `media_publish`; any ambiguous outcome → `RECONCILING` (container status + media match) → never blind retry.

## 4. Webhooks and inbox (BB-SOC-005, BB-INBOX-*)

Receiver: `GET /webhooks/instagram` (handshake), `POST /webhooks/instagram` (verify `X-Hub-Signature-256` on raw body, ≤1 MB, persist, 200 fast). Persisted `webhook_event{dedupe_key PK, account_id, kind, occurred_at, body, state PENDING|DONE|RETRY|DEAD, attempts}`.
Dedupe keys: `comments:{comment_id}`, `live_comments:{comment_id}`, `message:{mid}`, `postback:{mid}`, others `field:{sha256(canonical value)}`.

```
GET  /v1/workspaces/{ws}/inbox/conversations?account&cursor -> [{id, participant{igsid, username?}, last_message_at,
      window:{type:"STANDARD|HUMAN_AGENT|CLOSED", closes_at}, assigned_to?, tags[], automation_paused}]
GET  /v1/conversations/{id}/messages?cursor  -> {messages[], history_complete:false, note:"provider returns 20 most recent"}
POST /v1/conversations/{id}/messages {text|attachment|template, human_agent?:bool}  Idempotency-Key
     -> 202 {state:"SENT|UNKNOWN|REJECTED", reason?}
GET  /v1/workspaces/{ws}/inbox/comments?media&cursor
POST /v1/comments/{id}/reply {text}; POST /v1/comments/{id}/hide {hidden}; DELETE /v1/comments/{id} (confirm)
```

## 5. Automation (BB-AUTO-*)

```
Rule { id, version (immutable once active), account_id, trigger:"comment|message|postback",
       keywords[], mode:"exact|contains|word", priority, media_ids[]|null, next_post_only,
       actions:["private_reply"|"public_reply"|"dm"], require_follow, on_follow_unknown:"suppress|ask_to_follow|proceed",
       per_user_cap_24h, per_rule_cap_hour, state:"DRAFT|TESTED|APPROVED|ACTIVE|PAUSED" }
POST /v1/rules/{id}/simulate {event} -> Decision (no sends)
Decision { matched, rule_id, rule_version, keyword, suppressed?, actions:[{action, allowed, reason, idempotency_key, channel}] }
AutomationAction { idem_key PK = sha256(rule_id:version:event_key:index:action), state:"SUPPRESSED|SENDING|SENT|FAILED|UNKNOWN|SIMULATED", provider_ref, reason }
```
Suppression reasons (stable codes): `self_or_echo_event, no_rule_matched, kill_switch, opted_out, human_handoff_active, per_user_cap, per_rule_cap, not_following, follow_status_unknown, missing_scope:*, private_reply_already_sent, private_reply_window_expired, live_broadcast_ended, no_user_initiated_conversation, outside_messaging_window, public_reply_requires_comment, live_comment_reply_unsupported`.
Follow status is tri-state `TRUE|FALSE|UNKNOWN`; absent profile/field → `UNKNOWN`.

## 6. Insights and content linkage (BB-ANL-*)

```
MetricObservation { subject_type:"media|account", subject_id, metric, status:"AVAILABLE|NOT_RETURNED|UNSUPPORTED|
   DEPRECATED|NOT_PERMITTED|PENDING|ERROR", value:number|null, unit:"count|ms|percent", period, breakdown?,
   fetched_at, api_version, provisional:bool, note }
GET /v1/content/{content_id}/metrics?revision -> {publication, ig_media_id, product_type, observations[], snapshots_url}
```
Snapshots are append-only; a later different value is a new snapshot, never an update. Derived metrics (e.g. engagement rate = total_interactions / reach) return `null` with a reason unless both inputs are AVAILABLE and reach > 0.

Linkage (one row per publication; one content item can have many):
```
ContentItem(content_id) 1─* ContentRevision(content_revision_id) 1─* Publication(id, approval_hash, kind, occurrence_key)
Publication 1─1 RemotePost(ig_user_id, container_id, child_container_ids[], ig_media_id, permalink, media_product_type,
                           published_at, reconciled_by:"response|reconciliation|human")
RemotePost 1─* MetricObservation
```
`ig_media_id` is unique per `ig_user_id`; a media id found by reconciliation that is already linked to another publication forces `UNKNOWN`.

## 7. Error mapping (provider → Blueberry)
| Provider | Category | Blueberry behaviour |
|---|---|---|
| 190 (463 expired, 460/458 revoked) | AUTH_* | account RECONNECT_REQUIRED; jobs BLOCKED |
| 10, 200–299 | PERMISSION | capability disabled; jobs BLOCKED |
| 4, 17, 32, 341, 613, 80002 | RATE_LIMIT | backoff (exponential, max 64 min); read `X-Business-Use-Case-Usage.estimated_time_to_regain_access` |
| 9/2207042 | PUBLISH_LIMIT | defer 1 h |
| 9007/2207027 | MEDIA_NOT_READY | poll |
| 24/2207008, 2207020 | CONTAINER_EXPIRED | recreate container |
| 2207050, 2207051, 368 | POLICY | stop, surface to user, no auto-retry |
| 2207004/5/9/10/23/26/28/40/52/57 | INVALID_MEDIA | FAILED with actionable message |
| timeout / 5xx on side effect | TIMEOUT (ambiguous) | RECONCILING / UNKNOWN |
