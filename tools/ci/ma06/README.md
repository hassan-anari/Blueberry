# MA-06 combined producer -> consumer test (PH06-MA-I02-FINAL)

The `phase06-ma-i01` Windows job builds a throw-away merge of PR #101 with PR #93 pinned to
`44c3b108e8abc9f7cda06f2a90dcbdf499a6acc2` (`tools/ci/ma06_merge.py`; nothing committed, nothing pushed to #93) and runs
`ma_ss_handoff` against the Studio's own Media handoff entry `bb_ss_import_transcript`, **with no consumer patch**.

* `pr93_ma06_import.patch` (CONT-B, for `75aaa9c9`) is retired and deleted; the job fails if it reappears.
* Studio packages: the accepted `bb.subtitle` 1.1.0 kit, recovered by the `ma06-kit` job from preservation artifact
  16431312166 (outer `cd1ee046…`), inner artifact 16424446582 zip `d92e3513…` and every identity in
  `engines/subtitle/qa_validation/EXPECT_I02.json` verified. The expiring original artifact is no longer downloaded.
  Durable preservation is tracked in Issue #89 (RS-1).
* Results: `ev/ma06/ma_ss.json` (shared checks fail the job; consumer checks PASS or FINDING) and
  `ev/ma06/ma_ss_findings.txt`. Findings for the PR #93 owner: `CONSUMER_FINDINGS.md`.
