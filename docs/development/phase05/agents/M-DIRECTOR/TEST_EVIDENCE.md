# M-DIRECTOR — test evidence (PH05-M01)

Status vocabulary per AGENTS.md: PASS / FAIL / PARTIAL / BLOCKED / NOT RUN. Windows x64 CI results are recorded below
once the run on the exact executable source SHA completes; local results are development evidence only.

## Windows x64 CI (workflow `phase05-director.yml`)
PENDING — first run on the CP-06 source checkpoint (see HANDOFF.md for SHA, run ID, artifacts).

## Local development evidence (Linux x86_64 gcc, Xvfb + Mesa llvmpipe) — NOT acceptance
| Suite | Result |
|---|---|
| `dir_tests` | 96 PASS / 0 FAIL |
| `validate_outputs.py` (contract schemas, hash-pinned toolchain versions) | 49 PASS / 0 FAIL |
| `dir_interact` (30 frames) | 25 PASS / 0 FAIL; 1280x720 viewport p50 16.0 ms / p95 16.6 ms (62.9 fps); idle 2 s 0.04 ms CPU |
| `dir_gpu_harness` fake backend: missing, incompatible, precheck_fail, create_fail, render_fail, ok, hang | all PASS; stall detected at 1531 ms with 1500 ms timeout, CPU fallback 20 ms, abandoned thread cleaned up |
| `dir_gpu_harness` REAL R3D backend on Xvfb/llvmpipe (3 cycles) | 11 PASS / 0 FAIL; 6.0 fps continuous no-input (software GL), close during render 1668 ms (bounded by 8000 ms) |
| `check_packages.py` + `dir_pkg_smoke` (with packs, CPU-only without packs) | PASS |
