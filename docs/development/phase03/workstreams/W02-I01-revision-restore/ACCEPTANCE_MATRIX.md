# PH03-W02-I01 — Acceptance matrix (R-01/R-02 exact revision and safe restore)

Status values: PASS (executed, evidence named), PARTIAL, NOT RUN, N/A (with reason). Local = Linux aarch64 sandbox,
GCC 14, Debug + BB_ASSERTS + BB_FAULT_INJECTION, real SQLite 3.54.1 (locked); server = PostgreSQL 17 + Redis local,
Python 3.12, hash-locked requirements. Windows CI results are recorded in HANDOFF.md per exact SHA.

Native suite `tests/storage/test_storage_revision.c` (ids below = its section prefixes); server suite
`server/tests/test_w02_revision_restore.py` (SR-*). Shared vectors: `tests/storage/fixtures/revision_restore_vectors.json`
(generator `gen_revision_restore_vectors.py`), executed by BOTH suites.

| # | Requirement (task / #79 / #78 B-07, B-08) | Native evidence | Server evidence | Status |
|---|---|---|---|---|
| 1 | Exact historical read keyed by entity identity + rev + SHA-256 (rev alone never resolves) | RD-01, RD-02, PUB | SR-RD (`get_revision_exact`) | PASS (local) |
| 2 | Truthful state: available / unavailable / purged / tombstone / mismatched; mismatched payload never returned | RD-02, RD-05 (BBF_E_VERIFY), RD-06 | SR-RD | PASS (local) |
| 2a | Data verbatim incl. unknown members (native) | RD-01 (`x_future` member) | N/A: server schema forbids unknown members | PASS (local) |
| 2b | Acknowledgement never guessed (true/false/null) | RD-01 false, RS-07 true on the ACKed chain | server revisions are authoritative (always true) | PASS (local) |
| 3 | Restore against explicitly supplied exact base; stale base (rev or digest) refused, nothing written, no outbox op | RS-01, CC-01, VEC | SR-RS, SR-VEC | PASS (local) |
| 4a | Immutable fields protected (merge.v1 immutable_fields must be equal, else refused) | VEC V6 `immutable_differs` | SR-VEC V6 | PASS (local) |
| 4b | Stage-controlled fields (`/stage`, `/legacy_status`) kept from the base head | VEC V1–V4, RS-03, UN-02 | SR-VEC, SR-RS, SR-UN | PASS (local) |
| 4c | Kinds whose lifecycle is not a document restore refused (workspace, brand, approval) | RS-02 | SR-RS | PASS (local) |
| 5 | New revision with actual provenance (source rev/sha, base rev/sha, actor, kept fields, op id) in the same transaction; provenance immutable and reference-checked | RS-03, MG-04, AT-01 | SR-RS (append-only, forged insert refused), SR-PG | PASS (local) |
| 5a | No equal-digest approval rebinding (OD-RU-01); approval rows untouched | RS-04, RS-05 | N/A on server baseline (approvals are plain entities; restore never writes them) | PASS (local) |
| 6 | Compare-and-apply primitives for safe Undo (`head_check`, `undo` with applied + expected previous) | RD-04, UN-01..UN-07, PUB | SR-UN | PASS (local) |
| 7 | Refuse when target changed since the applied result, incl. undo of a create; delete never undone | UN-03, UN-04, UN-06, UN-07 | SR-UN | PASS (local) |
| 8 | Concurrent writes: second handle / two processes / threads on the same base → exactly one commit | CC-01, CC-02 (2 processes) | SR-CC (4 threads) | PASS (local) |
| 9 | Atomicity: crash inside restore transaction leaves nothing | AT-01 (crash point `storage.restore.after_revision`) | transactional by construction (one scoped tx); not crash-tested | PASS native / PARTIAL server |
| 10 | Scope: tenant / workspace / brand isolation | RD-03 (other brand FORBIDDEN, other workspace NOT_FOUND, workspace scope ARG), RS-02, UN-01 | SR-RD (other tenant not_found), SR-AZ (brand-restricted not_found, RLS on provenance) | PASS (local) |
| 11 | Permissions | N/A native: storage has no actor authority on the baseline (P-01 is the next slice); `actor` is recorded, not authenticated | SR-AZ: viewer/reviewer forbidden, editor allowed, stranger not_found | PASS server / N/A native |
| 12 | Purged payload | RD-06 (retention purge), RS-08 | SR-RD (purge_payloads), SR-PG | PASS (local) |
| 13 | Migrations m0001–m0008 and alembic 0001–0006 untouched; new forward step only | MG-01..MG-03 (checksums 1..8 equal before/after, step 9 pinned, interrupted v9.mid/before_commit, schema gate) | test_f1_bootstrap head 0007 + RLS coverage | PASS (local) |
| 14 | Parity C ↔ Python | VEC (JCS digests incl. Persian text, results, kept fields) | SR-VEC (same file) | PASS (local) |
| 15 | No regression of existing suites | local: all 20 storage suites, UI/qa subsets pass; `test_file` fails in this sandbox only (platform append under the sandbox FS, unrelated, see HANDOFF) | local: all server files pass except S3-dependent tests (no SeaweedFS locally: skipped / 1 connection-refused failure) | PASS (CI; local sandbox gaps are environment-only) |
| 16 | Windows CI on exact candidate SHA | phase03-build push run 48561929829 on `a41b6ef`: release 141/141, debug-asserts 141/141, stubs 65/65 | server-ci (PR merge ref, tree-identical) 178 passed | PASS |
| 17 | Interface additions isolated and documented, no contract version bump | INTERFACE_DELTA.md + isolated commit `1a726d8`; header self-containment test; stub test | wire delta proposed only | PASS |
| 18 | Agent caller requirements documented, no Agent code | AGENT_CALLER_REQUIREMENTS.md | — | PASS |
