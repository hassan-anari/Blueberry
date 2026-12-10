# PH04-AB-QA03 — Final combined Agent product acceptance — HANDOFF

Status: **FINAL-COMBINED-AGENT-PRODUCT-VERDICT delivered — CONDITIONAL, NOT YET ACCEPTED FOR INTEGRATION**
(bridge/controller/ledger/lifetime/reporting ACCEPTED; blockers C-01, C-02). See REVIEW.md, FINDINGS.md, VISUAL_MATRIX.md.

Owner: E-QA (independent). Branch `phase04/qa-agent-combined` from PR #67 records head `4710517`. QA-only: no
implementation edits, no merge, no live provider, no signing, no deployment. Earlier QA branches (#70, #72) untouched.

## Frozen inputs
Candidate `e28d3307f6b7a9254b90aaacabbc882fd0e08f4f`; records `4710517f0a8d83ea10e77b813ccadbd175fbbbb0`; QA #72 `b2279be`;
QA #70 `caa985e`; PR #76 `161fa36` (via `c2909ad`); baseline `1b9270d0e1011bf7f86df5ca2b210d786cdddd20`; runs 48586268189,
48586301407; artifacts 16424077926, 16426620660.

## Checkpoints
- CP0 `3b6ac44` probes + workflow → QA run 48600853312 (success; Windows 16430754492, Linux 16430778141)
- CP1 `7f4955c` bidi order probe Q1b, code-token probe fix → QA run 48602660197 (success; Windows 16433378223, Linux 16433246288)
- CP2 (this commit) records + curated evidence [skip ci]

## Reproduce
- Linux: `cmake -S . -B build -G Ninja -DBB_FETCH_DEPS=ON -DBB_ASSERTS=ON -DCMAKE_PROJECT_INCLUDE=<qa>/qa_hook.cmake` on
  exact `e28d330`; `QA_SHOTS=out ./build/qa_sending_probe`; `./build/qa_composer_probe`; with a backend (see the
  author linux-e2e job) `BB_E2E_ORIGIN=... BB_E2E_HARNESS=... BB_E2E_SHOTS=out ./build/qa_combined_connected`
  (`QA03_BIDI_ONLY=1` stops after Q1b).
- Windows: push to this branch (workflow `qa-phase04-agent-combined`).

## Next action (owners)
C-01 (L-AGENT-UI / PH04-AB-INT01) and C-02 (B-UI CUI layout + L-AGENT-UI) on PR #67, exact-head author CI, then a
targeted QA03 delta: qa_sending_probe P1/P3 expectations inverted, Q0, Q1/Q1b in four looks. Integration PR per REVIEW §10.
