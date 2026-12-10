# Owner close-wait probe — predeclared protocol (PH03-CR002-QA01, Q3)

Status: **PREDECLARED** (committed with the job that runs it; not edited afterwards).

Probe: `qa_owner_close_wait.c` (QA-owned). Cases CW-1 (main thread closes while a job thread holds the package-manager
owner for 300 ms after close started), CW-2 (same, close from a worker thread), CW-3 (CW-1 plus a second job thread
waiting for the owner). PASS = close returned no earlier than 240 ms (300 − 60 slack), the holder completed its leave,
and the waiter returned `BBF_OK` or `BBF_E_ARG` (closed), with no crash.

Sensitivity (mutation) check: the same probe linked against `src/packages/pkg_owner.c` from `d7cfd43` (the pre-fix
revision: `enter_mode(pm, 1)` = 1 ms bound) in a scratch copy of the candidate tree. Expected: fixed = PASS on every
case, pre-fix = FAIL on CW-1/CW-2 (close returns after one 50 ms bounded-wait slice). A pre-fix PASS means the probe is
not sensitive and its fixed-PASS is not evidence.

Build: a **scratch copy** of the exact candidate tree (`3b77cfb`) with one appended QA line in the copy's
`tests/qa_validation/e03/qa_targets.cmake` (`qa_val_test(qa_owner_close_wait …)`); nothing is committed to any
reviewed path. Platforms: Windows x64 (windows-2025, locked UCRT64, release flags) and Linux x64 (ubuntu-24.04, gcc
Debug). Each binary runs exactly once. QA-local pre-check (Linux aarch64, zig/clang; not x64 evidence): fixed 3/3 PASS
(~301 ms), pre-fix 3/3 FAIL (~50 ms) — recorded in `results/local-aarch64.txt`.
