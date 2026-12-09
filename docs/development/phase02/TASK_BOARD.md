# Phase 02 — task board

A-owned. Updated from remote PRs/handoffs at each A invocation. Exact SHAs live in PR comments and handoffs.

## Gates

| Gate | Status | Evidence |
|---|---|---|
| G0-BOOTSTRAP | **ACCEPTED** — E G0-GO + owner GO on `0b499421cc89db648535dce2583aa41826ffb998` (E CI [47943656034](https://github.com/hassan-anari/Blueberry/actions/runs/47943656034)) | executable source `b6e0efc1be17e76dab25fe748ec29d8b5767caf5`, Windows CI [47942131476](https://github.com/hassan-anari/Blueberry/actions/runs/47942131476) PASS; READY comment on PR #11 |
| G1-WORKSTREAM | **INTEGRATED** | A #13/#26, C #15, D #16, QA #12/#25/#27 merged into `phase02/integration`; B #14 and QA #29 merged into `phase02/final-candidate` (Draft PR #28) |
| G2-NATIVE-VISUAL | **FOLDED INTO G3** | UI PR #14 evidence on the final candidate (21/21 screenshots, 9/9 UIA walks, owner qualitative review); next-cycle polish in [NEXT_VERSION_UI_BACKLOG.md](NEXT_VERSION_UI_BACKLOG.md) |
| G3-INTEGRATED | **ENGINEERING FOUNDATION ACCEPTED** (PH02-DEC-028); full frozen acceptance INCOMPLETE with owner-scheduled obligations ([register](PHASE02_DISPOSITION_REGISTER.md)); production release NOT authorized. E: CR-004 GO, engineering GO, full NO-GO. Closure candidate on Draft PR #28, awaiting owner merge approval | [`G3_HANDOFF.md`](G3_HANDOFF.md) (31-row accounting, NOT RUN list, final CI) |

## Umbrella

| Item | Value |
|---|---|
| Umbrella Draft PR | [#11](https://github.com/hassan-anari/Blueberry/pull/11) (Draft, base `main`, do not merge) |
| Integration branch | `phase02/integration` |

## G0 tasks (A)

| ID | Task | State |
|---|---|---|
| A0-1 | Verify main + frozen heads, read freeze/design, source transfer map | ACCEPTED |
| A0-2 | Integration branch + umbrella Draft PR + coordination scaffold | ACCEPTED |
| A0-3 | Production layout + ownership map | ACCEPTED |
| A0-4 | Coordination docs + contracts + handoff | ACCEPTED |
| A0-5 | Compilable skeleton, public headers, stubs, contract tests | ACCEPTED |
| A0-6 | Local build commands + Windows CI workflow | ACCEPTED |
| A0-7 | READY status + E review request | ACCEPTED |

## G1 workstreams

| ID | Owner | Scope | Depends on | State |
|---|---|---|---|---|
| A1 | A | F-02 URL policy (first), F-03/F-07 assert + Windows ABI asserts, PF-03 toolchain pin, F-05/F-06; platform port, jobs/events (condvar), host lifecycle + trust gate hook, logging/rotation, paths/disk-full/temp cleanup, Monocypher Ed25519, deps lock build, footprint; TB-003/004/006/007 | G0 GO | **A1 INTEGRATED** — PR #13 `e3de6c7` → integration `f7d700e` (run 47968565188 PASS). A2 follow-up (CR-001, F-08…F-12, B/C enablement): IN REVIEW on `phase02/core` |
| B1 | B | CUI pin + BB-CUI-001/002 (PF-04), shell, router, theme resolver, FA/EN, Overview, SET-01, showcase, icons per PH02-DEC-005, TB-001/002 | G0 GO; settings API (C) | STARTED BY OWNER |
| C1 | C | SQLite WAL store, scope/isolation, revisions, outbox, settings persistence, migrations, recovery | G0 GO | STARTED BY OWNER |
| D1 | D | package manager, trust classes (F-04), safe ZIP, catalog fixtures, install/remove/rollback, update helper; depends on A1 F-02 fix | G0 GO; A1 F-02; storage API (C) | NOT STARTED (owner starts D when available) |
| E1 | E | acceptance tests against contract v1.0.0; review of each candidate head | G0 GO | suite INTEGRATED (PR #12 `9db2c99` → `389e203`, run 47969125258 PASS) |

## QA findings (G0 verdict) — disposition

| ID | Sev | Owner | Disposition | State |
|---|---|---|---|---|
| F-01 | P1 | A | `PROGRESS_REGISTER.md` maps all 31 phase-2 inventory rows | READY FOR REVIEW |
| F-02 | P1 | A | URL policy: reject UNC/device/`//` paths, strict bracket host; first A1 item | READY FOR REVIEW (`a652b05`; test_url_policy 37 cases) |
| F-03 | P1 | A | assert-enabled (Debug) CTest job in CI | READY FOR REVIEW (debug-asserts job; off-thread assert fires) |
| F-04 | P1 | D (A contract) | production trust restriction; contract note via PH02-CR when D starts | TODO (D) |
| F-05 | P2 | A | predicate vs status conventions documented in `contracts/README.md` | READY FOR REVIEW |
| F-06 | P2 | A | INTEGRATION_PLAN aligned to `--version`/`--status` | DONE (this commit) |
| F-07 | P1 | A | Windows LLP64 static asserts for ABI structs | READY FOR REVIEW (test_abi_layout, Windows build) |
| PF-03 | P1 | A | MSYS2 toolchain pinning (archived package URLs + SHA-256) | READY FOR REVIEW (DEC-010 lock) |
| PF-04 | P1 | B | CUI patch vendoring + strict apply | TODO (B1) |

## Requests (PH02-CR-NNN)

| ID | From → To | Title | Ref | Disposition |
|---|---|---|---|---|
| — | — | none yet | — | — |

## Merge record (integration)

| Candidate | PR | Head SHA | E verdict | Merged SHA / parents |
|---|---|---|---|---|
| — | — | — | — | — |

## A2 follow-up (owner instruction 2026-12-08)

| ID | Item | State |
|---|---|---|
| F-08 | strict canonical SemVer (P1, before D1 GO) | IN REVIEW (CR-001) |
| F-09 | mapped network drives refused | IN REVIEW |
| F-10 | MSYS2 base reproducibility (pinned installer + recorded base) | IN REVIEW |
| F-11 | CI failure diagnostics in console + artifact | IN REVIEW |
| F-12 | version label `0.2.0-ph02.dev` | IN REVIEW (CR-001) |
| B REQ-1/2/3, C CR-C-01..04 | enablement + contract v1.1.0 | IN REVIEW (see contracts/INTEGRATION_ENABLEMENT.md on the PR) |
| B REQ-4 | CUI UIA/IME plan (P0, not waived) | PLAN PUBLISHED; B implements |
| B REQ-5 | UI settings keys | REVIEWED; C implements |
