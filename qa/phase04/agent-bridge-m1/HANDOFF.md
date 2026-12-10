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
- [ ] Provenance: 7 author runs, artifact 16349618110, source identities, merge-tree vs commit-exact.
- [ ] Independent probes (protocol/identity, digest parity F-M1-02, ledger/recovery, UI mapping) + QA workflow.
- [ ] REVIEW.md, acceptance matrix, findings, FINAL-INDEPENDENT-M1-VERDICT.
