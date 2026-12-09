# Phase 01R-D — continuation handoff

Branch `feasibility/phase01r-d-subtitle-intelligence`, Draft PR #8 (open, unmerged). Updated with every checkpoint.
Everything needed to resume is on GitHub; no private sandbox state is required.

## Checkpoints (continuation agent, 2026-12-06)

| SHA | Content |
|---|---|
| d679e10 | starting HEAD (previous agent) |
| 93f13b2 | audio preservation, Lab worker snapshots + mutex job state, async tinyasr, input validation, pinned base fonts, portable staging (81 tests) |
| 51989ac | Windows workflow + CI harnesses, karaoke/podcast parameter fixes (renderer 0.2.0, bb.podcast 1.0.1), emoji fallback font |
| 27902a6 | Latin-term digit policy (compositor + ASS), ASS font weights, asset validation, segmentation pins, renderer/libass + rotation + typography evidence (88 tests) |
| dec823e | bounded-memory segmentation harness, this handoff |
| 43cea6e | specs (caption, template), factory workflow, marketplace, trend register; catalog feature checks (factory 40/40) |
| 482a390 | Windows CI fixes: ALAC crash (decoder-less audio stream, now explicit refusal), Lab --auto JSON escaping of Windows paths; renderer/typography docs |

Latest checkpoint SHA: see `git log -1` on the branch (this file is committed in that checkpoint).

## Completed and verified locally (Linux aarch64 dev sandbox — NOT Windows evidence)

- Baseline reproduced: original 62/62 tests pass from committed source once the base fonts are supplied
  (missing input found: base fonts were never committed or scripted -> `spikes/subtitle_intelligence/fonts/fetch_fonts.sh` + `FONTS.lock`).
- Now 88/88 `bbsi_tests` (new: snapshot/merge/stale semantic, override survival, hostile-input validation, asset/font, digit policy, animation bindings).
- Audio: AAC copy, PCM/MP3/Opus/ALAC -> AAC transcode, no-audio input, explicit `--strip-audio`, undecodable audio = export refused (never silently dropped).
  `ci/media_tests.py` 19/19 incl. A/V sync 0.0 ms on the flash/beep fixture, 24/30/60 fps, VFR, rotation, cancel, TXT/SRT/ASS.
- Rotation: libbbsi `rot=270` for a display matrix ffprobe reports as `90` is the clockwise-degree convention; rendered output matches FFmpeg autorotate
  (PSNR 32.5 dB vs autorotate, 0.3 dB vs the opposite rotation). Evidence `results/media/rotation_*.png`. Not a bug.
- Lab `--auto`: real worker threads, snapshot/merge, edit during analysis (stale detected), model unload step, media switch during export, cancel 45 ms, all steps OK.
- Template Factory `ci/factory_e2e.py`: 36/36 (3 post-build families x 12 steps, exe hashes unchanged, 1.0.0 -> 1.1.0 update with pinned project byte-identical, rollback, immutable republish refused, missing version, offline).
- Template collection `ci/template_collection.py`: 22 packages, 21 functional non-experimental distinct families, `subject-depth` experimental. Fixed: karaoke accent param had no effect (renderer), podcast accent only bound an unused state (bb.podcast 1.0.1).
- Preview/export: normalised word geometry 360x640 vs 1080x1920 max diff 0.0037, identical line/phrase assignment; preview vs decoded export ~39-40 dB (codec), pre-encode 360 vs downscaled 1080 31.5-43.7 dB (rasterisation scale, not layout).
- Native WordPiece tokenizer: 115/115 identical ids + word maps vs the committed HF reference.
- Renderer vs libass visual comparison: `results/renderer/renderer_vs_libass.png` + unsupported-feature reports.

| c9429b8..b499158 | Windows run-1 evidence, preview/export, inventory, owner guide, ADRs, Lab refresh button |
| (this commit) | segmentation results + report; workflow PYTHONUTF8 (semantic parity step crashed printing rho on cp1252) |

## Second CI run (workflow_dispatch semantic=true on 482a390)
https://github.com/hassan-anari/Blueberry/actions/runs/47660968279 — dev-time ONNX conversion OK (fp32 189cd1a5…, int8 ae0fce4f…, INT8 vs torch max 0.0275),
Windows build+acceptance job SUCCESS (all gates incl. media + factory), native semantic job FAILED only at parity print (UnicodeEncodeError); sem-eval
ran: model mean 61.3 ms (INT8, 2 threads), 20.5 ms second model run, hybrid 62.0 ms, rules 0.01 ms. Re-dispatch after this commit.

## First Windows CI result (run 47659665084 on 27902a6)

https://github.com/hassan-anari/Blueberry/actions/runs/47659665084 — build, Rust plugin, staging, unit 88/88, tokenizer 115/115,
Lab EN+FA `--auto`, DLL closure PASS, clean environment PASS, template collection 21 families PASS, bench PASS.
Failures fixed in the next commit: media `AUDIO-ALAC` (access violation: minimal FFmpeg has no ALAC decoder and
`av_find_best_stream(...,&dec)` returned a negative index) and factory (Lab `lab_auto.json` had unescaped Windows backslashes).

## In progress (older notes)

- CI run on 27902a6: https://github.com/hassan-anari/Blueberry/actions/runs/47659665084 (build-test only; the semantic jobs need `workflow_dispatch` with `semantic=true`).
  Earlier run 47658496639 (51989ac) was cancelled by the workflow's own concurrency group after the build step succeeded.
- Segmentation evaluation `segmentation/seg_eval.py` (MediaPipe + MODNet, ORT + native tract) running locally with SEG_MAX_FRAMES=90; first attempt OOM-killed with the full clip.

## Status (final for this agent)

Tested source 9cceb5d, Windows CI https://github.com/hassan-anari/Blueberry/actions/runs/47663681173 — all 3 jobs success; evidence in `results/windows_ci_run2/`.
All 18 reports written. Gate G19 (ShenavaSanj INT8 latency on Windows x64) FAILS on that runner — documented, recommendation revised.

## Remaining work for a successor (optional, in priority order)

1. Owner-PC `bbsi sem-bench --model models\shenavasanj --threads 4 out.json` (INT8 vs FP32) → decide INT8/FP32/ORT runtime.
2. Real tinyasr (PR #7 artifact) inside the Lab on Windows.
3. Moving-mask subject-depth demo export with MediaPipe FP32 masks (`seg_eval.py` writes masks; `bbsi export-mp4 --mask-dir`).
4. CI artifacts expire after the repository's retention period (default 90 days); re-dispatch the workflow (`semantic=true`) to regenerate.

## Reproduce locally (Linux)

```
apt-get install cmake pkg-config libharfbuzz-dev libfreetype-dev libfribidi-dev libavformat-dev libavcodec-dev libswscale-dev libswresample-dev libavutil-dev
SI=spikes/subtitle_intelligence
bash $SI/fonts/fetch_fonts.sh /tmp/basefonts
cmake -S $SI -B /tmp/b -DBBSI_WITH_LAB=OFF && cmake --build /tmp/b -j
/tmp/b/bbsi_tests /tmp/basefonts $SI/templates/initial /tmp/work
python3 $SI/ci/media_tests.py /tmp/b/bbsi /tmp/basefonts $SI/fixtures/media $SI/templates/initial /tmp/media --encoder libx264
# Lab (needs X11 dev libs for CUI): -DBBSI_WITH_LAB=ON, then $SI/package/stage.sh BUILD /tmp/basefonts /tmp/lab ; python3 $SI/ci/factory_e2e.py /tmp/lab $SI /tmp/fe
```
Windows: `.github/workflows/phase01r-d-subtitle-intelligence.yml` (MSYS2 UCRT64, PR #4 minimal FFmpeg build script copied byte-identical).

## Next action to resume

Nothing mandatory remains; start with item 1 of "Remaining work" when the owner reports hardware results.
