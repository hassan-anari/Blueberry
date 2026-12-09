# PH04-K-QA01 — Independent Phase 04 Agent backend acceptance (handoff)

Status: **PH04-K-QA02 COMPLETE — FINAL-DELTA-VERDICT at the end** (supersedes the PH04-K-QA01 FINAL-QA-VERDICT for
items 1–4; that verdict is kept unchanged below). Date: 2026-12-09. Not for merge.

| | |
|---|---|
| QA branch / PR | `phase04/qa-agent-backend` (created from `3e1e5642115a73a4929323969d69cdfd3c776ffb`) / Draft PR #45 → `phase04/agent-backend` |
| Implementation PR | #42, untouched |
| Initial review candidate | `3e1e5642115a73a4929323969d69cdfd3c776ffb` |
| Tested executable | `e50d14776ade47e8a77a4b08c020c38267543d40` (author server-ci 48250523332: 235 passed, 2 skipped, x86_64; verified) |
| Aligned Phase 03/04 candidate | `34e3f80bf52168dab1adc17e3d230dfc68ea4938` (PH04-K02; merge of `0bf324d`; ag01 → 0006; `[skip ci]`, no author CI) |
| Accepted Phase 03 backend | `0bf324da4e08bc46f314657f756604db1c107cfb` |
| **PH04-K-QA02: corrected executable (reviewed)** | `009847685aaf7fbdeceaa71fce916d7d0062a7cc` (PH04-K03; contains `3c76809` and `0bf324d`) |
| **PH04-K-QA02: PR #42 head** | `10b923187588d2fb2f83e3db24bdaf9d96291f58` (docs only over `009847685`, `[skip ci]`) |
| **PH04-K-QA02: original QA head** | `cf2881f27d2ae35780341e1f3e2e54220991f96f` |
| QA-owned files | `qa/phase04/agent-backend/{REVIEW.md,HANDOFF.md,tests/}`, `.github/workflows/qa-phase04-agent-backend.yml` |

PH04-K-QA02 changes (QA-owned only):
* The QA-K-F1…F4 strict-xfail markers are removed (4 markers, 5 instances); every assertion is unchanged.
* QA-K4-b now closes its owner connection explicitly. This fixes the harness leak that hung the suite.
* `tests/test_qa_k03_delta.py` adds 8 focused cases.
* The workflow is re-pointed to `009847685` with 0 expected findings.

Read `REVIEW.md` §D1–D7 for the delta review.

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

## FINAL-DELTA-VERDICT (PH04-K-QA02, 2026-12-09)

**Reviewed:**
* corrected executable `009847685aaf7fbdeceaa71fce916d7d0062a7cc`
* PR #42 head `10b923187588d2fb2f83e3db24bdaf9d96291f58` (docs only)
* base and accepted Phase 03 `0bf324da4e08bc46f314657f756604db1c107cfb`
* original QA head `cf2881f27d2ae35780341e1f3e2e54220991f96f`

**CI on the exact executable** (verified by QA through the API, logs read; merge `a967a2f` = `009847685` into
`0bf324d`, x86_64):
* server-ci **48317608579**: 266 passed, 2 skipped
* Phase 04 validation **48317608185**: 45 passed, provenance 7/7
* Phase 03 validation **48317608319**: 50 passed
* contracts-v1 **48317608143** / **48317594886**: success

**QA:**
* Locally the unmodified `cf2881f` suite gives exactly 5 XPASS(strict); with the markers removed, the QA suite passes
  53/53 (45 + 8 delta).
* QA workflow run **48322554848** on QA head `a2f8787` against `009847685`: success: job `acceptance (final)` on x86_64, tree `009847685` (provenance and single head `ag05` checked), independent suite **53 passed** (45 original + 8 delta), 0 XFAIL/XPASS/SKIPPED; author suite (reuse) 266 passed, 2 skipped; Phase 03 validation copy 50 passed. Same push: server-ci 48322554861 and contracts-v1 48322555285 / 48322537318 success.

1. **Closure of RK-1…RK-5: GO.** All five are closed.
   * **RK-1 (F1).** Attempt numbers and budgets are durable. Interrupted attempts become `interrupted`, with cost
     `unknown` and the reservation `held_unknown`; usage is never zero. Fencing, admission and the kill switch are
     preserved; QA02-RK1-a shows the kill switch is honoured after a crash.
   * **RK-2 (F2).** K02 `on_exhausted` is revalidated: the run is terminal, partial output is kept, a stale worker is
     fenced and the branch is released.
   * **RK-3 (F4).** The `on_cancel` hook is additive. Queued, running, lease-loss (takeover and reaper) and
     queued-job/active-run cases all end job and run `cancelled`, with partial output kept and the zombie fenced.
     Phase 03 job behaviour is unchanged: no hook means the old path, and the validation copy passes 50/50.
   * **RK-4 (F3).** Priority order is verified: the brand profile and approved facts outrank history, summary and
     attachments. Isolation and approved-only memory hold.
   * **RK-5.** Exact-SHA CI ran and is verified. Provenance is verified. The gc fixture was shown to be test hygiene:
     the hang came from QA-K4-b's own leaked owner-role session, not from the application. QA now closes that
     connection explicitly.
2. **Agent backend component acceptance: GO** at `009847685`. Two new Low, non-blocking observations:
   * **QA-K-O10:** the context "hard" budget can be exceeded by framing it does not cost (+56 on 900 measured).
   * **QA-K-O11:** a Job Center cancel that lands between run completion and job commit labels the job `cancelled`
     while the run is `completed`.
   
   O1…O9 still stand.
3. **Integration of PR #42 at the exact reviewed candidate: GO** for `009847685`, and for head `10b9231`, which is
   docs only. Conditions:
   * the migration chain is single-head `0001…0006 → ag01…ag05`
   * QA performs no merge; the merge is the owner's decision under the Phase 03 branch-protection and required-checks
     obligation (QA-O6)
   * any commit after `10b9231` that touches `server/`, `migrations/` or `contracts/` needs a new delta review
4. **Native Agent UI development: GO**, unchanged from QA01, against contracts/v1 1.0.0 + P-1/P-2 and the mock profile.
   K03 changes no wire contract. Keep the QA01 constraints:
   * follow the INTEGRATION.md SSE procedure; `proposal_ref` is required
   * show honest unavailable, quota and unknown states
   * no route modes, chat export, memory history, artifact versions or delete, or revert until CP-K1…K6 are decided
   * do not wait for runs to resume after approval (CP-K8)
   * a Job Center cancel of `agent.run` is now safe, but the run cancel remains the primary UI action
5. **Remaining provider, privacy, operator and production obligations: NOT accepted (open).**
   * **G10 open:** no live provider smoke, no Persian or model-quality evaluation. Nothing here is a live or Persian
     claim.
   * **G01 open:** discovery is honestly `unavailable`.
   * **CP-K1…CP-K8:** unapplied, pending owner approval.
   * **Still required before production:**
     * an operator reconciliation path for `unknown` runs and `held_unknown` reservations (CP-K7, O3, O4; RK-1 adds
       more `held_unknown` reservations from interrupted attempts)
     * a retention or sweep decision for orphan artifact bytes (O2)
     * explicit provider configuration, never the default `mock` (O9)
     * attachment parser and EXIF/malware decisions, plus provider egress consent wording
     * cost alerting (O7), heartbeat during silent provider waits (O8), Retry-After on `quota_exceeded` (O5)
     * O10 and O11 above
     * PG ≥ 17 and R5 settings from Phase 03; O-15/O-16 legal retention
     * BB-AGT-015 live evaluation; owner visual acceptance of the native chat UI

FINAL-DELTA-VERDICT.
