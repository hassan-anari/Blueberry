# PH04-AB-M1-QA01 — Independent engineering acceptance of Agent Capability Bridge M1 — QA handoff

| Field | Value |
|---|---|
| Review target | PR #67 `phase04/agent-bridge-m1` → `phase03/integration-candidate` (Draft) |
| Final documentation head | `1affa09466d23af56c16e9f78b85c805f3c37fe0` (docs-only over the executable) |
| Exact executable source | `4c78929fd10433dd25cfae8f3fc672ef6302a4bb` |
| QA branch / Draft PR | `phase04/qa-agent-bridge-m1` (created at `1affa09`) → `phase04/agent-bridge-m1` (do not merge) |
| QA-owned paths | `qa/phase04/agent-bridge-m1/**` + at most one workflow `.github/workflows/qa-phase04-agent-bridge-m1.yml` |
| Preserved | PR #70 (`phase04/qa-agent-ui`, PH04-L-QA01) and its evidence are not modified; its findings stay open |
| Out of scope | M1b, engine adapters/activation, INT02 combined-head alignment, targeted UI remediation acceptance, E2 |

## Rules
No reviewed implementation edit, no contract change, no provider call, no activation, no merge, no force-push.
Commit-exact evidence (runs on `4c78929`) is kept separate from PR merge-tree evidence (pull_request runs on
`refs/pull/67/merge`).

## Progress
- [x] CP-01: branch created at `1affa09` (= PR #67 head); Draft QA PR opened.
- [x] Provenance read locally (sandbox, GitHub API): 7 runs all `success`, head 4c78929; **3 pull_request runs
      (Windows TLS E2E 48433863373, server-ci 48433863537, contracts-v1 48433863396) checked out the merge commit
      `1904c59` (4c78929 into base `ae1ebf1`, +70 files / 2775 lines of INT02) = PR merge-tree evidence, not
      commit-exact**; the four dispatch/push runs checked out 4c78929. Artifacts (6) digests = M1_EVIDENCE; reviewed
      artifact 16349618110 zip c812e3a5…4b33, inner zip ff9c371e…32c9, blueberry.exe aee58beb…c6d3,
      blueberry-agent-preview.exe b7d49f7b…4050 (both embed 4c78929).
- [x] CP-02: QA probes + workflow pushed (verify_provenance.py, qa_digest_parity.py + qa_jcs_driver.c,
      qa_m1_bridge.c, qa_tls_probe.c, test_qa_m1_server.py, qa_hook/qa_targets.cmake, workflow).
- [ ] QA workflow run on the CP-02 commit (provenance, linux, windows) — results into REVIEW.md.
- [ ] REVIEW.md, acceptance matrix, findings, FINAL-INDEPENDENT-M1-VERDICT.
