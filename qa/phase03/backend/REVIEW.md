# PH03-E02 — Independent Phase 03 backend acceptance review

| | |
|---|---|
| Reviewed candidate | `phase03/backend` @ `5b9668c46cdb13935c9c813c7f00756b69c5d97f` (PR #32 → `phase03/integration`), untouched |
| Contract baseline | `001b5419ecad1b202c7d56b09a9263e18f31ed44` |
| Review branch / PR | `phase03/qa-backend`, Draft PR #40 → `phase03/backend` (QA paths only: `qa/phase03/backend/`, `.github/workflows/qa-phase03-backend.yml`) |
| Services | PostgreSQL 17, Redis 7, SeaweedFS 4.57 S3 over TLS — real, locally (aarch64) and on GitHub Actions (x86_64, digest-pinned) |
| Date | 2026-12-09 |

## 1. Verdicts

| # | Question | Verdict |
|---|---|---|
| 1 | Integrate PR #32 at `5b9668c` | **NO-GO as-is — GO after R1–R5** (finite, local, no contract change; R1 and R4 are failures of the approved P-1/P-2 acceptance criteria). |
| 2 | Begin Phase 04 Agent development | **GO.** Identity, device-bound sessions, isolation (RLS + composite FKs), sync/ACK/reconcile, outbox, SSE and the private-object boundary hold under independent adversarial tests. The findings sit in job/lifecycle internals that Phase 04 consumes through stable contracts; R1–R5 can land in parallel, but must land before Phase 04 integration. |
| 3 | Desktop integration obligations | §6 (nothing desktop-side is accepted here; no native client was executed). |
| 4 | Open production / legal gates | §7. |

Accuracy labels: **PASS** = executed here against real services; **FAIL** = reproduced defect; **NOT RUN** = not executed.

## 2. Evidence

| Evidence | Result |
|---|---|
| Author suite at exact SHA, local real services | PASS — 153 passed, 1 skipped (58.7 s); matches the claim |
| Author CI on exact SHA: server-ci 48235561047 (test + compose), contracts-v1 PR 48235561062, push 48235553537 | verified via API: all `success`, head `5b9668c…`; log shows 153 passed / 1 skipped, 60 ops = 38 implemented + 22 future (503), delta guard OK |
| contracts-v1 validator, local with native ABI JSON (gcc C99 pedantic) | PASS — 3919 assertions, 0 failed |
| Contract delta guard | PASS — exactly the 10 pinned files |
| Independent suite `qa/phase03/backend/tests` (local) | 44 passed + 6 strict xfails (each a reproduced defect, failing at its intended assertion) |
| Independent suite on GitHub Actions, run 48238913483 (head `2ab210d`) | `success`: 44 passed, 5 xfailed (QA-F5 added afterwards, see HANDOFF) |
| Final QA revision `d394d52`: qa-phase03-backend 48239625079 | `success`: 44 passed, 6 strict xfails (QA-F1..F5) on x86_64 |
| server-ci 48239625092 / contracts-v1 48239625067 on `d394d52` | `success` (153 passed, 1 skipped) |
| server-ci on PR #40, run 48238913446 (implementation identical to `5b9668c`) | **failure**: author test `test_frozen_worker_cannot_commit_after_losing_its_lease` (`run_once("rescuer")` returned None). Root cause reproduced deterministically: QA-F5. Flaky, not caused by QA files. |

Strict xfail means: the test asserts the correct behaviour, fails today, and an unexpected pass fails CI, forcing the
marker's removal when the defect is fixed (`-o xfail_strict=true` in the QA workflow).

## 3. Material findings

### QA-F1 — Medium — stale export worker replaces the recorded export (P-1 SHA-256/size metadata)
* **Where:** `server/blueberry_server/lifecycle.py` `_export` (L37–66): the S3 `put_object` (L62) runs after the last
  `heartbeat` (L50) and is not fenced; the success update in `jobs.run_once` is fenced by `lease_owner`, the storage
  write is not. The key is per job, not per attempt, and the document embeds `generated_at`, so two attempts never
  write identical bytes.
* **Reproduction:** `test_qa_jobs_storage_fencing.py::test_stale_export_worker_cannot_replace_the_recorded_export`.
  W1 stalls inside the S3 write past its 1 s lease, W2 takes over and succeeds (`result_ref.sha256 = A`), W1 resumes and
  overwrites the object with bytes B. The intent then advertises `sha256 = A` (from the job) and `size` (from the
  object); the downloaded bytes hash to B. A conforming client rejects the file every time until a new export is
  requested; nothing is silently accepted.
* **Remediation (R1):** write each attempt to an attempt-unique key (e.g. `exports/<job>/<lease token>.json`), record
  that key in `result_ref` in the same fenced transaction that sets `succeeded`, serve the intent from the recorded key,
  and purge the `exports/<job>/` prefix in the sweep/purge. (Alternatively a conditional put plus a digest check at
  intent time, answering 410 on mismatch.) Generalise as a handler rule: external effects are per-attempt and only the
  fenced commit publishes them.

### QA-F2 — Medium — bytes uploaded through an intent issued before deletion survive workspace deletion and account purge
* **Where:** `lifecycle.py` `_delete_workspace` (L224–) and `_purge_account` (L187–) delete only the keys of object rows
  that exist at purge time (L230, L195) plus `accounts/<id>/` (L198). Object keys live under `t/<tenant>/w/<ws>/…`
  (`objects._key`); a presigned PUT stays valid for `objects.upload_intent_ttl_s` (900 s) and cannot be revoked.
* **Reproduction:** `test_upload_url_issued_before_workspace_deletion_leaves_no_bytes` and
  `test_upload_url_issued_before_account_purge_leaves_no_bytes`: intent → deletion/purge completes → the in-flight PUT
  returns 200 → after a sweep 60 days later the private bytes are still in the bucket with no row referencing them. A
  normal desktop flow (upload in progress on one device, server copy deleted from another) is enough.
  Positive control `test_account_purge_removes_every_stored_byte_it_knows_about` passes.
* **Impact:** violates `retention_policy.account_deletion` / workspace deletion ("all its data"); user content persists
  indefinitely after deletion. No cross-tenant exposure (the bucket is private and the key is unguessable).
* **Remediation (R2):** purge by prefix (`t/<tenant>/w/<ws>/`, and every `t/<tenant>/` of a purged personal tenant),
  and schedule a durable follow-up prefix purge at `now + upload_intent_ttl_s ceiling + skew` (a delayed job keyed by
  the deletion), or keep a content-free tombstone of deleted prefixes for a periodic orphan reconciler. Add the QA tests
  to server-ci.

### QA-F3 — Low/Medium — lease takeovers ignore `max_attempts` (unbounded retries of a worker-killing job)
* **Where:** `migrations/versions/0003_domain_sync.py` `bb_claim_job` (L312–316): an expired `running` job is
  re-claimed with `attempt + 1` without comparing against `max_attempts`; the bound is only checked on a handled
  exception (`jobs.run_once`).
* **Reproduction:** `test_lease_takeovers_respect_max_attempts`: `max_attempts = 3`, eight workers claim and die →
  claimed 8 times, `attempt = 8`, still `running`. A job that crashes or OOM-kills its worker loops forever.
* **Remediation (R3, migration 0006):** on takeover with `attempt >= max_attempts`, move the job to `failed` (or
  `unknown` for effectful kinds that need reconciliation) with a sanitised error and a `job.updated` event instead of
  claiming it.

### QA-F4 — Low — cancelling `workspace.delete` does not require the permissions its request needed (P-2)
* **Where:** `server/blueberry_server/jobs.py` `cancel` L157–158 checks `delete` only; `request_workspace_deletion`
  requires `delete` **and** `link_workspace`; SPEC §5.2 (P-2): "only a member without brand restriction, holding the
  permissions the job's request needed, may cancel them".
* **Reproduction:** `test_qa_p1_p2.py::test_p2_workspace_delete_cancel_requires_the_requesting_permissions`: an
  unrestricted `editor` (has `delete`, lacks `link_workspace`) is refused the deletion request (403) but cancels the
  owner's deletion (202 `cancelled`).
* **Remediation (R4):** also `authz.check(actor, "link_workspace", tenant)` for `workspace.delete` cancellation; add the
  case to `test_p1_p2.py`.

### QA-F5 — Medium — a worker frozen inside a transaction blocks lease takeover indefinitely
* **Where:** `JobContext.heartbeat` (`jobs.py` L200–) holds `SELECT … FOR UPDATE` on the job row for the length of
  its transaction; `bb_claim_job` uses `FOR UPDATE SKIP LOCKED`, so a locked row is invisible to every replacement.
  No `idle_in_transaction_session_timeout`, `lock_timeout` or `statement_timeout` is configured for the application or
  worker connections (PostgreSQL default 0 = never), so the lock lives as long as the frozen process's connection
  (VM pause, SIGSTOP, debugger, half-open TCP until keepalive ≈ 2 h).
* **Reproduction:** `test_replacement_takes_over_when_stale_worker_froze_inside_a_transaction` (deterministic,
  in-process): the stale worker pauses inside its heartbeat transaction; after lease expiry no replacement can claim
  for 8 s (`run_once` → None). This is also why the author's `test_frozen_worker_cannot_commit_after_losing_its_lease`
  is timing-dependent: it fails whenever SIGSTOP lands inside a heartbeat transaction (seen on server-ci run
  48238913446).
* **Remediation (R5):** set `idle_in_transaction_session_timeout` (e.g. 2 × `job_lease_s`) and a bounded
  `lock_timeout`/`statement_timeout` on the application role or per connection (`options` in the DSN), keep heartbeat
  transactions free of anything but the row update, and make the author's frozen-worker test deterministic (freeze
  outside a transaction, plus this case for inside).

**Remediation list (finite):** R1 export per-attempt key; R2 prefix purge + delayed re-purge; R3 claim respects
`max_attempts` (migration 0006); R4 one authorization check; R5 transaction timeouts + deterministic test. None changes
`contracts/v1`. Acceptance of the fix: server-ci and qa-phase03-backend green on the fixed SHA with the six strict
xfails removed (they then pass), and `test_frozen_worker…` stable over repeated runs.

## 4. Observations (non-blocking)

| Id | Severity | Observation | Suggested disposition |
|---|---|---|---|
| QA-O1 | Low | After workspace deletion the brand registry is gone, so `GET /jobs?workspace_id=&brand_id=` answers 404 while the finished workspace job stays pollable by id and by the unfiltered listing. SPEC §5.2 reads as if the brand-filtered listing keeps working. | Clarify SPEC (poll by id after deletion) or accept a deleted brand id in the filter. Desktop: poll by id. |
| QA-O2 | Low | A later `workspace.delete` purges every other job row of the workspace, including re-homed historical `workspace.delete` rows and a second, separately requested deletion job; a client polling one of those gets 404 (before 0005 the account-level row survived). Shown in the populated migration test. | Keep terminal workspace-level job rows (content-free) on purge, or delete only brand-level rows. |
| QA-O3 | Low | The terminal, non-persisted `stream.reset` takes `seq = cursor+1` on its connection; if an event commits between the last fetch and the reset, both share `(stream, seq)`. A §5.4-compliant client recovers without Last-Event-ID and loses nothing; a client that resumes with Last-Event-ID = the reset's seq skips the real event (test shows it). | Desktop obligation (§6). Optionally document in SPEC that a terminal reset's seq is connection-local. |
| QA-O4 | Low | `/capabilities.schemas` lists only `schemas/*.json`; `blueberry.limits` 1.1.0 (claimed in SPEC/CONTRACT_P1_P2) is not advertised by version. The new key itself is advertised in `limits`. | Advertise policy versions or correct the text; desktop gates on the key's presence. |
| QA-O5 | Info | Migration 0005's backfill relies on the migrating role bypassing FORCE RLS on `jobs` (true for `blueberry_owner` BYPASSRLS, asserted by the QA test). Under a non-bypass migrator the UPDATE would silently re-home nothing. Two corrupt edge rows (payload tenant ≠ link tenant, no link) stay account-level and owner-pollable. | Add a post-condition check to the migration (fail if re-homeable rows remain). |
| QA-O6 | Info | Contract guard: covers `contracts/` only; `tools/contracts/validate.py` (the enforcement tool) changed outside it (one exemption entry, reviewed and correct). The pin file can be rewritten by `--write` in the same PR, so the guard proves consistency with a pin, not approval. | CODEOWNERS (owner) on the pin file and `tools/contracts/`; see §5 for Integration. |
| QA-O7 | Info | Idempotency in-progress lease is 60 s; an effect transaction that stays open longer (lock waits) could be re-run by a retry with the same key. Not reproduced; effects are short. | Bound by R5's statement/lock timeouts (< 60 s). |
| QA-O8 | Info (future) | Workers act under the requester's RLS but do not re-check authorization at effect time; with team-role management (BB-ACC-004, not exposed in Phase 03) a removed member's queued job would become a silent no-op `succeeded`. | Phase with team roles: recheck membership in handlers and fail with `forbidden`. Not a Phase 03 defect. |

## 5. Area-by-area results (independent cases, all real services)

| Area | Result | Independent evidence (`qa/phase03/backend/tests/…`) |
|---|---|---|
| Identity, device-bound sessions | PASS | reuse revokes only the session family, reuse checked before device binding; uniform 401s for malformed/foreign tokens; remote revocation immediate on REST, SSE and effectful routes |
| Refresh rotation / reuse revocation | PASS | `test_refresh_reuse_revokes_only_that_session_family` (+ author's concurrency single-winner) |
| AuthN/AuthZ failure behaviour, no oracle | PASS | identical 404 bodies (minus trace_id) for foreign vs unknown ids (exports, workspaces, jobs) |
| FORCE RLS, tenant isolation, brand restriction | PASS | app role NOSUPERUSER/NOBYPASSRLS, FORCE RLS on 14 tables, no-actor sees nothing, non-member actor sees nothing, SECURITY DEFINER helpers refuse out-of-scope use, brand-restricted admin cannot read/delete other brand rows in any table |
| Composite FKs, immutable scope | PASS | job scope immutable for owner and app roles; account job cannot be adopted into a tenant; (author: entity/brand FKs) |
| Atomic revisions, outbox, events | PASS | job+outbox roll back together; relay failure keeps rows (attempts+1) and redelivers |
| Idempotency under concurrency/retries | PASS | 8 concurrent identical sync ops → one revision, one event, identical ACKs; 8 concurrent identical HTTP requests → one job; per-account key scope |
| Exact ACK, revision-aware reconcile | PASS | lost-ACK retry after the head advanced returns the ORIGINAL `(rev, sha256)`, reconcile `applied` rev 1 |
| Worker leases, termination, stale fencing | **FAIL (QA-F1, QA-F3, QA-F5)**; DB effects fenced PASS | `test_stale_worker_cannot_finish_or_fail_a_job_it_lost` passes |
| Durable Celery dispatch | PASS (author's real Celery test re-run) + relay durability case | |
| Account and workspace deletion | **FAIL (QA-F2)**; otherwise PASS | purge removes every byte it knows about; workspace job pollable after deletion |
| Retention, revision evidence | PASS | export 7-day boundary ±; (author: tombstone payload purge keeps evidence) |
| Private storage, consent-bound uploads | PASS (except QA-F2) | signature cannot be retargeted, unsigned listing refused, no bearer to storage |
| SSE continuity, watermark, replay | PASS | 48 concurrent writers: both identities exact and gap-free from W+1; Last-Event-ID resume gap-free |
| **P-1** export download intents | **PASS except QA-F1** | X-Amz-Expires = 300, `expires_at` = now+300 s, 409/404/410 matrix incl. `running`/`cancel_requested`/`failed`/`cancelled`, same-tenant admin gets 404, 7-day boundary and sweep, revocation semantics (below), audit without URL material, purge ends issued URLs |
| **P-2** job scope levels | **PASS except QA-F4** | baseline 1.0 reader accepts every 1.1 shape; no artificial brand; workspace/brand stream routing; identical versions on every identity; restricted member over HTTP, RLS and events; viewer/reviewer/restricted cancellation; post-deletion polling for all members; DB enforcement |
| Migration 0005 on populated data | PASS | see §5.1 |
| SSE `reset-no-loop` | PASS (server side) | see §5.2 |
| Contract compatibility | PASS | see §5.3 |

**P-1 revocation semantics (proven, not assumed):** logout/session revocation stops new intents immediately (401), but an
already issued presigned URL **keeps working until its 300 s expiry** (`test_p1_revocation_semantics_are_as_documented`
asserts 200 after logout). Immediate revocation happens only when the object is deleted: account purge and the
retention sweep end every issued URL (403/404). The implementation makes no stronger claim; neither does this review.
Seven-day export retention is accepted as a development default only.

### 5.1 Migration 0005 (populated upgrade)
`test_qa_migration_0005_populated.py`: dedicated database at 0004 (real Alembic chain, BYPASSRLS owner), populated with
generated rows shaped as the 0004-era code (commit `7b33762`) wrote them — account-level `account.export`
(succeeded, queued), `account.purge` (cancelled), brand-level jobs (succeeded, queued), historical account-level
`workspace.delete` (succeeded on a deleted workspace, queued, cancelled, another tenant's, a corrupt tenant/workspace
pair, one without a link) — plus unrelated identity, tenancy, entity, revision, stream, event, object and outbox rows.
After `upgrade 0005`: head 0005; all unrelated tables byte-identical (md5 of every row); no job lost or added; every
historical `workspace.delete` with a matching link re-homed to `(tenant, workspace, brand NULL)`, including the deleted
workspace; corrupt/linkless rows left account-level; every other column (state, version, result, timestamps, attempt)
preserved; old CHECK dropped, `jobs_scope_level`, `jobs_workspace_fk` and the immutability trigger present; outbox
DELETE grant effective for the app role. Through the candidate's own `jobs.get`/`jobs.list_` under FORCE RLS as the
application role: owner reads all own jobs with correct `scope_level` and `scope: null` for non-brand jobs; the
brand-restricted member reads re-homed workspace jobs and its brand's job only; the other tenant only its own; the
re-homed queued deletion runs to `succeeded` under the new code (QA-O2 recorded).

### 5.2 SSE `reset-no-loop`
A legitimate synthetic fixture exists without any production trigger: `QAHub.reset` writes one persisted
`stream.reset` (next gap-free seq, under the `stream_heads` row lock, owner role, test data only) into the subscribed
identity, matching `refmodel.ScopeHub.reset`. Against the live server the fixture converges exactly as specified
(`consistent`, `ok`, `live`, 2 recoveries); the reset is applied once and never re-emitted; all streams stay gap-free.
Server boundary (`test_persisted_reset_replay_window_semantics`): Last-Event-ID before the reset replays it verbatim
once; at the reset never returns it; no Last-Event-ID starts after the watermark. **The no-loop property is client
behaviour** (apply, advance, recover without Last-Event-ID); the server only guarantees faithful, gap-free, bounded
replay. Phase 03 limitation (justified): no operation persists a reset (team roles are not exposed); the terminal
non-persisted resets are covered by the author (`test_terminal_reset_frames`) and QA-O3. **Desktop §5.3/§5.4 is not
accepted here** — only the contract's reference model was the consumer.

### 5.3 Contract compatibility
* `git diff 001b541..HEAD -- contracts/` = exactly the 10 pinned files; guard passes; only other tooling change is one
  Idempotency-Key exemption (`createAccountExportDownloadIntent`, consistent with `createDownloadIntent`).
* Responses produced by the candidate (`getJob`, `listJobs`, `exportAccount`, `deleteServerWorkspace`, brand job,
  `job.updated` envelope) validate against the **baseline 1.0 reader profile** built from the baseline commit's files
  in a separate process. The baseline strict writer rejects the 1.1 members (expected: the server is the only Job
  writer; clients must not echo Job bodies).
* OpenAPI: one added operation, no 1.0 operation moved, `info.version` stays 1.0.0 (native C API version not reopened),
  60 operations. `/capabilities`: `api_version` and `min_client_contract` 1.0.0, `blueberry.domain` 1.1.0, new limit
  advertised; `blueberry.limits` version not advertised (QA-O4).
* **Integrating later approved native contract changes without disabling enforcement:** (1) every approved change gets
  its own pinned delta file (e.g. `CONTRACT_DELTA_<CR>.sha256`, owner-approved, CODEOWNERS-protected), and
  `contract_delta.py` checks the union of approved pins against the baseline; when two CRs touch the same file
  (`SPEC.md`, OpenAPI, `index.json`) the combined file is re-pinned in an owner-approved Integration commit; (2) once the
  integration line containing the accepted contract is approved, advance `CONTRACT_BASELINE` in server-ci to that commit
  and retire the absorbed pins — in the same reviewed commit, never by deleting the step; (3) contracts-v1 (schema,
  examples, native ABI on Linux, Windows cross-compile) and the delta guard both stay required checks throughout; a
  failing guard means "needs owner approval", never "skip".

## 6. Desktop integration obligations (not accepted here; need native-client execution against this server)
1. §5.3 race-safe recovery in C (buffer > W, snapshot, apply idempotently by `version`), bounded attempts, degraded mode.
2. §5.4: apply `stream.reset` (persisted or terminal), advance `last`, recover **without** Last-Event-ID; never resume
   with a reset's seq (QA-O3); handle 409 `snapshot_required`; inactivity timeout.
3. P-2 job model: read `scope_level`/`workspace_id`, derive from `scope` when absent, never invent a brand; take
   workspace job updates from any identity by `version`; poll by id after workspace deletion (QA-O1); hide cancel for
   brand-restricted members.
4. P-1: call the intent after `account.export` succeeds; download with the intent's headers only (no bearer to storage),
   to staging; verify `size` and `sha256` (this is what makes QA-F1 detectable), publish atomically; 409 → Retry-After;
   410 → offer a new export; never cache the URL.
5. Refresh single-flight per session with `device_id` (concurrent refresh = reuse = revocation); secure token storage.
6. Uploads: intent headers (`content-type`, `x-amz-checksum-sha256`), complete/verify, consent per exact SHA-256.
7. Exact ACK/reconcile with full query fields; never resend `indeterminate`/`superseded`.
8. Windows x64 portable artifact and physical owner test for any desktop milestone (AGENTS.md).

## 7. Unresolved production / legal gates (not defects of this backend)
* Retention windows (incl. 7-day export, 14-day grace, 30-day tombstone, 7-day unreferenced objects) are development
  approvals only (O-15/O-16); legal/production confirmation before real user data.
* Presigned URLs are not revocable before expiry (300 s download, 900 s upload): needs explicit production acceptance.
* Backup/restore with deletion-log replay, encryption at rest, key/secret management and rotation, incident response.
* Audit log keeps account/tenant ids after account purge (content-free) — legal review of retention of identifiers.
* Email delivery is a capture table only (no provider); registration is invite-only by operator CLI.
* Team roles/membership management (BB-ACC-004) not exposed; multi-member isolation is proven only with synthetic
  memberships.
* Hosting, TLS/Nginx, edge rate limiting, migration-role (BYPASSRLS owner) operations, DB timeouts (R5) as deployment
  settings; G12 and the real multi-user deployment gate remain open; Phase 09 release gates.
