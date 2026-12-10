# N-12 bounded comparison — predeclared protocol (PH03-CR002-QA01)

Status: **PREDECLARED**. This file is committed and pushed *before* any comparison run is started. Its commit SHA is the
protocol identity; results recorded later must cite it. Nothing below may be changed after the first run; any deviation is
recorded as a deviation, never by editing this file.

## Question
Does the CR-002 candidate (`3b77cfba37d236c4055ce865f5cb4facef78556a`) change the safety or the liveness of the
independent N-12 stress case N12-C (`tests/qa_validation/e03/qa_e03_n12.c`, E-owned, unmodified) compared with the
CR-002 baseline (`53c92ece608eb7f738f68d88b36776b9f46b3aa9`, the design head #64 branched from)?
The implementer reported (TEST_EVIDENCE §0.4): Linux 2-vCPU, liveness failure (`ok=0`) in 6/13 candidate runs vs
1/9 baseline runs, safety held in every run.

## Arms and matching
- Arm B = baseline `53c92ec`, arm C = candidate `3b77cfb`. The QA test source `qa_e03_n12.c` is byte-identical in both
  trees (verified: `git diff 53c92ec 3b77cfb -- tests/qa_validation` touches only `tests/acceptance/qa_abi.c`).
- Same machine, same job, same compiler and flags, same build type, the same unmodified test executable target
  `qa_e03_n12_validation` built from each tree; runs interleaved in one session.
- Order: fixed ABBA pairs (pair i odd: B then C; pair i even: C then B) to balance drift and warm-up.
- Each run: one process, fresh fixture root (the test derives it from its PID), `timeout 300`, stdout/stderr and exit code
  kept. **No run is repeated, discarded or replaced**; a crash, timeout or missing marker is recorded as that outcome.

## Environments (each bounded, each a separate stratum; never pooled with another)
| Stratum | Machine | Build | K per arm |
|---|---|---|---|
| S1 | QA sandbox, Linux x64, 2 vCPU, 7 GB (the same class as the implementer's "Linux 2-vCPU") | zig cc 0.17.1 (clang 22.1), Debug, `BB_WERROR=OFF`, `BB_FETCH_DEPS=ON` | 10 |
| S2 | GitHub `ubuntu-24.04` (QA workflow), whole runner | gcc (runner default), Debug, no sanitizers, `BB_WERROR=ON` | 10 |
| S3 | same S2 job, pinned to 2 CPUs (`taskset -c 0,1`) | same binaries as S2 | 10 |
| S4 | GitHub `windows-2025` MSYS2 UCRT64 with the locked toolchain of phase03-build (`tools/ci/msys2-ucrt64.lock`), its release flags (`-DBB_FETCH_DEPS=ON -DBB_ASSERTS=OFF -DBB_FAULT_INJECTION=OFF`, Release, static link) | gcc UCRT64, Release | 10 |

S2–S4 run once, in the single QA workflow run started by the checkpoint that adds the workflow. If the runner fails
before any test run (infrastructure), the workflow may be re-dispatched once and that is recorded; once any N-12 run has
produced output, the stratum is final.

## Outcomes per run (parsed from the unmodified test output)
- `safety_ok` = the N12-C line has `bad=0` **and** `ready_while_other_active=0`.
- `live_ok` = the N12-C line has `ok>0`.
- `suite_rc` = exit code of `qa_e03_n12_validation` (all N12 cases A–G); failing check names kept.
- harness outcome: `CRASH` (signal / 0xC0000005), `TIMEOUT`, `NO-MARKER` (N12-C line missing).
- also recorded: `ok`, `busy`, `refused`, pkg `ops`, wall time.

## Decision rules (fixed now)
1. **Safety**: any run in any stratum/arm with `bad>0` or `ready_while_other_active>0` → SAFETY FAIL for that arm.
   A crash or timeout in arm C that does not occur in arm B is a finding (harness or product) and is investigated by
   reading, not by re-running.
2. **Liveness**: per stratum, liveness failures f_B/K and f_C/K. One-sided Fisher exact test (C worse than B).
   - p < 0.05 and f_C > f_B → **LIVENESS REGRESSION (statistically supported) in that stratum**.
   - otherwise → **NOT DISTINGUISHABLE at K=10** (never reported as "no regression").
   The implementer's 6/13 vs 1/9 is evaluated with the same test as reported data (not re-labelled as QA evidence).
3. **Harness limitation**: the N12-C liveness assertion (`ok>0` in a 4 s window while a worker holds the owner almost
   continuously) depends on scheduler fairness; a liveness failure is classified as a harness/scheduling outcome unless
   (a) it is statistically supported as a regression (rule 2) or (b) a product cause is identified by code reading.
   Classification never turns a failure into a pass: every failing run stays FAIL in the tables.
4. Authoritative N-12 acceptance stays with E on the combined head (mandatory later gate). This comparison is
   decision input only.
