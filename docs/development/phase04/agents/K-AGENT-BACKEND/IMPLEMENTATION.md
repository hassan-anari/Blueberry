# Agent backend implementation notes (PH04-K01)

Namespace `server/blueberry_server/agent/`; composition-root changes only: router registration (`app.py`), the
`agent.run` handler import (`jobs._ensure_handlers`), Agent feature states in `/capabilities` (`routes/meta.py`),
`routes/future.py` emptied (the 22 operations moved to `PHASE04_OPERATIONS`), operator CLI command (`cli.py`).

| Module | Responsibility |
|---|---|
| `core.py` | per-transaction `lock_timeout` 5 s / `statement_timeout` 20 s / `idle_in_transaction_session_timeout` 30 s for every Agent transaction (Agent share of QA-F5/R5), scope resolution, owner-only checks |
| `store.py` | conversations, branches (path = parent chain from the head; shared prefixes, nothing copied), messages, blocks, edit/regenerate/fork, deterministic title, tombstone delete |
| `runs.py` | run state machine read from `state-machines.v1.json` (`agent_run`), gap-free `run:<id>` events under the run row lock, cancel, retry |
| `orchestrator.py` | `agent.run` job handler: claim with lease-token rotation (fencing), bounded turns/attempts/tool calls/deadline/output, streaming flushes (each a fenced transaction), atomic finish, restart recovery, dispatch bound |
| `providers/` | `base` (provider-independent model), `mock` (deterministic), `openrouter` (adapter), `config` + `providers.v1.json` (versioned routes/admission), `gateway` (ordered admitted candidates, kill switch) |
| `quota.py` | durable per-account counters, row-locked reservations, settle/release/held_unknown |
| `context.py` | context assembly with priorities and token budget, untrusted wrapping + injection scan, deterministic cached summaries |
| `memory.py` | brand memory facts, revisions, approval/correction/disable/delete (redaction), full-text retrieval |
| `tools.py` | typed registry and execution (validate → authorise → record → fenced handler → validate output) |
| `proposals.py` | digest-bound proposals, atomic single-use apply through `domain.apply_op`, stale/expired commit-then-refuse, revert ops |
| `artifacts.py`, `exporters.py` | typed artifacts with immutable revisions, deterministic Markdown/JSON/CSV exporters, private storage, download intents |
| `attachments.py` | consent/scope/owner/readiness/format checks, bounded supported-format policy |
| `capabilities.py`, `ops.py` | honest capability states; operator kill switch CLI (redacted) |

## Run lifecycle
`send/edit/regenerate/retry` → one transaction: user message (+attachments, context), run `queued`, account-level
`agent.run` job + outbox dispatch, `run.status` (seq 1). Worker claim → `running` (`run.started`), assistant output
message `streaming`. Events: `step.updated`, `block.started`, `message.delta` (UTF-8 byte offsets, ≤4096 chars each,
event data ≤ `sse.event_data_max_bytes`), `tool.started/completed`, `block.snapshot` (typed blocks, published once
valid), `approval.required`, `artifact.ready`, then in ONE transaction `block.completed`, `message.snapshot`,
`usage.updated`, terminal `run.completed|failed|cancelled` (or `run.status` with `unknown`).
Cancel: queued → cancelled immediately; running → `cancel_requested`, observed at the next flush/poll (≤250 ms) and
before each tool; committed internal effects stay and are reported. Retry/regenerate: new linked run on a new branch.

## Recovery and fencing
* Lease token rotated at every claim; every worker write checks it under the run row lock → a stale worker is inert.
* Re-dispatch of a `running` run: a tool execution left `started` with an external side effect → `unknown`
  (no external tools exist in Phase 04; internal effects commit atomically with their `succeeded` record, so a `started`
  internal record provably did nothing); visible partial output or committed internal effects → `failed` (interrupted),
  partial kept; nothing visible → provider work restarts. `MAX_DISPATCHES = 3` bounds crash loops.
* Job exhausted (PH04-K02, Phase 03 R3): when the `agent.run` job's last allowed attempt loses its lease, the jobs
  reaper finalises the job and calls `orchestrator.on_job_exhausted` in the same transaction: the run is fenced and
  closed with the recovery outcome (`unknown` for a started tool, `cancelled` on a cancel request, otherwise `failed`
  with partial output kept); it is never continued.
* Artifact bytes use attempt-unique keys inside the brand prefix and are published only by the fenced commit.

## Provider operations
Profiles: `mock` (default, CI) and `openrouter-dev` (needs `BLUEBERRY_AGENT_ALLOW_LIVE_PROVIDER=1` and a server-side
key). OpenRouter candidates are `admission: pending` → never admitted for user data; synthetic evaluation needs an
explicit `BLUEBERRY_AGENT_EVAL_ADMITTED_MODELS` entry, live `GET /models` zero pricing on every dimension, and the
request pins one exact model with `allow_fallbacks:false`, `require_parameters:true`, zero `max_price`, no plugins.
Fallback only before visible output or effects. Diagnostics: attempts table holds model, route, config version,
latency/TTFT, tokens, measured flag, cost (null = unknown), error class — never prompts, payloads or keys; log lines
carry only ids and exception class names.

## Context and memory
Priority 0 policy + current request (never dropped; oversized → `payload_too_large`), 1 brand profile + active
content (exact revision), 2 approved relevant facts (FTS rank then recency, k=12), 3 recent branch history (12), 4
extractive summary of older history (cached by exact covered ids + digest; rebuilt on mismatch), 5 attachment text
(untrusted). Every run records `context_refs` (exact revisions/digests, dropped parts, flagged sources).

## Attachments and open parser decisions
See `attachments.py` policy. Open (owner/E decisions, not made here): PDF text extraction library and limits; DOCX
(none); audio/video summaries (local ASR first, Phase 06); malware scanning service for `quarantined` (Phase 03 has
signature checks only); image re-encoding/EXIF stripping before provider egress; per-format size ceilings beyond
`objects.attachment_max_bytes`.

## Discovery and analytics boundaries
`discovery.search` returns `unavailable` with the manual/reference alternative (G01 open, no scraping, no undocumented
APIs, nothing fabricated); `discovery.add_reference` cites only URLs present in the user's own request, never fetched.
No scheduled analysis, no metrics collection, `analytics_summary`/`location_assessment` artifacts not offered (Phase 08,
vision eval). No autonomous background execution: runs exist only for an explicit user send/edit/regenerate/retry.
