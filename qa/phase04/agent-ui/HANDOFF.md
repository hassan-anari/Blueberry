# PH04-L-QA01 — Independent component acceptance of the native Agent UI (PH04-L01) — QA handoff

| Field | Value |
|---|---|
| Review target | PR #48 `phase04/agent-ui` (Draft) |
| Reviewed final HEAD | `1ff36a1519c6145d1b30f73644dc24b9623d432c` (docs-only over the tested executable) |
| Exact tested executable source | `a44523e1496083486d9b83f535ac3967c6cad148` |
| QA branch / Draft PR | `phase04/qa-agent-ui` (created at `1ff36a1`) → `phase04/agent-ui` (do not merge) |
| QA-owned paths | `qa/phase04/agent-ui/**` + one workflow `.github/workflows/qa-phase04-agent-ui.yml` |
| Out of scope | PR #67 (not the baseline), product transport binding (IR-L-01/02), live providers (G10), Discovery (G01), operational acceptance |

## Rules
No reviewed source edits, no contract change, no provider call, no deployment, no merge, no force-push.
Reviewed executables are downloaded from artifact 16314684933 and hash-verified, never rebuilt for visual acceptance.
Physical IME, Narrator, per-monitor DPI and manual pointer checks are NOT RUN unless genuinely exercised.

## Progress
- [x] CP-01: branch `phase04/qa-agent-ui` created at `1ff36a1` (= PR #48 head); Draft QA PR opened.
- [ ] CP-02: QA probes + QA workflow pushed (before Windows runs).
- [ ] Windows QA run: artifact digest + exe identity, re-run of the reviewed exes, focused QA probes.
- [ ] REVIEW.md, findings / acceptance matrix, FINAL-AGENT-UI-QA-VERDICT.
