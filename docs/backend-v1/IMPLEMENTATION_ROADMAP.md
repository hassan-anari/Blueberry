# Backend/Agent delivery roadmap
Owner direction 2026-12-08. Clarifies chronology; no change to frozen feature IDs, G3, or active Phase 02 tasks.

| Checkpoint | Deliverables | Exit gate |
|---|---|---|
| Phase 02 | Native Foundation, shared Core/Storage/UI/Packages, existing CR-002 scope | Independent G3 + explicit owner approval; outstanding P0 scheduling documented, no waiver |
| Contract freeze (after G3, before Phase 03) | Documentation/schema-only: versioned OpenAPI 3.1, Pydantic/JSON Schema definitions or equivalent contract fixtures, typed block envelopes, error/cursor/idempotency/SSE examples, auth/scope/sync decisions, API transport CR plan, mapping to frozen IDs; no production services | Validate schemas/examples and compatibility, owner/API/E review; no server deployment/provider calls |
| Phase 03 | Backend skeleton, migrations, identity, roles, workspace/brand/content revisions, durable job/outbox, private object upload foundation, desktop API transport and sync client | Actual integration/restart/isolation/ACK/conflict/transport tests; G12 remains open until satisfied |
| Phase 04 | Agent orchestrator, sessions/history/memory, OpenRouter adapter/mock, provider operations, native chat and attachments, typed artifacts, Discovery | Independent BB-AGT-001..015, visual owner review, live synthetic eval and separate eligibility gates G01/G10 |
| Phase 05/06 | Director and media/ASR/subtitles via selected native engines and shared package manager; consume stable backend contracts where applicable | Existing frozen acceptance gates, local-first |
| Phase 07 | Instagram OAuth, webhook, durable publication/scheduler, automation, eligibility/UNKNOWN reconciliation | Actual permitted live G02–05; no unsupported action |
| Phase 08 | Insights, grounded recommendations, scheduled analysis | G06 exact revision/provenance |
| Phase 09 | Hosting/release/security/commercial decisions, signed distribution, backup/deletion/ops acceptance | G11/G13 and explicit owner release approval |

No additional development workstream while Phase 02 active. Preserve maximum five active, independent QA and normal checkpoint policy. Each phase opens only assigned scope, no blanket spike merge. DECISION_REGISTER.md gives deadline and evidence for each open decision. Existing plan may schedule independent work only with owner approval and validated dependencies. Documentation PR merge is separate from Phase 02 code merge; do not merge without explicit owner instruction.
