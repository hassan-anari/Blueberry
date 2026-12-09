# Phase 02 — coordination

A-owned. Durable coordination lives in this repository and PR comments, never in a private chat transcript.
The owner starts and resumes every role manually; no role runs continuously or triggers another.

## Current gate

| Field | Value |
|---|---|
| Gate | **G1-WORKSTREAM ACTIVE** — G0-GO accepted by E (verdict on `0b499421cc89db648535dce2583aa41826ffb998`) and by the owner, 2026-12-08 |
| Baseline | `main@dc5f72968cca36cfa4dddab76f097c0c2eb1bc1e` |
| Integration branch | `phase02/integration` |
| Umbrella PR | [#11](https://github.com/hassan-anari/Blueberry/pull/11) (Draft, base `main`, never merged by A) |
| Contract | **v1.0.0** — `include/bbf/bbf_contract.h`; contract SHA `b6e0efc1be17e76dab25fe748ec29d8b5767caf5`, reviewed integration baseline `0b499421cc89db648535dce2583aa41826ffb998`. Any `include/bbf/**` change needs E re-review before integration |
| Ownership | `OWNERSHIP.md` (seed files in B/C/D paths transferred to their owners at G0 GO) |
| Scope register | `PROGRESS_REGISTER.md` (F-01) |
| QA | E verdict `docs/development/phase02/qa/G0_VERDICT.md` on `phase02/qa` (PR #12) |
| Source transfer | `SOURCE_TRANSFER_MAP.md` |
| Decisions | `DECISION_LOG.md` |
| Build / CI | `BUILD.md`, `.github/workflows/phase02-build.yml` |

## Branches and PRs

| Role | Branch | PR base | Handoff |
|---|---|---|---|
| A-CORE | `phase02/core` (created by A at G1 start from `0b49942`) | `phase02/integration` | `docs/development/phase02/agents/A-CORE/HANDOFF.md` |
| B-UI | `phase02/native-ui` (created by B) | `phase02/integration` | `.../agents/B-UI/HANDOFF.md` |
| C-STORAGE | `phase02/storage` (created by C) | `phase02/integration` | `.../agents/C-STORAGE/HANDOFF.md` |
| D-PACKAGES | `phase02/packages` (created by D; D not started yet — owner starts D when available) | `phase02/integration` | `.../agents/D-PACKAGES/HANDOFF.md` |
| E-QA | `phase02/qa` (created by E) | `phase02/integration` | `.../agents/E-QA/HANDOFF.md` |

A does not create B/C/D/E branches. No workstream PR targets `main`.

## Status vocabulary

- Role status comments: `[PH02][<ROLE>][CHECKPOINT|READY|BLOCKED|DONE] <title>` with the full SHA.
- Requests: `[PH02][REQ|ACK|RESOLVED|BLOCKED|READY][FROM=<ROLE>][TO=<ROLE>] <title>` in the format below, one
  thread per dependency, on the umbrella PR when issues are unavailable.
- Evidence results: **PASS / FAIL / PARTIAL / BLOCKED / NOT RUN**. A stub, fixture or Linux compile is never a
  Windows runtime PASS.
- Task states on the board: `TODO`, `IN PROGRESS`, `READY FOR REVIEW`, `CHANGES REQUESTED`, `ACCEPTED`,
  `MERGED`, `BLOCKED`, `DEFERRED`.

```
[PH02][REQ|ACK|RESOLVED|BLOCKED|READY][FROM=B-UI][TO=A-CORE] <short title>
Ref: <branch>@<full SHA>; PR/issue link
Need: <specific interface, behavior, or missing evidence>
Impact: <affected consumer, tests, ownership>
Proposed: <minimal compatible change / temporary independent work>
Acceptance: <test or evidence>
```

## Contract change process

1. Consumer posts `[PH02][REQ]` with exact header/function and a proposed additive change.
2. A assigns `PH02-CR-NNN`, records it in `TASK_BOARD.md`, decides (additive preferred).
3. A lands the header change on integration, bumps `BBF_CONTRACT_VERSION` (minor for additive, major for breaking),
   posts the new contract SHA. Breaking changes require all affected owners + E before integration.
4. Owners merge updated integration into their branch normally (never force-push).

## CI triggers

| Trigger | Job | Notes |
|---|---|---|
| `pull_request` to `phase02/integration` | `windows-x64` cheap gate | path-filtered to build inputs |
| `push` to `phase02/integration` | `windows-x64` cheap gate | path-filtered |
| `workflow_dispatch` (input `ref`) | `windows-x64` (+ `heavy` when `heavy=true`) | for E or A on an exact remote head |

Heavy tests (soak, lifecycle cycles, footprint) are a separate job, only on dispatch. No required checks are
configured in repository settings (owner decision); G-gate evidence names the exact run.
