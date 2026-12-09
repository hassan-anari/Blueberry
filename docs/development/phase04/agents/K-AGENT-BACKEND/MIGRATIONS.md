# Agent migration line and final chain alignment

| Revision | Down revision (this branch) | Content |
|---|---|---|
| `ag01` | `0005` | conversations, branches, messages (+ context), blocks, message attachments; owner-only FORCE RLS; scope/owner and complete-block immutability triggers |
| `ag02` | `ag01` | runs (one generating run per branch: partial unique index), run events (append-only), steps, tool executions, provider attempts |
| `ag03` | `ag02` | provider runtime controls (kill switch; app role read-only), quota counters, usage reservations |
| `ag04` | `ag03` | memory facts (+ full-text vector), memory revisions (redaction-only guard), summaries, proposals |
| `ag05` | `ag04` | artifacts, artifact revisions (immutability guard) |

All forward-only (`downgrade` raises). Identifiers use the `ag` prefix so they never collide with Phase 03 remediation
revisions (`0006…`). The branch does **not** contain `0006`.

## Required alignment at integration (owner/integrator)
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
