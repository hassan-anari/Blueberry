# I-SUBTITLE — Phase 06 handoff

## PH06-IJ-INT01 (current)

Status: **integration candidate** `integration/subtitle-rules-int01` (Rules-only Subtitle adoption, `bb.subtitle` 1.1.0, accepted by PH06-IJ-QA03 / PR #57). Not promoted; promotion into `phase03/integration` needs scoped owner approval. Record: `INTEGRATION_IJ_INT01.md` (inputs, exact package binding, preservation, C3, CI, Issue #68/#69 dispositions, remaining obligations RS-1..RS-8). Studio: `SUBTITLE_STUDIO_TRACKING.md` (SS-01..SS-09, EN/LTR + FA/RTL × Light + Dark). L1 stays a visible FAIL. The sections below are historical.

## PH06-I02 (current)

Status: **CONDITIONAL GO — component engineering, PH06-I-QA02 reviewed**. Product integration/activation NO-GO. Owner disposition and remaining adoption work: `OWNER_DISPOSITION_IQA02.md`, issue #68. Draft PR #51 stays Draft; no merge, no activation, no deployment.

| Item | Value |
|---|---|
| Tested executable source | `6e6747caad0d2dc36b2becf9b9a58ee7e73bacf6` (`bb.subtitle` **1.0.2**; `font.base` / `bb.tpl.core` 1.0.0 byte-identical to PH06-I01) |
| Author run / artifact | 48404629407 (all jobs success; selftest 79/0/0, golden 18/18, pm 16/16, contract 3849/0, outputs 43/43×3) / Windows 16336091584 (zip `f18c30d3ed04d7723388108c6314944d39bc92de1e764041bce99a421a711625`), contracts 16333658796 |
| DLL | `bb_subtitle.dll` 2 828 509 B, sha256 `0cf73832cd450ad47ac689fb34253b8bab32041cdc460ff6745e36ce13a038a7` |
| Author validation copy of the QA harness | run 48406171455 (pin `7c244a3`): **869/869, PASS 2 127, FAIL 0, INFO 45; PM NOT_RUN (E1)**; report 16336358273 (`d4c58e96…f626`), Windows 16336323141 (`26975eb7…991f`) |
| Previous candidate (kept) | `5919ce0` / 1.0.1, author 48399368057 / 16332959134; validation 48400516176: FAIL 2 (F2-R1), report 16333486565 (`4e0db6dc…b18`), Windows 16331329905 (`3a7efdf1…728`) |
| Documents | REMEDIATION_I02.md (dispositions F1–F8, F2-R1), CORRECTIONS.md (V1–V7, implementation corrections), TEST_EVIDENCE.md §I02 |

Independent QA #57 (run 48413261090): 1001/1001 cases, 3351 PASS / 5 FAIL / 131 INFO; original 869 cases 0 FAIL, PM 33/33, golden 18/18. F1–F6, F2-R1 and F8 resolved. F7 partially resolved; F7-R1, O1 and O2 scheduled for CR-002 Subtitle adoption (#68), not waived. D1/F8 interpretation recorded; E1 evidence text corrected, prevention fix scheduled in #68. No standalone I03 or broad repeat QA. See OWNER_DISPOSITION_IQA02.md.

For the delta reviewer: diff `5919ce0..6e6747c` is `bbs_interchange.c` (SRT line rule), `bbsub_tests.c` (SRT parser
criterion, Q2c) and the version bump; `9e4c1d3..6e6747c` is the full PH06-I02 delta. The validation copy diff against
QA `883e36a` is exactly V1–V7.

Open gates (unchanged): IR-01…IR-06, host asset resolution (IR-04), FriBidi LGPL distribution, production signing
(fixture test key only), runtime trust, production activation. Not touched: `contracts/`, shared contracts, QA branch
`phase06/qa-subtitle` / PR #57.

### PH06-I02 checkpoints (remote, fast-forward only, Git Data API)
| SHA | Content |
|---|---|
| `ebbca9d`, `45e3f40`, `52956d6` | plan, F1–F8 engine fixes + regressions, 1.0.1 packaging (unverified on Windows) |
| `5919ce0` | first remediation executable (1.0.1) + validation copy V1–V6 |
| `499aa41`, `6b7654e` | docs; pin of author run 48399368057 (validation 48400516176: FAIL 2) |
| `f9ba7b2` | recovered author evidence of 48399368057 + validation 48400516176 evidence |
| `6e6747c` | **F2-R1 executable (1.0.2)** — tested source |
| `7c244a3` | author evidence 48404629407 + V7 pin (validation 48406171455 PASS) |
| (next) | validation evidence, TEST_EVIDENCE / REMEDIATION / HANDOFF (docs/evidence only) |

---

## PH06-I01 handoff (historical, unchanged)

Status: **READY-FOR-INDEPENDENT-REVIEW** (Draft PR #51 kept as Draft; no merge, no activation).
Final executable source `9e4c1d3f8f017f699bd9bb7088b4d1c106c4dc5b`; Windows x64 CI run 48362910337 green
(selftest 67/0/0 with golden frames, real package-manager import 16/16, DLL closure, clean extraction, contract v1
3849/0, module outputs 43/43 ×3). Later commits are documentation/evidence only. Details: TEST_EVIDENCE.md.

This handoff was **recovered from the committed tree** at `2a11a40b7223fd858399934e859152b550240fa7` (continuation
session, 2026-12-09). The previous handoff (skeleton at `dc3a207`) was stale: it listed only the plan. Everything below
under "Recovered state" was read from committed files; nothing was taken from the previous private sandbox.

## Task
Native `subtitle@1` engine and shared subtitle compositor (PH06-I01).

- Repository: hassan-anari/Blueberry
- Accepted baseline: `001b5419ecad1b202c7d56b09a9263e18f31ed44` (main, PR #22 merge)
- Branch: `phase06/subtitle`; Draft PR #51 → `phase03/integration`
- Feasibility source transferred: PR #8 tested source `9cceb5dea7b0da5ddbd0b10956ed58e78a5429a7` (PR #8 HEAD `62cd866b…`)
- Text-library pins: PR #4 `spikes/native_media/ffmpeg/deps.lock` @ `0aa0039e` == PR #8
  `spikes/subtitle_intelligence/ffmpeg/deps.lock` @ `62cd866b` (identical pin lines, verified by diff this session)

## Recovered state (committed at 2a11a40)

| Obligation | State | Where |
|---|---|---|
| I1 ABI/lifecycle (`bbf_module_entry`, size-gated engine table, envelopes, errors, cancel/deadline, producer-owned memory, active_work) | source present; Linux harness PASS reported | `engines/subtitle/src/bbs_module.c`, `bbs_json.c`, `bbs_resources.c`, `bbs_fs.c` |
| I2 Transcript → SubtitleDocument, JCS SHA-256 verification | source present; Linux PASS reported | `bbs_compose.c`, `bbs_model.c`, `bbs_sha256.c` |
| I3 shared compositor (FreeType/HarfBuzz/FriBidi), premultiplied BGRA, PNG | source present (transferred from PR #8 behind `bbsc.h`) | `src/compositor/*`, `bbs_preview.c` |
| I5 import_srt / export_srt / export_ass / export_vtt | source present | `bbs_interchange.c` |
| I6 template primitives + 13 templates | present | `src/compositor/bbsc_template.c`, `templates/core/*/<ver>/template.json` (12 × 1.0.0, `community.sticker-tilt` 1.0.1) |
| I4/I7 typography, timing, seek, cancellation, lifecycle, visual harness | present | `harness/*` (selftest suites A/C/P/X/T/…/V/L; `bench`) |
| Fixtures generator | present | `engines/subtitle/tests/make_fixtures.py` |
| Fonts lock + fetch | present | `engines/subtitle/deps/FONTS.lock`, `fetch_fonts.sh` |
| `deps/deps.lock`, `deps/build_textdeps.sh` | was MISSING → **recreated** (pins verbatim from PR #4/#8; libass asm off) | `engines/subtitle/deps/` |
| `packaging/make_packages.py`, `ed25519_ref.py`, notices, `dll_closure.py`, `engine_manifest.json` | was MISSING → **recreated** | `engines/subtitle/packaging/`, `engines/subtitle/engine_manifest.json` |
| `tests/pkg_import/`, `tests/validate_outputs.py`, `tests/golden/check_frames.py` | was MISSING → **recreated / added** | `engines/subtitle/tests/` |
| Windows workflow | **created** `.github/workflows/phase06-subtitle.yml` (owner-requested; outside owned paths) | green: run 48362910337 |
| Golden frame hashes (V02) | **done**: `tests/golden/windows-x64.json` accepted after technical + cross-stack + visual validation; V02 PASS 18/18 | TEST_EVIDENCE §4 |
| Six documentation files | HANDOFF, SUBTITLE_ENGINE, COMPOSITOR_INTERFACE, INTERFACE_REQUIREMENTS, DEPENDENCY_LICENSE_INVENTORY, TEST_EVIDENCE | this directory |

### Corrections made in this session
- `src/bbs_resources.c`, `harness/bbsub_main.c`: data packages resolved in the real installed layout
  `store/<id>/<ver>/payload/` (found by the real package-manager import test); the engineering layout without
  `payload/` is kept as fallback. Linux dev check: selftest 66/0/1 on both layouts, identical frame hashes.
- `CMakeLists.txt`: `CJSON_HIDE_SYMBOLS` — the Windows export gate found 78 cJSON functions exported from
  `bb_subtitle.dll`; now only `bbf_module_entry`.
- `deps/build_textdeps.sh`: libass built with `-Dasm=disabled` (nasm not in the locked toolchain; harness-only).

### BB_PKG_TEST_DEFS check
`BB_PKG_TEST_DEFS` is a CACHE INTERNAL list set by `src/packages/CMakeLists.txt` only when the real package manager is
configured; it carries `BBF_PKG_REGISTRY_PKGREG/MEMBERSHIP/HAVE_STORAGE_EXT/HAVE_PIN_VERIFIED` so sources including
`pkg_internal.h` agree with the library. It is **not** the test-trust injection: that is `BBF_PKG_TEST_TRUST=1`, a
PUBLIC definition of `bb_packages_testtrust` (BB_BUILD_TESTS=ON). The root build cannot be `add_subdirectory`'d (root
and tests use `CMAKE_SOURCE_DIR`), so `tests/pkg_import/inject.cmake` is passed as `CMAKE_PROJECT_blueberry_INCLUDE`
and defines the test target in a deferred call at the end of the unchanged root. It fails configuration when the
target, `BBF_PKG_TEST_TRUST` or `BB_PKG_TEST_DEFS` is missing and records both (CI: `pkg_import_config.txt`).

### Open owner decisions
FriBidi LGPL distribution (DEPENDENCY_LICENSE_INVENTORY §4; engineering static build preserved, production
redistribution not approved); interface proposals IR-01…IR-06 (INTERFACE_REQUIREMENTS.md); release license;
signing authority. No frozen contract changed (`git diff 001b5419 -- contracts/ include/ src/ cmake/ tests/` empty).

### Reproduce (Windows, MSYS2 UCRT64 with the locked toolchain + meson 1.9.1)
```
bash engines/subtitle/deps/build_textdeps.sh $PWD/textdeps
bash engines/subtitle/deps/fetch_fonts.sh $PWD/basefonts
python engines/subtitle/tests/make_fixtures.py $PWD/fixtures          # needs tools/contracts requirements
cmake -S engines/subtitle -B build-sub -G Ninja -DCMAKE_BUILD_TYPE=Release -DBB_TEXTDEPS_DIR=$PWD/textdeps
cmake --build build-sub
python engines/subtitle/packaging/make_packages.py --dll build-sub/bb_subtitle.dll --fonts basefonts \
  --licenses textdeps/share/licenses --sources textdeps/share/blueberry/SOURCES.txt --out pkg --stage-store stage
build-sub/bbsub_harness selftest <abs dll> <abs stage> <abs contracts/v1/fixtures/native> <abs fixtures> <abs out> \
  engines/subtitle/tests/golden/windows-x64.json
cmake -S . -B build-pm -G Ninja -DBB_FETCH_DEPS=ON -DBB_BUILD_TESTS=ON \
  -DCMAKE_PROJECT_blueberry_INCLUDE=$PWD/engines/subtitle/tests/pkg_import/inject.cmake
cmake --build build-pm --target bbsub_pkg_import && build-pm/bbsub_pkg_import pkg/import pmroot pkg/test_key.json rep.txt
```

Reported (not reproduced here yet) Linux arm64 development evidence from the last session: selftest 66 PASS / 0 FAIL /
1 NOT_RUN; 91/91 contract checks. Not authoritative; no Windows result exists.

## Commands (engineering)
```
cmake -S engines/subtitle -B build-subtitle -G Ninja -DCMAKE_BUILD_TYPE=Release -DBB_TEXTDEPS_DIR=<prefix>
bbsub_harness selftest <bb_subtitle.dll> <packages-root> contracts/v1/fixtures/native <test-fixtures> <out> [golden.json]
bbsub_harness bench    <bb_subtitle.dll> <packages-root> contracts/v1/fixtures/native <test-fixtures> <out> [warm-iters]
```
Packages root layout: `<root>/store/font.base/1.0.0/fonts/*.ttf`, `<root>/store/bb.tpl.core/1.0.0/templates/<id>/<ver>/template.json`.

## Checkpoints
| # | Remote SHA | Content |
|---|---|---|
| 1 | `dc3a207` | Handoff skeleton |
| 2 | `13bed94`,`cdb7a9f` | PR #8 compositor transfer |
| 3 | `39e558a`,`355423a` | module core |
| 4 | `8cda87b`…`460103a` | harness, fixtures generator, templates |
| 5 | `ea9a4f2`,`eef361c`,`2a11a40` | Linux-green fixes (word mode, display-length budget, Style absent-vs-null) |
| 6 | `a89c531` | handoff recovered from tree |
| 7 | `c9cc6ad`…`36b09f5` | deps lock/script, packaging, import test, validators, workflow |
| 8 | `b8a7d06`,`6cb81aa`,`a1f4062` | CI bring-up fixes (meson, libass asm, cJSON exports) |
| 9 | `9e4c1d3` | golden references + evidence — **final executable source**, CI 48362910337 green |
| 10 | (docs commits after 9e4c1d3, see PR) | TEST_EVIDENCE, HANDOFF final; docs/evidence only |

## Push method (this session)
Git over HTTPS was not available from the sandbox; commits were published with the GitHub Git Data API
(blob → tree → commit with the remote head as parent → fast-forward ref update, never forced) and each checkpoint was
verified by re-reading the remote ref. Commit history is linear on top of `2a11a40`.

## Next action
Independent review of PR #51 at `9e4c1d3` (+ docs-only commits). Owner decisions listed above. No further engineering
work is pending for PH06-I01 acceptance obligations.
