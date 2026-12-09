# Phase 03 — F-BACKEND handoff (PH03-F01)

Branch `phase03/backend`, PR #32 → `phase03/integration` (https://github.com/hassan-anari/Blueberry/pull/32).
Baseline `001b5419ecad1b202c7d56b09a9263e18f31ed44`. Not merged. No deployment, no provider calls, no paid resources,
no repository-setting changes.

Status: **READY-FOR-REVIEW** — F1–F5 complete and tested against real PostgreSQL 17, Redis 7 and SeaweedFS S3 (TLS);
owner-approved contract proposals P-1 and P-2 implemented (see [CONTRACT_P1_P2.md](CONTRACT_P1_P2.md)). The exact
final remote SHA and the CI run links of the final executable revision are recorded in the PR description (a commit
cannot contain its own SHA); a docs-only follow-up commit, if any, is labelled `[skip ci]` and changes no executable
source.

## Milestones
| Milestone | Status | Evidence |
|---|---|---|
| F1 bootstrap, DB, CI | DONE | `server/`, Alembic 0001–0005, hash-pinned `server/requirements.lock`, Compose stack, `.github/workflows/server-ci.yml` (test + compose jobs) |
| F2 identity, sessions, authz, workspace/brand | DONE | `test_f2_identity.py` (16), `test_f2_isolation.py` (11) |
| F3 revisions, sync, reconcile, outbox | DONE | `test_contract_sync_fixtures.py` (11/11 fixtures over HTTP), `test_f3_domain.py` (10) |
| F4 SSE, workers, objects, deletion | DONE | `test_f4_events.py` (6), `test_f4_objects.py` (7), **`test_f4_jobs_lifecycle.py` (8)**, **`test_sse_recovery_fixtures.py` (9 + 1 documented skip)** |
| F5 coverage, acceptance, handoff | DONE | **`test_f5_acceptance.py` (60: all 22 future ops → 503, all 38 implemented ops routed)**, `ROUTE_COVERAGE.md` (60 ops: 38 implemented, 22 future, 0 problems; `--check` in CI) |
| P-1 export download intents | DONE | `test_p1_p2.py` (4) + export storage in lifecycle tests |
| P-2 job scope levels | DONE | `test_p1_p2.py` (5), migration 0005 |

Local full suite on the final executable source: **153 passed, 1 skipped** (skip = `reset-no-loop`, see below),
53 s, PostgreSQL 17.12 / Redis / SeaweedFS 4.57 (aarch64 sandbox). contracts-v1 validator: 3892 assertions, 0 failed
(local run without the native ABI JSON; CI runs the native step).

## F4 completion (this continuation)
`test_f4_jobs_lifecycle.py`, all against real services:
- worker subprocess (`python -m blueberry_server.cli worker`, lease 2 s) **SIGKILLed mid-job**; nobody can claim before
  lease expiry; replacement claims, `attempt=2`, one `succeeded` transition, strictly monotonic `version` on both streams;
- **frozen worker** (SIGSTOP past its lease, rescued by another worker, then SIGCONT) commits nothing afterwards;
- handler failure → re-queue with backoff and `attempt+1`, then `failed` with a sanitised `internal_error`;
- cancel queued (never runs) and running (worker acks within `jobs.cancel_ack_ms`), terminal cancel → 409, idempotent
  replay, cross-tenant 404;
- **real Celery worker** consumes `blueberry.run_jobs` only after the durable outbox relay publishes the dispatch through
  Redis; export stored privately in S3 (digest = `result_ref.sha256`, unsigned GET refused);
- account deletion: wrong password refused, other sessions revoked at once, export still allowed in grace, accepted
  14-day grace on the purge job, cancel restores the account, then (test-only override grace = 0) purge removes
  account, tenant, scoped rows, sessions, idempotency records and the S3 prefix, writes `deletion_log`, login fails;
- workspace deletion purges only that workspace (other workspace and other tenant intact), stream/derived rows gone,
  link stays as a tombstone (`id_collision` for other tenants), job pollable;
- retention sweep: idempotency expiry frees the key, tombstone payloads purged after `retention.tombstone_payload_days`
  with revision evidence kept and reconcile still `applied`, live payloads untouched, sweep idempotent; derived index
  rows invalidated in the delete transaction.

**Defect found and fixed:** the relay's cleanup `DELETE FROM outbox` failed (`permission denied`) — the app role lacked
DELETE on `outbox`; every relay pass after its first publish would have failed. Fixed in migration 0005.

## SSE contract coverage
`test_sse_recovery_fixtures.py` replays `contracts/v1/fixtures/sse/recovery.json` against the live server (real HTTP
SSE, real writes, HTTP snapshots), with the contract's reference client as the deterministic consumer. 8/9 scenarios
pass with the fixture's expectations (consistency, result, mode, recoveries; seq lists compared relative to the first
snapshot): race during snapshot, brand-filtered identity, reconnect replay, replay expiry → 409 → re-snapshot, unknown
event ignored, must_understand → degraded, bounded buffer overflow, account job polled. Server invariants checked:
gap-free seq on every stream, watermark header only without Last-Event-ID, 409 `snapshot_required` outside the window.

**Incompatibility found and fixed:** OpenAPI `scopeEvents` and SPEC §5.4 say loss of access ends the stream with
`stream.reset`; the server only closed the connection. It now sends a terminal, non-persisted `stream.reset`
(`permission_changed`, `logout`, `replay_expired`; `seq = cursor+1`, `snapshot_seq = cursor`) and closes
(`test_terminal_reset_frames`). `reset-no-loop` (a *persisted* reset) is skipped with reason: Phase 03 exposes no
permission-changing operation that would persist one; the no-loop rule itself is client behaviour.

Server-side evidence vs desktop: everything above proves server behaviour. The desktop's C implementation of §5.3
(buffering, backoff, degraded mode, cursor storage, UI) needs its own integration run against this server.

## Commands
```
# services: PostgreSQL 17 (superuser postgres), Redis, SeaweedFS S3 over TLS (see server-ci.yml), or Compose
python3 -m venv .venv && .venv/bin/pip install --require-hashes --only-binary=:all: -r server/requirements.lock
cd server && BB_TEST_PG_ADMIN_URL=postgresql+psycopg://postgres:postgres@127.0.0.1:5432/postgres \
  BLUEBERRY_S3_ENDPOINT=https://127.0.0.1:18333 BLUEBERRY_S3_PUBLIC_ORIGIN=https://127.0.0.1:18333 \
  BLUEBERRY_S3_CA_BUNDLE=<cert.pem> BLUEBERRY_REDIS_URL=redis://127.0.0.1:6379/0 BB_TEST_REQUIRE_S3=1 \
  ../.venv/bin/python -m pytest -q
../.venv/bin/python scripts/coverage_matrix.py --check
python3 scripts/contract_delta.py 001b5419ecad1b202c7d56b09a9263e18f31ed44     # contract guard
python tools/contracts/validate.py --native-abi out/native_abi.json             # contracts-v1 (repo root)
```
Push method: Git Data API replay preserving commit SHAs (no force-push). Credentials are not in the repository.

## CI evidence
- Previous: server-ci success on `727ef8f` (run 48231156790) and `fede6b8` (run 48231644779).
- `2ebe176` (F5 + P-1/P-2 implementation): server-ci **success** (run 48234980565, test + compose); contracts-v1
  failed one assertion (`C API contract version != OpenAPI info.version`) because OpenAPI `info.version` had been
  bumped to 1.1.0. Fixed by keeping `info.version` 1.0.0 (the native C API version is not reopened); the additive
  members are versioned per schema (`domain`/`limits` 1.1.0).
- Final revision: see PR #32 description and checks.

## Contract changes
Only the owner-approved P-1/P-2 delta (10 files, pinned by SHA-256 in `CONTRACT_DELTA_P1_P2.sha256`, enforced by
server-ci). Details, compatibility and desktop adoption requirements: [CONTRACT_P1_P2.md](CONTRACT_P1_P2.md).

## Design decisions (routine)
server_seq per workspace; event seq per stream via `bb_append_event` (owner BYPASSRLS, app NOBYPASSRLS). Mail is a
capture table only (no email provider). Retention values only from `limits.v1.json` (development approval, not
production/legal; new `retention.account_export_days` = 7 is a development value for P-1). Future Agent/Memory/Artifact
operations answer 503 `capability_unavailable`. Workspace-level jobs are readable by all tenant members and cancellable
only by unrestricted members.

## Known limitations / next actions
1. Owner review of PR #32 and of the P-1/P-2 desktop adoption list.
2. Desktop (A/C) integration run of §5.3 recovery, export download and job scope levels against this server.
3. Migration 0005's backfill of pre-existing account-level `workspace.delete` rows is exercised only on empty
   databases in CI (no production data exists).
4. The persisted `stream.reset` path has no Phase 03 trigger (team-role management is not exposed, BB-ACC-004).

## Desktop integration obligations (A/C)
Bearer only to the API origin; storage via signed URLs (+ `x-amz-checksum-sha256`, `content-type` headers from the
intent); refresh single-flight with `device_id`; reconcile with full query fields; SSE §5.3 recovery using
`Blueberry-Event-Seq`, applying a terminal `stream.reset` and re-snapshotting without `Last-Event-ID`; snapshot resume
via `listEntities` watermark; job `scope_level`/`workspace_id`; export download intents (verify size + SHA-256).
