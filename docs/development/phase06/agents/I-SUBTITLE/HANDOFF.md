# I-SUBTITLE — Phase 06 PH06-I01 handoff

Status: IN PROGRESS (Draft PR #51). Not ready for review. Windows x64 CI NOT RUN yet.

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
| `deps/deps.lock`, `deps/build_textdeps.sh` | **MISSING (never pushed)** — referenced by `CMakeLists.txt` | to recreate |
| `packaging/make_packages.py`, `ed25519_ref.py`, notices, bundle scripts, `engine_manifest.json` | **MISSING** | to recreate |
| `tests/pkg_import/`, `tests/validate_outputs.py` | **MISSING** | to recreate |
| Windows workflow `phase06-subtitle.yml` | **MISSING** | to create |
| Golden frame hashes (V02) | **NOT RUN** — by code inspection the single NOT_RUN is V02, which records NOT_RUN when no golden file is passed | to produce on Windows + visually validate |
| Six documentation files | only HANDOFF.md exists | to write |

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
| 6 | (this commit; see PR) | handoff recovered from tree |

## Next action
Recreate `deps/deps.lock` + `deps/build_textdeps.sh` from the recovered pins, then packaging/notices/manifest, then the
Windows workflow; push before the first CI run.
