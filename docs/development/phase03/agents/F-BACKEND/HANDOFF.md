# Phase 03 — F-BACKEND handoff (PH03-F01)

Branch `phase03/backend`, Draft PR #32 → `phase03/integration` (https://github.com/hassan-anari/Blueberry/pull/32).
Baseline `001b5419ecad1b202c7d56b09a9263e18f31ed44`. `contracts/v1/**` unchanged (asserted in CI). Not merged, not ready for review.

Status: **CHECKPOINT (capacity stop)** — F1–F4 implemented and tested locally; F5 partial. Last code commit before
this handoff: `fede6b8cc346f6b64640e2f120daea63564eb05d` (the handoff commit itself follows it).

## Milestones
| Milestone | Status | Evidence |
|---|---|---|
| F1 bootstrap, DB, CI | DONE | `server/` package, Alembic 0001–0004, hash-pinned `server/requirements.lock`, `server/docker-compose.yml` (Postgres 17, Redis 7.4, SeaweedFS 4.57 S3 over TLS, api, Celery worker + beat), `.github/workflows/server-ci.yml`. server-ci **success** on `727ef8f`: https://github.com/hassan-anari/Blueberry/actions/runs/48231156790 (test + compose jobs) |
| F2 identity, sessions, authz, workspace/brand | DONE | invite-only register (idempotent), verify, login + device binding (1 live session/device), 15-min opaque access, rotating refresh + reuse/device-mismatch revocation, logout, remote revoke, recovery, password change, throttling, `/me`, members, link (id_collision); RLS (FORCE, non-bypass app role) + composite FKs + immutable-scope triggers. Tests: `test_f2_identity.py` (16), `test_f2_isolation.py` (11) |
| F3 revisions, sync, reconcile, outbox | DONE | push (exact ACK, per-op + batch idempotency, conflicts, MergeProposal, blocked, dependency_missing), changes (signed cursors, bounded, snapshot_required), listEntities + `Blueberry-Sync-Seq`, entity REST (If-Match/428/409/410/304), RevisionEvidence, purge markers, revision-aware reconcile, durable outbox, derived-index invalidation. Tests: `test_contract_sync_fixtures.py` (**all 11 contract sync fixtures over HTTP**), `test_f3_domain.py` (10) |
| F4 SSE, workers, objects, deletion | MOSTLY DONE | SSE scope streams (gap-free per identity, watermark, replay/expiry 409, auth recheck), jobs with leases (`bb_claim_job`), cancel, Celery app + relay, consent-bound uploads to real S3 (signed checksum PUT, finalize verify, quarantine, expiry, cleanup, downloads), account export/deletion/purge, workspace deletion, retention sweep. Tests: `test_f4_events.py` (6), `test_f4_objects.py` (7) |
| F5 coverage, acceptance, handoff | PARTIAL | route matrix `ROUTE_COVERAGE.md` (59 ops: 37 implemented, 22 future → 503, 0 gaps; `scripts/coverage_matrix.py --check` in CI) |

Local result at `fede6b8`: 67 tests passed (6+16+11+11+10+6+7), PostgreSQL 17.12, Redis, SeaweedFS 4.57 (aarch64). The
commits after `727ef8f` (F4 tests) have not yet had a CI run of their own when this was written — check PR #32 checks.

## Pending / known gaps (next steps in order)
1. **Exact next step:** add `tests/test_f4_jobs_lifecycle.py`: worker restart (start `python -m blueberry_server.cli worker` subprocess on a `test.sleep` job, `kill -9` mid-run, expire lease, second worker completes with `attempt=2`), cancel queued/running, Celery worker process consuming `blueberry.run_jobs` via relay, account export result in S3, account deletion (revokes other sessions, cancel, purge with `BLUEBERRY_LIMIT_OVERRIDES='{"retention.account_deletion_grace_days":0}'` then data gone + `deletion_log` row), workspace deletion job, `lifecycle.sweep()` (idempotency expiry, tombstone payload purge). Code exists (`jobs.py`, `lifecycle.py`, `relay.py`, `celery_app.py`) but is **not yet covered by tests** — treat as unverified.
2. Desktop SSE fixture parity test (replay `contracts/v1/fixtures/sse/recovery.json` against live streams) — not done.
3. Run full suite in CI on the final SHA; update this table with run links.

## Contract notes / additive proposals (not applied; contracts unchanged)
- P-1: no download path for the `account.export` result (Job.result_ref `{kind: account_export}`); export is stored privately under `accounts/<id>/exports/<job>.json`. Proposal: additive `POST /account/export/{job_id}/download-intents`.
- P-2: `Job.scope` requires a brand, so workspace-wide jobs (`workspace.delete`) are reported as account-level (scope null, polled).
- `PUT /workspaces/{id}/link` `data` is stored as link metadata; the workspace entity rev 1 comes via `/sync/push` (as fixture 01 expects).

## Design decisions (routine)
server_seq is per workspace (row lock → commit order = seq order); event seq per stream via `bb_append_event` (SECURITY DEFINER, owner role must be BYPASSRLS, app role NOBYPASSRLS — checked by migration 0001). Mail = deterministic capture table only (`BLUEBERRY_MAIL_DELIVERY=capture`); **no real email provider exists**. Retention values only from `limits.v1.json` (development approval; not production/legal). Future Agent/Memory/Artifact operations answer 503 `capability_unavailable`.

## Reproduce
```
# services: PostgreSQL 17 (superuser postgres), Redis, SeaweedFS S3 over TLS (see server-ci.yml step), or:
docker compose -f server/docker-compose.yml up --build
python3 -m venv .venv && .venv/bin/pip install --require-hashes --only-binary=:all: -r server/requirements.lock
cd server && BB_TEST_PG_ADMIN_URL=postgresql+psycopg://postgres:postgres@127.0.0.1:5432/postgres \
  BLUEBERRY_S3_ENDPOINT=https://127.0.0.1:18333 BLUEBERRY_S3_PUBLIC_ORIGIN=https://127.0.0.1:18333 \
  BLUEBERRY_S3_CA_BUNDLE=<cert.pem> BLUEBERRY_REDIS_URL=redis://127.0.0.1:6379/0 BB_TEST_REQUIRE_S3=1 \
  ../.venv/bin/python -m pytest -q
../.venv/bin/python scripts/coverage_matrix.py --check
python -m blueberry_server.cli migrate | invite EMAIL | ensure-bucket | worker | relay | sweep | serve
```
Push method: Git Data API replay preserving commit SHAs (no force-push). Credentials are not in the repository.

## Desktop integration obligations (A/C)
Bearer only to the API origin; storage via signed URLs (+ `x-amz-checksum-sha256`, `content-type` headers from the intent); refresh single-flight with `device_id`; reconcile with full query fields; SSE §5.3 recovery using `Blueberry-Event-Seq`; snapshot resume via `listEntities` watermark.
