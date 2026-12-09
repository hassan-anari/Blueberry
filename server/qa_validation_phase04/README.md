# PH04-K03 validation copy of the independent Phase 04 Agent QA suite

**Source:** `qa/phase04/agent-backend/tests/` of PR #45 (`phase04/qa-agent-backend`) at
`cf2881f27d2ae35780341e1f3e2e54220991f96f`. The QA branch and its REVIEW/HANDOFF are **not modified**. This directory
is the implementation side's validation copy for RK-5. It runs in `.github/workflows/qa-phase04-agent-backend-validation.yml`
(same pinned services as the QA workflow, `xfail_strict=true`, exactly 45 passed, no XFAIL/XPASS/SKIPPED). It is not
part of `server-ci` (`testpaths = tests`).

The copy is byte-identical to the source except for these changes, each marked `VALIDATION COPY` in the file.
`python3 server/qa_validation_phase04/provenance.py` reverses them and checks every file against its source SHA-256
(`PROVENANCE.json`). No assertion, fixture or parameter is changed.

| File | Change | Why |
|---|---|---|
| `conftest.py` | `parents[4]` → `parents[3]` | The copy sits one directory shallower. Path only. |
| `test_qa_k1_k2.py::test_k2_restart_after_crash_while_waiting_for_provider_completes` | strict xfail QA-K-F1 removed | RK-1: attempt numbers come from durable state |
| `test_qa_k1_k2.py::test_k2_repeated_worker_crash_ends_run_terminal` | `xfail(ALIGNED, strict)` QA-K-F2 removed | RK-2: closed by PH04-K02 `83ce4c9` (`on_exhausted`), revalidated unchanged |
| `test_qa_k1_k2.py::test_k2_job_center_cancel_does_not_strand_the_run[queued]`, `[running]` | strict xfail QA-K-F4 removed (one parametrised marker = 2 instances) | RK-3: Job Center cancel propagates to the run |
| `test_qa_k4.py::test_k4_budget_drops_old_history_before_approved_facts` | strict xfail QA-K-F3 removed | RK-4: priority-ordered context fitting |

QA reference: on the aligned candidate `34e3f80` the source suite gave 40 passed + 5 xfail(strict). Expected here: 45
passed, 0 xfailed, 0 xpassed, 0 skipped.
