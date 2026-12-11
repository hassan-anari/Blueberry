# M-DIRECTOR — PH05-M01 Native 3D Director Engine + PH05-M02 remediation + PH05-M-ADOPT01 product-host adoption — handoff

| Field | Value |
|---|---|
| Task | PH05-M01 (M1–M9); PH05-M02 remediation of PR #54 QA findings (F1–F8, F11) |
| Baseline | `001b5419ecad1b202c7d56b09a9263e18f31ed44` (main, PR #22) |
| Branch | `phase05/director` → Draft PR #49 into `phase03/integration` (draft; no merge, no activation) |
| QA input | PR #54 `phase05/qa-director` @ `4d30a96a71b8dea69c16da1ded71cc2ce52fc8fb`, QA run 48353718987 (not modified) |
| Feasibility source | PR #6 head `1f7250bf15921bf3b2b47cf7149470a1edf63173`, tested exe `e765cad3ac41fe55da199e8140605508a00fee52`, run 47685970156 |
| **Tested executable SHA** | `757e2da0a37efa19cf375346f1fcf5704809a813` — run [48372999699](https://github.com/hassan-anari/Blueberry/actions/runs/48372999699), 11/11 jobs success |
| QA validation | run [48386223379](https://github.com/hassan-anari/Blueberry/actions/runs/48386223379) @ `5e54fff` (authoritative), 48385157539 @ `445a31f` |
| Last verified remote SHA | recorded in the PR #49 description / comments (a commit cannot embed its own SHA) |
| **Status** | **READY-FOR-TARGETED-DELTA-REVIEW** — CPU-only Director: READY for targeted delta review. Optional GPU activation: **NO-GO, disabled** (F4 valid NO-GO, F8 open, TB-012 physical hardware open) |

## PH05-M-INT01 — Director CPU integration candidate (read first)
| Field | Value |
|---|---|
| Task | PH05-M-INT01 Phase 1: prepare and validate the integration of the accepted CPU Director into `phase03/integration` (NOT promoted) |
| Independent QA | PR #54 head `251079155b68b62f582a49ecd794b4f3ae723f1e`, run 48581801588: **ACCEPT WITH CONDITIONS** (Q3-01, Q3-03, Q3-04) |
| Candidate | branch `integration/director-cpu-int01`: no-ff merge `e6e678500c20e216d89dec074c4be4bbdf35cbae` of PR #49 head `af8f555d` into `21c995f5`, plus docs-only closure commits |
| Package binding | bb.director 0.6.0 = archive `1dde7de8…0d9a` / manifest `060b8ea6…8d27` / DLL `0ba9d9e3…233f` only; the 3a30ac8 build (`ab3ec3c8…2ae7`) is **superseded, not for use** |
| Dispositions | IR-10 **DEF** (engine prerequisite implemented; host approval integration outstanding); Studio S-series = adapter evidence, unverified on the product path |
| Records | [INTEGRATION_M_INT01.md](INTEGRATION_M_INT01.md), [DIRECTOR_STUDIO_TRACKING.md](DIRECTOR_STUDIO_TRACKING.md) (DS-01..DS-08, all OPEN) |
| **Status** | Integration candidate; promotion into `phase03/integration` is a separate, owner-approved step. F4 NO-GO, F8/IR-11, TB-012, production signing, G11/TB-008/TB-023, photo consent, N-12 activation carried forward unchanged |

## PH05-M-ADOPT01 — Director CPU product-host adoption (read first)
| Field | Value |
|---|---|
| Task | PH05-M-ADOPT01: adopt the accepted CPU engine into the promoted native contract 1.5.0 product host |
| Foundation | `c2572623458c30697067e02d8f22e0acbda2e91a` merged forward by `5eeebb642e6238c8a84f648c446b406e0a7474b4` |
| **Tested executable SHA** | `9ee3102bff6e389f37aa240519d51ba1d9009756` — run [48560765718](https://github.com/hassan-anari/Blueberry/actions/runs/48560765718), 3/3 jobs success (first green run 48558976976 @ `3a30ac8`) |
| Engine package | bb.director **0.6.0** (new immutable identity; 0.5.2 stays as produced) — identities in ADOPTION_M_ADOPT01.md §5 |
| **Status** | **READY-FOR-DIRECTOR-CPU-ADOPTION-ACCEPTANCE** (CPU only). Optional GPU: unchanged, **disabled** (F4 valid NO-GO, F8 route = CR-002 4.5, TB-012 open) |

Record: [ADOPTION_M_ADOPT01.md](ADOPTION_M_ADOPT01.md) (changes, interface dispositions, validation, GPU boundary, Studio
handoff, limitations). Evidence text copies: `evidence/adopt01/`. Workflow: `.github/workflows/phase05-director-adopt.yml`
(push to `phase05/director` or dispatch). `phase05-director.yml` is dispatch-only from now on (frozen GPU memory experiments
are not re-run).

Exact commands (local, Linux):
```
cmake -S engines/director -B bd -DDIR_ENGINE_VERSION=0.6.0 && cmake --build bd -j
bd/dir_tests <repo> bd/bb_director.so out && bd/dir_interact <repo> out_i 60 && python3 tools/director/validate_outputs.py out
bd/dir_describe em.json && python3 tools/director/package.py --engine-dll bd/bb_director.so --engine-entry bb_director.so \
   --platform linux-x64 --engine-manifest em.json --packs engines/director/packs --version 0.6.0 --out canon
cmake -S . -B bf -DBB_FETCH_DEPS=ON -DBB_BUILD_TESTS=ON -DBB_WERROR=OFF \
   -DCMAKE_PROJECT_INCLUDE=$PWD/engines/director/tests/host/dir_host_inject.cmake && cmake --build bf --target dir_host
bf/dir_host "<root, may be non-ASCII>" canon engines/director/packs "<out>" 0.6.0 1.0.1
```
Engineering kit (Windows): artifact `director-adopt-engineering-kit-win64` → `run_dir_host.cmd [ROOT]`.

Exact next action: independent CPU adoption acceptance of PR #49 at the tested SHA (targeted: dir_assets, dir_engine host
modes, dir_view, dir_host). Then (separate tasks) the GPU remediation (CR-002 4.5, boundary in ADOPTION §6) and the
Director Studio UI binding of `director_view@1` after the owner adopts CONTRACT_DELTA §9.

## PH05-M02 — current state (history)
- Remediation record: [REMEDIATION_M02.md](REMEDIATION_M02.md). Evidence: [TEST_EVIDENCE.md](TEST_EVIDENCE.md) §PH05-M02 and
  `evidence/` (text copies + SHA256SUMS). Harness corrections: [CORRECTIONS.md](CORRECTIONS.md). F8 proposal:
  [F8_RUNTIME_COMPATIBILITY_PROPOSAL.md](F8_RUNTIME_COMPATIBILITY_PROPOSAL.md). Frozen criterion:
  [GPU_MEMORY_ACCEPTANCE_M02.md](GPU_MEMORY_ACCEPTANCE_M02.md) (unchanged).
- Canonical identities: bb.director 0.5.2 `8b0d47e2…9ce6` (DLL `3bb1853f…f96d`), bb.director.gpu.r3d 0.5.2 `2d352829…c8f3`
  (DLL `b4e80240…56c5`), bb.materials.core 1.0.1 `8f97d808…4f`, bb.assets.interior 1.0.1 `37ef1d9c…2c`.
- Resolved: F1, F2, F3 (engine side), F5, F6, F7, F11; CPU handle ownership (+497 → +0). Open: F4 (valid NO-GO), F8
  (owner decision), IR-05 (active verified asset selection = host interface), IR-01..IR-11, N-12, TB-012.
- The six frozen memory experiments of run 48372999699 are final and must not be re-run unless a material
  evidence-integrity problem is found (none found: all six VALID; verdict reproduced locally byte-for-byte in JSON).

### PH05-M02 checkpoints (remote SHAs verified on GitHub after each push)
| CP | Content | Remote SHA | CI |
|---|---|---|---|
| M02-1 | F1/F2/F3/F5/F6/F7/F11 + frozen F4 criterion (unverified) | `cdc3b19` | `[skip ci]` |
| M02-2 | CI for the remediation (real bbf_pkg job, frozen memory experiments + verdict, F1 step) | `0f17e0b` | run 48365714262 FAIL (memory series INVALID EVIDENCE; CPU control +497 handles) |
| M02-3 | verbatim QA harness copy (PR #54 @ 4d30a96) | `9f90e46` | `[skip ci]` |
| M02-4 | R1 evidence validity + R2 handle ownership; bb.director 0.5.2 | `757e2da` | **run 48372999699 success (tested SHA)** |
| M02-5 | QA validation copy retargeted (C-01..C-09) + active workflow | `445a31fba9b97cacff3c123f3e8cfe7585d6f2e4` | QA validation 48385157539 |
| M02-6 | preserved text evidence of run 48372999699 | `445d3922e4d90b4da0306fdb7375202c48bc3bdb` | `[skip ci]` |
| M02-7 | C-10 thread-origin diagnostics (INFO only) | `5e54fffe82bc8957a4b77a56684f92c688cfcc63` | QA validation 48386223379 |
| M02-8 | REMEDIATION_M02, F8 proposal, TEST_EVIDENCE, INTERFACE_REQUIREMENTS, CORRECTIONS, HANDOFF; QA validation evidence | see PR #49 | `[skip ci]` (docs only) |

### Exact commands (PH05-M02)
```
# evidence: download + verify each artifact zip against GitHub's digest, then
python3 tools/director/gpu_mem_rule.py mem --report gpu_mem_verdict.json --min-switch 500 --expect-renderer llvmpipe
#   (mem/ = the six director-gpu-mem-* artifacts of run 48372999699) -> identical to director-gpu-mem-verdict
python3 tests/qa-validation/phase05/director/tools/qa_pkg_static.py cpu-only <asset-packs> <gpu-r3d>   # 8 PASS / 0 FAIL
python3 tests/qa-validation/phase05/director/tools/qa_resign.py <canon> qavariant . qahist            # PM08 diagnostic
```
Windows: `.github/workflows/phase05-director.yml` (not re-run after 757e2da: no executable change) and
`.github/workflows/phase05-director-qa-validation.yml` (push to `tests/qa-validation/phase05/director/**` or dispatch).

### Known failures (recorded, not hidden)
- Frozen GPU memory verdict: NO-GO (switch first-150 continued growth; settled above limit; raw/precheck controls also fail).
- QA validation gates: qa job fails on L001, gpu job on I013 — QA baseline artifacts disclosed by QA (REVIEW §8);
  L002 failed once (48385157539) and did not reproduce (48386223379, C-10 diagnostics: no extra thread).

### Exact next action
Targeted delta review of PR #49 at tested SHA `757e2da` with the QA validation evidence. Owner decisions: F8 option
(A/B/D), IR-05 adoption, IR-01..IR-11 / CR-002, N-12. GPU stays disabled unless F4 is passed under the frozen rule
(only on new, valid evidence) and TB-012 owner hardware acceptance passes. No merge, no activation.

## PH05-M01 (history)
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
- GPU committed-memory plateau (~40-48 MB, non-monotonic) on Mesa llvmpipe — NOT root-caused; superseded by PH05-M02 F4 (valid NO-GO).
- Real package-manager integration: PH05-M01 NOT RUN; PH05-M02: real `bbf_pkg` (test trust) 17/17 and QA 11/0 — product activation still needs N-12.
- Native contract adoption and CR-002; IR-01..IR-10 owner decisions (proposals only).
- Director Studio UI / interactive window host not built; acceptance is headless harnesses.
- Actual AI provider integration and photo consent; proposal approval/consent/digest binding (IR-10) and location
  provenance (IR-04) are host integration requirements — the engine validates scenes only.
- Production signing and legal acceptance (test signatures `test-director-ci` only).
- Byte-reproducible compiler output not claimed.
- Known code debt: dir_gpu.c close/hostmu partly reviewed; render_shot mutates scene aspect copy; `../..` pack root assumes portable layout; one hang disables GPU for the process; -Wrestrict warnings on Linux.

Resolved at `839bfb6`: one canonical package per id@version (bb.director `ae6cd525…`); M6 engine-side untrusted-input
handling and acceptance cases.

## Next action (PH05-M01, superseded)
Independent review of PR #49 at tested SHA `839bfb6` — done by PR #54; see PH05-M02 above.


## PH05-M-GPU01 (2026-12-10) — GPU runtime adoption, F4 (branch `phase05/director-gpu`, Draft PR #85)
READY-FOR-DIRECTOR-GPU-TARGETED-ACCEPTANCE. Record: `GPU_ADOPTION_M_GPU01.md`. F8/IR-11 closed engine-side via the
1.5 runtime lease (`dir_gpu_rt.c`); `bb.director.gpu.r3d` 0.7.0 kind runtime, interface `bb3d_gpu@2`, no Mesa. F4 frozen
criterion GO on Windows software GL (run 48598081727, after corrections at `47d910e`); TB-012 physical GPU OPEN. GPU not
activated. Functional tested SHA `66bb562` (run 48602844271). PR #49 untouched.
