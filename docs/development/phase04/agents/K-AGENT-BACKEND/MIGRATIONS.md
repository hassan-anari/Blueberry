# Agent migration line and final chain alignment

| Revision | Down revision (this branch) | Content |
|---|---|---|
| `ag01` | `0006` (was `0005` before PH04-K02) | conversations, branches, messages (+ context), blocks, message attachments; owner-only FORCE RLS; scope/owner and complete-block immutability triggers |
| `ag02` | `ag01` | runs (one generating run per branch: partial unique index), run events (append-only), steps, tool executions, provider attempts |
| `ag03` | `ag02` | provider runtime controls (kill switch; app role read-only), quota counters, usage reservations |
| `ag04` | `ag03` | memory facts (+ full-text vector), memory revisions (redaction-only guard), summaries, proposals |
| `ag05` | `ag04` | artifacts, artifact revisions (immutability guard) |

All forward-only (`downgrade` raises). Identifiers use the `ag` prefix so they never collide with Phase 03 revisions.

## Final chain (PH04-K02, integrated)
Since PH04-K02 the branch contains the accepted Phase 03 backend `0bf324da4e08bc46f314657f756604db1c107cfb`
(merge commit `970e9f5`, history not rewritten) and has exactly one head:

```
0001 -> 0002 -> 0003 -> 0004 -> 0005 -> 0006 (qa_remediation) -> ag01 -> ag02 -> ag03 -> ag04 -> ag05   (head)
```

The two edits applied are exactly the ones planned below (`ag01.down_revision = "0006"`; `test_migrated_to_head`
expects `ag05`). No migration body changed.

### Migration evidence (`server/tests/test_k02_migration_chain.py`, `test_f1_bootstrap.py`)
* **Fresh install:** the test database is created empty and upgraded to head; `test_migrated_to_head` asserts `ag05`.
* **Populated 0005 and 0006** (parametrised): data written by the real application through the live API (accounts,
  devices, sessions, tenants, memberships incl. a brand-restricted member, workspaces, brands, entity revisions,
  events, outbox, objects with stored bytes, export / workspace.delete / brand / account-level jobs in several states,
  idempotency records, audit rows, deletion log, purge-queue rows) is copied into a database at exactly `0005` or
  `0006` (that schema's columns only) and upgraded to head by the owner role. Asserted: one `alembic_version` row =
  `ag05`; every pre-existing row byte-identical (md5 over the source schema's columns, all tables); `0006` objects
  present (`storage_purge_queue`, `bb_claim_job`, `bb_exhausted_jobs`, `bb_purge_tenants`, `jobs.result_internal`);
  every new table except the documented content-free exceptions (`agent_provider_controls`, `storage_purge_queue` —
  QA delta D-O1) has ENABLE + FORCE RLS; app-role isolation per account/tenant/brand for jobs, idempotency records and
  objects, nothing visible without an actor, Agent tables empty; the application (app role) reads the migrated jobs and
  runs the queued ones to `succeeded` under the 0006 claim/reaper.
* **Not a supported upgrade source:** a database migrated by the *pre-integration* Agent branch (`0005 -> ag05`
  without `0006`). Alembic would consider it at head and never apply `0006`. No such database exists outside throwaway
  test runs; recreate it (dev data only).

## Planned alignment (historical, applied in PH04-K02)
Phase 03 remediation R1–R5 adds `0006_qa_remediation` (`down_revision = "0005"`), now on `phase03/backend` @
`0bf324da4e08bc46f314657f756604db1c107cfb` (not yet independently closed). Integrating both lines without a change
would give Alembic two heads. The single required edit:

```
server/migrations/versions/ag01_agent_conversations.py:  down_revision = "0006"   # was "0005"
server/tests/test_f1_bootstrap.py::test_migrated_to_head: expected head "ag05"      # remediation expects "0006"
```

No Agent migration touches a table that 0006 changes (`jobs` columns/functions, purge queue, `result_internal`); the
Agent line only adds tables and references `accounts`, `brands`, `objects` (unchanged by 0006). The Agent `agent.run`
jobs are ordinary account-level rows of `jobs`, so 0006's bounded takeovers and exhausted-job reaper apply to them
unchanged; the Agent keeps its own run-level fencing and dispatch bound on top.

### Local pre-integration probe (evidence only, not integration acceptance)
Local throwaway merge of `phase04/agent-backend` @ `18b48087` into `phase03/backend` @ `0bf324d`, with exactly the two
edits above (worktree commit `60f33e9`, never pushed), real PostgreSQL 17 / Redis 8 / SeaweedFS 4.57 TLS (aarch64):
* `server/tests`: **252 passed, 2 skipped** (Phase 03 + remediation + all Agent K1–K6 tests);
* `server/qa_validation/tests` (remediation validation copy of the QA suite): **50 passed**.
This is not CI evidence and does not claim integration acceptance; Phase 04 integration stays blocked until R1–R5 are
independently closed.
