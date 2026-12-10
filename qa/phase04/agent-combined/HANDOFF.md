# PH04-AB-QA03 — Final combined Agent product acceptance — HANDOFF

Owner: E-QA (independent). Branch `phase04/qa-agent-combined` (from PR #67 records head `4710517`). QA-only: no
implementation edits, no merge, no live provider, no signing, no deployment.

## Frozen inputs
- Candidate (executable) `e28d3307f6b7a9254b90aaacabbc882fd0e08f4f`; records head `4710517f0a8d83ea10e77b813ccadbd175fbbbb0` (PR #67)
- QA #72 `b2279be`, QA #70 `caa985e`, PR #76 (records `161fa36`, incorporated by `c2909ad`)
- Baseline `1b9270d0e1011bf7f86df5ca2b210d786cdddd20` (phase03/integration, Director-inclusive)
- Runs 48586268189, 48586301407; artifacts 16424077926, 16426620660

## Checkpoint CP0 (unverified on Windows)
- QA probes mounted with -DCMAKE_PROJECT_INCLUDE (candidate tree unmodified): qa_sending_probe, qa_composer_probe,
  qa_combined_connected; workflow `.github/workflows/qa-phase04-agent-combined.yml` (Linux probes + one Windows TLS run).
- Local (Linux aarch64, Debian 13, gcc) results so far recorded in REVIEW.md once final.

## Next action
Collect the Windows run, write REVIEW.md / VISUAL_MATRIX.md / FINDINGS.md, deliver FINAL-COMBINED-AGENT-PRODUCT-VERDICT.
