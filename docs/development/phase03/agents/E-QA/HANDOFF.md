# E-QA — Phase 03 Core/Network acceptance review (PR #36) — handoff

| Field | Value |
|---|---|
| Review target | PR #36 `phase03/core` → `phase03/integration` |
| Candidate HEAD | `d39267b3ac8f8039598fc47ca212c729f497ec14` (docs-only over the tested implementation) |
| Tested implementation | `196ab4413c130de0e3db48755f3a16ce3ea2d049` |
| Integration baseline | `823c40a62c5a132a29c6cbaee1296cb4587d6d27` |
| Review branch | `phase03/qa-core` (branched from the candidate HEAD; QA-owned paths only) |
| Last verified remote SHA | see the latest `[PH03][E][CP-NN]` comment on the QA Draft PR |

## Scope rules
- Implementation and contract version are NOT modified. QA files only: `tests/acceptance/**`,
  `docs/development/phase03/qa/**`, `docs/development/phase03/agents/E-QA/**` (OWNERSHIP.md, E rows).
- Windows claims only from real `phase03-build` Windows jobs (workflow_dispatch with `ref` = exact SHA).

## Progress
- [x] Evidence read (AGENTS.md, SPEC §4.6/§5.3-5.5/§8, DESKTOP_API_REQUIREMENTS, A-CORE HANDOFF, CR-001, CR-002,
      G3 N-7/N-11/N-12 dispositions).
- [x] CI run 48231018868 provenance checked (built PR merge ref `0f3d15a8…` of `196ab44` into `823c40a`).
- [x] Source review of `src/platform/bbf_net.c`, `src/app/bbf_app.c`, `src/net/*`.
- [x] Linux local build (stubs, Debug, gcc 14) + `ctest -L net`: 5/5 PASS (fixture backend; NOT Windows evidence).
- [x] Independent tests `tests/acceptance/qa_ph03_core.c` (suite `ph03_core`, registered in `tests/acceptance/CMakeLists.txt`,
      strict on `src/net/bbf_api.c`). Linux fixture backend: 56 PASS / 3 FAIL (RF-01, ORG-07, ORG-08) / CM unavailable-by-config.
      RF-01 deterministic (3/3 runs). A local, UNCOMMITTED one-line remediation of RF-01 turned RF-01 PASS and kept
      test_api_transport PASS (implementation restored afterwards; nothing of it is pushed).
- [x] Windows: run 48234698347 on `92900f8` failed compiling the QA test (MinGW include order; fixed in `ab9bef4`).
      Run 48235148780 on `ab9bef49054bad834414eac8718748291a33c059` (= candidate + QA files only): release, debug-asserts,
      stubs — all other suites PASS; qa_ph03_core 61 PASS / 3 FAIL (RF-01, ORG-07, ORG-08) in every config; CM-01..05 PASS.
- [x] Report `docs/development/phase03/qa/PH03_CORE_REVIEW.md`: **NO-GO** for PR #36 as is (QA-PH03-01 High; QA-PH03-02 Low).

## Commands
```
cmake -S . -B /tmp/bld -G Ninja -DCMAKE_BUILD_TYPE=Debug -DBB_FETCH_DEPS=OFF -DBB_WERROR=ON && cmake --build /tmp/bld -j2
ctest --test-dir /tmp/bld -L net ; /tmp/bld/tests/acceptance/qa_ph03_core
# Windows (exact SHA): POST actions/workflows/phase03-build.yml/dispatches {ref: phase03/qa-core, inputs: {ref: <sha>}}
```
Git pushes go through the GitHub Git Data API (fast-forward only, never force); commits on this branch use [skip ci] and
the Windows evidence comes from the explicit workflow_dispatch on the exact SHA (no duplicate PR-triggered run).

## Next action
Wait for A-CORE remediation (R-1, R-2 or owner deferral). Then merge the fixed `phase03/core` head into a QA re-run
(dispatch phase03-build on the fixed head with `tests/acceptance/qa_ph03_core.c` present) and flip the verdict to GO when
`QA-SUMMARY suite=ph03_core ... fail=0` in all three configurations. Do not re-review unrelated areas.
