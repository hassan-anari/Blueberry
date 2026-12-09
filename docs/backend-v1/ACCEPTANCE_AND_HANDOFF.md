# Acceptance and handoff
Documentation-only checkpoint, 2026-12-08. No source implementation, provider key, API call, deployment, CI or production approval. Main baseline dc5f72968cca36cfa4dddab76f097c0c2eb1bc1e; frozen documents and active Phase 02 workstreams untouched. Exact remote commit and PR recorded in delivery report. Next action: owner reviews docs PR; do not merge without explicit owner approval; after G3, freeze executable contract schemas and implementation plans in a documentation/contract-only checkpoint before Phase 03; implementation begins in the assigned phase.

## Traceability and gates
- Phase 02: native Foundation only, generic HTTPS/cancel/timeouts/streaming transport seams where approved in CR-002; no provider/agent/Meta server implementation, no new mandatory dependency or change to G3. Record any SSE/auth transport gap as future request rather than unapproved expansion.
- Phase 03: backend baseline, auth, tenant/brand scope, sync/outbox, content revisions; validate restart/replay, isolation (including same-workspace cross-brand), conflict/ACK, offline, attachments foundational security. TB-009/G12 remain open until evidence.
- Phase 04: all BB-AGT-001..015 remain V1. 001/004/014 gateway/routing/budget/outage; 002/007/013 scoped chat/memory/history; 003/005/008/009 typed tools, progress, approval and undo; 006 multimodal consent; 010/012 scheduled review and grounding; 011 hostile input and secrets; 015 evaluation. Chat formatting and attachment UX clarify AGENT-01 and OV-01; no replacement of frozen IDs. TB-010/TB-011, G01/G10 live eligibility and quality remain open.
- Phase 07: Instagram server OAuth/webhook/publish/automation, actual eligibility and reconciliation (G02–05/TB-021), no blind retry or unsupported feature claim. Phase 08 actual metrics G06/TB-022. Phase 09 legal, deployment, signing, retention and hosting gates G11/G13/TB-023.

## Required independent acceptance
| Area | Evidence required |
|---|---|
| API | Generated versioned OpenAPI 3.1 and JSON schemas; contract tests shared by native client and server; compatibility and invalid input tests |
| Isolation | Cross-tenant, cross-workspace, same-workspace other-brand, other-owner chats; direct ID, search, export, SSE, background workers, object URLs, approval and memory; no existence oracle |
| Persistence | Restart/reconnect, durable run/outbox, duplicate delivery, idempotency mismatch, exact revision conflict, concurrent branch turn, cancellation before/after commit |
| SSE | UTF-8 split boundaries, replay/duplicate/gap/snapshot, partial stream, disconnect and reconnect, expired auth/permissions, final atomic commit, bounded memory |
| Attachments | Explicit consent, scope, size/type/hash, malicious parser fixtures, quota, cancellation, cleanup; no hidden upload/download or execution |
| Chat UI | Native Windows visual and interactive artifact, Markdown/select/copy/RTL/IME/UIA, long transcripts, light/dark, dock/full state, file/image preview, typed artifacts and approvals |
| Memory | Provenance, proposed vs approved, correction/delete invalidation, no stale summary or retrieval leakage |
| Agent | Typed tool validation, hostile external inputs, no model authority to change scope, digest-bound approval, stale revision, no repeated effects, undo internal only |
| Provider | Deterministic mock CI, 0-spend guard, capability mismatch, safe fallback, Persian evaluation, measured vs estimated usage, privacy and eligibility |
| Meta | Separate live permitted tests, signed webhook, desktop-off scheduler after verified upload, unknown effects reconciliation |
| Release | Secrets/custody, retention/deletion/backups, license, OS/signing, deployment security and owner approval |

## Open decisions
The consolidated [DECISION_REGISTER.md](DECISION_REGISTER.md) assigns each decision a deadline, owner and closure evidence. Its selected defaults supersede ambiguous provisional wording in this supplement; no release or implementation gate is waived.
Exact provider/model winner after synthetic tests; commercial privacy/eligibility; numerical retention/deletion/backup windows; attachment formats/size limits; auth TTL and account recovery policy; production hosting/domain/S3 provider; dependency versions and native Markdown/math renderer license/footprint; provider pricing and budgets; Meta actual grants and current API version; release license and signing authority. No paid resources or production keys authorized.
Defaults proposed in this supplement (single in-flight run per branch, initial six tool calls, typed block schemas, SSE replay, free-model shortlist/rubric, file formats, PostgreSQL search baseline) are engineering decisions to validate, not evidence of implementation. No requirement waiver. Preserve maximum five active development workstreams and checkpoint/recovery policy; do not interrupt current Phase 02 team.
