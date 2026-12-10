# Deviations from dll13/PROTOCOL.md (recorded; PROTOCOL.md not edited)

1. **D2 and D3 did not execute in QA run 48503920295** (job 149004841533). The D1–D3 step ran under GitHub's default
   `bash -e`; D1 (baseline under ASan) exited non-zero because DLL-13 failed, which ended the step before D2 and D3.
   This is a QA harness defect, not a product result. D1's outcome is kept exactly as produced (`results/D1.log`) and is
   **not repeated**. D2 and D3 — never executed — are executed once each by the follow-up job `dll13-asan-d2d3` on a commit
   marked `[qa-dll13-d2d3-only]`, with the identical build flags and options; every other job is skipped on that commit,
   so no N-12 stratum and no other DLL-13 run is repeated. The candidate binary is rebuilt in the follow-up job; its
   SHA-256 is recorded next to the original job's candidate binary hash for comparison.
2. D4 and D5 (no sanitizer) executed as declared in job `n12-linux` of the same run.
