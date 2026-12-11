# Blueberry contract v1 — normative specification

Contract family `blueberry.*` 1.0.0 (Phase 02.5, 2026-12-09), with the owner-approved additive 1.1.0 members of Phase 03 proposals P-1 and P-2 (2026-12-09; `domain` and `limits` 1.1.0, §5.2 and §7; API major/minor and the native C API version stay 1.0.0). This file states the rules the machine-readable sources cannot. Where both speak, the machine source wins and CI keeps them aligned (`tools/contracts/validate.py`).

| Source | Content |
|---|---|
| `openapi/blueberry-api.v1.yaml` | OpenAPI 3.1, `/api/v1`: 55 paths, 64 HTTP operations |
| `schemas/*.v1.json` | JSON Schema 2020-12 writer schemas: `common`, `domain`, `sync`, `auth`, `events`, `agent` (reader profile generated, §1) |
| `schemas/native/*.v1.json` | `media`, `transcript`, `subtitle`, `render`, `director`, `engine` interchange and `operations` (per-operation engine requests/results) |
| `policy/*.v1.json` | errors, limits (incl. retention) and security defaults, compatibility (reader profile), roles, merge rules, state machines |
| `native/*.h` | proposed additive C declarations (API client, engine interop), not in `include/bbf` |
| `examples/`, `fixtures/` | valid and invalid examples; sync, SSE (frames and scope recovery), compat, isolation, state and native per-operation fixtures |

These are contract tests. Nothing here proves that a production endpoint, client or engine exists.

## 1. Versioning and compatibility
- **Majors and versions.** The URL major is `/api/v1`. Each schema has its own SemVer (`x-contract.version`), and `GET /capabilities` (`schemas`) advertises the versions the server speaks. Within a major, changes are additive only: a new optional member, a new value of an extensible enum (`policy/compat.v1.json`), a new event type, a new endpoint. Senders never rename, remove or retype a member. A member added after 1.0.0 carries `x-since`.
- **Writer schemas.** The published schemas are writer schemas. They are strict (`additionalProperties: false`, closed enums). They state what a sender emits at the version the receiver advertises, and what a server accepts on requests. The server validates every request with them.
- **Reader profile.** Readers (the desktop reading responses and events, workers reading queued payloads) **must not** validate inbound payloads with the writer schemas. They use the reader profile, which `tools/contracts/contractlib.py` generates from the writer schemas with the rules in `policy/compat.v1.json`, so there is no second hand-maintained definition:
  - `additionalProperties: false` is dropped, so unknown members are accepted and ignored.
  - `oneOf` becomes `anyOf`.
  - Each listed extensible enum accepts any token `^[a-z][a-z0-9_.]{0,63}$`.
  - Everything else is kept: required members, types, formats, patterns, bounds, `const` values (`schema_version`, `paid_fallback: false`, discriminators) and closed enums.
- **Extensible and closed enums.** Every enum in the wire schemas is classified exactly once (CI). An extensible enum has a declared safe fallback. A closed enum guards security or effect semantics (`Role`, `OpKind`, proposal ops, transfer method, `EntityKind`, `Locale`, request-only values). An unknown value of a closed enum makes the containing item unprocessable.
- **Unprocessable items** are handled per context, never by guessing:

  | Item | Handling |
  |---|---|
  | push result item | outcome unknown, then reconcile (§4.6) |
  | change item | quarantined unapplied while the cursor advances, and applied after a client update |
  | SSE envelope | malformed, then recovery (§5.4) |
  | block | `unavailable` |
  | proposal | unsupported, with approve disabled |

- **Entity data is kept verbatim.** Entity `data` is hashed, so a reader keeps it verbatim, including members it does not know. An update starts from the stored document and is never re-serialised from the reader's own model.
- **Required semantics.** Behaviour an old reader must not ignore is signalled only by an event with `must_understand: true` (§5.5) or by a new major. A v1.x member is always optional for v1.0 readers.
- **Emission.** A client emits a member or value only when its `x-since` is no newer than the version the server advertises for that schema (`refmodel.may_emit`).
- **Native contract unchanged.** The accepted Phase 02 native contract stays at **1.3.0**, with module ABI 1 and core API 1. This checkpoint changes no accepted header, struct, status or migration, and CI asserts this. Native interchange schemas are versioned by capability id (`media@1` and so on) and validated strictly by the host.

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
### 4.1 Stores and linking
- **Stores.** SQLite (one WAL database per workspace) stays the local-first store, and PostgreSQL is authoritative for server state. Redis is used only for wake-ups, caches and queues and is never the record.
- **Local-only by default.** Workspaces are local until the user links one with `PUT /workspaces/{id}/link`. Local use never requires an account. Linking sends metadata and text (entities) but never media bytes or local paths. `asset.path` is device-local, and only the fingerprint travels.

### 4.2 Push and exact ACK
`POST /sync/push` sends local outbox rows in ascending `seq`. Each op is atomic on its own, and the batch is not. There is exactly one result per op:
- `accepted` gives the **exact ACK**. `acked_rev` must equal the op's `entity_rev`, and `acked_sha256` must equal its `sha256` (null for a delete). The client checks both before `bbf_outbox_ack`, whose local CHECK already enforces `acked_rev = entity_rev`.
- `conflict` carries `stale_base`, `deleted` or `already_exists` with the server head. Local data is never overwritten (`bbf_outbox_conflict`).
- `rejected` is permanent: validation, not_found, forbidden, id_collision or idempotency reuse.
- `blocked` means an earlier op of the same entity is unresolved, or approval is required.
- `retry` means a transient failure proven to have had no effect.
- A result item the reader profile cannot process makes the op's outcome unknown (§4.6).

### 4.3 Idempotency
- **Scope.** Op scope is **(account, device, key)**. The existing local key `kind:entity:id:rev` is unique per device only, so two devices editing the same revision produce a conflict, not a key reuse (fixture `03`).
- **Same key.** With the same canonical op, the server returns the stored result with `duplicate: true`. With a different op, it answers `idempotency_key_reused`.
- **Server processing.** The server registers the key as in progress before applying, so a late copy of the same request is a duplicate.
- **Retention.** Records are kept for `idempotency.retention_days`. Expiry of a record is not evidence about the op (§4.6).
- **Opaque keys (OD-3, owner-approved 2026-12-09).** Keys are opaque to the server. A client MAY append `:<op_id>` to the local key for a new operation that re-uses a revision number this device already used (for example a rebased replacement after `keep_local` / `merged`); the server compares keys byte for byte and assigns no meaning to their parts.

### 4.4 No last-write-wins
An automatic merge happens only when local and remote changed-field sets, measured against the same base, are disjoint and every field is in `independent_fields`. The server then returns `MergeProposal`. The client applies it as a new local revision on the server head, records it as an automatic resolution, and pushes. Coupled fields (stage, schedule, document body, plan items) are never merged, and the user resolves those in OV-04.

### 4.5 Revision evidence
- **What is kept.** For every accepted revision the server keeps content-free evidence (`sync.v1.json` `RevisionEvidence`): kind, id, rev, parent_rev, sha256, deleted, origin device, origin op_id, server_seq and created_at.
- **How long.** Evidence survives payload purge (`retention.tombstone_payload_days`) for the life of the entity. After the entity's tombstone is purged, a content-free purge marker (kind, id, final rev, sha256) remains until account deletion. Account deletion removes evidence and markers with everything else (§7).
- **Tombstone digests.** A tombstone's `sha256` is SHA-256 of JCS `null`. A delete is identified by `deleted = true` plus its op, never by a digest of content.

### 4.6 Unknown outcomes and reconciliation
Before a request leaves, the op is durably `in_flight`. A lost response, a crash while in flight, or an unprocessable result leaves it `unknown`. The client then calls `POST /sync/reconcile` with the exact query for each op: (idempotency_key, op_id, entity, entity_id, entity_rev, op, sha256). The sha256 is null exactly for a delete. `device_id` must be the authenticated session's device. The server answers each query from the idempotency record while it exists, and otherwise from §4.5 evidence:

| Evidence at `entity_rev` | Answer | Outbox |
|---|---|---|
| this device's op_id, same digest, or both tombstones; head unchanged **or advanced** | `applied`, exact ACK (`acked_rev`, `acked_sha256`) | `unknown → succeeded` |
| another op or device, or another digest | `superseded` with `server_head`; `same_effect` when the digests are equal or both are tombstones | `unknown → conflict`; the user resolves, or the client resolves automatically when `same_effect`; never resent |
| no row and `head.rev < entity_rev` (or no entity in the caller's scope) | `not_applied` (evidence `revision_history`) | `unknown → pending`, same key |
| key being processed | `in_progress` | stays `unknown`; ask again later |
| purged entity (marker) or any evidence gap | `indeterminate` with `server_head` | `unknown → conflict`; never resent |

- **No guessing from missing evidence.** Missing, expired or purged evidence is never `not_applied`, and an unknown answer value is read as `indeterminate`.
- **Out-of-scope ids.** An id outside the caller's scope is answered exactly like one that never existed, so there is no existence oracle. A later push then fails `id_collision` or `not_found`.
- **No automatic resend.** Uncertain or superseded ops are never resent automatically.
- **Fixtures.** `fixtures/sync/09` and `11` cover every row, plus device binding and tenant isolation.

### 4.7 Pull, storage change and logout
- **Pull.** `GET /sync/changes` returns heads after an opaque cursor, ordered by server sequence. A cursor older than `sync.change_log_retention_days` answers `409 snapshot_required`. The client then lists heads with `GET /workspaces/{id}/entities`, which returns a `Blueberry-Sync-Seq` watermark, and resumes from there. SSE `sync.changed` is a hint only. The sync sequence is never an event seq.
- **Phase 03 storage change (scoped).** The change includes:
  - additive transitions `blocked→pending` and `conflict→failed` (resolved by a new revision), plus a claim predicate so that a resolved conflict stops blocking later ops of its entity (today `bb_stg_outbox.c` treats every `conflict` as blocking);
  - a remote-revision cache for divergent heads;
  - the `legacy_status` migration;
  - sync metadata (link state, cursor, device id);
  - storage for the reconcile query fields of `unknown` ops, which are already present in `pending_operation`.
- **Logout.** Tokens are erased, authorised requests and streams are cancelled, and cached server-only data (conversations, memory, remote heads) is purged. Linked workspace data stays on the device, sync pauses, and the outbox is kept. Signing in as a different account never syncs a workspace linked to someone else, and relinking means explicit copy.

## 5. HTTP conventions, jobs and events
### 5.1 HTTP
- **Errors** are `application/problem+json` per `common.Problem`. The catalogue in `policy/errors.v1.json` holds the code, HTTP status, retryable flag and native `bbf_status`. A Problem never carries tokens, stacks, upstream payloads or out-of-scope facts. An unknown code is classified by `status` and `retryable`.
- **Concurrency.** Mutations of existing resources need `If-Match: "rev-N"`, or they get 428. A stale value gets `409 revision_conflict` with `Problem.current`. Creates use `If-None-Match: *`.
- **Idempotency-Key** is required on creating and effectful POST, PUT and DELETE calls. It is scoped to (account, endpoint, resource), with a device added for sync ops. A retry happens only with the same key. After an uncertain outcome the client reads state first, and it never re-POSTs blindly.
- **Pagination** uses opaque, signed, query-bound cursors. The default is 50 and the maximum is 200. Ordering is deterministic.
- **Limits** in `policy/limits.v1.json` are configurable server-side up to hard ceilings. Effective values are advertised by `/capabilities`.

### 5.2 Durable jobs
- **Execution.** Jobs are PostgreSQL records worked by leased, at-least-once workers with idempotent handlers.
- **Cancel** is a durable request: queued goes to cancelled, and running goes to cancel_requested. Committed effects are not undone. `unknown` is left only through reconciliation.
- **Version.** `Job.version` is monotonic, so a snapshot or `job.updated` is applied only when its version is newer.
- **Account-level jobs** (`scope: null`, such as account export) are on no event stream. They are observed by polling `GET /jobs/{job_id}`, honouring `Retry-After` or `jobs.poll_interval_ms`.
- **Scope levels (since 1.1.0, P-2).** `Job.scope_level` is `account`, `workspace` or `brand`, and `Job.workspace_id` names the workspace of workspace- and brand-level jobs. `scope` keeps its 1.0 meaning: the brand `Scope` for brand jobs and null otherwise, so a 1.0 reader treats a workspace-level job as polled and never sees an artificial brand. Readers without `scope_level` derive it from `scope`.
  - Account-level jobs are owned by one account, are on no stream and are polled.
  - Workspace-level jobs (such as `workspace.delete`) carry no brand. Their `job.updated` events go to `scope:<workspace_id>` and to every brand stream of the workspace, like other workspace-level events, until the workspace is deleted. Every member of the tenant may read and poll them (`GET /jobs/{job_id}`, `GET /jobs?workspace_id=` with or without `brand_id`); only a member without brand restriction, holding the permissions the job's request needed, may cancel them. A finished `workspace.delete` stays pollable after the workspace is gone.
  - Brand-level jobs are unchanged.
- **Local ids.** `bbf_jobs` ids are process-local and never sent to the server.

### 5.3 Stream identities and scope recovery
- **Streams.** `GET /agent/runs/{id}/events` serves `run:<run_id>`. `GET /events?workspace_id=` serves `scope:<workspace_id>`, which carries all events of the workspace and needs a membership with no brand restriction (otherwise 403). `GET /events?workspace_id=&brand_id=` serves `scope:<workspace_id>:<brand_id>`, which carries that brand's events plus workspace-level events.
- **Sequences.** Every stream identity has its own gap-free `seq`. The server appends an event to every stream identity it belongs to in the same transaction as the change it describes. No filter ever removes events from inside a stream identity. The sync sequence (`server_seq`, `Blueberry-Sync-Seq`) is never an event seq.
- **Frames.** Frame `id` = `seq`, `event` = `type`, and `data` = one `events.Envelope`.
- **Watermark.** A subscription without `Last-Event-ID` returns `Blueberry-Event-Seq: W`, the last seq committed to the stream when the subscription was registered. Frames that follow have seq > W.
- **Race-safe recovery** (scope streams; reference: `refmodel.RecoveringScopeClient`, fixtures `sse/recovery.json`):
  1. Subscribe without `Last-Event-ID` and read W. Buffer every frame with seq > W, up to `sse.recovery_buffer_max_events`. Nothing is applied while buffering.
  2. Snapshot. Read `GET /sync/changes` from the stored cursor until `has_more = false` (or `GET /workspaces/{id}/entities` after `snapshot_required`), and `GET /jobs` for the scope. Because events commit with their changes, the snapshot reflects every event with seq ≤ W, and possibly some later ones.
  3. Set `last = W`, then apply the buffered frames in seq order, starting at W+1 and gap-free. Applying is idempotent against the snapshot: `sync.changed` triggers a cursor pull, and `job.updated` applies only a newer `version`. Then continue live.
  4. If the buffer overflows, discard it and restart at step 1 with a new watermark. Recovery attempts are bounded by `sse.recovery_attempts_max` with exponential backoff (`sse.reconnect_*`). After that the client switches to degraded snapshot polling, and only a user action or a new session restarts streaming.
- **Run streams.** The snapshot is `GET /agent/runs/{id}`, whose `last_event_seq` is the position on `run:<id>`. The client resubscribes with `Last-Event-ID` set to that value.

### 5.4 Reconnect, replay and resets
- **Reconnect.** A reconnect sends `Last-Event-ID = last`. The server replays from last+1 when the window still holds it (`sse.replay_retention_hours` or `sse.replay_retention_events`). Otherwise, or when the client is ahead, it answers `409 snapshot_required`, and the client runs §5.3.
- **Stopping.** A gap or a malformed frame (invalid JSON, invalid envelope, `id ≠ seq`, `event ≠ type`, another stream) stops applying and starts §5.3. `stream.reset` is applied, so `last` advances, and then §5.3 runs without `Last-Event-ID`. A reset or a bad frame is therefore never redelivered, and no state re-requests an event it has advanced past. This prevents a permanent reset loop.
- **Heartbeats.** Heartbeat comments arrive every `sse.heartbeat_interval_s`. The client times out after `sse.inactivity_timeout_s`. Disconnecting is not cancelling, and events never trigger UI actions.

### 5.5 Unknown event types
- **Ignored by default.** A structurally valid envelope (reader profile) whose `type` the client does not know advances `last` and is ignored.
- **must_understand.** With `must_understand: true` it also advances `last`, but nothing is applied and the stream enters degraded snapshot polling. The client does not reconnect to receive it again. Both cases are covered by fixtures.

## 6. Agent and AI envelope (feature logic in Phase 04)
- **Ownership.** Blueberry owns history. Upstream sessions are ephemeral adapter metadata.
- **Conversations and branches.** A conversation is owner-only and bound to one brand. Edit creates a sibling branch, and regenerate creates a new assistant sibling. Neither repeats committed effects.
- **Runs.** One generating run is allowed per branch (`active_run`). The run snapshot is authoritative, and its states are listed in `state-machines`.
- **Messages and blocks.** Messages hold ordered typed blocks: `markdown`, `image_ref`, `file_ref`, `citation`, `tool_status`, `artifact_ref`, `proposal_ref`, `error` and (since 1.1.0) `local_action`. A complete block is immutable. Unknown kinds fall back to `fallback_text`, or to `unavailable` when the block is required. There is never HTML, script, executable UI or hidden reasoning.
- **Streaming.** Only markdown streams, as `message.delta` with a UTF-8 byte offset. Typed payloads publish atomically (`block.snapshot`). The final message and the terminal event commit together.
- **Tools and proposals.** Tools return typed proposals bound to `RevisionRef` targets with `digest` = SHA-256 of JCS `{scope, tool, ops, expires_at}`. A decision quotes the digest. Applying is single-use, happens in the same transaction, and is all-or-nothing per selected op. A changed target makes the proposal `stale`. External publish, delete and rule activation are never model-callable without an explicit policy.
- **Run completion and approvals (1.1.0 clarification, CP-K8).** A V1 run completes after emitting `proposal_ref` / `approval.required` or a `local_action`; a proposal decision or a local outcome is independent of the run and never resumes generation. `waiting_approval` is reserved and not entered by V1 servers.
- **Local actions (since 1.1.0).** A tool whose execution location is the desktop does not execute on the server: it records a `LocalActionRequest` bound to scope, account, the sending device (`SendMessage.context.device`), op, canonical args, input `RevisionRef`s, catalogue digest, policy version and expiry (`digest` = SHA-256 of their JCS), and emits a `local_action` block. Only the bound account and device may acknowledge (`ackLocalAction`) or report (`reportLocalActionOutcome`); others get 404. Silence never implies non-delivery: unacknowledged past `expires_at` is `delivery_uncertain`, acknowledged without outcome past grace is `effect_unknown`; neither is ever retried automatically. Terminal records are immutable. A server offers a local op to the model only when the run's `CapabilitySnapshot` reports it `ready`/`busy`. Outcome summaries never carry media, transcript text, paths or file names.
- **Revert (since 1.1.0, CP-K6).** `revertProposal` creates a pending revert proposal bound to current heads; it is decided like any proposal.
- **Memory.** Memory is brand-scoped and revisioned. `model_inferred` facts start `proposed`, and only `approved` facts are retrieved. Provenance is kept (`source`, `origin`). Delete denies retrieval immediately and then purges.
- **Artifacts** are immutable per revision. They are produced by trusted deterministic exporters and are downloadable only through short-lived intents.
- **Provider and quota envelopes.** `ProviderError` is sanitised. `Usage` reports `unknown` rather than zero. `QuotaState` exists, and `quota_exceeded` never blocks export of owned data.
- **OpenRouter development policy (BE-007)** is unchanged: synthetic-only evaluation, a free allowlist, `paid_fallback: false` (schema `const`), no provider credentials on the desktop, and no provider calls in CI.

## 7. Objects, deletion, retention and backup foundations
- **Upload.** An upload needs a `consent` bound to the exact asset SHA-256 and purpose, recorded at the user's confirmation (OV-06). Without one the answer is `consent_required`. A changed file needs new consent.
- **Transfer.** The flow is intent → single PUT to a signed URL on an advertised storage origin (15-minute lifetime, never credentials) → `complete`, which verifies size, SHA-256 and type (`verifying→ready|quarantined|rejected`). After an uncertain `complete`, the client calls `GET` before any re-upload. Resumable multipart is an additive Phase 07 extension.
- **Download.** A download intent returns a 5-minute URL plus the expected size and hash. The desktop writes to staging, verifies, publishes atomically, and never opens or executes the file automatically.
- **Retention (approved for development, owner 2026-12-09).** The numeric windows are kept only in `policy/limits.v1.json` as `retention.*`. Backend and Storage read them, `/capabilities` advertises the effective values, and the rules are in `retention_policy`:
  - Account deletion: purge after `retention.account_deletion_grace_days`. Export stays available during the grace period.
  - Account export file (since 1.1.0, P-1): kept in private storage for `retention.account_export_days` after the export job finished and downloadable only through `POST /account/export/{job_id}/download-intents` by the owning account (short-lived URL, size and SHA-256 equal to the job's `result_ref`); afterwards `410 entity_deleted` and a new export is requested. Account purge deletes it, so an already issued URL stops working.
  - Tombstoned payloads: purged after `retention.tombstone_payload_days`. Content-free revision evidence stays (§4.5).
  - Rejected or unreferenced objects: purged after `retention.unreferenced_object_days`.
  - Encrypted backups: expire after `retention.backup_days`. A backup is never restored over a newer deletion without replaying the deletion log.
  - Active conversation history and approved memory are kept until the user explicitly deletes them.
  - Every deletion (entity, conversation, message, memory fact, object, artifact or account) invalidates derived retrieval data (indexes, embeddings, caches, search rows) immediately, before the deletion is acknowledged.
  - Export of owned data is preserved and is never blocked by quota.
  - Legal and production confirmation is still required before real user data (O-15/O-16), and real multi-user deployment is separately gated.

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

## 9. Native engine interoperability (`native/bbf_interop_v1.h`, `schemas/native/operations.v1.json`)
- **Phases.** Director/3D is **Phase 05**. Media, ASR, Subtitle and Render are **Phase 06**. Isolated engine development may start earlier against these declarations and `fixtures/native`, but nothing is enabled before N-12 and the interop CR.
- **Module ABI.** Engines are optional, user-downloaded packages under module ABI 1 and the optional-package model. Capability tables:
  - `media@1` uses `bbf_media_v1`: probe, open, seek, read_audio, read_video and close.
  - `asr@1` uses `bbf_asr_v1`: the `bbf_engine_v1` layout plus `transcribe` over host PCM.
  - `subtitle@1`, `render@1` and `director@1` use `bbf_engine_v1`: describe plus run.
- **Operations.** Every operation of every capability has a request input schema and a result output schema in `operations.v1.json` `x-operations`, and the table must equal the header's `BBF_*_OPS` (CI). `EngineRequest` and `EngineResult` dispatch on (capability, operation), so an undeclared pair is invalid. Status `BBF_OK` carries the operation's output, and any other status carries null.

  | Capability | Operation | Input | Output | Files beside JSON |
  |---|---|---|---|---|
  | asr@1 | transcribe | `AsrTranscribeInput` (+ `bbf_pcm_source_v1`) | `Transcript` | — |
  | asr@1 | list_models | `AsrListModelsInput` | `AsrListModelsOutput` | — |
  | subtitle@1 | compose | `SubtitleComposeInput` (Transcript + digest) | `SubtitleDocument` | — |
  | subtitle@1 | render_preview | `SubtitleRenderPreviewInput` | `PreviewOutput` (PNG) | output |
  | subtitle@1 | import_srt | `SubtitleImportSrtInput` | `SubtitleImportSrtOutput` (timed text) | source |
  | subtitle@1 | export_srt, export_ass, export_vtt | `SubtitleExport*Input` | `SubtitleExportOutput` | output |
  | render@1 | export | `RenderRequest` | `RenderResult` | source, output |
  | director@1 | validate_scene | `DirectorValidateSceneInput` | `DirectorValidateSceneOutput` | — |
  | director@1 | render_preview | `DirectorRenderPreviewInput` | `PreviewOutput` (PNG) | output |
  | director@1 | export_shot_list | `DirectorExportShotListInput` | `DirectorShotListOutput` | — |

  Media's standalone contract is `probe → MediaInfo` plus the struct calls. Each operation has a valid and an invalid request fixture and result fixture, so Media, ASR, Subtitle, Render and Director can each be developed and tested alone.
- **ASR audio transport (architecture decision).** ASR consumes host-supplied PCM at exactly 16 kHz, mono, float32.
  - **Decoding.** The host decodes with `media@1` (`read_audio` to that format) and lends the samples through `bbf_pcm_source_v1`, a bounded pull source: `read(ctx, dst, max_frames ≤ BBF_ASR_PCM_MAX_PULL_FRAMES (30 s), &got)`.
  - **Ownership.** The source and its ctx are host-owned and valid only during `transcribe()`. `dst` is engine-owned, so no sample memory crosses the boundary by pointer.
  - **Threading.** `read` is called only on the transcribe thread, and never after it returns.
  - **End and errors.** `BBF_OK` with `got = 0` means end of stream. `BBF_CANCELLED` means the host cancelled. Any other status stops the engine, which returns that status.
  - **Cancellation.** Cancel is checked between pulls and at least every 250 ms.
  - **Isolation.** ASR never opens media and never embeds a demuxer or decoder (no FFmpeg inside ASR). The ASR manifest does not require `media@1`. The recording is never required to be resident in memory.
  - **Result.** ASR returns the canonical `Transcript`. Subtitle compose consumes that `Transcript` (with `transcript_sha256` = SHA-256 of JCS) and produces a `SubtitleDocument`.
- **Manifests.** Each manifest's `provides[].table_min_size` must equal the capability's `*_MIN_SIZE`, which `native_abi_test.c` exports on the target: x64 `media@1` 64, `asr@1` 40, the others 32. Features must come from the capability's vocabulary, and operations must be a non-empty subset of the capability's operations (empty for `media@1`). CI checks all of these. Unimplemented operations answer `BBF_E_UNSUPPORTED`.
- **Data formats.** Audio uses `bbf_audio_format`. Pixels use `bbf_pixel_format`, with premultiplied BGRA for UI. Enum values are ABI, and their names equal the schema enums (CI).
- **Ownership.** The producer owns every buffer. The consumer releases it exactly once, and may retain it to keep it longer. Buffers are read-only. Memory is freed only by the module that allocated it.
- **Paths and handles.** Paths are separate, host-validated arguments (`local_paths` in the order the operation table lists them). JSON carries handles, never paths.
- **Cancellation and output.** Cancellation takes effect within 250 ms and leaves no output under the final name. Output is written to a temp file, verified, then renamed.
- **Unsupported features** return `BBF_E_UNSUPPORTED` and are never emulated: no synthesised word timing or confidence.
- **Threading.** Create, destroy and query run on the main thread. Long calls run on host jobs. Engines never call UI or network code. Data arrives as packages through the host after explicit user action.
- **Interchange.**
  - `transcript.v1` has stable word ids, microsecond timing and nullable confidence.
  - `subtitle.v1` has ordered, non-overlapping cues whose words come from the transcript, a resolved style, and an exact template version plus SHA-256 (data only).
  - `render_request/result.v1` covers export profiles and handles. Audio is omitted only with `none_explicit`.
  - `director_scene.v1` is PR #6 with Blueberry identity (UUID scene/content, revision, script `RevisionRef`). It is Z-up, right-handed, in metres, and has no paths or scripts.
- **N-12.** Before any native engine package is enabled, host trust-gate package-manager calls go through the single pm owner, and the `bbf_ui` process singleton is documented.
- **Evidence.** CI compiles and executes the ABI fixture on Linux x64, and cross-compiles it for Windows x64 (compile-time layout asserts only; not executed on Windows).
