# I-SUBTITLE — Phase 06 PH06-I01 handoff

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
