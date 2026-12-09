# M-DIRECTOR — test evidence (PH05-M01)

Status vocabulary per AGENTS.md: PASS / FAIL / PARTIAL / BLOCKED / NOT RUN. Windows x64 CI results are recorded below
once the run on the exact executable source SHA completes; local results are development evidence only.

## Windows x64 CI (workflow `phase05-director.yml`)
**PASS** on tested executable SHA `839bfb6b7f7ebc04a1bf2c4d33b66374704be8a2` (M6 completion + canonical package
identity) — run [48343456856](https://github.com/hassan-anari/Blueberry/actions/runs/48343456856), conclusion success.
Companion `contracts-v1` runs 48343457161 (push) and 48343480324 (pull_request): success. Runner `windows-2025`,
MSYS2 UCRT64 (locked). The engine source (`dir_scene.c`), tests, packaging tools and workflow changed after `8912a46`,
so every Windows job was rerun; the `8912a46` evidence is kept below as history and is superseded for acceptance.

| Job (ID) | Step results |
|---|---|
| windows-cpu (148444001437) | build PASS; export surface + DLL closure system-only; `dir_tests` **162 PASS / 0 FAIL** (96 earlier cases + 66 M6 cases); `dir_interact` 25/0; fake-backend `dir_gpu_harness` missing 5/0, incompatible 5/0, precheck_fail 5/0, create_fail 5/0, render_fail 6/0, ok 11/0, hang 8/0; canonical packaging + `check_packages` 3/0; `test_packaging` **18/0**; packaging metadata deterministic for the same built DLL (second `package.py` run, `SHA256SUMS.txt` byte-identical); clean extraction with spaces: `dir_pkg_smoke` with packs 5/0, CPU-only without packs 5/0; Gate PASS |
| windows-gpu (148445726276), `needs: windows-cpu` | downloaded `director-engine-cpu-win64` + `director-asset-packs`, `sha256sum -c` OK for all 10 canonical files; published ONLY `bb.director.gpu.r3d@0.5.0` (no competing bb.director/asset package; step asserts it); `check_packages canonical dist/gpu --expect-identity` 4/0 + identity 3/3 (bb.director manifest `da2e67ed…`, archive `ae6cd525…`); installed GPU DLL byte-identical to the build; canonical `bb.director` from the CPU+GPU installed layout (system PATH only): `dir_pkg_smoke` 5/0 with packs; **installed** R3D package on Mesa llvmpipe 26.3.1 (GL 4.6): `dir_gpu_harness` ok 11/0 — 40/40 CPU→GPU→CPU cycles, render target created once, no-input 40 frames in 5.0 s (8.0 fps, worst 1358 ms; 30 fps target NOT met on software GL, reported, not gated), close during active render 1365 ms (bound 8000 ms), memory (unchanged gate): private bytes floor 50.9 MB, peak 99.4 MB, envelope max 97.3 → 99.4 / min 49.3 → 49.9 MB (38 cycles), working set 66.9 → 102.8 MB reported; installed package with system GL only: precheck refused (OpenGL 1.1 GDI Generic) in 152.1 ms → CPU fallback 5/0; Gate PASS |
| contract-validate (148445726313) | `validate_outputs` **93 PASS / 0 FAIL** (49 earlier outputs + M6 validation results) |

Artifacts (run 48343456856, expire 2027-01-08; test signatures `test-director-ci`, never production):

| Artifact | ID | Bytes | Digest |
|---|---|---|---|
| director-engine-cpu-win64 (canonical bb.director) | 16302699748 | 302975 | sha256:60b7c6ed31a0f07cf6592ecd246ee4ce1c328d0b13039baaa9be6632697abc49 |
| director-asset-packs (canonical packs) | 16303298835 | 2806640 | sha256:d18060eaf91c58dea31a45d85bfb017c2b25e2809c7afd043ccb3a70607e9072 |
| director-gpu-r3d-win64 (GPU backend only) | 16305037400 | 1766080 | sha256:ee54871a8af709f369e8e7f993c6348ccbffe14edd2eb8c46886400f22a10be5 |
| director-evidence-windows-cpu | 16302624689 | 8016861 | sha256:da89120d997f56cfe831f605276f929d065c0c0bf671a221d0a958cd7b448b25 |
| director-evidence-windows-gpu | 16306300803 | 3906013 | sha256:82608a3d035e3e73da7998f33c38e979351c20355196035b276f631ab46818fd |
| director-evidence-contract-outputs | 16304119788 | 2674 | sha256:7f40e2f279fc82ead770bfb155e0fc6529f98dbae04110052caf0da6d0476c07 |

### Canonical packages (one per id@version)
| Package | Producer | Zip bytes | Installed bytes | Files | Archive SHA-256 | Manifest SHA-256 |
|---|---|---|---|---|---|---|
| bb.director@0.5.0 | windows-cpu only | 300343 | 641838 | 3 (`bb_director.dll`, `licenses/DEPENDENCY_LICENSE_INVENTORY.md`, `licenses/THIRD_PARTY_NOTICES.txt`) | ae6cd5251c7d6d91f615ea80059c7b405c73cb8dbeafacefea830e5529bff519 | da2e67eddf88a0463a7c3efde0af71a544d2bffa2fedb5790f6426472061f68f |
| bb.materials.core@1.0.0 | windows-cpu only | 1075070 | 1099880 | 35 | efb711e3768dab51923d53cdabfb05b7807060e68ad7991eead0cd19bae87581 | 8dae4d59e114ce026267a9fec7edb80ec56514cc91a5f61b3596c90406661cc1 |
| bb.assets.interior@1.0.0 | windows-cpu only | 1783481 | 2617414 | 34 | c0022c874cf02b28e4043880a4028327cbd76dab279101d06c72d80c3bc3c377 | 6e0b3e4ede6f497be717bdb170d7844bf73e60dd62e6245b48abcd46a80e0c4e |
| bb.director.gpu.r3d@0.5.0 (depends on bb.director@0.5.0) | windows-gpu only | 1788663 | 4005720 | 4 (`bb3d_gpu_r3d.dll`, R3D, raylib, THIRD_PARTY_NOTICES) | 067a201e8e03c4cd50c97c451a00ec93050bdc4c7c57a638ca376fdc031b7873 | 0c927d98ea4d6ebc8b2d240f53d8acfdc4448d619b7555465c3f2f9408d83b31 |

The GPU dist's `packages.json` records `requires: bb.director@0.5.0 manifest da2e67ed… archive ae6cd525…`, equal to
the canonical row. Package hashes include `source_sha` provenance, so they change with every source revision; they
are deterministic for the same built DLL and inputs. **Byte-reproducible compiler output is not claimed** (not
demonstrated). The old discrepancy (`0582e6a1…` 3 files vs `856e9235…` 2 files at `8912a46`) is resolved by construction:
the GPU job no longer builds a `bb.director` package.

`test_packaging.py` (18/0, stand-in payloads): canonical producer; deterministic metadata; GPU publishes only its
backend; GPU depends on the canonical director (manifest + archive hash recorded); refuses to re-package director,
refuses without `--canonical`, refuses a missing canonical version and a canonical identity mismatch; CPU+GPU and
CPU-only installs of the canonical package (same DLL bytes in both layouts); idempotent identical reinstall; competing
package for the same id@version rejected; an installed version is never overwritten; unresolved dependency rejected;
another version does not satisfy an exact dependency; non-canonical director detected by `--expect-identity`; tampered
archive rejected with nothing installed. Not the Core `bbf_pkg` import path (NOT RUN).

### M6 acceptance cases (`dir_tests`, prefix `m6.`; 66 cases)
Scene validation only — no proposal approval is implied (see DIRECTOR_ENGINE.md M6). Every rejection case also renders
to an output path holding a sentinel file and checks the render is refused (`BBF_E_FORMAT`) and the file unchanged.
- strict structure: unknown member `proposal_id`, missing `provenance`, schema `…v2`, duplicate JSON key, nesting 300
  deep, 20 000-byte string;
- asset references: Windows path, file name, uppercase, empty, non-string; pack asset without its pin reported
  `unknown_asset` and drawn as placeholder (pack never used implicitly); pinned 2.0.0 with 1.0.0 installed never
  substituted;
- dimensions/transforms: room width 100.5, depth -5, height 51; scale 101 and -1; position 1e5 and 1e308, rotation
  1e6, camera target 2000 (`out_of_bounds`); FOV 1; 2-component vector; string coordinate; preview height 15;
- non-finite: `NaN`, `Infinity`, `-Infinity`, `1e999`, `-1e400` refused by the parser (never clamped);
- identifiers: uppercase, leading digit, 49 chars, Cyrillic homoglyph, space, embedded NUL, duplicate object id,
  duplicate shot id, truncated UUID;
- pins: 10 non-exact versions (`^1.0.0`, `1.0`, `v1.0.0`, `latest`, empty, `01.0.0`, trailing space, `1.0.x`,
  `>=1.0.0`, `1.0.0-01`) → `version_not_exact`; exact `1.0.0-rc.1+build.5` accepted; missing version; uppercase SHA;
- uncertainty: `room.certainty` measured / estimated / unknown preserved byte-identically through the canonical round
  trip; missing or null certainty rejected;
- non-mutation + determinism: an accepted proposal-derived scene (packs pinned); a rejected next-revision proposal
  (rev 3, position 1e300) does not touch the accepted preview file; the accepted scene re-validates, re-exports and
  re-renders identically afterwards; reordered members + whitespace give the same shot list and preview bytes;
  validation output carries only schema/valid/issues; no state retained (resources idle, bytes_reserved 0).

### Previous tested SHA `8912a46` (superseded for acceptance; kept as history)
Run 48338322574 success: windows-cpu 148425435817 (`dir_tests` 96/0, `dir_interact` 25/0, fake backend all PASS,
`check_packages` 3/0, `dir_pkg_smoke` 5/0 + 5/0), windows-gpu 148425436639 (ok 11/0, 40/40 cycles, 7.9 fps, close
1376 ms, private bytes floor 50.4 / peak 98.2 MB, envelope max 96.4 → 98.2 / min 49.7 → 49.5 MB, system GL refused in
80.6 ms), contract-validate 148427821521 (49/0). Artifacts: director-engine-cpu-win64 16301829241 (301821 B,
sha256:61849eeb…), director-gpu-r3d-win64 16300883900 (1765146 B, sha256:31b9c73c…), director-asset-packs
16301317862 (2806636 B, sha256:41959d05…), evidence-windows-cpu 16302746181, evidence-windows-gpu 16303505201,
evidence-contract-outputs 16302074169. Packages then: bb.director@0.5.0 CPU job `0582e6a1…` (3 files) and GPU job
`856e9235…` (2 files) — the discrepancy resolved at `839bfb6`.

### Earlier failing runs (kept for the record)
| Run | SHA | Result |
|---|---|---|
| 48342816770 | `6f697c6` | windows-cpu: every test PASS (`dir_tests` 162/0, `test_packaging` 18/0) but Gate FAIL — `cmp` is not in the locked MSYS2 package set (packaging determinism step exit 127); windows-gpu skipped (needs windows-cpu); contract-validate PASS 93/0. Fixed at `839bfb6` with a Python byte compare. |
| 48334906276 | `05a974b` | FAIL — windows-cpu and windows-gpu builds: `OUT` macro collided with windows.h; pthread link errors. contract-validate PASS. |
| 48335749372 | `07a72fc` | windows-cpu PASS, contract-validate PASS; windows-gpu 10/1 — memory gate on working set (end-delta 66.5 -> 99.2 MB) failed; working set alternated ~67 / ~100 MB between cycles. |
| 48337007612 | `bb66177` | windows-cpu PASS, contract-validate PASS; windows-gpu 10/1 — committed private bytes alternated between a ~50 MB floor and a ~93 MB plateau and returned to the floor (cycles 9, 12, 15), so the slope gate failed though usage was not monotonic. |

### GPU memory-gate methodology history (complete; threshold not weakened after `8912a46`)
| # | Introduced | Metric and rule | Outcome | Why it was replaced |
|---|---|---|---|---|
| 1 | CP-06/`07a72fc` | process **working set**, endpoint delta between early and last cycle must stay small | FAIL in 48335749372 (66.5 → 99.2 MB) | working set alternated ~67 / ~100 MB between cycles; an endpoint delta depends on which phase the last cycle lands in |
| 2 | `bb66177` | **committed private bytes**, least-squares slope + total growth over 20 cycles | FAIL in 48337007612 | private bytes alternated between a ~50 MB floor and a ~93 MB plateau and returned to the floor (cycles 9, 12, 15): not monotonic, so a slope gate misreads oscillation as growth |
| 3 | `8912a46` (current, unchanged at `839bfb6`) | committed private bytes, 40 cycles (38 measured): **bounded** peak < cycle-2 floor + 64 MB **and no accumulation** — first-half vs second-half max envelope and min envelope each grow < 8 MB | PASS in 48338322574 and 48343456856 | — |

Observed oscillation at `839bfb6` (run 48343456856): private bytes return to ~49-54 MB at cycles 0-7, 12, 15, 19, 22,
26, 29 and sit at ~88-99 MB otherwise; working set ~66-67 vs ~100-108 MB. The ~40-48 MB committed-memory plateau on Mesa
llvmpipe is **NOT root-caused**; no fix or root cause is claimed. It remains an independent-QA and TB-012
owner-hardware acceptance item; no Mesa optimisation or GPU-engine replacement was attempted.

## Local development evidence (Linux x86_64 gcc, Xvfb + Mesa llvmpipe) — NOT acceptance
| Suite | Result |
|---|---|
| `dir_tests` | 162 PASS / 0 FAIL (at `839bfb6`; 96 before M6) |
| `validate_outputs.py` (contract schemas, hash-pinned toolchain versions) | 93 PASS / 0 FAIL |
| `test_packaging.py` | 18 PASS / 0 FAIL |
| `dir_interact` (30 frames) | 25 PASS / 0 FAIL; 1280x720 viewport p50 16.0 ms / p95 16.6 ms (62.9 fps); idle 2 s 0.04 ms CPU |
| `dir_gpu_harness` fake backend: missing, incompatible, precheck_fail, create_fail, render_fail, ok, hang | all PASS; stall detected at 1531 ms with 1500 ms timeout, CPU fallback 20 ms, abandoned thread cleaned up |
| `dir_gpu_harness` REAL R3D backend on Xvfb/llvmpipe (3 cycles) | 11 PASS / 0 FAIL; 6.0 fps continuous no-input (software GL), close during render 1668 ms (bounded by 8000 ms) |
| `check_packages.py` + `dir_pkg_smoke` (with packs, CPU-only without packs) | PASS |
