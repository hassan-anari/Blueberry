# N-12 bounded comparison — results (PH03-CR002-QA01)

Protocol: `n12/PROTOCOL.md`, committed at `0f6a6dfb39626a26110b08020ab26afeb37cfcc4` before any run. Deviation: S1 is
Linux **aarch64** (see `results/DEVIATIONS.md`). Every run executed once; 80 runs, 80 outcomes kept
(`results/S*/runs.csv`, per-run logs in `results/S*/logs.tar.gz`). B = baseline `53c92ec`, C = candidate `3b77cfb`.
Test = unmodified E suite `qa_e03_n12_validation` (N12-A…G); identical test source in both trees.

| Stratum | Environment | Arm | Runs | Safety held (`bad=0`, `ready_while_other_active=0`) | Liveness failures (`ok=0`) | Suite exit ≠ 0 | Harness (crash/timeout/no marker) | `ok` median (min–max) |
|---|---|---|---|---|---|---|---|---|
| S1 | QA sandbox, Linux aarch64, 2 vCPU, zig/clang Debug (local) | B | 10 | 10/10 | **1/10** | 1 (only N12-C L333 `ok > 0`) | 0 | 2 (0–4) |
| S1 | same | C | 10 | 10/10 | **2/10** | 2 (only N12-C L333) | 0 | 1 (0–4) |
| S2 | GitHub ubuntu-24.04, 4 vCPU Xeon 6975P-C, gcc 13.3 Debug | B | 10 | 10/10 | 0/10 | 0 | 0 | 536.5 (518–545) |
| S2 | same | C | 10 | 10/10 | 0/10 | 0 | 0 | 531 (520–551) |
| S3 | S2 runner pinned to 2 CPUs (`taskset -c 0,1`) | B | 10 | 10/10 | 0/10 | 0 | 0 | 509.5 (490–525) |
| S3 | same | C | 10 | 10/10 | 0/10 | 0 | 0 | 507 (495–541) |
| S4 | GitHub windows-2025, MSYS2 UCRT64 gcc 16.2.0 (locked), Release static | B | 10 | 10/10 | 0/10 | 0 | 0 | 95 (79–115) |
| S4 | same | C | 10 | 10/10 | 0/10 | 0 | 0 | 89.5 (84–169) |

QA workflow run: 48503920295 (S2/S3 job 149004842007, S4 job 149004841225); S1 local, environment in `results/S1/env.txt`
(binary SHA-256 B `3421b6e7…668e`, C `85f66a9b…51e9`).

## Decision per the predeclared rules
1. **Safety: PASS in all 80 runs** (both arms, all strata). No crash, timeout or missing marker in either arm.
2. **Liveness:**
   - S1: C 2/10 vs B 1/10, one-sided Fisher p = 0.50 → **NOT DISTINGUISHABLE at K=10**.
   - S2, S3, S4: 0/10 vs 0/10 → **NOT DISTINGUISHABLE at K=10** (no failure in either arm).
   - Implementer's data (TEST_EVIDENCE §0.4, not QA evidence, not predeclared, pre- and post-fix runs pooled): C 6/13 vs
     B 1/9, one-sided Fisher p = 0.10 → not statistically supported at 0.05 either.
3. **Harness limitation (classification, not a pass):** the N12-C liveness assertion `ok > 0` is a fairness property of a
   4-second window. On machines where one main-thread load takes ~1 s (S1: the whole suite takes ~44 s per process vs
   ~4.1 s on the CI runners), both arms produce only 0–4 successful loads, and `ok=0` occurs in both arms; on the CI
   runners, including the 2-CPU pinned stratum, both arms produce ~500 (Linux) or ~90 (Windows) successful loads with no
   failure. No product cause for a candidate-specific liveness loss was found by reading (`pkg_owner.c` keeps the
   pre-1.5 semantics for every pre-existing call site; see REPORT §Q3). The failing S1 runs remain **FAIL** in the table.

Descriptive only (no test was predeclared on counts): medians are within 1 % on S2/S3; S4 candidate median is ~6 % lower
with overlapping ranges; S1 medians 2 vs 1. These do not support a regression claim and do not exclude a small
throughput difference on a starved machine.

## What this does not establish
- It is not N-12 re-acceptance. E's N-12 (and N-13) re-acceptance on the **combined head** remains mandatory.
- K=10 per arm can only detect large differences; "not distinguishable" is not "no regression".
- The QA recommendation for the criterion itself (separating the liveness assertion from the safety assertion and
  stating its environment) is in `GUARD_AMENDMENTS.md` G-5; the original criterion is unchanged.
