# Backend and product decision register
Updated 2026-12-08. Owner confirmed the architecture/UX and delegated selection of the best remaining interface decisions. SELECTED = normative design choice, not implemented or independently accepted. PROVISIONAL = selected engineering default, validate at milestone. OPEN = explicit decision/evidence still required. Existing Phase 02 register and frozen feature inventory remain authoritative for their own scopes; references below are not changes to those documents.

## Selected
| ID | Decision | Status | Boundary |
|---|---|---|---|
| BE-001 | Windows native C99/CUI, local-first SQLite WAL, optional user-triggered packages, GitHub Releases, FA/EN and frozen visual tokens | SELECTED | Existing freeze/design; no WebView |
| BE-002 | FastAPI/Pydantic, PostgreSQL, SQLAlchemy/Alembic, Redis/Celery, private S3-compatible storage, Nginx/TLS/Compose modular monolith | SELECTED | Pin versions during implementation |
| BE-003 | Backend owns Agent, chats, memory, provider keys, Instagram OAuth/publish/automation and durable server jobs | SELECTED | No direct desktop provider coupling |
| BE-004 | HTTPS REST /api/v1 + resumable SSE, OpenAPI 3.1, typed versioned output; one WinHTTP platform stack | SELECTED | CR-002 does not prove authenticated app API; Phase 03 extension via CR |
| BE-005 | Durable provider-independent conversation/branch/run history; approved brand-scoped memory; scoped auth and role checks | SELECTED | No cross-brand retrieval; explicit approval for effects |
| BE-006 | Native Markdown/chat/attachments, typed interactive blocks and immutable generated files; existing AGENT-01/OV-01 | SELECTED | No arbitrary executable model UI; no visual acceptance yet |
| BE-007 | OpenRouter development gateway; synthetic-only free-model allowlist, no paid fallback; mock CI | SELECTED | Production vendor/model open |
| BE-008 | Pre-Phase-03 contract-only checkpoint after G3, actual backend implementation in Phase 03 | SELECTED | No scope expansion now |
| BE-009 | Instagram-only V1, verified upload/approved revision before desktop-off scheduling, unknown effects reconcile | SELECTED | Live Meta approvals open |
| BE-010 | Server-admin control plane, audited provider config, quota reservations, kill switch and durable job reconciliation | SELECTED | Minimal operations API, no new public admin UI before existing ops phase |
| BE-011 | One generating run per conversation branch; six tool calls per turn initially | PROVISIONAL | Bound by configurable quotas; benchmark |
| BE-012 | Nemotron 3.5 Super VL primary test candidate, Gemma 4 31B challenger, 26B A4B optional | PROVISIONAL | Revalidate endpoint and compare on real synthetic Persian eval |
| BE-013 | PostgreSQL structured/full-text retrieval; pgvector only if evaluation requires it | SELECTED | No separate vector database by default |
| BE-014 | cmark-gfm candidate for native Markdown AST, safe literal math fallback until reviewed native renderer | PROVISIONAL | Verify license, footprint and correctness before selecting dependency |
| BE-015 | System theme with Dark fallback; restrained native chat UX, no copying third-party assets | SELECTED | Existing design; visual signoff Phase 04 |

## Open decision register
| ID | Decision to close | Deadline / phase | Responsible | Closure evidence / guard |
|---|---|---|---|---|
| O-01 | Blueberry distribution license (PH02-DEC-007) | Before release / G11 | Owner + release/legal | Compatible source/binary license, dependency/asset/model rights |
| O-02 | Minimum supported Windows (DEC-008) | Before support/release claim; provisional target testing Phase 02 | Owner + A/B/E | Clean-machine test matrix, Windows 10 22H2/11 x64 provisional only |
| O-03 | Signing authority, Authenticode and trust-root custody (DEC-009) | Before production trust/release | Owner + A/D | Key custody, rotation/revocation, signed clean upgrade; empty production trust meanwhile |
| O-04 | Package registry layout/API (DEC-011) | Phase 02 before package integration | A/C/D + E | Single shared SQLite service/library, no duplicate database ownership, migration/recovery tests |
| O-05 | F-01 scheduling: 16 P0 rows not fully IMPLEMENT in Phase 02 | Before G3 owner closure | Owner + A/E | Explicit schedule/full acceptance per frozen ID, no waiver; PROGRESS_REGISTER.md |
| O-06 | Executable OpenAPI/JSON schemas and compatibility fixtures | After G3 before Phase 03 implementation | API contract owner + E | Versioned schemas and validated examples, no live backend required |
| O-07 | Registration, recovery, identity and collaboration rules | Phase 03 design before auth implementation | Backend + owner | Account lifecycle, tenant isolation, role matrix and abuse tests |
| O-08 | Auth access/refresh TTL, session revocation and secure storage details | Phase 03 before auth acceptance | Backend/desktop + E | Threat model, rotation/replay/logout tests |
| O-09 | Sync merge/conflict/revision and offline rules | Phase 03 before G12 | Backend/storage + E | Exact ACK, conflict UX, restart/replay, isolation |
| O-10 | Free OpenRouter model winner | Phase 04 before default enablement | Agent + owner Persian review | Dated synthetic benchmark, tool/vision/schema gates, actual price/capability evidence |
| O-11 | Commercial model/provider eligibility and privacy | Before real user data; Phase 04/G10 | Owner + backend/security | Terms/DPA/retention, authorization, measured quality/cost, no free-data assumption |
| O-12 | Final tool/token/deadline limits | Phase 04 before Agent acceptance | Agent + E | Bounded run, quota/concurrency, cancellation and eval evidence |
| O-13 | Attachment allowed formats, byte/page/pixel limits, parser dependencies | Phase 03 upload foundation / Phase 04 before attachments | Backend/UI + E | Threat model, supported formats and hostile input tests |
| O-14 | Native Markdown/math renderer and license | Phase 04 before chat renderer integration | UI + A/E | Lightweight C-compatible parser/rendering, license, Unicode, measured footprint |
| O-15 | Chat and memory retention | Before accepting real user data | Owner + backend/privacy | Visible configurable retention, legal review and deletion acceptance |
| O-16 | Deletion, backup expiry, restore and derived-index purge | Phase 03 design, before real data | Backend + owner/security | Tested purge/redaction/restore safeguards, policy windows |
| O-17 | Discovery providers and permitted coverage | Phase 04/G01 | Owner + backend | Authorized sources, Persian queries, quotas/provenance, no broad search claim |
| O-18 | Meta API version, account eligibility, scopes, App Review and webhook permissions | Phase 07 before live use/G02–05 | Owner + backend | Current official docs and actual eligible live tests |
| O-19 | Hosting, domain, S3 provider, TLS/data residency | Before live deployment/G13 | Owner + operations | Lawful hosting, isolation, backups/security, actual region and service costs |
| O-20 | Subscription, pricing, entitlements, payment and budgets | Before commercial launch/G13 | Owner + backend | Approved cost model, payment sandbox, budget enforcement, no paid purchases now |
| O-21 | Final chat visual acceptance | Phase 04 before UI acceptance | Owner + UI/E | Native screenshots and interaction review against CHAT_VISUAL_SPEC.md |
| O-22 | Exact dependency versions/lockfiles and backend operational SLOs | Phase 03 before backend build/deploy | Backend + operations | Reproducible locks, security/license review, measured resource/availability targets |
| O-23 | Desktop API transport capability extension beyond CR-002 | Phase 03 before API client | A/desktop + E | DESKTOP_API_REQUIREMENTS.md; actual WinHTTP method/header/upload/SSE tests |
| O-24 | Exact typed artifact schemas and output/file limits | Pre-Phase-03 envelope; Phase 04 feature schemas | API/Agent/UI + E | Shared validation fixtures and hostile payload acceptance |

Status must be updated with exact evidence in assigned phase. Do not equate selected architecture with completion of any frozen feature, G0–G13, live API or owner acceptance. None of the OPEN rows authorizes paid resources, new Phase 02 work, or bypass of independent review.
