# Phase 02 — task board

A-owned. Updated from remote PRs/handoffs at each A invocation. Exact SHAs live in PR comments and handoffs.

## Gates

| Gate | Status | Evidence |
|---|---|---|
| G0-BOOTSTRAP | **A: READY FOR REVIEW** (pending E independent GO) | executable source `b6e0efc1be17e76dab25fe748ec29d8b5767caf5`, Windows CI [47942131476](https://github.com/hassan-anari/Blueberry/actions/runs/47942131476) PASS; READY comment on PR #11 |
| G1-WORKSTREAM | TODO — starts only after E GO + owner resume | — |
| G2-NATIVE-VISUAL | TODO | — |
| G3-INTEGRATED | TODO | — |

## Umbrella

| Item | Value |
|---|---|
| Umbrella Draft PR | [#11](https://github.com/hassan-anari/Blueberry/pull/11) (Draft, base `main`, do not merge) |
| Integration branch | `phase02/integration` |

## G0 tasks (A)

| ID | Task | State |
|---|---|---|
| A0-1 | Verify main + frozen heads, read freeze/design, source transfer map | READY FOR REVIEW |
| A0-2 | Integration branch + umbrella Draft PR + coordination scaffold | READY FOR REVIEW |
| A0-3 | Production layout + ownership map | READY FOR REVIEW |
| A0-4 | Coordination docs + contracts + handoff | READY FOR REVIEW |
| A0-5 | Compilable skeleton, public headers, stubs, contract tests | READY FOR REVIEW |
| A0-6 | Local build commands + Windows CI workflow | READY FOR REVIEW |
| A0-7 | READY status + E review request | READY FOR REVIEW |

## G1 workstreams (not started; blocked on G0 GO)

| ID | Owner | Scope | Depends on | State |
|---|---|---|---|---|
| A1 | A | host lifecycle, F02 negotiation, jobs/events, trust handshake, logging/paths/disk-full/log rotation, deps closure, footprint, TB-003/004/006/007 | G0 GO | BLOCKED (G0) |
| B1 | B | CUI pin + BB-CUI-001/002, shell, router (route registry from `NAVIGATION_ROUTING.json`), theme resolver, FA/EN, Overview, SET-01, component showcase, icons per PH02-DEC-005, TB-001/002 | G0 GO; settings API (C) | BLOCKED (G0) |
| C1 | C | SQLite WAL store, scope/isolation, revisions, outbox, settings persistence, migrations, recovery (TB-006 part), G12 local | G0 GO | BLOCKED (G0) |
| D1 | D | package manager from PR #9, trust classes, safe ZIP, catalog fixtures, install/remove/rollback, update helper, D01–D05 fixtures, TB-005 | G0 GO; storage API (C) | BLOCKED (G0) |
| E1 | E | independent G0 review; acceptance tests against G0 contract | G0 READY | TODO (owner triggers) |

## Requests (PH02-CR-NNN)

| ID | From → To | Title | Ref | Disposition |
|---|---|---|---|---|
| — | — | none yet | — | — |

## Merge record (integration)

| Candidate | PR | Head SHA | E verdict | Merged SHA / parents |
|---|---|---|---|---|
| — | — | — | — | — |
