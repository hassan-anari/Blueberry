# Phase 03 — F-BACKEND handoff (PH03-F01 + PH03-F02 independent-QA remediation)

Branch `phase03/backend`, PR #32 → `phase03/integration` (https://github.com/hassan-anari/Blueberry/pull/32).
Baseline `001b5419ecad1b202c7d56b09a9263e18f31ed44`. Not merged. No deployment, no provider calls, no paid resources,
no repository-setting changes. The independent QA branch (`phase03/qa-backend`, PR #40) is not modified.

Status: **READY-FOR-DELTA-REVIEW** (PH03-F02). R1–R5 for the independent findings QA-F1..F5 are implemented and tested
against real PostgreSQL 17, Redis 7 and SeaweedFS S3 over TLS. The accepted P-1/P-2 contracts are unchanged (`contracts/`
delta = the same 10 pinned files). The exact final executable SHA and its CI run links are in the PR #32 description
(a commit cannot contain its own SHA). A later docs-only commit, if any, is labelled `[skip ci]`.

## PH03-F02 — the five corrections
| Finding | Correction | Where | Regression (author) | Independent case (validation copy) |
|---|---|---|---|---|
| **QA-F1 / R1** a stale export worker replaced the recorded export | Every attempt writes its own key `accounts/<acct>/exports/<job>/<attempt>-<worker-hash>.json`. The key, SHA-256 and size are published in `jobs.result_internal` **only** by the fenced success commit (`lease_owner` under `FOR UPDATE`), in the same transaction as `result_ref`. Download intents are signed for the committed key only. A losing attempt deletes its own object, and the sweep (`cleanup_export_attempts`) removes unpublished attempt objects of jobs that can no longer publish, including late writes of a dead attempt. Expiry deletes the whole job prefix plus the legacy key. Account purge still deletes `accounts/<id>/` and also queues it (R2). Privacy is unchanged (private bucket, 300 s signed GET). | `lifecycle._export`, `export_key`, `cleanup_export_attempts`, `expire_exports`; `jobs.JobContext.publish`, `run_once` | `test_r1_stale_export_attempt_never_replaces_the_published_result`, `test_r1_sweep_removes_unpublished_attempt_objects_and_expiry_removes_all` | `test_stale_export_worker_cannot_replace_the_recorded_export` |
| **QA-F2 / R2** uploads through intents issued before deletion survived | New durable `storage_purge_queue` (0006), holding opaque id prefixes only (`t/<tenant>/w/<ws>/`, `t/<tenant>/` of tenants the purge removes, `accounts/<acct>/`). Rows are inserted **in the deletion transaction itself** (workspace purge and `bb_purge_account`, with tenants from the new `bb_purge_tenants`). Each row gets an immediate pass and a final pass at `final_after = DB now() + ceiling(objects.upload_intent_ttl_s) (3600 s) + 300 s skew`. The ceiling, not the current value, covers URLs issued before a configuration change. Passes are claimed for 600 s (`FOR UPDATE SKIP LOCKED`), so a crashed or restarted worker's pass is retried, and concurrent sweeps are safe. After the final pass the row is deleted; the content-free `deletion_log` entry stays. A guard refuses any prefix that is not a well-formed `.../<uuid>/`, so another tenant's or workspace's keys can never match. **Issued presigned upload URLs are not revoked**: a PUT can still succeed until the URL expires, and its bytes are removed by the final pass. | `lifecycle.queue_storage_purge`, `process_storage_purges` (sweep and immediate), `_delete_workspace`, `_purge_account`, `_delete_prefix` | `test_r2_workspace_purge_queue_two_passes_and_isolation`, `test_r2_purge_queue_survives_a_worker_crash_and_restart`, `test_r2_account_purge_queues_tenant_and_account_prefixes`, `test_r2_prefix_guard_rejects_malformed_prefixes` | `test_upload_url_issued_before_workspace_deletion_leaves_no_bytes`, `test_upload_url_issued_before_account_purge_leaves_no_bytes` (+ positive control) |
| **QA-F3 / R3** lease takeovers ignored `max_attempts` | Migration **0006** replaces `bb_claim_job`: an expired lease is taken over only while `attempt < max_attempts`. New `bb_exhausted_jobs()` lists exhausted expired rows. `jobs.reap_exhausted` (run before every claim) finalises each one under the job's own RLS scope, in one transaction with its `job.updated` event (`version + 1`). The outcome is `cancelled` if a cancel was requested. Kinds with **uncertain external effects** (`workspace.delete`, `account.purge`, registered `uncertain_effects=True`) end in `unknown` (state machine `effect_uncertain`; only reconciliation leaves it). All others end in `failed`. The handled-exception path uses the same rule. | 0006, `jobs.reap_exhausted`, `_terminal_on_exhaustion` | `test_r3_takeovers_are_bounded_and_exhaustion_is_finalised_with_an_event[failed/unknown]`, `test_r3_exhausted_cancel_request_ends_cancelled` | `test_lease_takeovers_respect_max_attempts` |
| **QA-F4 / R4** cancelling `workspace.delete` needed only `delete` | Cancel now checks `delete` **and** `link_workspace`, the same as the request. Brand restriction (403), tenant isolation (404) and read access for every tenant member are unchanged. | `jobs.cancel` | `test_r4_editor_cannot_cancel_owners_workspace_deletion` | `test_p2_workspace_delete_cancel_requires_the_requesting_permissions` |
| **QA-F5 / R5** a worker frozen inside a transaction blocked takeover | Every application and worker connection sets `statement_timeout` 30 s, `lock_timeout` 10 s, `idle_in_transaction_session_timeout` 30 s and (PG ≥ 17) `transaction_timeout` 45 s (`db._session_limits`, configurable). Transactions that lock a job row (`jobs.job_tx`: claim follow-up, heartbeat, fenced commit/cancel/fail, reaper) additionally set lease-derived `idle_in_transaction_session_timeout` and `lock_timeout` = lease/2 (15 s at the 30 s default). A frozen worker's session is therefore terminated, and its row lock released, before its lease expires. The heartbeat transaction is only the row lock plus one UPDATE. Long jobs keep their lease through heartbeats, because each heartbeat is its own short transaction. | `db.py`, `config.py`, `jobs.job_tx`, `JobContext.transaction/heartbeat` | `test_r5_replacement_claims_when_worker_froze_holding_the_row_lock`, `test_r5_legitimate_long_job_keeps_its_lease_across_many_heartbeats`, `test_r5_sessions_have_bounded_timeouts_below_the_idempotency_lease`; **deterministic** `test_frozen_worker_cannot_commit_after_losing_its_lease[frozen-outside-tx / frozen-holding-row-lock]` (SIGSTOP at a marker the worker writes at a known point) | `test_replacement_takes_over_when_stale_worker_froze_inside_a_transaction` |

### Evidence (PH03-F02)
| Run | Result |
|---|---|
| Author suite, local real services (PG 17.12, Redis, SeaweedFS 4.57 TLS) | **171 passed, 1 skipped** (153 earlier + 1 new frozen-worker variant + 17 F02 regressions; the skip is still `reset-no-loop`) |
| Independent QA suite, validation copy (`server/qa_validation`, xfail_strict) | **50 passed, 0 xfailed, 0 xpassed** (was 44 passed + 6 strict xfails on `5b9668c`) |
| Frozen-worker scenarios repeated 20 × (author outside-tx, holding-row-lock, in-process; QA-F5 case) | recorded in the PR #32 description |
| Contract delta guard / route matrix / contracts-v1 validator (local) | 10 pinned files OK / 60 ops (38 + 22 future, 0 problems) / 3892 assertions, 0 failed |
| CI on the final executable SHA (server-ci, contracts-v1, qa-phase03-backend-validation) | run links in the PR #32 description |

Desktop obligations are unchanged from PH03-F01 (see the end of this file and QA REVIEW §6), plus: verify export
`size`/`sha256` (R1 guarantees they match the served object); poll jobs by id after workspace deletion (O1); recover
from a terminal reset without `Last-Event-ID` (O3); treat `unknown` as "effect uncertain, awaiting reconciliation"
(R3, `workspace.delete`/`account.purge` after exhausted attempts); never assume an issued upload URL is revoked by a
deletion (R2).

### Observations
| Id | Disposition |
|---|---|
| QA-O1 | Documented in [CONTRACT_P1_P2.md](CONTRACT_P1_P2.md) (PH03-F02 clarifications): after deletion, poll by job id or use the unfiltered `?workspace_id=` listing. A brand-filtered listing answers 404. |
| QA-O2 | Fixed. A workspace purge keeps every `workspace.delete` row of the workspace (content-free records). A second request for an already deleted workspace returns at once without touching anything (`test_o2_workspace_deletion_keeps_other_deletion_records`; validation copy of the populated-migration test updated accordingly). |
| QA-O3 | Documented (CONTRACT_P1_P2.md): recover from a terminal reset **without** `Last-Event-ID`. Never resume with a reset's seq. |
| QA-O4 | Documentation corrected: `capabilities.schemas` lists schemas only. `blueberry.limits` 1.1.0 is not advertised by version. Gate on the presence of the `retention.account_export_days` key. |
| QA-O5 | 0006 refuses to run unless the migrating role bypasses RLS, re-runs the idempotent re-homing, and **fails** if any re-homeable account-level `workspace.delete` row remains. Covered on a populated 0005 database by `test_o5_0006_rehomes_leftover_rows_and_checks_the_postcondition` (one re-homeable row plus one corrupt pair left account-level) and by the QA populated 0004 → 0005 suite (validation copy, then → head). |
| QA-O6 | Kept as an **owner-controlled integration guard obligation**: CODEOWNERS on `CONTRACT_DELTA_*.sha256` and `tools/contracts/`, plus required checks. Not changed here (repository settings are the owner's). |
| QA-O7 | Bounded: `transaction_timeout` 45 s and `statement_timeout` 30 s are both below the 60 s idempotency in-progress lease, so an effect transaction cannot outlive the lease that protects it. Validated live by `test_r5_transaction_timeout_aborts_an_overlong_effect_transaction`. Deployments on PostgreSQL < 17 have no `transaction_timeout`; they rely on statement/lock/idle limits. |
| QA-O8 | Scheduled for team-role implementation (BB-ACC-004). Not a Phase 03 change. |

## Milestones
| Milestone | Status | Evidence |
|---|---|---|
| F1 bootstrap, DB, CI | DONE | `server/`, Alembic 0001–0006, hash-pinned `server/requirements.lock`, Compose stack, `.github/workflows/server-ci.yml` (test + compose jobs) |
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
- **frozen worker** (SIGSTOP past its lease, rescued by another worker, then SIGCONT) commits nothing afterwards
  (made deterministic in PH03-F02: frozen outside a transaction and while holding the job row lock);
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
3. Migration 0005's backfill is now covered on populated databases (QA suite 0004 → 0005, and
   `test_o5_…` 0005 → 0006 with the 0006 postcondition guard).
4. The persisted `stream.reset` path has no Phase 03 trigger (team-role management is not exposed, BB-ACC-004).
5. PH03-F02: `unknown` jobs (exhausted destructive purges) need an operator reconciliation runbook before production;
   R5 timeouts are development defaults (deployment settings); `transaction_timeout` requires PostgreSQL ≥ 17.

## Desktop integration obligations (A/C)
Bearer only to the API origin; storage via signed URLs (+ `x-amz-checksum-sha256`, `content-type` headers from the
intent); refresh single-flight with `device_id`; reconcile with full query fields; SSE §5.3 recovery using
`Blueberry-Event-Seq`, applying a terminal `stream.reset` and re-snapshotting without `Last-Event-ID`; snapshot resume
via `listEntities` watermark; job `scope_level`/`workspace_id`; export download intents (verify size + SHA-256).

## PH03-INT01 integration update (2026-12-09)
No backend code changed. The native client was validated end to end against this server (`phase03-e2e`: register,
verify via mail capture, login, link, push/reconcile/changes/entities snapshot, SSE scope stream incl. revocation,
account export download intent). OD-3 text added to `contracts/v1/SPEC.md` §4.3 and its digest re-pinned in
`CONTRACT_DELTA_P1_P2.sha256` (owner-approved). OD-2 needs F's `state-machines.v1.json` amendment first
(`../integration/OD2_F1_DELTA.md`).
