# HANDOFF — PH03-E-QA-INT01 (E-QA)

| Field | Value |
|---|---|
| Task | Independent combined acceptance of PR #55 |
| Candidate | `d9d12f0e58016af39d41163994aaa6e20c5571d1` (tested executable `7ab4fbf50d3330ecbf3b73c0e64e23a33882d4a9`) |
| QA branch | `phase03/qa-combined-integration` (created at `d9d12f0`) |
| Draft PR | #61 → `phase03/integration-candidate` (do not merge) |
| Last verified remote checkpoint | see PR #61 head (each checkpoint pushed via the GitHub API and verified by returned commit SHA) |
| State | **FINAL-INDEPENDENT-COMBINED-VERDICT** (REVIEW.md §10) |

## Verdicts
| Scope | Verdict |
|---|---|
| Combined foundation | **GO** (track F-INT-01, Low) |
| Phase 03 product completeness | **NO-GO** (OD-10, F-INT-02, O-OD2, owner-profile acceptance, G-WIN-E2E, R-10 deferral) |
| Phase 04 development readiness | **GO** (engine activation stays disabled; CR-002 separate) |
| Production activation | **NO-GO** |

## Checkpoints (remote)
| # | Commit | Content |
|---|---|---|
| 0 | `c014497e6aae4595d31bf8f044f51cf69905f7ea` | README (scope, plan) |
| 1 | `1c1d4436b02bdc3a06c308020a729baecb18aa8a` | PROVENANCE.md |
| 2 | `b2d5eb1f8791a235729102a046eb307683afd134` | E-QA boundary checks, Linux evidence |
| 3 | `d4fcee5ba25de9a593d218ef93ad60af56d87ff9` | dedicated Windows QA workflow (+ Linux boundary log) |
| 4 | (checkpoint 4) | REVIEW, matrices, findings, handoff |
| 5–6 | `4d832da`, `619b113` | Windows QA workflow harness fixes (no product change) |
| 7 | (this commit) | final Windows result recorded; Windows boundary evidence |

## Runs
| Run | What | Commit | Result |
|---|---|---|---|
| 48387759356, 48387766300, 48383692134, 48383699844, 48383707256, 48383683658, 48383683753, 48383683769 | author evidence | `7ab4fbf` | all Success (PROVENANCE.md) |
| 48396622974, 48397622997, 48399172584 | E-QA Windows: earlier workflow revisions | `d4fcee5`…`4d832da` | Failure — harness only (boundary step exit 127 / link rc=2 from the MinGW command-wrapper handling); 1.4.0 suites 8/8 PASS in each run that reached them. Kept as history, superseded. |
| **48399946718** | E-QA Windows final: 1.4.0 suites + boundary checks (`qa-phase03-combined-integration.yml`) | `619b113c5a0b84f5c98f5ff37e461972465f6d82` (tree outside qa/** == `d9d12f0`, checked in-job) | build 584/584; **1.4.0 suites 8/8 PASS**; E-QA boundary compile 0 / link 0 / **19 PASS / 1 FAIL (OD1-05 = F-INT-01, same as Linux)** → job Failure *by design* (preserved defect, not tooling). Artifact `qa-phase03-combined-integration-windows` sha256:eca63b06ffabdae17eefb883e3655d2b68d5e3e34a907ff685ac06bf621a8801 |
| local (E-QA sandbox, Linux aarch64) | CTest −heavy | `d9d12f0` tree | 121/122 (test_file = JuiceFS environment) |
| local | `test_e2e_backend` vs E-QA backend stack | same | 17/17, 112/0 |
| local | mutation M1 (sign-out keeps online ws) + M2 (stale approval accepted) | same + local mutation, reverted | 110/112 — both mutants killed |
| local | `qa_int_storage_boundary` | same | 19 PASS / 1 FAIL (OD1-05 = F-INT-01) |

## Exact commands (local)
```
git clone https://github.com/hassan-anari/Blueberry.git && cd Blueberry && git checkout d9d12f0e58016af39d41163994aaa6e20c5571d1
cmake -S . -B ../build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DBB_FETCH_DEPS=ON -DBB_ASSERTS=ON -DBB_FAULT_INJECTION=ON -DBB_BUILD_TESTS=ON \
      -DBB_SOURCE_SHA=7ab4fbf50d3330ecbf3b73c0e64e23a33882d4a9
cmake --build ../build && (cd ../build && ctest -LE heavy -j2 --timeout 300)
# backend: postgres 17 + redis + seaweedfs 4.57 (linux_arm64 sha256 3e6782a9…f04a8 on aarch64; workflow pins linux_amd64 e20d3349…cee9)
psql -f server/docker/postgres-init.sql; pip install --require-hashes --only-binary=:all: -r server/requirements.lock
python -m blueberry_server.cli migrate|ensure-bucket|serve|relay; celery -A blueberry_server.celery_app worker -Q blueberry
NO_PROXY=127.0.0.1,localhost BB_E2E_ORIGIN=http://127.0.0.1:8000 BB_E2E_SERVER_DIR=$PWD/server \
  BB_E2E_HARNESS="python tests/e2e/harness.py" ../build/tests/e2e/test_e2e_backend
```
Environment caveats: build tree on JuiceFS (F-INT-08); sandbox HTTP proxy (F-INT-07); aarch64 host.

## Open / next actions (owners)
1. C-STORAGE: F-INT-01 fix + regression (≈1 commit); acknowledge F-INT-03.
2. Owner: decide OD-10 and the server-origin mechanism (F-INT-02); record R-10 deferral or schedule the route.
3. F then C: O-OD2 coordinated amendment, then E-QA re-review.
4. A-CORE + F: G-WIN-E2E (Windows E2E vs controlled TLS backend) — F-INT-06.
5. Owner: read-only `blueberry --diagnose-packages` on the real profile.
6. A-CORE: F-INT-04 / F-INT-05 docs.
7. Re-run this acceptance (delta only) after any OD adoption or the above code changes.

Nothing merged, no force-push, no implementation/contract/owner-profile change, no signing/deployment/provider call.

---

# PH03-INT-QA02 — targeted combined delta acceptance of PH03-INT02 (appended; everything above is preserved unchanged)

| Field | Value |
|---|---|
| Candidate | PR #55 docs HEAD `374d616ad52b63e5152dda9323af5d785ac94cba`; tested executable `5382803f9ccf28b11e01c0cba7bfa5a22b523f7d` (delta from `d9d12f0`) |
| Report | `delta/DELTA_REVIEW.md` (provenance, CI identities incl. the collected A04 48418719773 = success 6/6, R1–R5, findings QA02-F1/F2 + observations, owner-decision recommendations, remaining gates) |
| Delta tests / evidence | `delta/tests/` (RUN.md, `qa_int02_od10_gate.c`, `qa_int02_m0007_probe.c`), `delta/evidence/` (replays, mutation replays, guard before/after/negative controls, exact guard patch) |
| State | **FINAL-TARGETED-COMBINED-DELTA-VERDICT** |

| Scope | Verdict |
|---|---|
| Combined foundation (`5382803`) | **GO** (track QA02-F1 Low, F-INT-03 acknowledgement) |
| Product integration (PH03-INT02 R1–R5) | **TECHNICALLY ACCEPTED — completion NO-GO until owner decisions** ODR-INT02-01/02/03/06, guard-patch application, manual Windows/staging smoke |
| Activation (online/production) | **NO-GO** |

Prior findings: F-INT-01 CLOSED · F-INT-02 REMEDIATED (decision-gated) · F-INT-03 OPEN (not acknowledged by C-STORAGE) ·
F-INT-04 CLOSED · F-INT-05 CLOSED · F-INT-06 CLOSED as automated G-WIN-E2E evidence · F-INT-07/08 Info unchanged.
The original FINDINGS.md, REVIEW.md, matrices and the failing OD1-05 evidence (Linux, Windows 48399946718) are kept as history.

Next actions: owner — ODR-INT02-01…06 (DELTA_REVIEW §7); A — apply `delta/evidence/guard/guard_update.patch` unmodified on
PR #55 (E-QA-attributed), expect qa-phase03-backend-validation 50/50; C-STORAGE — acknowledge F-INT-03, fix QA02-F1;
person — Windows ZIP smoke against an approved staging origin. Re-run this delta review after any of these code changes.

Nothing merged, no force-push, no deployment, no provider call, no signing, no implementation edit (E-QA files only under
`qa/phase03/combined-integration/delta/**` plus this appended section).
