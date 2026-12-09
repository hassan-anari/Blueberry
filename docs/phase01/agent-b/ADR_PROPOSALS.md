# ADR Proposals — Phase 01B (agent B)

Status of every ADR: **PROPOSED** — requires owner approval. Date 2026-12-04.

## ADR-B01 Primary integration path: Instagram API with Instagram Login
- Context: three official setups (Instagram Login, Facebook Login, Unified Login). Primary users are solo creators/small businesses.
- Decision: use Instagram Login (`graph.instagram.com`) for V1; scopes `instagram_business_*`.
- Consequences: no Page or business portfolio needed for end users; no media deletion, hashtag search, product tags or resumable upload; mentions arrive via `comments` webhook; no insights webhooks.
- Alternatives: Facebook Login (Page friction; existing-integration positioning); Unified Login (ADR-B02).

## ADR-B02 Re-evaluate Unified Login before Phase 07 freeze
- Context: Meta recommends Unified Login for new integrations and ships new features only there; it requires a business portfolio and BISU tokens and has a temporary messaging-webhook limitation.
- Decision: keep the adapter host/token-agnostic; run a Unified Login spike after G02 resolution; switch only if end-user friction is acceptable.
- Trigger: any P0/P1 feature that becomes Unified-only, or Meta announcing an Instagram Login end date.

## ADR-B03 Graph API version pin v25.0
- Decision: pin `v25.0` (available until 2028-07-29) via `BB_IG_API_VERSION`; CI fixtures pin the same. Re-pin to v27+ once its end date is published; upgrade checklist = changelog diff + live read-only check.

## ADR-B04 Publication idempotency via container id and reconciliation; UNKNOWN is terminal for automation
- Decision: persist PUBLISHING with container id before `media_publish`; ambiguous outcomes go to RECONCILING; never auto-retry on ambiguity; unmatched → UNKNOWN requiring a human decision (UI: "We can't confirm whether this posted — check Instagram and tell us").
- Consequence: no claim of exactly-once; duplicates prevented in all tested crash/timeout paths.

## ADR-B05 Server-hosted final media with signed expiring URLs
- Decision: desktop uploads final asset via resumable upload; server stores privately and exposes HMAC-signed URLs (≤2 h) to Meta; purge after publication + 24 h. Raw originals are never uploaded.
- Consequence: scheduling works while desktop is off; storage retention must be in the privacy policy.

## ADR-B06 Webhook ingestion: verify-persist-ack, async processing, dedupe keys, dead letter
- Decision: HMAC-SHA256 verification over raw body with the Instagram app secret; persist with dedupe key before 200; process asynchronously with ≤5 attempts then DEAD; optional mTLS decided at deployment.

## ADR-B07 Messaging safety defaults
- Decision: automation never uses HUMAN_AGENT tag; ambiguous sends are UNKNOWN and never resent; follow status tri-state with `suppress` default for UNKNOWN; opt-out keywords FA/EN; per-user cap 1/24 h per rule and per-rule cap (configurable, conservative default) independent of Meta limits; kill switch per account.

## ADR-B08 Metric observation model
- Decision: append-only `MetricObservation` with explicit status; zero ≠ missing; deprecated metrics never requested; derived metrics null unless inputs available; store `api_version` and `fetched_at`; provisional for the first 48 h.

## ADR-B09 Spike stack (non-binding)
- Decision: prototype in Python 3.12 with stdlib HTTP, `cryptography` (Fernet) and optional FastAPI receiver; SQLite stands in for PostgreSQL. Production stack remains as proposed in Phase 00 ARCHITECTURE.md and is decided in Phase 02.
