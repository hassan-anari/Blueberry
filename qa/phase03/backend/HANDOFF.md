# PH03-E02 — Independent Phase 03 backend acceptance (handoff)

Branch `phase03/qa-backend`, Draft PR #40 → `phase03/backend` (https://github.com/hassan-anari/Blueberry/pull/40).
Not for merge. Reviewed candidate (untouched): `phase03/backend` @ `5b9668c46cdb13935c9c813c7f00756b69c5d97f`
(PR #32). Contract baseline `001b5419ecad1b202c7d56b09a9263e18f31ed44`. Last verified remote checkpoint: see PR #40
head (a commit cannot contain its own SHA).

## PH03-E02-DELTA (2026-12-09) — FINAL-DELTA-VERDICT
Remediated candidate `phase03/backend` @ `0bf324da4e08bc46f314657f756604db1c107cfb` (PR #32, untouched).
* PR #32 at `0bf324d`: **GO** for integration (QA-F1..F5 resolved; no guarantee weakened; P-1/P-2 intact).
* Phase 04 development: **GO**. No implementation remediation outstanding; owner/desktop/production obligations in
  REVIEW.md §D5.
* Evidence: author CI server-ci 48245453331, contracts-v1 48245453291 / 48245447203, qa-phase03-backend-validation
  48245453308 / 48245447297 (verified via API); local real services on `0bf324d`: author 171 passed / 1 skipped,
  validation copy 50 passed, original unmodified QA suite = exactly 6 XPASS(strict) + 2 adapted tests, frozen-worker
  20/20 (author, both params) and 20/20 (QA-F5). Independent x86_64 run: `.github/workflows/qa-phase03-backend-delta.yml`
  run **48250472814** `success` (QA head `4e050e7`): exact deviation set, validation 50/0, frozen 20/20 + 20/20.
  Same push: qa-phase03-backend 48250472834, qa-phase03-backend-validation 48250472800, server-ci 48250473039,
  contracts-v1 48250472828 / 48250465444 — all `success`.
* `qa-phase03-backend.yml` now checks out the QA head itself (original candidate + original suite), preserving the
  original evidence; it no longer runs against the PR merge ref.

Original status (preserved):

Status: **REVIEW COMPLETE** — verdicts and findings in [REVIEW.md](REVIEW.md).
* PR #32 at `5b9668c`: **NO-GO as-is, GO after R1–R5** (QA-F1..F5; no contract change needed).
* Phase 04 Agent development: **GO** (R1–R5 to land before Phase 04 integration).

## Frozen inputs
`AGENTS.md`, `contracts/v1/SPEC.md`, `docs/backend-v1/{ARCHITECTURE,HANDOFF,IMPLEMENTATION_ROADMAP}.md`,
`docs/development/phase03/agents/F-BACKEND/{HANDOFF,CONTRACT_P1_P2,ROUTE_COVERAGE}.md`, all at `5b9668c`.

## What is here (QA-owned paths only)
| Path | Content |
|---|---|
| `qa/phase03/backend/REVIEW.md` | verdicts, findings QA-F1..F5 with reproduction/source/remediation, observations QA-O1..O8, area results, desktop obligations, open gates |
| `qa/phase03/backend/tests/conftest.py` | reuses the author's real-service harness in a separate database `blueberry_qa` |
| `tests/test_qa_jobs_storage_fencing.py` | stale export worker (F1), uploads after deletion/purge (F2), unbounded takeovers (F3), frozen-in-transaction takeover (F5), positive fencing and purge controls |
| `tests/test_qa_p1_p2.py` | P-1 lifetime/retention/ownership/tampering/revocation/audit; P-2 restricted member over HTTP/RLS/events, role cancellation (F4), post-deletion polling (O1) |
| `tests/test_qa_identity_sync_isolation.py` | refresh reuse family, uniform 401s, immediate revocation, concurrent idempotency (sync + HTTP), exact ACK after head moved, outbox atomicity, relay durability, RLS of the app role |
| `tests/test_qa_migration_0005_populated.py` | populated 0004 → 0005 upgrade in database `blueberry_qa_mig` (O2, O5) |
| `tests/test_qa_sse_reset.py` | `reset-no-loop` with a synthetic persisted reset, replay-window semantics, terminal reset seq aliasing (O3) |
| `tests/test_qa_sse_concurrency.py` | 48 concurrent writers, two identities exact and gap-free, Last-Event-ID resume |
| `tests/test_qa_contract_compat.py` | exact delta, baseline 1.0 reader accepts every 1.1 shape, capabilities (O4), additive OpenAPI |
| `.github/workflows/qa-phase03-backend.yml` | runs the independent suite on real PostgreSQL 17 / Redis 7.4 / SeaweedFS 4.57 S3 (TLS), same pins as server-ci, `xfail_strict=true` |

Defects are **strict xfails**: they assert the correct behaviour and fail today; when fixed they XPASS and the job fails
until the marker is removed. Remove each marker in the remediation PR.

## Results
| Run | Where | Result |
|---|---|---|
| Author suite at `5b9668c` | local (aarch64, PG 17.12, Redis 7, SeaweedFS 4.57 TLS) | 153 passed, 1 skipped (58.7 s) |
| Author CI evidence | server-ci 48235561047, contracts-v1 48235561062 / 48235553537 | verified `success` on head `5b9668c` (logs: 153 passed / 1 skipped; 60 ops = 38 + 22 future; delta guard OK) |
| contracts-v1 validator + native ABI (gcc) | local | 3919 assertions, 0 failed |
| Independent suite | local | 44 passed, 6 xfailed (25 s) |
| Independent suite | qa-phase03-backend 48238913483 (head `2ab210d`, x86_64) | success: 44 passed, 5 xfailed (before QA-F5 was added) |
| server-ci on PR #40 | 48238913446 attempt 1 (head `2ab210d`) | failure: author's `test_frozen_worker_cannot_commit_after_losing_its_lease` (flaky; root cause QA-F5); re-run of failed job requested (attempt 2) |
| Author frozen-worker test, 15 local repeats | local | 15/15 passed locally (intermittent; failure needs SIGSTOP inside the heartbeat transaction) |

| **Final executable revision `d394d52`** | qa-phase03-backend 48239625079 | **success: 44 passed, 6 xfailed** (all six defects reproduced on x86_64) |
| | server-ci 48239625092 (test + compose) | success: 153 passed, 1 skipped (author suite on an implementation identical to `5b9668c`) |
| | contracts-v1 48239625067 (PR), 48239619276 (push) | success |

Later commits on this branch are docs-only and labelled `[skip ci]`.

## Commands
```
# services (as server-ci): PostgreSQL 17 (postgres/postgres), Redis on 6379, SeaweedFS S3 over TLS on 18333
python3 -m venv .venv && .venv/bin/pip install --require-hashes --only-binary=:all: -r server/requirements.lock
cd server
export BB_TEST_PG_ADMIN_URL=postgresql+psycopg://postgres:postgres@127.0.0.1:5432/postgres BB_TEST_REQUIRE_S3=1 \
  BLUEBERRY_S3_ENDPOINT=https://127.0.0.1:18333 BLUEBERRY_S3_PUBLIC_ORIGIN=https://127.0.0.1:18333 \
  BLUEBERRY_S3_CA_BUNDLE=<cert.pem> BLUEBERRY_REDIS_URL=redis://127.0.0.1:6379/0 NO_PROXY=127.0.0.1,localhost
../.venv/bin/python -m pytest -q -rxXs -p no:cacheprovider -o xfail_strict=true ../qa/phase03/backend/tests   # independent
../.venv/bin/python -m pytest -q --runxfail ../qa/phase03/backend/tests -k <case>   # see a defect's failing assertion
../.venv/bin/python -m pytest -q                                                    # author suite
python3 scripts/contract_delta.py 001b5419ecad1b202c7d56b09a9263e18f31ed44           # delta guard
```
The independent suite uses databases `blueberry_qa` and `blueberry_qa_mig` (override with `BB_TEST_DB`,
`BB_TEST_MIG_DB`); it never touches the author's `blueberry_test`.

Push method: GitHub Git Data API (one commit per checkpoint on the remote head, no force). Credentials are not in the
repository.

## Limitations of this review
* No native desktop client was executed; desktop §5.3/§5.4, export download and P-2 adoption are obligations, not
  results (REVIEW §6).
* Team memberships, clock shifts and the persisted reset are synthetic fixtures written by the owner role (the Phase 03
  API exposes none of them); everything else goes through the live API or the server's own worker entry points.
* Interleavings for F1/F5 are made deterministic in-process (a paused thread inside a real S3 call / a real DB
  transaction) as a stand-in for GC pauses, VM suspension or SIGSTOP; F3 calls the production claim function directly.

## Next actions
1. Owner: review REVIEW.md; decide R1–R5 (and whether R2/R3/R5 may be tracked instead of blocking integration).
2. F-BACKEND: implement R1–R5 on `phase03/backend` (migration 0006 for R3), remove the six strict-xfail markers here (or
   port the cases into server-ci), make `test_frozen_worker_cannot_commit_after_losing_its_lease` deterministic.
3. QA: re-run qa-phase03-backend and server-ci on the fixed SHA; flip verdict 1 to GO when both are green.
4. Desktop (A/C): integration run per REVIEW §6.
