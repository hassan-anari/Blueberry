# Phase 03 — coordination

A-owned. Reuses the accepted Phase 02 structure (`docs/development/phase02/COORDINATION.md`); this file records only
what changes for Phase 03. Durable coordination lives in this repository and PR comments.

## Current gate

| Field | Value |
|---|---|
| Gate | **P03-BOOTSTRAP** — Phase 02 (G3) and Phase 02.5 (contracts v1, QA GO on `80a892a`) accepted and merged |
| Frozen baseline | `main@001b5419ecad1b202c7d56b09a9263e18f31ed44` (Merge PR #22) |
| Integration branch | `phase03/integration` (created from the exact baseline; only A writes it) |
| Umbrella PR | Draft, base `main`, never merged without explicit owner approval and independent QA |
| Native contract | **1.3.0** unchanged at bootstrap (`include/bbf/bbf_contract.h`); Phase 03 CRs are additive minors |
| Wire contract | `contracts/v1` (blueberry.* 1.0.0) — accepted; not redesigned in Phase 03 |
| Ownership | `OWNERSHIP.md` |
| Tasks | `TASK_BOARD.md` |
| Integration order | `INTEGRATION_PLAN.md` |
| Decisions | `DECISION_LOG.md` |
| CI | `.github/workflows/phase03-build.yml` (native Windows), `contracts-v1.yml` (unchanged, every PR) |

## PH03-INT01 status (2026-12-09)

| Field | Value |
|---|---|
| Candidate | `phase03/integration-candidate`, Draft PR #55 → `phase03/integration` |
| Native contract on candidate | **1.4.0** (approved set; `integration/CONTRACT_1_4_ADOPTION.md`) — `phase03/integration` itself still 1.3.0 |
| Gate | owner decisions OD-1..OD-9; combined-head Windows evidence; then independent combined review |
| Records | `integration/HANDOFF.md` and siblings |

## Branches and PRs

| Role | Branch | PR base | Handoff |
|---|---|---|---|
| A-CORE | `phase03/core` | `phase03/integration` | `docs/development/phase03/agents/A-CORE/HANDOFF.md` |
| B-UI | `phase03/native-ui` (created by B) | `phase03/integration` | `.../agents/B-UI/HANDOFF.md` |
| C-STORAGE | `phase03/storage` (created by C) | `phase03/integration` | `.../agents/C-STORAGE/HANDOFF.md` |
| D-PACKAGES | `phase03/packages` (created by D) | `phase03/integration` | `.../agents/D-PACKAGES/HANDOFF.md` |
| F-SERVER | `phase03/server` (created by F) | `phase03/integration` | `.../agents/F-SERVER/HANDOFF.md` |
| E-QA | `phase03/qa` (activated separately) | `phase03/integration` | `.../agents/E-QA/HANDOFF.md` |

No workstream PR targets `main`. A does not create other roles' branches.

## Status vocabulary

PR comment prefixes: `[PH03][<ROLE>][CP-NN]` checkpoint, `[PH03][<ROLE>][CR-NNN]` contract change,
`[PH03][<ROLE>][REQ]`, `[PH03][<ROLE>][BLOCKED]`, `[PH03][<ROLE>][READY-FOR-REVIEW]`, always with the full SHA.
Evidence results: **PASS / FAIL / PARTIAL / BLOCKED / NOT RUN**. A Linux fixture run or a cross-compile is never a
Windows runtime PASS. Task states as in Phase 02.

## Contract change process (unchanged from Phase 02)

1. Consumer posts `[PH03][<ROLE>][REQ]` with the exact declaration and implementation requirement.
2. A assigns `PH03-CR-NNN`, records it in `TASK_BOARD.md` and `DECISION_LOG.md`; additive preferred.
3. A lands the header/root-build change, bumps `BBF_CONTRACT_VERSION` (minor additive), posts the contract SHA.
4. Shared public headers (`include/bbf/**`) and the root build are changed only through an A-owned CR. C and D propose
   declarations; they do not rewrite the shared ABI.

## CI triggers (Phase 03)

| Trigger | Workflow | Notes |
|---|---|---|
| any PR / push | `contracts-v1` | unchanged, no path filter |
| PR to `phase03/integration` or `main` from `phase03/*`, push to `phase03/**` | `phase03-build` Windows x64 release / debug-asserts / stubs | path-filtered to native build inputs; `server/**`-only changes do not trigger it |
| `workflow_dispatch` (`ref`, `heavy`) | `phase03-build` | exact remote head for QA |

Superseded runs of the same ref are cancelled. Backend CI is F-owned and coordinated with A.

PH03-INT01 (2026-12-09) adds `phase03-e2e` (A-owned): PR to `phase03/integration`/`main` touching `include/**`, `src/**`,
`server/**`, `tests/e2e/**` or the build; also `workflow_dispatch` (`ref`). One Linux runner: the real backend (F's
server on loopback: PostgreSQL/RLS, Redis, Celery worker, relay, SeaweedFS over plain HTTP) and the native composition
(`test_e2e_backend`). Linux end-to-end evidence, not Windows evidence. F: the E2E uses only the public API plus the
operator CLI (`invite`), the dev mail capture table and two test-only SQL statements (session revocation, purge floor);
no backend code was changed. OD-3 touched `contracts/v1/SPEC.md` §4.3 (text) and re-pinned its digest in
`CONTRACT_DELTA_P1_P2.sha256`; OD-2 is the coordinated F→C change in `integration/OD2_F1_DELTA.md`.
