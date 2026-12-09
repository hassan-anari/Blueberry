# M-DIRECTOR — test evidence (PH05-M01, PH05-M02)

Status vocabulary per AGENTS.md: PASS / FAIL / PARTIAL / BLOCKED / NOT RUN. Windows x64 CI results are recorded below
once the run on the exact executable source SHA completes; local results are development evidence only.

## PH05-M02 — Windows x64 CI on tested executable `757e2da0a37efa19cf375346f1fcf5704809a813`
Run [48372999699](https://github.com/hassan-anari/Blueberry/actions/runs/48372999699) (push, attempt 1): **11/11 jobs
success**. Companion runs on the same SHA: contracts-v1 48372999717 (push) and 48373019589 (pull_request), phase03-build
48373019751 — success. Runner `windows-2025`, MSYS2 UCRT64 locked (`lock_sha256 bf0b0b5e…f5f2`), gcc 16.2.0, cmake 4.5.1.
Text copies of the safe evidence: `evidence/run-48372999699/` (SHA256SUMS.txt). The executable source has not changed
since `757e2da`; later commits touch only `docs/development/phase05/agents/M-DIRECTOR/`, `tests/qa-validation/phase05/director/`
and `.github/workflows/phase05-director-qa-validation.yml` (enforced by the QA validation provenance step, C-06).

| Job (ID) | Result |
|---|---|
| windows-cpu (148550044738) | export surface `bbf_module_entry` only, system-only DLL closure; **`dir_tests` 194 PASS / 0 FAIL** (incl. `m02.f1_*` 4, `m02.f3_*` 8, `m02.f5_*` 4, `m02.f6_*` 3, `m02.f7_*` 5, `m02.f11_*` 4, handle-ownership regression 3 × 300 refused opens +0 handles + attribution case); `dir_interact` 25/0; fake-backend `dir_gpu_harness` missing 5/0, incompatible 5/0, precheck_fail 5/0, create_fail 5/0, render_fail 6/0, ok 11/0, hang 8/0; `test_packaging` 20/0 (incl. `schema1.no_undeclared_top_level_keys`, `schema1.asset_identity_in_provenance`); `check_packages` 3/0; asset packs 1.0.1 byte-identical to their canonical identity (6/6 `sha256sum -c`); clean extraction with packs 5/0, CPU-only 5/0; F1 installed layout under ASCII and `C:/bb u002 پوشه‌ها ü ✓/` 5/0 each, renders byte-identical (`667bdece…8bce`) |
| contract-validate (148551651935) | `validate_outputs` **98 PASS / 0 FAIL** |
| windows-gpu (148551652157) | GPU dist publishes only `bb.director.gpu.r3d@0.5.2`; `check_packages` 7/0 incl. identity of bb.director 0.5.2 (`a7ef6cf1…`/`8b0d47e2…`) and both 1.0.1 packs; installed layout smoke 5/0; installed R3D on Mesa llvmpipe 12/0 (40/40 switches, no-input 14.9 fps — 30 fps target not met on software GL, not gated —, close during render 823 ms), mapped `OPENGL32.dll` = pinned Mesa (`82899c97…`); system GL → refused → CPU 5/0 |
| windows-pm (148553874806) | real `bbf_pkg` (test trust) **17 PASS / 0 FAIL** (P000–P014, P020, P021); test-only resolver Mesa 12/12 (renderer llvmpipe, GL DLL = pinned Mesa), system GL 5/5 |
| windows-gpu-mem × 6 (148553874909 cpu, 148553875149 switch, 148553875018 raw, 148553875020 precheck, 148553874950 switch_pinned, 148553875129 raw_threads) | all series VALID (complete, 0 failures, llvmpipe, Mesa DLL proven) |
| gpu-mem-verdict (148566975835) | **NO-GO — a rule failed** (switch: first-150 private-bytes continued growth +8.59 MB / +8.28 per 100; settled 110.35 > 109.21 MB). Controls: cpu PASS (handles +0); raw, precheck FAIL. Details REMEDIATION_M02.md §F4 |

Artifacts (run 48372999699, expire 2027-01-08; test signatures `test-director-ci`, never production):

| Artifact | ID | Bytes | Digest |
|---|---|---|---|
| director-engine-cpu-win64 | 16316469747 | 305630 | sha256:b1da8d14e6c57ac917a82f7cf546458e190b18e42c9360a0e1738835dc05a98f |
| director-asset-packs | 16318254435 | 2806640 | sha256:204a0d48bd9654d4bc28bc1cdec28bd81c864db3dccb0f3a54f72b1569385948 |
| director-gpu-r3d-win64 | 16320115770 | 1766844 | sha256:cf1cbc425bdb6b24e5f41be627eefb005da74b562c3c611b08c1d7b915d2a6f5 |
| director-gpu-test-harnesses-win64 | 16320350475 | 681420 | sha256:359705bb91998c604a7a06204361e3ff11786d6a32887d2d7fee9885e7c9afba |
| director-evidence-windows-cpu | 16318930192 | 30650246 | sha256:596a24cc9480bd099c386877bf29950ac4bcd47937aa8189e8c0ab5c675464ad |
| director-evidence-windows-gpu | 16320415490 | 3906616 | sha256:36c3807132763def7b1a92bac9ac8f99945923898a81e87bef8ac46927c25884 |
| director-evidence-windows-pm | 16319280403 | 2953592 | sha256:5f8f905fff21fd186396f7415be34db78a36e25f1b5361a95a78867b6fec19c5 |
| director-evidence-contract-outputs | 16316469832 | 2802 | sha256:43c1eab8ae89217ed66ad9b9c7dd402b90ea892bbf09ebbf45432edf14bee190 |
| director-gpu-mem-switch | 16323191404 | 6876 | sha256:3ec65812b865ac7be38fda60a35ed79a3d01c4b20b102718b3d85a79e042f203 |
| director-gpu-mem-raw | 16322995685 | 6866 | sha256:a71d0b0b05011f18a1c6aaa5443cdf9c55aba5e1c8139883ad04697fd5536e13 |
| director-gpu-mem-precheck | 16318013237 | 5424 | sha256:1da3dcfaab10753542bb2504d0dd282bdad41de9047d44bdb8aaab5f192f91b5 |
| director-gpu-mem-cpu | 16318439127 | 3218 | sha256:a80cdead24346ddc2d5ba900295027f6b4daeecf0a104ef610c54c67e63220e5 |
| director-gpu-mem-switch_pinned | 16321316350 | 4831 | sha256:79f028387c07918df57eb30d352b5bbb9898e45fe2605045e2e4c056e94349b7 |
| director-gpu-mem-raw_threads | 16318674749 | 4857 | sha256:656c9bc6e6df536a1c4fce6b99623dd1fe7a042d578d6dcb10b0a464a68562b4 |
| director-gpu-mem-verdict | 16323301599 | 4875 | sha256:40f90adf07cc3648ee0cddb4a2cedef7e6279943e78b5a7bb63e9708facf4c93 |

Each artifact zip was downloaded and its SHA-256 compared with the digest above (all equal) before any evidence was read.

### Exact package identities (canonical; one per id@version)
| Package | Archive SHA-256 | Manifest SHA-256 | Entry / identity |
|---|---|---|---|
| bb.director@0.5.2 (native, `director-engine`) | 8b0d47e229f5d58499714e290f7a215b32defd2e3ecddb990133bcc35a409ce6 | a7ef6cf1471ccff4bc19ab008e1cb62f0e4a348c484185de24ce6f4542980c79 | `bb_director.dll` 3bb1853fafc9bb81300d478c01698812496afa9914163e0c3392f7c25d82f96d (644440 B), source 757e2da |
| bb.director.gpu.r3d@0.5.2 (native, `runtime`; depends bb.director 0.5.2) | 2d3528291d0a35048d52b4487ce1f94d4059766272dfdca5d727bdccb74fc8f3 | 42867a78c976b1b07ea58446da568c938b56d32a7662b73312bfd4faf5424068 | `bb3d_gpu_r3d.dll` b4e80240a81852f2edb1d4cb9e1951074329ae54ccf351a773e4d27170b856c5; R3D 86303391 (v0.11.0), raylib c1ab645c |
| bb.materials.core@1.0.1 (asset) | 8f97d808b2f63b9c68c9900f95ec55cd9fa855cc238b8889badfa7a9a5543e4f | 796add12ca0a6136a53bc60af8a36d5a20a8df3bc172151f3c135ba33b5ba0fa | `provenance.pack_identity_sha256` = SHA-256(pack.json) 7ff54f913f56d9114df5e8c01f8ac4b6a35022da6580807365e0ab93c04c100c; source 0f17e0b |
| bb.assets.interior@1.0.1 (asset; depends bb.materials.core 1.0.1) | 37ef1d9c0dfdf04ff25a0de96f523f3b9dba14e864dc00550f2cc40a7473f12c | 10c10a91168b69f717a17d77482f922af2b1b1112e116c1f791005ad4fb7640a | 1728aa42f84d2b2eedf4d6de9092da47d7c246ad869b4a4b6d0f9fe2be3a4159; source 0f17e0b |

Superseded identities stay as produced and are never reused: bb.director 0.5.0 (`ae6cd525…`, M01) and 0.5.1 (0f17e0b
build), packs 1.0.0 (`efb711e3…`, `c0022c87…`; not schema-1 conformant, F2). Pinned Mesa 26.3.1 (CI only, never shipped):
archive `c7d8c39f…09cf`, `opengl32.dll` `82899c97…b12a`.

### PH05-M02 QA validation (copy of the PR #54 harness on the exact artifacts above)
Workflow `phase05-director-qa-validation.yml`; corrections C-01..C-10 in CORRECTIONS.md; text evidence in
`evidence/qa-validation/`. Both runs verified all 11 input artifacts (digest, producing run, head SHA, per-file SHA256SUMS),
the installed DLL `3bb1853f…` and both backend copies `b4e80240…`.

| Suite | QA run 48353718987 on 0.5.0 (reference) | Run [48385157539](https://github.com/hassan-anari/Blueberry/actions/runs/48385157539) @ 445a31f | Run [48386223379](https://github.com/hassan-anari/Blueberry/actions/runs/48386223379) @ 5e54fff (authoritative) |
|---|---|---|---|
| MSVC host suite (exact `bb_director.dll`) | 145 PASS / 7 FAIL (D010, D037, C020–C022, U002, L001) | 150 / 2 (L001, L002) | **151 PASS / 1 FAIL (L001)**, 9 INFO |
| cycles (30 load/unload) | L010 PASS | PASS | PASS (handles 57→57, threads 2→2, image unmapped each time) |
| image assertions `qa_images.py` | 18/0 | 18/0 | 18/0 |
| static packages `qa_pkg_static.py` | 7 / 1 (K06 FAIL, F2) | 8/0 | 8/0 |
| contract validation `qa_validate.py` | PASS | 4/0 | 4/0 |
| real package manager `qa_dir_pm` | 9 / 3 (PM04/PM05 F2, PM21 F3; PM10 skipped) | 11/0 | **11 PASS / 0 FAIL** (PM00–PM08, PM10, PM11, PM30), PM07 INFO (F8) |
| GPU func on Mesa (exact backend) | 13/0 | 13/0 | 13/0 (F011 llvmpipe; F017 12 cycles handles 258→258; F018 16.1 fps) |
| system GL / fake backends | 1/0, 1/0, 5/0 | same | same |
| interactive session (rebuilt core) | 11 PASS / 1 FAIL (I013) | 11 / 1 (I013) | 11 / 1 (I013) |

Remediation checks that changed from FAIL to PASS: **D010** (F5), **D037** (F6), **C020–C022** (F7: 3/137/447 ms for
1/100/400 ms deadlines on an 8287 ms render), **U001/U002** (F1), **PM04/PM05 + K06** (F2), **PM10** (F3, the engine loaded
from the store as the Core host loads it renders the PM-installed pinned packs, no placeholder), **D004** now refused
`BBF_E_INCOMPATIBLE` (F11; INFO by QA design). **PM08**: a validly test-signed 0.5.2 with different archive bytes over
the canonical one → `BBF_E_CONFLICT`, canonical entry still verifies.

Remaining FAILs and their classification (identical to QA's own disclosure, REVIEW §8, not engine findings):
- **L001** — QA baseline artifact: the "before" snapshot is taken while earlier test threads are still exiting (threads
  4→1); memory after render 200→600 is flat (10.1→4.0 MB, run 48386223379; 3.8 / 10.1 flat in 48385157539).
- **I013** — one or two `GetProcessTimes` ticks (15.6 / 31.2 ms) and OS loader workers in the MinGW harness process; the
  exact-DLL MSVC idle check L002 is the authoritative one.
- **L002 in run 48385157539** (3 threads after work) — did not reproduce in 48386223379 (threads 1; C-10 diagnostics L003
  "none", L004 thread count 1). In 48385157539 the same 3 threads persisted after `FreeLibrary` with the engine image
  unmapped (D099), so they cannot run engine code; attributed to process/OS threads, not the engine.
Both validation workflow runs therefore end with the qa and gpu job gates failing on these QA-classified checks, exactly
as QA's authoritative run did; no check was relaxed to hide them.

## PH05-M01 — Windows x64 CI (workflow `phase05-director.yml`) — superseded for acceptance by PH05-M02 (kept as history)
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
