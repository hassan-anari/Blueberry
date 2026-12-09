# Blueberry contract v1 — normative specification

Contract family `blueberry.*` 1.0.0 (Phase 02.5, 2026-12-09). This file states the rules the machine-readable sources cannot. Where both speak, the machine source wins and CI keeps them aligned (`tools/contracts/validate.py`).

| Source | Content |
|---|---|
| `openapi/blueberry-api.v1.yaml` | OpenAPI 3.1, `/api/v1`, 50 operations |
| `schemas/*.v1.json` | JSON Schema 2020-12: `common`, `domain`, `sync`, `auth`, `events`, `agent` |
| `schemas/native/*.v1.json` | `media`, `transcript`, `subtitle`, `render`, `director`, `engine` interchange |
| `policy/*.v1.json` | errors, limits and security defaults, roles, merge rules, state machines |
| `native/*.h` | proposed additive C declarations (API client, engine interop), not in `include/bbf` |
| `examples/`, `fixtures/` | valid and invalid examples, sync, SSE, isolation, state and native fixtures |

These are contract tests. Nothing here proves that a production endpoint, client or engine exists.

## 1. Versioning and compatibility
- The URL major is `/api/v1`. Each schema has its own SemVer (`x-contract.version`), and `GET /capabilities` advertises them all. Within a major, changes are additive only. Readers ignore unknown object keys and must not reject them. Senders never rename, remove or retype a field. Closed enums (error codes, states, block kinds) grow only in a minor revision, and a reader maps an unknown value to its safe fallback: `unavailable`, the block's `fallback_text`, or the problem's `status` class.
- The accepted Phase 02 native contract stays at **1.3.0**, with module ABI 1 and core API 1. This checkpoint changes no header, struct, status or migration. CI asserts this.

## 2. Domain model
**Identifiers.** Every entity id is a canonical lowercase 8-4-4-4-12 UUID, the exact rule of `bbf_uuid_is_canonical`. The nil UUID is rejected and the version nibble is not interpreted. Ids are generated **by the client** for anything that can be created offline: workspace, brand, brand profile, content item, plan, brief, calendar entry, document, asset, approval, outbox op, device, upload consent, `client_message_id` and `client_request_id`. Ids are generated **by the server** for account, tenant, session, conversation, message, run, proposal, memory fact, artifact, object, job and publication. Existing local ids are reused verbatim on link. There is no second id system and no re-keying. The one exception: a workspace id already linked to another tenant answers `409 id_collision`, and the user may explicitly "link as copy", which creates new local ids by export/import.

**Hierarchy and cardinality.**

```
account 1─* session (1 device each) ; account *─* tenant via membership(role, brand restriction)
tenant 1─* workspace(link) 1─* brand 1─1 brand_profile
brand 1─* content_item 1─0..1 brief(live) ; 1─* calendar_entry ; 1─* document ; 1─* asset ; 1─* approval(target rev)
brand 1─* plan *─* content_item (plan.items reference ids, never copies)
brand 1─* conversation(owner) 1─* message/branch ; 1─* agent_run ; brand 1─* memory_fact ; brand 1─* artifact(revisions)
content_item(rev) 1─* publication(Instagram) ; objects belong to one brand scope
```

- V1 is personal use. Registration creates one `personal` tenant whose single member is `owner`. Team roles (`admin`, `editor`, `reviewer`, `viewer`) are defined in `policy/roles.v1.json` and switch on with BB-ACC-004.
- `brand_profile` is a singleton whose id equals `brand_id`.
- **Scope is immutable.** An entity's `id`, `kind`, `workspace_id` and `brand_id` never change. This matches the local triggers `content_item_no_move`, `brand_no_move` and `asset_no_move`. Fields listed under `immutable_fields` in `merge.v1.json` are fixed at create.

**Content identity.** The `content_item` id is the single identity that runs from planning through brief, scripts and shot lists (`document`), Director scenes (`director_scene.content_id`), media assets, transcripts, subtitle documents, renders (`render_request.content`), publication (`PublicationRef.content` holds the exact approved revision) and analytics (keyed by publication id plus remote media id). Workflow position is `content_item.stage`. The Phase 02 default `draft` is a valid stage. Phase 03 migration m0005 preserves any other legacy value in `legacy_status` and never drops it silently.

**Revisions.** Every entity carries `rev`, which starts at 1 and goes up by exactly 1 for each accepted change, including a delete. It also carries `parent_rev` and `sha256` = SHA-256 of RFC 8785 canonical JSON of `data`. Revision rows are immutable, both locally (triggers) and on the server. A rev number is only unique once acknowledged: two devices can each create a local rev N+1. The unambiguous reference is therefore `RevisionRef` (kind, id, rev, sha256), and approvals, proposals, publications and artifacts bind to it.

**Deletion.** A delete is a tombstone revision. `data` becomes null, `deleted_at` is set, and the item is never physically removed by sync. Tombstones are listed by `/sync/changes`. An update based on a pre-delete revision conflicts with reason `deleted`. A create with a used id conflicts with `already_exists`, which means no resurrection. Purge of tombstoned payloads happens only through retention (§7).

**Time.** Instants are RFC 3339 UTC `Z` with at most millisecond precision, which is lossless with local `*_ms` integers. User-scheduled times are `ScheduledTime {utc, local, time_zone}`. `local` plus the IANA zone is the user's intent and `utc` is its resolution with the OS zone rules. When rules change, the writer re-resolves and writes a new revision, and readers never recompute silently. All-day entries carry Gregorian dates only. Solar Hijri and Gregorian are display preferences (`Account.calendar`) and never stored values (BB-PLAN-007). Media positions are integer microseconds, and frame-exact times use `pts` plus a rational timebase.

## 3. Identity, sessions and isolation
- **Registration is invite-only.** It needs an operator-issued, single-use, email-bound invite (default lifetime 7 days). The email must be verified before the first login. Login, recovery and invite failures never reveal whether an account exists.
- **Passwords** are hashed with Argon2id and must be 12 to 128 code points after NFC. There are no composition rules, and logins are rate limited.
- **Tokens** are opaque: `bbat_…` access tokens live 15 minutes and `bbrt_…` refresh tokens last 30 days idle and 90 days absolute. Every refresh rotates the refresh token, and reusing a rotated token revokes the session family. The server stores token hashes only. Logout, a remote session revoke, a password change or reset, and an account deletion request each revoke sessions as their endpoint states.
- **Authorisation order** follows the oracle in `refmodel.authorize`:
  1. A request without a valid token gets 401.
  2. Tenant membership, workspace link and brand restriction are checked next. Anything outside them gets **404 `not_found`**, so there is no existence oracle.
  3. Conversations, messages and runs are owner-only, and anyone else gets 404.
  4. A role without the action gets 403.
  5. A tombstoned item read inside scope gets 410.
  The same check applies to REST, SSE subscribe and replay, object intents, exports, search, jobs, worker effects and tool calls. Workers recheck before every effect. PostgreSQL row-level security with a non-bypass role is defence in depth.

## 4. Offline synchronisation
- **Stores.** SQLite (one WAL database per workspace) stays the local-first store, and PostgreSQL is authoritative for server state. Redis is used only for wake-ups, caches and queues and is never the record.
- **Local-only by default.** Workspaces are local until the user links one with `PUT /workspaces/{id}/link`. Local use never requires an account. Linking sends metadata and text (entities) but never media bytes or local paths. `asset.path` is device-local, and only the fingerprint travels.
- **Push.** `POST /sync/push` sends local outbox rows in ascending `seq`. Each op is atomic on its own, and the batch is not. There is exactly one result per op:
  - `accepted` gives the **exact ACK**. `acked_rev` must equal the op's `entity_rev`, and `acked_sha256` must equal its `sha256` (null for a delete). The client checks both before `bbf_outbox_ack`, whose local CHECK already enforces `acked_rev = entity_rev`.
  - `conflict` carries `stale_base`, `deleted` or `already_exists` with the server head. Local data is never overwritten (`bbf_outbox_conflict`).
  - `rejected` is permanent: validation, not_found, forbidden, id_collision or idempotency reuse.
  - `blocked` means an earlier op of the same entity is unresolved, or approval is required.
  - `retry` means a transient failure proven to have had no effect.
- **Idempotency.** Op scope is **(account, device, key)**. The existing local key `kind:entity:id:rev` is unique per device only, so two devices editing the same revision produce a conflict, not a key reuse (fixture `03`). The same key with the same canonical op returns the stored result with `duplicate: true`. The same key with a different op is `idempotency_key_reused`. Records are kept 30 days.
- **No last-write-wins.** An automatic merge happens only when local and remote changed-field sets, measured against the same base, are disjoint and every field is in `independent_fields`. The server then returns `MergeProposal`. The client applies it as a new local revision on the server head, records it as an automatic resolution, and pushes. Coupled fields (stage, schedule, document body, plan items) are never merged, and the user resolves those in OV-04.
- **Unknown outcomes.** Before a request leaves, the op is durably `in_flight`. A lost response, or a crash while in flight, leaves it `unknown`. `POST /sync/reconcile` then returns `applied` (succeeded), `not_applied` (back to pending) or `expired`, in which case the head (rev, sha256) is compared explicitly. An op is never blindly resent.
- **Pull.** `GET /sync/changes` returns heads after an opaque cursor, ordered by server sequence. A cursor older than retention (30 days) answers `409 snapshot_required`. The client then lists heads with `GET /workspaces/{id}/entities`, which returns a `Blueberry-Sync-Seq` watermark, and resumes from there. SSE `sync.changed` is a hint only.
- **Phase 03 storage change (scoped).** Additive transitions `blocked→pending` and `conflict→failed` (resolved by a new revision) are needed, plus a claim predicate so that a resolved conflict stops blocking later ops of its entity. Today `bb_stg_outbox.c` treats every `conflict` as blocking. Also needed: a remote-revision cache for divergent heads, the `legacy_status` migration, and sync metadata (link state, cursor, device id).
- **Logout.** Tokens are erased, authorised requests and streams are cancelled, and cached server-only data (conversations, memory, remote heads) is purged. Linked workspace data stays on the device, sync pauses, and the outbox is kept. Signing in as a different account never syncs a workspace linked to someone else, and relinking means explicit copy.

## 5. HTTP conventions, jobs and events
- **Errors** are `application/problem+json` per `common.Problem`. The catalogue in `policy/errors.v1.json` holds the code, HTTP status, retryable flag and native `bbf_status`. A Problem never carries tokens, stacks, upstream payloads or out-of-scope facts.
- **Concurrency.** Mutations of existing resources need `If-Match: "rev-N"`, or they get 428. A stale value gets `409 revision_conflict` with `Problem.current`. Creates use `If-None-Match: *`.
- **Idempotency-Key** is required on creating and effectful POST, PUT and DELETE calls. It is scoped to (account, endpoint, resource), with a device added for sync ops. A retry happens only with the same key. After an uncertain outcome the client reads state first, and it never re-POSTs blindly.
- **Pagination** uses opaque, signed, query-bound cursors. The default is 50 and the maximum is 200. Ordering is deterministic.
- **Limits** in `policy/limits.v1.json` are configurable server-side up to hard ceilings. Effective values are advertised by `/capabilities`.
- **Durable jobs** are PostgreSQL records worked by leased, at-least-once workers with idempotent handlers. Cancel is a durable request: queued goes to cancelled, and running goes to cancel_requested. Committed effects are not undone. `unknown` is left only through reconciliation. Local `bbf_jobs` ids are process-local and never sent to the server.
- **SSE.** `GET /events` serves scope streams and `GET /agent/runs/{id}/events` serves run streams. Frame `id` = `seq` (gap-free per stream), `event` = `type`, and `data` = one `events.Envelope`.
  - The client applies only `last+1`, drops duplicates, and treats a gap, a malformed frame or `stream.reset` as a stop.
  - Recovery is: fetch the snapshot (`GET` job or run), then resubscribe with `Last-Event-ID` = the snapshot's `last_event_seq`.
  - Replay is retained for 24 hours or 10,000 events. Past that, or when the client is ahead of the server, the answer is `409 snapshot_required`.
  - Heartbeat comments arrive every 15 seconds, and the client times out after 45 seconds of inactivity. Disconnecting is not cancelling. Events never trigger UI actions.

## 6. Agent and AI envelope (feature logic in Phase 04)
- **Ownership.** Blueberry owns history. Upstream sessions are ephemeral adapter metadata.
- **Conversations and branches.** A conversation is owner-only and bound to one brand. Edit creates a sibling branch, and regenerate creates a new assistant sibling. Neither repeats committed effects.
- **Runs.** One generating run is allowed per branch (`active_run`). The run snapshot is authoritative, and its states are listed in `state-machines`.
- **Messages and blocks.** Messages hold ordered typed blocks: `markdown`, `image_ref`, `file_ref`, `citation`, `tool_status`, `artifact_ref`, `proposal_ref` and `error`. A complete block is immutable. Unknown kinds fall back to `fallback_text`, or to `unavailable` when the block is required. There is never HTML, script, executable UI or hidden reasoning.
- **Streaming.** Only markdown streams, as `message.delta` with a UTF-8 byte offset. Typed payloads publish atomically (`block.snapshot`). The final message and the terminal event commit together.
- **Tools and proposals.** Tools return typed proposals bound to `RevisionRef` targets with `digest` = SHA-256 of JCS `{scope, tool, ops, expires_at}`. A decision quotes the digest. Applying is single-use, happens in the same transaction, and is all-or-nothing per selected op. A changed target makes the proposal `stale`. External publish, delete and rule activation are never model-callable without an explicit policy.
- **Memory.** Memory is brand-scoped and revisioned. `model_inferred` facts start `proposed`, and only `approved` facts are retrieved. Provenance is kept (`source`, `origin`). Delete denies retrieval immediately and then purges.
- **Artifacts** are immutable per revision. They are produced by trusted deterministic exporters and are downloadable only through short-lived intents.
- **Provider and quota envelopes.** `ProviderError` is sanitised. `Usage` reports `unknown` rather than zero. `QuotaState` exists, and `quota_exceeded` never blocks export of owned data.
- **OpenRouter development policy (BE-007)** is unchanged: synthetic-only evaluation, a free allowlist, `paid_fallback: false` (schema `const`), no provider credentials on the desktop, and no provider calls in CI.

## 7. Objects, deletion, retention and backup foundations
- **Upload.** An upload needs a `consent` bound to the exact asset SHA-256 and purpose, recorded at the user's confirmation (OV-06). Without one the answer is `consent_required`. A changed file needs new consent.
- **Transfer.** The flow is intent → single PUT to a signed URL on an advertised storage origin (15-minute lifetime, never credentials) → `complete`, which verifies size, SHA-256 and type (`verifying→ready|quarantined|rejected`). After an uncertain `complete`, the client calls `GET` before any re-upload. Resumable multipart is an additive Phase 07 extension.
- **Download.** A download intent returns a 5-minute URL plus the expected size and hash. The desktop writes to staging, verifies, publishes atomically, and never opens or executes the file automatically.
- **Defaults until O-15/O-16 close** (to be validated before real user data):
  - Account deletion: 14-day grace, then purge.
  - Tombstoned payloads: purged 30 days after deletion.
  - Rejected or unreferenced objects: purged after 7 days.
  - Backups: encrypted, 35 days, never restored over a newer deletion without replaying the deletion log.
  - Export of owned data is always available.

## 8. Desktop/backend integration (Phase 03 CR, `native/bbf_api_client_v1.h`)
- **One stack.** There is one WinHTTP stack. `bbf_api` is a second logical client over the same session code. Package downloads keep the `bbf_net` catalogue policy.
- **Origin isolation.** The bearer token goes only to the exact API origin. Storage origins get signed URLs and never credentials. API redirects are refused. TLS uses system validation with revocation hard-fail.
- **Async model.** `bbf_api_submit` is any-thread and non-blocking. Events (DONE, PROGRESS, SSE, SSE_GAP, AUTH_CHANGED) are drained on the UI thread with `bbf_api_poll` after a wakeup that only posts a message. Borrowed pointers stay valid until the next poll.
- **Bounds and backpressure.** Each request has a bound. SSE lines, events and queue are bounded. When the queue is full the reader stops reading the socket, and when `max_in_flight` is reached submit returns `BBF_E_BUSY`.
- **Tokens.** The access token is held in memory. The refresh token is kept in Credential Manager (per-user DPAPI, `CRED_PERSIST_LOCAL_MACHINE`). Refresh is single-flight, and afterwards only idempotent or keyed requests are replayed. `outcome_unknown` forces reconciliation.
- **Uploads.** An upload opens the local file no-follow after `bbf_path_check_local`, pins the file identity, hashes while streaming, and aborts on mismatch. It never hydrates cloud placeholders.
- **Network grants (N-11).** Reference-counted `bbf_net_grant_acquire/release` replace the process-wide flag for new callers, and `bbf_net_authorize` maps to one legacy grant.
- **Shutdown order (N-7).** `bbf_net_revoke_all` runs before any pool join.
- **Before real backend operations are enabled,** N-11 is fixed as above. N-12 is fixed before native engine packages are enabled (§9).

## 9. Native engine interoperability (Phase 05/06, `native/bbf_interop_v1.h`)
- **Module ABI.** Engines are optional, user-downloaded packages under module ABI 1. Capabilities are `media@1` (struct table: probe, open, seek, read_audio, read_video, close) and `asr@1`, `subtitle@1`, `render@1` and `director@1` (generic `bbf_engine_v1`: describe plus run, taking JSON validated by `schemas/native`). The engine manifest must agree with `bbf_module_desc`.
- **Data formats.** Audio uses `bbf_audio_format`, and ASR input is 16 kHz mono f32. Pixels use `bbf_pixel_format`, with premultiplied BGRA for UI. Enum values are ABI, and their names equal the schema enums (CI).
- **Ownership.** The producer owns every buffer. The consumer releases it exactly once, and may retain it to keep it longer. Buffers are read-only. Memory is freed only by the module that allocated it.
- **Paths and handles.** Paths are separate, host-validated arguments. JSON carries handles, never paths.
- **Cancellation and output.** Cancellation takes effect within 250 ms and leaves no output under the final name. Output is written to a temp file, verified by decode, then renamed.
- **Unsupported features** return `BBF_E_UNSUPPORTED` and are never emulated: no synthesised word timing or confidence.
- **Threading.** Create, destroy and query run on the main thread. Long calls run on host jobs. Engines never call UI or network code. Data arrives as packages through the host after explicit user action.
- **Interchange.**
  - `transcript.v1` has stable word ids, microsecond timing and nullable confidence.
  - `subtitle.v1` has ordered, non-overlapping cues whose words come from the transcript, a resolved style, and an exact template version plus SHA-256 (data only).
  - `render_request/result.v1` covers export profiles and handles. Audio is omitted only with `none_explicit`.
  - `director_scene.v1` is PR #6 with Blueberry identity (UUID scene/content, revision, script `RevisionRef`). It is Z-up, right-handed, in metres, and has no paths or scripts.
- **N-12.** Before any native engine package is enabled, host trust-gate package-manager calls go through the single pm owner, and the `bbf_ui` process singleton is documented.

Shared fixtures in `fixtures/native` let each engine be developed and tested alone against the same inputs and expected shapes.
