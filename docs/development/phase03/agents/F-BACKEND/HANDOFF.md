# Phase 03 — F-BACKEND handoff (PH03-F01)

Branch `phase03/backend`, Draft PR → `phase03/integration`. Baseline `001b5419ecad1b202c7d56b09a9263e18f31ed44` (main, Phase 02.5 merged).

Status: **IN PROGRESS** — CP-0 plan checkpoint. Not ready for review.

## Plan (milestones)
| Milestone | Scope | Status |
|---|---|---|
| F1 | server bootstrap (FastAPI/Pydantic, PostgreSQL/SQLAlchemy/Alembic, Redis/Celery, S3 boundary), Compose, pinned deps + licences, CI with real services | pending |
| F2 | identity, sessions, refresh rotation/reuse, recovery, RLS + composite FKs, workspace/brand persistence | pending |
| F3 | revisions, sync push/changes/reconcile, RevisionEvidence, purge markers, idempotency, durable outbox, jobs | pending |
| F4 | SSE streams/watermark/replay, worker recovery, private objects, deletion/retention foundations | pending |
| F5 | route coverage matrix, fixture acceptance tests, desktop integration handoff | pending |

Frozen inputs: `contracts/v1/**` at baseline (unchanged by this branch).
