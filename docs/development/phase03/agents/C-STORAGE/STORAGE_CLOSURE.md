# PH03-C03 — C-STORAGE storage closure (remediation and evidence record)

| Item | Value |
|---|---|
| Work item | PH03-C03 storage closure (tracking issue #71 — **not closed** by this work: it carries other combined gates) |
| Branch / Draft PR | `phase03/storage-closure` → `phase03/integration-candidate`, Draft PR #74 |
| Base (exact INT02 candidate) | `ae1ebf1bd69102f6d6ca37c857a4d0865cbc554c` (E-QA guard patch `81d4de6f` is an ancestor, untouched) |
| Binding evidence | independent QA #61 @ `8b99c51f40cd63f7b6ee3cb839306be9b01e0312`, `qa/phase03/combined-integration/delta/DELTA_REVIEW.md` (R1, R3, QA02-F1), probe `qa/phase03/combined-integration/delta/tests/qa_int02_m0007_probe.c` |
| Decisions | P03-D-29 (C-STORAGE acknowledgement + QA02-F1 forward migration, checksums preserved), P03-D-31 (finite combined closure) |
| Executable code SHA | `44ceb89675394af625a2b4e9746de05997317954` (m0008 + tests; later commits on this branch are documentation only) |
| Status | **READY-FOR-TARGETED-STORAGE-DELTA-REVIEW** |

## 1. Ownership review (F-INT-03 / ODR-INT02-06)
Recorded in `HANDOFF.md` § "PH03-C03 C-STORAGE ownership review and acknowledgement". Summary:

| Code | Verified | Result |
|---|---|---|
| `da03137` RevisionRef approvals (`bb_approval_grant_ref`/`check_ref`, `bbf_` wrappers, stub) | one write tx for grant (head rev+sha, non-deleted, non-purged revision meta, trigger-frozen binding re-read equals request); check is one read snapshot; outs cleared; schema >= 6 gate; size gate | accepted, no objection |
| INT02 R1 `980b528` committed-only outs | outs published only after `bb_stg_wend` OK, cleared on rollback/COMMIT failure, error mapped before finalize | accepted; observation: inside a caller tx "committed" = SAVEPOINT released (documented convention) |
| INT02 R3 `8e6a590` m0007 + `bb_conflict_resolve` | single tx, no rebuild, converts only proven `blocked/obsolete` revision-aware rows; schema-dependent statement | accepted; inherited m0006-era gap QA02-F1 fixed by m0008 |

**F-INT-03 closed by C-STORAGE on 2026-12-10** (first and only acknowledgement; no earlier acknowledgement existed), subject to the
targeted independent delta review below.

## 2. QA02-F1 fix — schema step 8
| Item | Value |
|---|---|
| File | `src/storage/migrations/m0008_unknown_exit.h` (sha256 `4821406286489ba41e0d87306a1b36f8c7cc9d9b6cd6a51e873a40c2842d8ea9`) |
| Registry | `{ 8, "0008_unknown_exit", M0008_UP, NULL, NULL, NULL, 0 }` — irreversible (rollback = verified pre-migration backup), FK on |
| Step identity (`step_sum`, recorded in `schema_migration.checksum`) | `c23fa21bc26322697e853f7685995bc32ae6b07ee5055729365f79e5c0952bca` |
| Rule | trigger `pending_operation_unknown_exit`: BEFORE UPDATE OF state, `OLD.state='unknown'` → only `succeeded`, `pending`, `conflict` (or staying `unknown`) |
| Rows rewritten | none |
| Steps 1..7 | header files byte-identical to `ae1ebf1`; recorded checksums pinned in `test_storage_m0008`: 1 `637478cb…56be`, 2 `d0987fc0…f308`, 3 `b1a9419c…0ce7`, 4 `792fa91c…945f`, 5 `8e3ff48a…7a7e`, 6 `b3fc5c60…3038`, 7 `1bfab813…b767` |
| m0006 / m0007 header sha256 | `589bef7a…d8e0` / `6372348c…e708` (unchanged) |
| API / contract | unchanged (no public header, no contracts/v1 change) |

Why every op, not only `op_kind IS NOT NULL`: the Phase 02 outbox has the same `unknown` exit set and no Phase 02 path writes any
other state over `unknown` (`bbf_outbox_fail` requires `in_flight`; reconcile/ack/conflict leave `unknown` only for
succeeded/pending/conflict). The guard also closes detours (`unknown → in_flight|retry_wait|blocked → failed`).

**Not claimed:** the database does not authenticate SQL writers. The triggers are defence in depth inside the documented
application trust boundary; a privileged writer of the file can drop triggers. The QA #61 P-06 observation (two raw steps:
record `no_effect`, then `unknown → pending`) remains accepted at trigger level because it has the shape of legitimate reconcile
evidence; the guarantee for that path is the API (revision evidence required).

## 3. Verification (local Linux x86_64, clang 22.1.8 via zig, SQLite 3.54.1, Debug, BB_ASSERTS, BB_FAULT_INJECTION; non-authoritative)
Isolated test roots only (`stg_env`); no owner database opened or modified.

| Suite @ `44ceb89` | Result |
|---|---|
| `test_storage_m0008` (new) | **279/0** |
| `test_storage_m0007` (pinned to schema 7, unchanged assertions) | 118/0 |
| `test_storage_m0006` (incl. `test_public_od1_od4`, `test_f_int_01`) | 243/0 |
| `test_storage_sync` / `test_storage_outbox` / `test_storage_migrate` / `test_storage_m0005` | 150/0 / 130/0 / 92/0 / 182/0 |
| `qa_int02_storage_boundary_copy` (OD1/OD4 boundary) | 20/0 |
| all 18 `storage`-label CTest suites | 18/18 pass |
| QA #61 probe (unmodified) @ `ae1ebf1` | 8/2 — P-04 FAIL, P-04b FAIL (reproduced QA02-F1) |
| QA #61 probe (unmodified) @ `44ceb89` | 9/1 — P-04 PASS, P-04b PASS; P-00 "store is schema 7" now FAIL by design (store is schema 8) |

`test_storage_m0008` coverage: F1 refusal (P-04 one-statement edge; P-04b no `no_effect` derived; combined labels; detours via
in_flight/retry_wait/blocked; multi-row; API refusal; identity byte-equal; uncertain kept); controls (reconcile applied exact →
succeeded/applied, wrong digest → conflict, not_applied+revision_history → pending/no_effect, not_applied without evidence →
conflict, in_progress/malformed → unknown, superseded+same_effect → failed/same_effect, exact ACK after unknown incl. wrong
rev/digest refusals and raw succeeded refused, legacy reconcile both ways, legacy conflict, in_flight → failed still no_effect,
obsoleted_by_resolution unchanged); upgrades 7→8, 6→8, 5→8 (backup written, sound, older schema; identity and
conflict/approval/revision evidence byte-equal; step checksums pinned; FK clean; integrity ok); failing step rolls back (schema
7, no registry row); interrupted at `storage.migrate.v8.mid` and `.v8.before_commit` (schema 7, rows equal, reopen completes);
downgrade below 8 refused, pre-migration backup restored to schema 7 with identical rows.

**Mutation / negative controls (local, reverted; tree clean afterwards):**
- M1 guard neutralised (`WHEN 0 AND …`, original QA02-F1 behaviour at schema 8): `test_storage_m0008` **253/26** (P-04, P-04b,
  detours, legacy refusal and upgrade refusals all fail; step identity pin also fails).
- M2 legitimate exit removed (`pending` not allowed): **268/11** (reconcile not_applied controls fail) — proves the controls
  detect an over-restrictive fix.
- Restored: 279/0.

Full CTest (126) on this host: 119 pass; the 7 non-passing tests (`qa_e03_n12_validation`, `test_file`, 5 `test_ui_*`
timeouts) do not link the changed storage objects' test hooks and are compared against the unchanged base `ae1ebf1` on the
same host in §3a.

### 3a. Host-environment comparison at base `ae1ebf1`
Same host, unchanged base `ae1ebf1`: `test_file` FAIL (`test_file.c:140` append open, -15), `qa_e03_n12_validation` FAIL
(package host "entry binary changed after verification" / BUSY), `test_ui_shell`, `test_ui_overlay`, `test_ui_idle`,
`test_ui_header` TIMEOUT (300 s); `test_ui_motion` passed at 287 s on the base and timed out on the head run (load-dependent,
right at the limit). These are pre-existing sandbox-host effects (no display, filesystem semantics, CPU contention) in core/UI/
packages suites that this change does not touch; they are not storage regressions. Authoritative results are CI (§4).

## 4. CI (authoritative) — NOT RUN by this work
`phase03-build` / `phase03-e2e` / `phase03-win-e2e` trigger on PRs to `phase03/integration` (and `main`), not to
`phase03/integration-candidate`, and `workflow_dispatch` was not reachable from this session (GitHub REST via the token was
refused through the session proxy; only the GitHub MCP server, which has no Actions tools, was available). **Obligation:** an
owner/integration dispatch of `phase03-build` (Windows x64, MinGW-w64 UCRT64) and the Linux native build on the exact head of this
branch, with `test_storage_m0008`, `test_storage_m0007`, `test_storage_m0006`, `test_storage_sync` in the CI target list
(`.github/workflows/phase03-e2e.yml` lists m0006/m0007/sync only; adding m0008 there is a CI-owner change, not made here).

## 5. Independent-review obligations (targeted storage delta review)
1. m0008 rule vs `state-machines.v1.json` outbox_op `unknown` exits; no rows rewritten; steps 1..7 bytes/checksums.
2. Re-run QA #61 probe P-04/P-04b unmodified at the exact head (P-00 expected to report schema 8).
3. Re-run mutation M1 independently.
4. Confirm the ownership review above (F-INT-03 closure) and the P-06 observation disposition.
5. Windows + Linux CI on the exact head (§4).

## Out of scope (kept)
No API redesign or public contract addition; no CR-002 implementation change; no Agent UI change; no workspace deletion; no
engine activation; no production change; no manual change of owner databases; E-QA guard patch `81d4de6f` intact; no merge, no
force-push.
