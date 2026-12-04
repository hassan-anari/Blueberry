# Blueberry — Proposed Architecture
Revision 0.1.0 | 2026-12-04 | DRAFT — to be validated in Phase 01

## 1. Architectural decisions
C99+CUI for desktop application shell and core. Use maintained specialized libraries via C ABI rather than rewrite codecs or ML. C++ internals of whisper.cpp isolated behind C-compatible boundary; CUI pinned release/commit. Native UI is not a guarantee of render speed; decode, inference and encode have separate budgets. Prefer modular monolith backend and durable worker jobs over early microservices. Proposed stack: CMake, SQLite, libcurl, yyjson, FFmpeg/libav, OpenGL/texture integration, whisper.cpp, FreeType/HarfBuzz/FriBidi, libass for supported subtitle subset, custom overlay compositor for animated styles, RNNoise subject to evaluation. GPU acceleration probe NVENC/QSV/AMF and CPU fallback. Windows DPAPI/Credential Manager for client refresh credentials. Server proposal Python/FastAPI, PostgreSQL, SQLAlchemy/Alembic, Redis/Celery or equivalent durable queue with DB outbox, S3-compatible object store, Nginx/TLS, Docker Compose, structured logs/metrics/traces. Web proposal Next.js; defer framework choice to ADR. All licenses and actual support verified before selection.

```
Windows desktop (C99 + CUI)
  UI / workflows / localization / agent panel
  application services / project commands / SQLite + outbox
  local asset catalog / timeline / decoder / preview / ASR / compositor / encoder
       | authenticated API + sync + resumable upload (final assets only)
Backend modular monolith
  identity / tenant / permissions / brand / metadata / entitlement
  agent orchestrator / provider adapters / policy and approval gateway
  discovery adapter / scheduling / Instagram adapter / webhooks / inbox
  automation engine / insights snapshots / reports / audit
       | PostgreSQL + durable workers + object storage + cache
       | approved AI/data providers and official Instagram API
Website (account, subscription, support, download, public forms if approved)
```

## 2. Module boundaries
Desktop UI invokes domain commands; no database mutation from widgets. Media workers do not block UI frame loop; cancellable jobs, bounded queues and validated input. UI models are snapshots. Backend enforces tenant and role on every query/command, not merely UI. Shared contract versioned OpenAPI/JSON schemas; agent uses same application services as UI via restricted tool registry. Integrations implement capability registry (read, publish, message, insights), not platform assumptions in domain model. Future platform routes disabled server and client. Test fixtures never treated as live data. Full editor disabled; common media timebase, asset manifest, overlay track schema and renderer designed to support V2 without adding editor behavior now.

## 3. Conceptual domain data
- User, DeviceSession, Workspace, Membership, Role, Entitlement, UsageEvent.
- BrandProfile, BrandFact (source, revision, approved state), Persona, ContentPillar, Objective, Resource, Location, LocationMedia, Availability.
- ReferenceSource, DiscoveryResult, MetricObservation (provenance/time/availability/license), Inspiration, ContentPlan, PlanRevision, ContentItem, BriefRevision, ScriptRevision, Scene, Shot, FilmingTask, Take.
- Asset (hash, local locator, metadata), AssetRevision, MediaProject, OverlayTrack, TranscriptRevision, WordTiming, SubtitleCue, StylePreset, TemplateVersion, RenderJob, ExportManifest, UploadSession.
- SocialAccount, OAuthGrant, Capability, Publication, PublicationRevision, ScheduleOccurrence, PublishAttempt, RemotePost, WebhookEvent, Conversation, Message, Comment, Tag, RuleVersion, AutomationRun, Form, FormResponse, Lead.
- InsightSnapshot, MetricDefinition, Experiment, Recommendation, AgentConversation, AgentRun, ToolInvocation, Approval, AuditEvent, SyncOperation.

UUID stable IDs, tenant key, revision, timestamps and soft deletion where appropriate. Separate local file path from portable asset ID; local paths and raw assets not synchronized by default. Server is authority for accounts, approvals, schedules, webhook, usage and remote results; local is authority for file presence/processing and unsynced local edits. Project metadata sync uses revision/ETag, idempotency key and explicit conflict resolution. No blanket last-write-wins on script, timeline or approved schedule. Store UTC instant plus IANA timezone; display localized calendars; use rational media timebase not floating seconds as authoritative positions. Distinguish data not collected from zero.

## 4. Execution semantics
Publication approval binds account + exact final asset hash + caption/metadata revision + schedule parameters. Queue only after durable confirmed upload and grant. Atomic DB state transition + transactional outbox; worker lease, retries with backoff, dedupe by occurrence ID; external provider response may be ambiguous. Reconcile provider remote state before retrying; uncertain state is UNKNOWN/needs review, not claim exactly-once delivery. Webhook verify signature, persist event, dedupe provider ID or documented fallback; process asynchronously with bounded retries/dead letter. Automation eligibility and rate limits evaluated at execution, rule version immutable per run, kill switch and opt-out honored. Never replay a sensitive action without policy checks. A scheduled post needs final asset available online even with PC off. Retention and deletion policies must cover temporary object storage and backups.

## 5. AI orchestration
Input → select workspace/project → retrieve approved facts and allowed source data → plan/model → schema validation → capability/permission and approval → execute application command → audit + result. No LLM direct DB write or raw secret visibility. Separate provider adapters for text, vision, transcription fallback, embeddings if justified; do not require vector database at launch. Persist run metadata, evidence and user-visible outcomes; no raw private chain-of-thought requirement. Quotas, timeouts, cost limit, cancel and retry; no automatic duplicate bill. Sources cannot instruct agent to override policy. Evaluation datasets versioned and consented. Tool examples: search references, propose plan, draft script, analyze location, edit subtitle proposal, create draft publication, propose rule, summarize metrics, propose revision. Local media tool calls routed to desktop when available, never implicitly upload raw files.

## 6. Local media pipeline
Probe → decode/seek → extract audio → ASR/align → user-approved transcript/style → preview compositor → encode/mux → verify by decode + manifest → local save → optional resumable final upload. Immutable originals; temp outputs cleaned on cancel; atomic completed file move. Audio processing optional and reversible; preview and render same logical animation function at rational time. HarfBuzz/FriBidi/FreeType shape/layout mixed Persian; libass handles supported static ASS features, custom compositor dynamic animations. Avoid two incompatible layout implementations. Hardware acceleration capability probed; GPU failure fallback may require explicit restart/re-render. 4K only on validated profile. Separate model downloads from app, checksum and signed packages; no bundled proprietary fonts/assets unless licensed.

## 7. Security and operations
TLS, least-privilege roles, encrypted secrets, token rotation, webhook signature and replay defense, input size limits, safe media parsing/sandbox where practical, SBOM/license inventory, dependency pinning, signed update packages. Avoid secrets in crash dumps. Storage encryption/access policies, scoped short-lived signed asset links, backup restore exercises, audit retention, deletion and consent. Observability: queue latency, failures, duplicate suppressions, stale insights, AI usage, upload/resume, error traces. Local offline diagnostics and server health separated. No private provider credentials in repository or CI logs.

## 8. Suggested repository
```
/docs/                 # approved versioned specs, ADRs, evidence
/apps/desktop/         # C99 core, CUI adapters, UI, local services
/libs/media/           # C-compatible boundaries for media/ASR/compositor
/apps/api/             # backend domain modules and HTTP API
/apps/worker/          # scheduled jobs, webhook/automation processing
/apps/web/             # site/account/public pages
/contracts/            # schemas and generated clients where appropriate
/tests/                # fixtures, integration, security and E2E
/infra/                # Docker, migrations, deployment config
/.github/workflows/    # cloud CI, signed/reproducible release pipeline
```
This is a proposed monorepo, not a created repository. Phase 01 ADRs decide storage/sync conflicts, library licenses, precise process boundaries, queue, OS support, AI providers and API grants. No production architecture deployed.
