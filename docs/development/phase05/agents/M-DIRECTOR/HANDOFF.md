# M-DIRECTOR — PH05-M01 Native 3D Director Engine — handoff

| Field | Value |
|---|---|
| Task | PH05-M01 (M1–M9) |
| Baseline | `001b5419ecad1b202c7d56b09a9263e18f31ed44` (main, PR #22) |
| Branch | `phase05/director` → Draft PR into `phase03/integration` |
| Feasibility source | PR #6 head `1f7250bf15921bf3b2b47cf7149470a1edf63173`, tested exe `e765cad3ac41fe55da199e8140605508a00fee52`, run 47685970156 |
| Historical reference | PR #9 (older Director 1bb1044 — not the final feasibility revision) |
| Last verified remote SHA | recorded in PR comments (a commit cannot embed its own SHA) |
| Status | CP-06 implementation complete for M1–M8; first Windows CI run pending (UNVERIFIED on Windows) |

## Frozen inputs read
AGENTS.md; docs/freeze/{ARCHITECTURE_FREEZE (F09/F10), TECHNICAL_BACKLOG (TB-012..014), DEPENDENCY_REGISTER, EVIDENCE_AND_GATES};
contracts/v1/native/bbf_interop_v1.h; schemas/native/{director,engine,operations,render}.v1.json; fixtures/native/*director*.

## Checkpoints (remote SHAs verified on GitHub after each push)
| CP | Content | Remote SHA |
|---|---|---|
| CP-00 | plan + handoff | `50b58db97d1e1286f0174121bced55e1f87afca5` |
| CP-01 | selective source transfer from PR #6 | `22fb58bfa6487bf541f6d00c06e22aad7e23ba6e` |
| CP-02 | director@1 engine, canonical scene, catalogue, CPU bridge, GPU host | `21b54e18aaeb9f2fcc3801eac905f7c320e0f9a4` |
| CP-03 | dir_tests suite | `c4c687ddace265d6ca0ab59c183ecd61694d7507` |
| CP-04 | interaction harness, GPU isolation + fake backend | `0ceea706378e36d9cbccd09a0caa14a3bd7b49b9` |
| CP-05 | packaging, package check, output validator, installed-layout smoke | `0c5c35190b591357c146a4545e1a5f45109c42ce` |
| CP-06 | Windows CI workflow + docs (this commit; SHA in PR comment) | see PR #49 |

## Exact commands (local, Linux)
```
cmake -S engines/director -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build -j4
build/dir_tests <repo> build/bb_director.so out && python3 tools/director/validate_outputs.py out
build/dir_interact <repo> out_i 60
BB3D_FAKE_MODE=hang BB3D_FAKE_HANG_AT=3 build/dir_gpu_harness <repo> out_g build/bb3d_gpu_fake.so hang 1 1500
cmake -S engines/director -B bg -DDIR_BUILD_R3D=ON -DD3_R3D_DIR=<r3d@86303391 + patch> && cmake --build bg --target bb3d_gpu_r3d
python3 tools/director/package.py --engine-dll build/bb_director.so --packs engines/director/packs --version 0.5.0 --out dist
python3 tools/director/check_packages.py dist pkgroot
```
Windows: `.github/workflows/phase05-director.yml` (push to `phase05/director` or workflow_dispatch with `ref`).

## Pushing from the Hark sandbox
Plain `git push` over HTTPS is not available there; commits are recreated through the GitHub Git Data API with
identical tree/parents/author/committer/message so the remote SHA equals the local SHA (verified per commit).

## Known open items
- TB-012 owner-hardware GPU switch acceptance (cannot be reproduced on CI software GL) — OPEN.
- bbf_pkg import of the packages through the real package manager — NOT RUN (needs N-12 / D-PACKAGES test trust host).
- Contract amendments IR-01..IR-10 — proposals only.

## Next action
Watch the first `phase05-director` run on CP-06; fix any Windows-only failure; record run ID, test counts, artifact IDs,
SHA-256 and sizes in TEST_EVIDENCE.md; mark READY-FOR-INDEPENDENT-REVIEW.
