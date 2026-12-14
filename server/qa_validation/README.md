# PH03-F02 validation copy of the independent QA suite

**Source:** `qa/phase03/backend/tests/` on `phase03/qa-backend` (PR #40) at
`57a41c7dd3eea6a740acf44c2d5f1a69f402ea0e`. The independent review branch is **not modified**. This directory is the
F-BACKEND validation copy that the owner's acceptance asks for. It is run by `.github/workflows/qa-phase03-backend-validation.yml`
(same pinned services as the QA workflow, `xfail_strict=true`). It is **not** part of `server-ci`, whose testpaths are
`tests/`.

The copy is byte-identical to the source except for the changes below. Each one is marked in the file with
`VALIDATION COPY`. No assertion is weakened. `git diff 57a41c7:qa/phase03/backend/tests HEAD:server/qa_validation/tests`
shows every change.

| File | Change | Why |
|---|---|---|
| `conftest.py` | `parents[4]` → `parents[3]` | The copy lives one directory shallower. The path change only. |
| `test_qa_jobs_storage_fencing.py` | 5 `@pytest.mark.xfail(strict=True, …)` markers removed: QA-F1, QA-F2 ×2, QA-F3 and QA-F5 | Fixed by R1, R2, R3 and R5. The assertions are unchanged and now pass as ordinary assertions. |
| `test_qa_p1_p2.py` | The QA-F4 xfail marker removed | Fixed by R4. The assertion is unchanged. |
| `test_qa_p1_p2.py::test_p1_signature_cannot_be_retargeted_to_another_export` | Both object keys now come from `lifecycle.export_key()` (the committed key), not the old fixed `exports/<job>.json` layout | R1 stores exports under per-attempt keys. The property under test is the same: a signature cannot be retargeted to another account's export. |
| `test_qa_migration_0005_populated.py`, fixture `on_mig_db` | Runs `alembic upgrade head` (0005 → 0006) before the application code runs on the populated database | The current code needs schema 0006. All 0004 → 0005 checks still run on the 0005 schema exactly as in the original. |
| `test_qa_migration_0005_populated.py::test_historic_queued_workspace_delete_runs_after_upgrade` | The recorded QA-O2 behaviour is replaced by the approved remediation: the historical `wsdel_cancelled` record is **kept** and pollable, and brand jobs are still removed | QA-O2 remediation approved by the owner. The original assertions are quoted in the comment. |
| `test_qa_contract_compat.py` (PH04-AB-INT03 E-QA adaptation) | `AGENT_1_1_0` admits the 10 files of the accepted Agent 1.1.0 delta by name and exact SHA-256 (the accepted inventory, PR #67 `5218271a`, QA05 #92 ACCEPTED); `test_new_operation_is_additive` admits exactly the four Agent operations at their exact path and method (60 → 64); new `test_agent_schema_is_additive_1_1_0`; 18 negative controls (unadmitted/edited/removed file, unadmitted/moved/removed operation, info.version, non-additive schema) | Owner-chosen scoped adaptation (PR #116). Every earlier assertion is kept unchanged; the four paths already admitted by name are now also digest-pinned, which tightens the guard. |

Before the fixes, on the reviewed candidate `5b9668c`: 44 passed and 6 strict xfails. Expected on the remediated
revision: 50 passed, 0 xfailed, 0 xpassed (PH04-AB-INT03: 50 + 1 + 18 = 69 passed).
