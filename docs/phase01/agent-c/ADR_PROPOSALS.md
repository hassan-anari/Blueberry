# ADR Proposals — Agent C (Phase 01C)
2026-12-04 | Status of all ADRs: **PROPOSED** (owner decision required). Numbering is provisional and prefixed `C-` to avoid collisions with Agents A/B.

## ADR-C01 Modular-monolith backend
- **Context**: ≤10k active users modelled; workload is CRUD + scheduled jobs + AI calls; small team.
- **Decision**: One FastAPI deployable with internal modules (identity, tenant, brand/memory, agent, discovery, planning-proposals, scheduling, instagram, insights, audit) and one worker process type using the same codebase.
- **Consequences**: Simple deploy/rollback; module boundaries enforced by package structure and contract tests; revisit only with measured scaling evidence.
- **Evidence**: CLOUD_COST_MODEL §4 sizing; prototype module map.

## ADR-C02 PostgreSQL as system of record, RLS for tenancy, Postgres-backed job queue
- **Decision**: PostgreSQL with `tenant_id`, `workspace_id` on every tenant table and row-level security; transactional outbox and `SKIP LOCKED` job table for workers. **No Redis at launch.**
- **Consequences**: One stateful dependency; idempotency and exactly-once *state transitions* (not exactly-once external delivery) achievable in one transaction. Add Redis only on measured need.
- **Evidence**: isolation tests (`test_cross_tenant_*`, `test_context_never_contains_other_tenant_data`).

## ADR-C03 Provider-independent AI gateway with capability routing and pre-call budget
- **Decision**: Domain code depends on `ModelRequest/ModelResponse/ProviderError`; adapters per vendor; OpenAI-compatible adapter as the default portability layer (also self-hosted vLLM/llama.cpp); router selects by required capabilities, falls back only on transient errors; per-workspace budget checked against worst-case cost before sending.
- **Consequences**: Provider switch without domain changes; vendor-specific features (prompt caching, batch) used behind adapter options only.
- **Evidence**: `providers/`, tests `test_provider_timeout_falls_back`, `test_vision_task_never_routed_to_non_vision_model`, `test_budget_exhaustion_degrades`.

## ADR-C04 Validation and policy outside the model
- **Decision**: Every tool has Pydantic input/output models (extra=forbid) plus deterministic business validators (pillars, prohibited claims, approved CTAs, Persian orthography, duration, source provenance, location over-claim). Invalid output ⇒ no mutation, audited.
- **Consequences**: Model quality affects usefulness, not integrity. Validators must be versioned with prompts.

## ADR-C05 Sensitive actions are user-invoked, digest-bound and single-use
- **Decision**: Tools that change approved/scheduled content, send externally or delete are `model_callable=False`; they run only from explicit UI action with an approval bound to sha256(tool, canonical args), decided by editor/owner, consumed once. Removal = soft unschedule.
- **Consequences**: A manipulated model cannot trigger sensitive effects; replay/tamper fail closed.
- **Evidence**: `test_calendar_proposal_then_approval_then_apply`, `test_injected_tool_call_still_needs_approval`.

## ADR-C06 Memory = approved facts with provenance
- **Decision**: Brand memory items carry source, source_ref, status and revision. Only approved facts are used for grounding; agent inferences require approval; deletion redacts history.
- **Evidence**: `test_memory_provenance_and_review`.

## ADR-C07 Untrusted content handling
- **Decision**: External text (web, competitor posts, comments, transcripts, provider API data) is wrapped as data, scanned (FA/EN patterns), withheld when flagged, lowest priority in context budget, and never placed in the instruction block. Outputs may cite only supplied source refs.
- **Consequences**: Scanner is a signal; real protection is ADR-C05 + no secrets in context.

## ADR-C08 Discovery = transparent, basis-labelled, no pooling
- **Decision**: Every discovery item records legal basis, provider, collected_at and unavailable fields. V1 ships manual references + citations; Meta Business Discovery watchlist and per-user hashtag budget only if G01 conditions are met; no scraping vendors; no cross-client pooling. Outlier score formula published.
- **Evidence**: DISCOVERY_PROVIDER_MATRIX; `discovery.py` tests.

## ADR-C09 Adaptive strategy is observational and approval-gated
- **Decision**: Compare same media type and objective at a day-7 snapshot, organic only, ≥4 posts per group, ≥25% practical difference; median/MAD; confidence capped at "medium"; language "associated with", never causal; output is experiment proposals requiring approval; missing metrics are null.
- **Evidence**: `analytics.py`, `test_recommendation_finds_embedded_effect_with_caveats`, `test_exclusions_are_explicit`.

## ADR-C10 Data residency and deployment topology depend on the entity decision
- **Options**: (A) Non-sanctioned entity, international hosting (e.g. Hetzner EU), Western AI provider with ZDR, users outside sanctioned territory. (B) Iran-hosted stack (ArvanCloud/Liara), Iranian gateways, **no Western AI/Meta API eligibility**; AI features degraded. (C) Split topology (domestic core + foreign AI worker) — **not recommended** without counsel: it would route Iran-located users' requests to providers whose terms bar them.
- **Decision requested**: owner selects A or B after counsel (O1/O2). No ADR can make (C) compliant by architecture alone.

## ADR-C11 Self-hosted auth and secrets
- **Decision**: Own auth (Argon2id, short-lived JWT, rotating refresh tokens, device sessions); envelope-encrypted secrets; no SaaS auth dependency in the critical path.
- **Rationale**: Sanctions exposure of US SaaS and shutdown resilience; also keeps option B viable.

## ADR-C12 Cloud data minimization
- **Decision**: Only text artefacts, consented location images, final approved exports and metadata leave the device; raw footage never by default. Exports in object storage are lifecycle-deleted after publish + grace.
