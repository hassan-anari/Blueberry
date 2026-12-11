# L-AGENT-UI — implementation

## Architecture
```
src/ui/agent/            portable C99, no UI toolkit, builds in every configuration (stubs included)
  bb_agent.h             model + client API (the only interface the views use)
  bb_agent_model.c       contract JSON -> bounded structs: Conversation, Message, the 8 Block kinds (+ unknown),
                         Run, Proposal, Capabilities, Problem; block dispositions (native / fallback / unavailable)
  bb_agent_jcs.c         RFC 8785 JCS (UTF-16 key order, ES number form), proposal digest, UTF-8 checks
  bb_agent.c             client session: requests, run stream procedure, drafts, branches, proposals,
                         downloads (intent -> transfer -> verify -> atomic publish), uploads with consent
src/ui/bb_shell_agent.c  AGENT-01, OV-01 dock body, OV-04 / OV-06 / OV-07 / OV-09, link + save dialogs (CUI)
src/ui/bb_shell_agent_strings.h   EN/FA strings of this workstream (IR-L-06)
tests/ui/agent/          labelled fixture backend, portable + native tests, owner-review preview (never in product)
```
Requests are `bbf_api_request` values through a `bb_agent_transport { submit, cancel, poll }` — exactly the
`bbf_api` client shape (PH03-CR-001). The product binding is `bbf_api` itself (IR-L-01); this branch never calls it and
never opens a socket. Without a bound transport the model is `BB_AGA_NOT_CONNECTED` and every surface says so.
The fixture backend (tests/ui/agent/bb_agent_fixture.c) implements the same HTTP/SSE contract in-process with
synthetic MockProvider-shaped data and is labelled on screen ("Test fixture").

## Run stream procedure (SPEC §5.3 run streams, §5.4; K INTEGRATION.md; QA-K-O3)
1. `GET /agent/runs/{id}` — authoritative state, `last_event_seq` S.
2. `GET /conversations/{c}/messages?branch_id=` — content committed with its events (>= S).
3. `GET /agent/runs/{id}/events` with `Last-Event-ID: S`, `sse_stream = run:<id>` (the transport's frame tracker
   `bbf_api_sse_frame` drops duplicates and stops on gap / malformed / must_understand).
4. Apply: `message.delta` only when `byte_offset == local UTF-8 length` of the block; a delta wholly contained in the
   snapshot with identical bytes on a code-point boundary is skipped (overlap: the snapshot is ahead of the replay);
   anything else (beyond the end, inside a character, invalid UTF-8, unknown block) -> snapshot. `block.completed`
   must equal `SHA-256(JCS({"text","direction"}))` of the local block, else -> snapshot. `block.snapshot` never goes
   back in revision. `message.snapshot` replaces the message. Progress-only events never trigger actions.
5. `stream.reset` (connection-local seq, QA-K-O3), gap, malformed, `409 snapshot_required` -> back to 1 with the run
   snapshot's position — never the cursor the reset advanced; bounded exponential backoff (0, 1, 2, 4, 8 s); after 5
   -> DEGRADED: snapshot polling every 15 s, no automatic resubscription, user Reconnect restarts the procedure.
   A clean close before the terminal event -> replay with `Last-Event-ID = last applied seq`.
6. Terminal (`run.completed/failed/cancelled`, `run.status` unknown) -> TERMINAL; the final message is re-read.
* Disconnect is not cancel (closing the page or the dock leaves the run running server-side).
* `unknown`: no Retry button, `bb_agent_retry()` refuses, and nothing in the model resends; a send whose transport
  outcome is unknown re-reads state and is never re-posted (`run_unknown_send`).
* Cancel: durable `POST …/cancel`; the UI shows "Stopping…" (`cancel_requested`) until the terminal state; partial
  output stays and is labelled.

## Conversations, drafts, scope
* The scope is the shell's open workspace + brand (`bb_services_ws()`); any change drops the list, the selection, every
  stream and pending answer (generation counter: late answers of another scope are discarded) and all attachment
  consent. Lists keep only rows whose `scope` equals the active one (defence in depth over the server filter).
* Drafts are kept per (workspace, brand, conversation); the new-chat draft moves to the conversation it creates; a
  failed send restores its text as the draft; drafts never appear in another scope.
* Rename / archive / delete use `If-Match: "rev-N"`; a 409/412/428 re-reads the list. Delete goes through OV-09.
* Edit and regenerate create new branches (history kept); retry (failed/cancelled only) creates a linked attempt.
  The version label counts branches known on this device (IR-L-04).

## Typed blocks
markdown (CUI native renderer: HTML shown as text, images as links never fetched, task boxes read-only, links only
through the confirmation dialog and only `https://`), tool_status (localized name, genuine status), citation
(provenance, retrieval time, https URL only), artifact_ref (kind, summary, revision; module link disabled with reason),
proposal_ref (status, digest; Review opens OV-04), file_ref (name, MIME, size, SHA-256; Save a verified copy),
image_ref (alt, size; no automatic fetch), error (Problem code, retryable). Unknown optional kind -> its
fallback text with a note; unknown or invalid **required** block -> an "unavailable" alert, never dropped.

## Approvals (OV-04)
`GET /agent/proposals/{id}`; the client recomputes `SHA-256(JCS({scope, tool, ops, expires_at}))` from the proposal as
received and compares it with `digest` and with the block's `proposal_ref.digest`; Approve is disabled unless both
match and the state is `pending`. The decision quotes that exact digest. 409 / 410 re-read the proposal and show
stale / expired with the decision Problem. Approval resumes nothing (the run stays as it was). No undo / history.

## Downloads and attachments
* `POST /artifacts/{id}/download-intents` -> the intent must name the size and SHA-256 the block showed -> `bbf_api`
  DOWNLOAD (signed URL, no credentials, hash-verified `.part`) -> independent re-hash of the staged file -> atomic
  rename to the chosen destination (Windows: native Save dialog). Mismatch: staged file removed, destination
  untouched, "Not saved" shown. Never opened or executed.
* Attachments: probe (stat + SHA-256 + MIME) -> OV-06 lists every file, what leaves the device and what stays (PDF,
  audio, video are reference-only in Phase 04 and never uploaded) -> consent bound to each file's SHA-256 (a changed
  file needs new consent) -> `POST /objects/upload-intents` with the `UploadConsent` (asset_sha256 = consented hash)
  -> `bbf_api` UPLOAD (bytes must hash to the consented value) -> complete -> ready -> the message names the ids.

## Capability and provider states (OV-07)
From `/agent/capabilities` (`enabled / disabled / not_implemented / blocked`) and Problems: capability_unavailable,
blocked/forbidden, quota_exceeded, rate_limited, unknown outcome, offline, active_run, revision_conflict,
provider_error. `retry_after_s` (or the Retry-After header) disables send / regenerate / retry until it passes and the
notice counts it down. No provider names, model pickers, routing modes or paid fallback are shown.

## Integration with the shell
`AGENT-01` is AVAILABLE in the router and renders full height (own scroll areas, anchored composer). The AGENT-01 header
gets "New chat"; the Overview header actions are unchanged. The dock body is the Agent (shared model, Ctrl+J, Expand).
Agent dialogs render after the shell overlays. `bb_shell_selftest_override()` lets the preview reuse the Win32
selftest (screenshots + UIA walks) with fixture states; blueberry.exe uses its built-in list (now incl. AGENT-01).
