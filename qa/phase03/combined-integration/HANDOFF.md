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
