# Desktop/backend API contract v1 — implementation baseline

> Superseded for exact wire details by contracts/v1/openapi/blueberry-api.v1.yaml and SPEC §2–§5, §7 (2026-12-09). This document keeps rationale and requirements; where they differ, contracts/v1 wins.
Base https://api.<product-domain>/api/v1; domain is placeholder, no live endpoint. JSON UTF-8, UTC timestamps RFC3339, UUID resource IDs, explicit schema_version for typed payloads. Normal JSON errors use application/problem+json with machine code, trace_id, retryable, safe localized UI mapping and optional field errors; never expose tokens or upstream raw payload. HTTP 401 reauth, 403 forbidden, 404 inaccessible/not found, 409 conflict/idempotency mismatch, 422 invalid, 429 throttled (Retry-After), 503 unavailable. Stable cursor pagination; opaque cursors scoped to query, deterministic ordering, bounded limit. Revision/ETag + If-Match for mutation; stale conflicts surface, never overwrite silently.

## Identity, conversations and runs
All endpoints authenticated unless explicitly login/callback. Workspace/brand provided in create request or validated route context, never trusted simply because supplied. Every child inherits immutable scope and parent constraints.

| Method | Path (relative to /api/v1) | Behavior |
|---|---|---|
| POST | /auth/login | create auth session |
| POST | /auth/refresh | rotate refresh token |
| POST | /auth/logout | revoke session |
| GET | /me | identity and permitted scopes |
| GET | /agent/capabilities | capability flags, allowed modes, attachment limits, service availability, schema versions |
| POST | /conversations | create owner conversation with workspace_id, brand_id, optional content_id and title |
| GET | /conversations | scoped search/filter/archive with cursor |
| GET | /conversations/{id} | metadata, selected branch, revision |
| PATCH | /conversations/{id} | title/archive/active branch, revision guarded |
| DELETE | /conversations/{id} | tombstone, cancel active runs, deletion workflow |
| GET | /conversations/{id}/messages | cursor; branch_id optional, typed message parts |
| POST | /conversations/{id}/messages | append message and queue run atomically, 202 |
| POST | /conversations/{id}/messages/{mid}/edit | new sibling branch/revision, never overwrite history; 202 if generate requested |
| POST | /conversations/{id}/messages/{mid}/regenerate | new run/assistant sibling, no repeated side effects |
| GET | /conversations/{id}/export | authorized Markdown/JSON export, no secrets |
| GET | /agent/runs/{id} | authoritative snapshot, outcome and last event seq |
| GET | /agent/runs/{id}/events | SSE replay/live events; Last-Event-ID |
| POST | /agent/runs/{id}/cancel | durable cancellation request, idempotent |
| POST | /agent/runs/{id}/retry | new linked attempt only after terminal/reconcilable state |
| GET | /agent/proposals/{id} | typed diff, target revision and digest |
| POST | /agent/proposals/{id}/approve | exact digest and expected revision; single-use approval |
| POST | /agent/proposals/{id}/reject | reject pending proposal |
| GET | /brands/{id}/memories | scoped memory list/search |
| POST | /brands/{id}/memories | explicit fact submission |
| PATCH | /brands/{id}/memories/{mid} | revisioned correction, approval or disable |
| DELETE | /brands/{id}/memories/{mid} | remove fact and invalidate derived context |

Initial endpoint naming is baseline; freeze executable OpenAPI schemas and compatibility tests before client integration. Auth/refresh payloads and collaboration rules in Phase 03. One in-flight generating run per conversation branch (409 active_run with run ID), different branches/conversations may run concurrently subject to quota.

Example send:
```json
{"client_message_id":"<uuid>","text":"برای هفته آینده برنامه محتوا آماده کن","parent_message_id":null,"context":{"content_id":null,"planning_period":"next_week"},"mode":"auto","attachments":[]}
```
Authorization: Bearer <access-token>; Idempotency-Key: <uuid>. Server transaction persists user message, run and outbox before 202:
```json
{"conversation_id":"<uuid>","message_id":"<uuid>","run_id":"<uuid>","status":"queued"}
```
Idempotency scoped to actor/tenant/endpoint/resource; identical key + canonical payload returns same result; different payload 409. Persist across retry/restart. Do not promise zero vendor charge when upstream result is ambiguous; reconcile usage and display unknown rather than retry blindly. Client dedupes by message/run IDs.

## Attachments
POST /attachments/uploads -> authorized bounded upload intent (size, declared MIME, SHA256, purpose, scope); PUT bytes to scoped short-lived signed URL; POST /attachments/{id}/complete -> checksum/type verification, quarantine/scan/extraction state; GET /attachments/{id} -> safe status/metadata; DELETE /attachments/{id} -> detach/delete under retention policy. Local file selection is not upload permission; explicit send/consent. No remote URL fetch from arbitrary attachment input. Reject mismatched magic, traversal, active content, decompression bombs, oversized/malicious files, cross-scope references; bounded isolated parsers. Text/image/PDF and basic document attachments proposed V1, only capability-advertised formats enabled. Audio summaries/transcripts, not automatic raw audio/video upload. Unsupported formats are visible as unavailable. Never run file macros or embedded instructions.

## Message content blocks
Versioned union: markdown (source string), image_ref, file_ref (authorized ID, safe metadata), citation (source_id, title, permitted URL/excerpt/provenance), tool_status (public name/status only), artifact_ref (typed output), proposal_ref (digest/revision/status), error (safe code). Ordered stable block IDs; immutable canonical completed message; partial message marked incomplete. Unknown optional block -> safe text fallback, required unsupported action -> unavailable. No executable HTML, scripts or provider-generated UI code. Structured artifacts use registered schemas (content_plan, script, shot_list, calendar_proposal, analytics_summary); server validates references and actions, native renderer never executes arbitrary payload.

## Run state and event delivery
queued -> running -> waiting_approval -> running -> completed; terminal failed/cancelled, partial output status separate; cancel_requested is durable intermediate. External tool outcome unknown -> reconciliation; do not mark completed while unresolved side effect. Approval expiry/denial stops pending operation. Version/state transition compare-and-set. Cancel prevents new uncommitted actions; committed effect is not undone by cancel. Explicit retry regenerates from approved context, never replays committed effects.
SSE envelope: id monotonic per run, event type, data JSON with schema_version, run_id, seq, created_at, payload. Types run.started, plan.created, step.updated, message.delta (block_id, offset, delta), message.snapshot, tool.started/completed, proposal.created, approval.required, usage.updated, run.completed/failed/cancelled. Durable events in PostgreSQL (bounded/coalesced text batches); notify via Redis. Final message + final event committed atomically. SSE heartbeats, reconnect/backoff, duplicate and out-of-order handling, bounded buffer, no buffering proxy for SSE. Replay from Last-Event-ID after permission check; expired cursor returns snapshot-required (409) and client refreshes run/message snapshot; resubscribe at snapshot seq without gaps. Snapshot authoritative; malformed/incomplete events never trigger actions. Disconnect is not cancel. No provider chain-of-thought or raw tool secrets exposed.

## Instagram/automation facade
GET /instagram/accounts; POST /instagram/connect (server-generated auth URL, scoped nonce); POST /instagram/accounts/{id}/disconnect; POST /instagram/publications; GET /instagram/publications/{id}; POST /instagram/publications/{id}/cancel; GET /instagram/accounts/{id}/insights; GET/POST /automation/rules; PATCH /automation/rules/{id}. Server-only callback/webhook endpoints not desktop calls. Publication draft -> awaiting_approval -> uploading -> scheduled -> publishing -> published; failed/cancelled/unknown with explicit legal transitions. Verify upload before schedule; unknown reconciled against remote ID. Metrics with missing=null, timestamp, provenance and exact post/revision. Rule activation and outbound effects require configured approval. Live schemas/permissions validated Phase 07; no new platform support.

## Normative follow-up interface requirements
[DESKTOP_API_REQUIREMENTS.md](DESKTOP_API_REQUIREMENTS.md) defines authenticated transport behavior and cross-origin credential boundaries. [AGENT_OUTPUT_CONTRACT.md](AGENT_OUTPUT_CONTRACT.md) defines complete typed-block events and generated artifact download/versioning semantics; its block protocol extends the initial message.delta envelope above. [PROVIDER_OPERATIONS.md](PROVIDER_OPERATIONS.md) defines server-only administrative control APIs. Executable OpenAPI/JSON schemas are a pre-Phase-03 contract checkpoint, not delivered by this document.
