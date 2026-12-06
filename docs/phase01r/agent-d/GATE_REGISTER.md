# Gate register (Phase 01R-D)

Tested source: **9cceb5dea7b0da5ddbd0b10956ed58e78a5429a7**. Windows CI: https://github.com/hassan-anari/Blueberry/actions/runs/47663681173
(workflow_dispatch, semantic=true; windows-2025). Later commits on the branch are documentation/evidence only (`[skip ci]`).
Evidence files: `results/windows_ci_run2/`. Status vocabulary: PASS (Windows CI), PASS-LOCAL (Linux sandbox only), FAIL, NOT RUN, BLOCKED.

## Jobs

| Job | Outcome |
|---|---|
| ShenavaSanj FP32/INT8 ONNX (dev-time conversion, Linux) | success |
| Windows x64 build + acceptance + artifacts | success |
| Native ShenavaSanj on Windows (tract INT8/FP32) + artifact D | success |

## Gates

| # | Gate | Status | Evidence |
|---|---|---|---|
| G1 | Original 62-test baseline reproduced from committed source | PASS (inputs missing before: base fonts → now fetched + pinned) | unit_tests.txt |
| G2 | Unit/contract tests incl. continuation tests | PASS 88/88 | unit_tests.txt |
| G3 | Native WordPiece tokenizer = HF tokenizer | PASS 115/115 | tokenizer_parity.txt |
| G4 | Audio never silently dropped (AAC copy, PCM/MP3/Opus → AAC, ALAC refused on minimal build, no-audio, explicit strip) | PASS | media_tests.txt |
| G5 | A/V sync after export | PASS 0.0 ms | media_tests.txt |
| G6 | 24/30/60 fps, VFR, rotation, duration, PTS mapping | PASS | media_tests.txt |
| G7 | Export cancellation removes partial file | PASS | media_tests.txt |
| G8 | TXT/SRT/ASS export | PASS | media_tests.txt |
| G9 | Lab `--auto` EN + FA, real worker threads, edit during analysis, media switch during export, cancel | PASS | windows_ci_run1/lab, step `lab` |
| G10 | Portable runtime: DLL closure = package DLLs + Windows system DLLs only | PASS | dll_closure.txt |
| G11 | Clean environment (extracted ZIP, PATH = Windows only, no Python/Rust/MSYS2) | PASS | step `clean` |
| G12 | ≥ 18 distinct functional non-experimental templates, every parameter effective, previews + clips | PASS 21 (+1 experimental) | template_collection.txt |
| G13 | Template Factory: 3 post-build families, exe hash unchanged | PASS 40/40 | factory_e2e.txt |
| G14 | Immutable versions, update with pinned project unchanged, rollback, missing version, offline | PASS | factory_e2e.txt V-* |
| G15 | Catalog search / category / preview / compatibility / installed / favourite | PASS | factory_e2e.txt C-* |
| G16 | Preview/export layout equivalence (≤ 0.004 normalised), codec-only differences | PASS | collection.json preview_export |
| G17 | ShenavaSanj INT8 parity vs PyTorch FP32 on Windows (Pearson 0.9999, 115/115 alignment) | PASS | semantic/semantic_results.md |
| G18 | Semantic model optional, offline, unloadable (Lab model step) | PASS | semantic/lab_model_auto.json |
| G19 | ShenavaSanj INT8 latency acceptable on Windows | **FAIL on run 47663681173** (1.29 s short, 29 s long @2 thr); 61 ms mean on run 47660968279 — CPU dependent | semantic/sem_bench_* |
| G20 | Invalid/hostile input rejected without crash | PASS (unit VAL-*) | unit_tests.txt |
| G21 | Renderer vs libass visual comparison | PASS-LOCAL | results/renderer |
| G22 | Segmentation feasibility measured | PASS-LOCAL (ARM64); verdict experimental | results/segmentation |

## NOT RUN / BLOCKED register

| Item | Status | Reason |
|---|---|---|
| Real tinyasr transcription inside the Lab on Windows | NOT RUN | PR #7 ASR artifact not combined with this workflow (not merged); Lab path implemented, Linux-tested with a stub subprocess |
| Owner-hardware interactive testing (mouse/keyboard, playback smoothness, GPU encoders) | NOT RUN | requires owner; see WINDOWS_VALIDATION_GUIDE.md |
| Segmentation on Windows / artifact E | NOT RUN | verdict experimental; not packaged |
| Moving-mask `subject-depth` export with real per-frame masks committed as artifact | NOT RUN | time budget; mask-sequence exporter path unit-tested only |
| INT4 on Windows | NOT RUN | not recommended (larger than INT8) |
| Code signing | NOT RUN | artifacts are unsigned feasibility builds |
| ARM64 Windows | NOT RUN | not in scope of CI |
