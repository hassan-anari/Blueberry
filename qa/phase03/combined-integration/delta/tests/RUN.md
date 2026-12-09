# PH03-INT-QA02 delta checks — how to run

E-QA owned, not part of the product build. Deliberately outside `qa/phase03/combined-integration/tests/**` so pushing
them does not re-trigger the PH03-E-QA-INT01 Windows workflow (which pins the `d9d12f0` tree and keeps its preserved
OD1-05 failure as history).

Build the candidate once (Linux, as run by E-QA):
```
git checkout 5382803f9ccf28b11e01c0cba7bfa5a22b523f7d
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DBB_FETCH_DEPS=ON -DBB_ASSERTS=ON -DBB_FAULT_INJECTION=ON \
      -DBB_BUILD_TESTS=ON -DBB_SOURCE_SHA=5382803f9ccf28b11e01c0cba7bfa5a22b523f7d
cmake --build build
```

| File | Compile like | Link like | Expected on `5382803` |
|---|---|---|---|
| `../../tests/qa_int_storage_boundary.c` (original PH03-E-QA-INT01 source, unmodified) | `tests/storage/test_storage_sync.c` object | `tests/storage/test_storage_sync` (swap the object) | 20 PASS / 0 FAIL (OD1-05 now PASS) |
| `qa_int02_od10_gate.c` | `tests/ui/test_ui_workspace.c` object flags, plus `-DQA_OLD_SIZEOF=<sizeof(bbf_ui_account_ops) built from the d9d12f0 header>` (72 on LP64) | `tests/ui/test_ui_workspace` (swap the object) | 14 PASS / 0 FAIL |
| `qa_int02_m0007_probe.c` | `tests/storage/test_storage_m0007.c` object | `tests/storage/test_storage_m0007` (swap the object) | 8 PASS / 2 FAIL — P-04 and P-04b are the preserved finding QA02-F1 (by design, like OD1-05 was) |

Use `ninja -t commands <target>` for the exact compile and link lines and replace the source/object paths.
Markers: `QA-OD10 <id> PASS|FAIL`, `QA-M7 <id> PASS|FAIL`, `QA-M7-OBS …` (observations), `QA-SUMMARY suite=… pass=N fail=M`.

Guard update replay (`../evidence/guard/`): PostgreSQL 17 with `server/docker/postgres-init.sql` on 127.0.0.1:5432, Redis
on 6379, server lock installed in a venv, then from `server/`:
`NO_PROXY=127.0.0.1,localhost python -m pytest -v "qa_validation/tests/test_qa_contract_compat.py::test_delta_is_exactly_the_pinned_files"`
before and after `git apply ../evidence/guard/guard_update.patch`; the four negative controls are scratch commits (never
pushed) described in DELTA_REVIEW.md §R3.4.
