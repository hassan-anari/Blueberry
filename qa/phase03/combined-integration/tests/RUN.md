# E-QA boundary checks — how to run

`qa_int_storage_boundary.c` textually includes the accepted `tests/storage/test_storage_sync.c` (its `main` renamed) to
reuse the storage harness helpers; nothing in the product or the accepted tests is modified.

Linux (as run by E-QA on the candidate tree, Debug + BB_ASSERTS + BB_FAULT_INJECTION, test hooks):
```
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DBB_FETCH_DEPS=ON -DBB_ASSERTS=ON -DBB_FAULT_INJECTION=ON -DBB_BUILD_TESTS=ON
cmake --build build
# compile with the exact flags ninja uses for tests/storage/test_storage_sync.c, link with its exact link line
# (swap the object), see .github/workflows/qa-phase03-combined-integration.yml for the scripted form
```
Markers: `QA-INT <id> PASS|FAIL`, `QA-SUMMARY suite=qa_int_storage_boundary pass=N fail=M`.
Expected on `7ab4fbf`: 19 PASS, 1 FAIL (`OD1-05`, finding F-INT-01) — a preserved implementation defect, not a harness error.
