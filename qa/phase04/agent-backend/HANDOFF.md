# PH04-K-QA01 — Independent Phase 04 Agent backend acceptance (handoff)

Status: **COMPLETE — FINAL-QA-VERDICT below.** Date: 2026-12-09. Not for merge.

| | |
|---|---|
| QA branch / PR | `phase04/qa-agent-backend` (created from `3e1e5642115a73a4929323969d69cdfd3c776ffb`) / Draft PR #45 → `phase04/agent-backend` |
| Implementation PR | #42, untouched |
| Initial review candidate | `3e1e5642115a73a4929323969d69cdfd3c776ffb` |
| Tested executable | `e50d14776ade47e8a77a4b08c020c38267543d40` (author server-ci 48250523332: 235 passed, 2 skipped, x86_64; verified) |
| Aligned Phase 03/04 candidate | `34e3f80bf52168dab1adc17e3d230dfc68ea4938` (PH04-K02; merge of `0bf324d`; ag01 → 0006; `[skip ci]`, no author CI) |
| Accepted Phase 03 backend | `0bf324da4e08bc46f314657f756604db1c107cfb` |
| QA-owned files | `qa/phase04/agent-backend/{REVIEW.md,HANDOFF.md,tests/}`, `.github/workflows/qa-phase04-agent-backend.yml` |

## Files
* `REVIEW.md`: evidence, findings QA-K-F1…F4, acceptance per K1–K6, observations O1–O9, CP-K1…K8 classification,
  remediation RK-1…RK-5.
* `tests/` (45 cases): `test_qa_k1_k2.py`, `test_qa_k3.py`, `test_qa_k4.py`, `test_qa_k5.py`, `test_qa_k6_privacy.py`,
  harness `conftest.py` (reuses the author's real-service harness in a separate DB `blueberry_qa4`; `QA_SERVER_DIR`
  selects the tree) and `qa_common.py`. Known defects are strict xfail and fail CI once fixed, until the marker is removed.
* Workflow: matrix `candidate` (`e50d147`, 4 expected xfail) / `aligned` (`34e3f80`, 5 expected xfail). It also runs the
  alembic single-head check, the author suite (reuse) and the Phase 03 validation copy (aligned).

## Commands
```
source env (PostgreSQL 17, Redis, SeaweedFS TLS as in server-ci)
cd qa/phase04/agent-backend
QA_SERVER_DIR=<tree>/server python -m pytest -q -rxX -p no:cacheprovider -o xfail_strict=true tests
```

## Evidence summary
| Tree | Independent suite | Author suite (reuse) | Phase 03 validation copy |
|---|---|---|---|
| `e50d147` local | 41 passed, 4 xfail (F1, F3, F4×2) | 235 passed, 2 skipped | n/a |
| `34e3f80` local | 40 passed, 5 xfail (F1, F2, F3, F4×2) | 255 passed, 2 skipped | 50 passed |
| CI 48255227783 / 48255864639 (candidate + QA-local probe) | success | success | 50 passed |
| **CI 48256765628 (x86_64), exact `e50d147`** | 41 passed, 4 xfail | 235 passed, 2 skipped | n/a |
| **CI 48256765628 (x86_64), exact aligned `34e3f80`** | 40 passed, 5 xfail; single head `ag05` | 255 passed, 2 skipped | 50 passed |

Final CI on QA head `a0f89e0`: qa-phase04-agent-backend **48256765628** success (both jobs); same push: server-ci 48256765570, contracts-v1 48256765534 / 48256757831, all success. Commits after `a0f89e0` are docs-only `[skip ci]`.

Not run or not claimed: live OpenRouter smoke, Persian or model-quality evaluation (G10), Windows/native UI, production
deployment. aarch64 local results are non-authoritative; CI is x86_64.

## FINAL-QA-VERDICT (PH04-K-QA01, 2026-12-09)

1. **Agent backend component acceptance: NO-GO as-is; GO after RK-1…RK-4.** K1, K3, K5 and K6 PASS. Isolation, spend
   control, approvals, deletion and privacy hold. K2 is PARTIAL: QA-K-F1 (Medium) restart after a provider-attempt crash
   fails instead of restarting; QA-K-F4 (High) cancelling the `agent.run` job through the Job Center strands the run.
   K4 is PARTIAL: QA-K-F3 (Medium) the context budget drops approved facts and the brand profile before history.
2. **Integrating PR #42 at the exact reviewed candidate: NO-GO.** `e50d147`/`3e1e564` is not aligned with the accepted
   Phase 03 backend. The aligned candidate `34e3f80` has a correct single chain (`0001…0006 → ag01…ag05`, populated
   upgrade test, 255/2 skipped, validation copy 50). It adds QA-K-F2 (High): with bounded takeovers, a run whose worker
   dies three times stays `running` for good and blocks its branch. It also has no author CI (`[skip ci]`).
3. **Native Agent UI development: GO** against contracts/v1 1.0.0 + P-1/P-2 (unchanged) and the mock profile. RK-1…4
   are server-internal and do not change the wire. The UI must follow INTEGRATION.md: SSE procedure, `proposal_ref`
   required, honest unavailable/quota/unknown states, consent, hash-verified downloads. It must not offer route modes,
   chat export, memory history, artifact versions/delete or revert until CP-K1…K6 are decided, and must not wait for runs
   to resume after approval (CP-K8).
4. **Material defects and finite remediation:** RK-1 (F1) durable attempt numbering; RK-2 (F2) end the run when its
   `agent.run` job ends; RK-3 (F4) a job cancel ends the run, or refuse it for `agent.run`; RK-4 (F3) priority-ordered
   budget including history; RK-5 combined evidence: on the final aligned SHA, server-ci, contracts-v1 and
   qa-phase03-backend-validation must actually run, and this workflow must run with 0 expected findings. Each RK closes
   when its named independent test passes without the xfail marker. Further commits need a delta review.
5. **Remaining gates (not accepted here):**
   * Provider: G10 open (no live smoke, no Persian evaluation; OpenRouter candidates `pending`, synthetic only).
   * Discovery: G01 open (honest `unavailable`).
   * Production configuration: set the provider profile explicitly (O9); reconciliation operator path for `unknown`
     runs and held reservations (CP-K7, O3, O4); cost alerting (O7); PG ≥ 17 / R5 settings from Phase 03.
   * Privacy/retention: sweep or retention decision for orphan artifact bytes (O2); attachment parser and EXIF/malware
     decisions; provider egress consent wording on the desktop; O-15/O-16 legal retention.
   * Evaluation: BB-AGT-015 live evaluation; owner visual acceptance of the native chat UI (AGENT_CHAT_UX).
   * Owner decisions CP-K1…K8; Phase 03 QA-O6 (branch protection, required checks).
