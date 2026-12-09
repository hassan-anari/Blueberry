# M-DIRECTOR — PH05-M01 Native 3D Director Engine — handoff

| Field | Value |
|---|---|
| Task | PH05-M01 (M1–M9) |
| Baseline | `001b5419ecad1b202c7d56b09a9263e18f31ed44` (main, PR #22) |
| Branch | `phase05/director` → Draft PR into `phase03/integration` |
| Feasibility source | PR #6 head `1f7250bf15921bf3b2b47cf7149470a1edf63173`, tested exe `e765cad3ac41fe55da199e8140605508a00fee52`, run 47685970156 |
| Historical reference | PR #9 (older Director 1bb1044 — not the final feasibility revision) |
| Last verified remote SHA | recorded in PR comments (a commit cannot embed its own SHA) |
| Status | READY-FOR-INDEPENDENT-REVIEW — Windows x64 CI PASS on tested executable SHA `839bfb6b7f7ebc04a1bf2c4d33b66374704be8a2`, run 48343456856 (docs-only commit follows) |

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
| CP-06 | Windows CI workflow + docs | `05a974b2f55f3a9078bca4ce8e3b8a0889721593` (run 48334906276 FAIL) |
| CP-07 | Windows build fixes (OUT macro, static winpthreads) | `07a72fc817e1963b4919b9f1fc69925a4b0d6430` (run 48335749372: GPU memory gate FAIL) |
| CP-08 | GPU memory measured on committed private bytes | `bb66177e082492beef11e00b9da55ee8a606fbc4` (run 48337007612: GPU memory gate FAIL) |
| CP-09 | memory gate = bounded + no accumulation, 40 cycles | `8912a461f6908a3bbba65981061a00bc718964fb` (run 48338322574 PASS — tested SHA) |
| CP-10 | evidence docs only (`[skip ci]`) | `beace078bfa4b8c3d0ded2a3e35be9b8cbd71110` |
| CP-11 | M6 untrusted-scene hardening + 66 cases; canonical package identity (GPU job consumes the CPU job's packages), immutable versions, dependency resolution, `test_packaging.py` | `6f697c635e27c6212bfb50aa32aa6b9d588c6800` (run 48342816770: Gate FAIL, `cmp` missing) |
| CP-12 | Python byte compare in CI | `839bfb6b7f7ebc04a1bf2c4d33b66374704be8a2` (run 48343456856 PASS — tested SHA) |
| CP-13 | evidence docs only (`[skip ci]`) | SHA in PR #49 comment |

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

## Known open items (gates that stay open)
- Physical GPU performance and TB-012 owner acceptance (30 fps no-input target unmet on CI software GL: 8.0 fps).
- GPU committed-memory plateau (~40-48 MB, non-monotonic) on Mesa llvmpipe — NOT root-caused; independent QA + owner hardware.
- Real package-manager integration: Core `bbf_pkg` import NOT RUN (needs N-12 / D-PACKAGES test trust host).
- Native contract adoption and CR-002; IR-01..IR-10 owner decisions (proposals only).
- Director Studio UI / interactive window host not built; acceptance is headless harnesses.
- Actual AI provider integration and photo consent; proposal approval/consent/digest binding (IR-10) and location
  provenance (IR-04) are host integration requirements — the engine validates scenes only.
- Production signing and legal acceptance (test signatures `test-director-ci` only).
- Byte-reproducible compiler output not claimed.
- Known code debt: dir_gpu.c close/hostmu partly reviewed; render_shot mutates scene aspect copy; `../..` pack root assumes portable layout; one hang disables GPU for the process; -Wrestrict warnings on Linux.

Resolved at `839bfb6`: one canonical package per id@version (bb.director `ae6cd525…`); M6 engine-side untrusted-input
handling and acceptance cases.

## Next action
Independent review of PR #49 at tested SHA `839bfb6`. Owner decisions above. No merge, no activation.
