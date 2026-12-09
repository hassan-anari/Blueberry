# PH03-E02 — Independent Phase 03 backend acceptance (handoff)

Branch `phase03/qa-backend` (Draft PR → `phase03/backend`). Reviewed candidate (untouched):
`phase03/backend` @ `5b9668c46cdb13935c9c813c7f00756b69c5d97f` (PR #32). Contract baseline
`001b5419ecad1b202c7d56b09a9263e18f31ed44`.

Status: **IN PROGRESS** (checkpoint 1: plan and environment).

## Environment (QA sandbox, aarch64)
PostgreSQL 17.12 (Debian), Redis 7 (Debian), SeaweedFS 4.57 S3 over TLS (release binary, self-signed cert),
Python 3.12 venv from `server/requirements.lock` (`--require-hashes --only-binary=:all:`).

## Baseline reproduction
Author suite at the exact candidate SHA, local real services: **153 passed, 1 skipped** (skip = `reset-no-loop`),
58.7 s. Matches the author's claim.

## Plan
1. Independent adversarial tests under `qa/phase03/backend/tests/` (own database, real services).
2. Populated 0004 → 0005 migration test.
3. SSE persisted-reset investigation.
4. Contract delta / compatibility review.
5. QA workflow running the independent suite on GitHub Actions with real PostgreSQL/Redis/S3.
6. REVIEW.md verdicts.
