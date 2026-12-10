# PH04-AB-M1-QA01 — Independent engineering acceptance of Agent Capability Bridge M1 — QA handoff

Status: **PH04-AB-M1-QA02 delta review IN PROGRESS** (target c1f6877 / records f63696f). QA01 verdict (REVIEW.md) stands for 4c78929. QA02-CP1: probes re-pointed to c1f6877, local lifetime + number-domain evidence in evidence/qa02/; next: Linux QA run on c1f6877, DELTA_REVIEW.md, FINAL-M1-DELTA-VERDICT.

| Field | Value |
|---|---|
| Review target | PR #67 `phase04/agent-bridge-m1` → `phase03/integration-candidate` (Draft) |
| Final documentation head | `1affa09466d23af56c16e9f78b85c805f3c37fe0` (docs-only over the executable) |
| Exact executable source | `4c78929fd10433dd25cfae8f3fc672ef6302a4bb` |
| PR merge commit used by the author's pull_request runs | `1904c59419c4e10759ed4f00047c07199ed900be` (4c78929 into `ae1ebf1`) |
| QA branch / Draft PR | `phase04/qa-agent-bridge-m1` (created at `1affa09`) → Draft PR #72 → `phase04/agent-bridge-m1` (do not merge) |
| QA-owned paths | `qa/phase04/agent-bridge-m1/**` + `.github/workflows/qa-phase04-agent-bridge-m1.yml` |
| Preserved | PR #70 (`phase04/qa-agent-ui`) and its evidence untouched; its findings stay open |
| Reviewed branch | `phase04/agent-bridge-m1` still at `1affa09` (not modified) |

## Verdict (summary; full table in REVIEW.md)
Protocol/identity ACCEPTED (E1, Low findings) · Ledger/recovery ACCEPTED WITH CONDITION (QA-M1-F02) · Operational
bridge ACCEPTED WITH CONDITION (E1 Linux commit-exact; QA-M1-F02) · Real Windows/backend transport NOT ACCEPTED for the
frozen candidate (QA-M1-F01; TLS controls PASS) · Proposal/revision ACCEPTED for the supported backend/model portion
on Linux; Windows commit-exact unstable; content screen and Undo control NOT IMPLEMENTED · UI/accessibility NOT
ACCEPTED (F-M1-07 NOT RUN; #70 open) · Combined product readiness NOT READY · E2 NOT RUN.

## QA runs (workflow qa-phase04-agent-bridge-m1)
| Run | QA head | Result | Notes |
|---|---|---|---|
| 48504891209 | `82c49d4` (CP-02) | failure | QA-side: provenance log download 401 (redirect auth), Linux status check; Windows: TLS controls PASS, commit-exact E2E FAIL (R6), qa_m1_bridge crash (QA teardown order → led to QA-M1-F02) |
| 48507044041 | `697de7f` (CP-03) | failure | QA-side: server env collision (fixed); provenance 19/0/1; Windows: author test_bridge_ctl access violation; E2E #1 crash at step 16, #2 43 failures (contaminated) |
| 48511707711 | `ab8ba24` (CP-04) | failure | Clean Windows E2E: commit-exact FAIL (R6), merge-tree PASS; loops (merge-tree) test_bridge_ctl AV 6/10; server 23 pass + QS-04/QS-06 findings; Linux F06 step stopped on the expected crash (fixed) |
| **48514024409** | **`c7bda4e` (CP-05b)** | **success (5/5 jobs)** | Final: provenance 19 PASS / 0 FAIL / 1 FINDING; Linux server 23 passed + 2 strict-xfail findings, parity 20 013/20 015, qa_m1_bridge 44/0/1, F06 poisoning repro; Windows TLS controls 4/4 PASS, qa_m1_bridge 44/0/1; clean E2E commit-exact PASS 21/0, merge-tree PASS 21/0; loops AV test_bridge_ctl 1/10 + 1/10, as-is probe 1/10 + 7/10, deferred 0/10 + 0/10 |

Evidence copies: `evidence/run-*/` (logs), `evidence/run-48514024409/summary.txt` (final run digest of all jobs).

## Files
REVIEW.md (verdict) · FINDINGS.md (QA-M1-F01…F11 + author F-M1 positions) · ACCEPTANCE_MATRIX.md (M1 cases, CE/MT) ·
verify_provenance.py · qa_digest_parity.py + qa_jcs_driver.c · qa_m1_bridge.c · qa_ctl_teardown.c · qa_tls_probe.c ·
test_qa_m1_server.py · qa_hook.cmake / qa_targets.cmake.

## Open for others (not E-QA)
1. Author: QA-M1-F02 fix (controller teardown safety) and test order; explain QA-M1-F01 (Windows R6 sync timeout).
2. INT02 combined head: rerun phase03-e2e, phase03-win-e2e, phase04-win-agent-e2e (≥5 Windows runs), phase04-agent-ui,
   phase03-build on the combined SHA.
3. UI owner: F-M1-07 card visuals/UIA; #70 conditions QA-L-01/QA-L-03.
4. Low findings QA-M1-F04/F05/F06/F07 and Info F08–F11 at the owner's discretion.

## If the candidate changes
Any executable change after 4c78929: update `REVIEWED_SOURCE` in the workflow and `EXEC_SHA` in verify_provenance.py,
then re-run on the new exact SHA. Not reviewed: M1b, engine adapters, engine activation.
