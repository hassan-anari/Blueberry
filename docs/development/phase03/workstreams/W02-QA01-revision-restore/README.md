# PH03-W02-QA01 — Targeted Revision and Restore Acceptance (QA-only)

QA-only Draft PR. **Do not merge.** No fix of the reviewed code, no contract promotion, no shared-baseline merge.

| Input | Value |
|---|---|
| Implementation PR | #81 (`phase03/content-domain-r01-r02`) |
| Executable candidate | `a41b6efd60dc278c90b6a8420205af4d6aefaf68` |
| Documentation head (this branch's parent) | `1d6331b2b89dd742623c33ce586e5563c5756d5e` (docs-only over the candidate) |
| Foundation | `c2572623458c30697067e02d8f22e0acbda2e91a` |
| W01 promoted baseline | `21c995f507a5d31a1eed7c4160638daf6d445de3` (= `phase03/integration`, PR base; CI builds the merge ref = trial merge) |

Added by QA (nothing else changes):

- `tests/storage/test_qa_w02_r01r02.c` (+ one registration line in `tests/storage/CMakeLists.txt`): QN-01..QN-08
- `server/tests/test_qa_w02_r01r02.py`: QS-01..QS-07 (real PostgreSQL, FORCE RLS, alembic 0007 upgrade /
  interruption / recovery / downgrade refusal / older-build refusal, 0001..0006 byte pins)
- `VERDICT.md` (final report `FINAL-CONTENT-DOMAIN-R01-R02-VERDICT`)
