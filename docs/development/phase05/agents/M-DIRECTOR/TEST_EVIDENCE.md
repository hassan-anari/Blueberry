# M-DIRECTOR — test evidence (PH05-M01)

Status vocabulary per AGENTS.md: PASS / FAIL / PARTIAL / BLOCKED / NOT RUN. Windows x64 CI results are recorded below
once the run on the exact executable source SHA completes; local results are development evidence only.

## Windows x64 CI (workflow `phase05-director.yml`)
**PASS** on tested source SHA `8912a461f6908a3bbba65981061a00bc718964fb` — run
[48338322574](https://github.com/hassan-anari/Blueberry/actions/runs/48338322574) (conclusion success). Companion
`contracts-v1` runs 48338322555 (push) and 48338338466 (pull_request): success. Runner: `windows-latest`, MSYS2 UCRT64.

| Job (ID) | Step results |
|---|---|
| windows-cpu (148425435817) | build PASS; `bb_director.dll` exports only `bbf_module_entry`, DLL closure system-only; `dir_tests` 96 PASS / 0 FAIL; `dir_interact` 25 PASS / 0 FAIL — viewport 1280x720 p50 22.0 ms / p95 29.7 ms (44.0 fps; reported, not gated), preview 1080x1920 392.4 ms, 1920x1080 178.3 ms, edit/redraw soak 200 RSS 116.3 -> 113.0 MB, idle 2 s 0.00 ms CPU; `dir_gpu_harness` fake backend missing 5/0, incompatible 5/0, precheck_fail 5/0, create_fail 5/0, render_fail 6/0, ok 11/0, hang 8/0 (stall detected 1567 ms with 1500 ms timeout); `check_packages` 3/0; `dir_pkg_smoke` with packs 5/0, packs removed (CPU placeholder) 5/0; clean extraction to a path with spaces PASS; Gate PASS |
| windows-gpu (148425436639) | R3D v0.11.0 + raylib backend built; Mesa llvmpipe 26.3.1 (software GL 4.6): `dir_gpu_harness` ok 11 PASS / 0 FAIL — 40/40 CPU->GPU->CPU switch cycles, render target created once in continuous run, no-input 40 frames in 5.0 s (7.9 fps, worst 1346 ms; 30 fps target reported, NOT met on software GL, not gated), close during active render 1376 ms (bound 8000 ms), memory bounded: committed private bytes floor 50.4 MB, peak 98.2 MB, envelope max 96.4 -> 98.2 / min 49.7 -> 49.5 MB (1st -> 2nd half, 38 cycles); system GL (GDI Generic 1.1) refused by precheck in 80.6 ms with CPU fallback 5/0; `check_packages` 4/0; Gate PASS |
| contract-validate (148427821521) | `validate_outputs` 49 PASS / 0 FAIL against the frozen contract schemas |

Artifacts (run 48338322574, expire 2027-01-08; test signatures `test-director-ci`, never production):

| Artifact | ID | Bytes | Digest |
|---|---|---|---|
| director-engine-cpu-win64 | 16301829241 | 301821 | sha256:61849eeb7547fa9039ccbad944317877d4903df812a6df83a79f6e26714255c4 |
| director-gpu-r3d-win64 | 16300883900 | 1765146 | sha256:31b9c73cafd1290895a2e9a710c2d0a6f75b8bdabffa27840fcc621043121ccb |
| director-asset-packs | 16301317862 | 2806636 | sha256:41959d057f00847c269456d07aaaf34038d1583ed206a33cd8afd0f8031b0477 |
| director-evidence-windows-cpu | 16302746181 | 6508367 | sha256:fea8a615511f52cf4e2db260135bc646b85f6fa5baf9be8057b23178da2e39f6 |
| director-evidence-windows-gpu | 16303505201 | 1403313 | sha256:156957e2b02042dd053f431954a49d4ee928a82acb83ff778dd3c35f04febca1 |
| director-evidence-contract-outputs | 16302074169 | 1779 | sha256:4b5c7146592928d2c64aa3085b9166cadd771dbc888b492f807c99045d370c7b |

Packages (as reported by `check_packages.py` in the run):

| Package | Kind | Zip bytes | Installed bytes | Files | SHA-256 (zip) |
|---|---|---|---|---|---|
| bb.director@0.5.0 (CPU job) | native | 299185 | 639045 | 3 | 0582e6a1119551ab5dc7d94dadea122aeca35f716c9a87c24ca2e0b65fa3152a |
| bb.director@0.5.0 (GPU job layout) | native | 297373 | 636188 | 2 | 856e9235a8852fdac25edeadb1127eef98b56ff2a772a92608223b118dadf6c4 |
| bb.director.gpu.r3d@0.5.0 | native | 1787144 | 4003362 | 3 | 7424206562ef8195abe0e26ec3e664a154b1c3abc739c7e93984bc59d5f065f5 |
| bb.materials.core@1.0.0 | asset | 1075070 | 1099880 | 35 | efb711e3768dab51923d53cdabfb05b7807060e68ad7991eead0cd19bae87581 |
| bb.assets.interior@1.0.0 | asset | 1783481 | 2617414 | 34 | c0022c874cf02b28e4043880a4028327cbd76dab279101d06c72d80c3bc3c377 |

The two bb.director@0.5.0 zips differ (each job packages its own build; 3 vs 2 files). The CPU job's zip is the one
published as `director-engine-cpu-win64`. Reconciling to one reproducible package is an open item.

### Earlier failing runs (kept for the record)
| Run | SHA | Result |
|---|---|---|
| 48334906276 | `05a974b` | FAIL — windows-cpu and windows-gpu builds: `OUT` macro collided with windows.h; pthread link errors. contract-validate PASS. |
| 48335749372 | `07a72fc` | windows-cpu PASS, contract-validate PASS; windows-gpu 10/1 — memory gate on working set (end-delta 66.5 -> 99.2 MB) failed; working set alternated ~67 / ~100 MB between cycles. |
| 48337007612 | `bb66177` | windows-cpu PASS, contract-validate PASS; windows-gpu 10/1 — committed private bytes alternated between a ~50 MB floor and a ~93 MB plateau and returned to the floor (cycles 9, 12, 15), so the slope gate failed though usage was not monotonic. |

Memory gate change, stated plainly: from `8912a46` the GPU switch memory case gates on committed private bytes being
bounded (peak < cycle-2 floor + 64 MB) with no accumulation (first-half vs second-half max and min envelopes each grow
< 8 MB) over 38 measured cycles, instead of an endpoint delta. The ~43-48 MB plateau is NOT root-caused; it was observed
only on Mesa llvmpipe (software) and must be re-checked on owner hardware (TB-012).

## Local development evidence (Linux x86_64 gcc, Xvfb + Mesa llvmpipe) — NOT acceptance
| Suite | Result |
|---|---|
| `dir_tests` | 96 PASS / 0 FAIL |
| `validate_outputs.py` (contract schemas, hash-pinned toolchain versions) | 49 PASS / 0 FAIL |
| `dir_interact` (30 frames) | 25 PASS / 0 FAIL; 1280x720 viewport p50 16.0 ms / p95 16.6 ms (62.9 fps); idle 2 s 0.04 ms CPU |
| `dir_gpu_harness` fake backend: missing, incompatible, precheck_fail, create_fail, render_fail, ok, hang | all PASS; stall detected at 1531 ms with 1500 ms timeout, CPU fallback 20 ms, abandoned thread cleaned up |
| `dir_gpu_harness` REAL R3D backend on Xvfb/llvmpipe (3 cycles) | 11 PASS / 0 FAIL; 6.0 fps continuous no-input (software GL), close during render 1668 ms (bounded by 8000 ms) |
| `check_packages.py` + `dir_pkg_smoke` (with packs, CPU-only without packs) | PASS |
