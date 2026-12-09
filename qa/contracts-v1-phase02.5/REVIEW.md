# Phase 02.5 — final independent contract review (QA, E)

| Item | Value |
|---|---|
| PR | #22 (Draft, not merged, not marked ready) |
| Candidate | `917f55dc1a85cbbff82f57aeb2e32daa838bd078` |
| Accepted main | `6eaf7681153a06555e82420142e739307f532372` (PR base, mergeable_state clean) |
| Candidate CI | `contracts-v1` run 48215049821 (pull_request) success; run 48215040881 (push) success |
| Local reproduction | 2206 assertions, 0 failed, 10 checks; gcc 14.2 Linux x64 run; mingw-w64 14 Windows x64 cross-compile |
| Scope | Specification validation only. No production endpoint, client, engine or provider exists or was called. |

## Verdict: **NO-GO**

The contract set is internally validated by its own CI, but four defects give independent workstreams incompatible
assumptions (C1–C4). Each correction is additive inside v1 and owned by F (`contracts/**`); none reopens Phase 02 or
changes architecture. Re-review is a single delta check of C1–C6 plus `contracts-v1` CI on the corrected SHA.

Evidence: `qa/contracts-v1-phase02.5/adversarial.py` (6 probes against the candidate's own schemas and reference
model), workflow `qa-contracts-v1-review`.

## Findings and required corrections

### C1 — Forward-compatible readers vs closed schemas (Q1) — blocking
Every object schema is closed (`additionalProperties: false`, 172 occurrences) and enums are closed, while SPEC §1
says readers ignore unknown keys and map unknown enum values to fallbacks. Probe: Entity, PushResponse, Message,
Envelope and Capabilities examples plus one added field are all rejected. The SSE fixture `unknown-event-type.sse`
expects `malformed`, so a 1.0 client meeting a 1.1 event type stops, snapshots, resubscribes at ≤ that seq and hits
the same frame again (livelock). Backend (strict) and Desktop (validating reader) teams will diverge.

Required:
1. SPEC §1: the published schemas are **writer schemas** (what a sender emits and what a server accepts at its
   advertised version). Readers MUST NOT validate inbound payloads with them; they validate with the reader profile.
2. Add a reader profile (generated in `validate.py`: drop `additionalProperties:false`, open enums that SPEC gives a
   fallback) and a CI check that every valid example plus an unknown key and an unknown enum value passes it.
3. SSE: a structurally valid envelope with an unknown `type` advances `last_seq` and is ignored; change
   `unknown-event-type.sse` to `ok` with `applied:[1]`; `malformed` stays for invalid envelope/JSON/id/stream.
4. Clients send only fields within the server's advertised schema version (`/capabilities`).

### C2 — Expired idempotency record with an advanced head (Q2) — blocking
`refmodel.reconcile` never returns `expired`: a purged record is answered `not_applied`, SPEC then makes the op
pending, and the re-push returns `conflict/stale_base` against the device's **own** accepted revision. Reproduced with
head advanced (rev 3 by another device) and with head equal (rev 2); in both, server rev 2 sha256 equals the op's.
The server cannot tell "expired" from "never seen" with a key alone, and SPEC's "compare the head" is not decidable
once the head has moved past the op.

Required (deterministic, uses existing immutable revision history):
1. `ReconcileRequest` carries, per key, `entity`, `entity_id`, `entity_rev`, `sha256` (additive). When no record
   exists the server answers from revision history: revision `entity_rev` exists with equal sha256 → `applied`;
   exists with different sha256 → new state `superseded` (client records a conflict with the server head, never
   resends); absent and head.rev < entity_rev → `not_applied`. `expired` is then only informational.
2. SPEC §4/§7: revision rows keep `rev` and `sha256` after payload purge (tombstone retention 30 days), so the answer
   stays decidable for the lifetime of the entity.
3. Add sync fixture `11-reconcile-expired-head-advanced` (both cases above) to the reference model.

### C3 — Scope-stream snapshot recovery (Q3) — blocking
SPEC §5 recovery ("GET job or run, resubscribe with its `last_event_seq`") only works for run streams. For
`GET /events` there is no resource carrying the scope stream's seq (`last_event_seq` exists only on `Run` and `Job`,
and a Job's value is not the scope stream's position). The only declared watermark is `Blueberry-Sync-Seq`, which is a
sync sequence. Also, `/events` accepts `brand_id` while the stream id is `scope:<workspace_id>` with one gap-free
seq: a brand-filtered subscriber sees gaps (probe result `gap`) and resyncs forever. Jobs with `scope: null`
(account export) have no stream at all.

Required:
1. Scope recovery: connect `/events` without `Last-Event-ID`, read the first frame's seq (or a new
   `Blueberry-Event-Seq` response header), then snapshot (`/sync/changes` from the stored cursor, `GET /jobs`), then
   apply frames > that seq. State it in SPEC §5 and add an SSE fixture.
2. Stream identity includes the filter: `scope:<workspace_id>` without brand filter, `scope:<workspace_id>:<brand_id>`
   with it, each with its own gap-free seq (update the `stream` pattern), or remove `brand_id` from `/events` in v1.
3. State that `scope: null` jobs are observed by polling `GET /jobs/{id}`.

### C4 — Native interchange not sufficient for independent engines (Q4) — blocking for engine workstreams
Only `render.export` has an input schema and request fixture. `asr.transcribe`, `asr.list_models`, the six
`subtitle.*` operations and three `director.*` operations have no input/output schema (`EngineRequest.input` is
`{"type":"object"}`), so ASR, Subtitle and Director teams must invent request shapes. All manifest fixtures declare
`table_min_size: 40`, but the header gives x64 minimums of 64 (`media@1`) and 32 (`bbf_engine_v1`); nothing
cross-checks them.

Required:
1. Add `$defs` per operation (request input and result `output`) and an operation→schema table that `validate.py`
   enforces; one valid and one invalid request fixture per operation. Transcribe input names the audio source
   (asset handle via `media@1` from `host.require`, or host-supplied PCM — choose one), language, model package id;
   output is `Transcript`. Subtitle compose consumes `Transcript` and emits `SubtitleDocument`.
2. `native_abi_test.c` prints `BBF_MEDIA_V1_MIN_SIZE`/`BBF_ENGINE_V1_MIN_SIZE`; manifests use those values and the
   validator compares them.

### C5 — CI trigger coverage (Q5)
`push` runs only on `docs/backend-agent-contract-v1` and `contracts/**`; `pull_request` only targets `main` and is
path-filtered. PRs into integration branches never run it, and consumer changes (`server/**`, `src/net/**`,
`engines/**`) never run it. A path-filtered required check also stays pending on PRs outside the paths.

Required: `pull_request` without a branch filter (or `main`, `integration/**`, `phase-*/**`); add consumer paths, or
drop the path filter and gate cheaply inside the job; add `integration/**` to `push`.

### C6 — Text corrections
1. SPEC.md table: "50 operations" → "50 paths, 59 HTTP operations" (verified).
2. SPEC §7 and DECISION_REGISTER O-15/O-16: retention defaults are **approved for development** (14 / 30 / 7 / 35
   days); active conversation history and approved memory remain until explicit deletion; **every** deletion
   (entity, conversation, memory, object, account) invalidates derived retrieval data immediately; export of owned
   data preserved; real multi-user deployment separately gated. Add the windows as `retention.*` keys in
   `policy/limits.v1.json` so Backend and Storage read one source.
3. HANDOFF phase/owner/Windows-evidence corrections: applied on this branch (QA-owned docs commit, for F to adopt).

## Verified consistent (no action)
Exact ACK (`acked_rev`/`acked_sha256`) and local CHECK alignment; conflict/merge tables (coupled fields never merged);
tombstone no-resurrection; isolation order and 404 non-oracle (28 matrix cases); RFC 8785 hashing for the bounded
integer/string domain used by entity data; token, origin isolation and consent-bound upload/short-lived download
intents; buffer ownership/threading/cancellation text in `bbf_interop_v1.h`; Phase 02 native contract unchanged at
1.3.0.
