# ASR engine comparison — Phase 01R-A

Numbers: Windows CI VM (CI execution, real inference), run 47573513113 — details and full tables in PERSIAN_BENCHMARK_REPORT.md
and `results/`. Owner hardware: NOT RUN.

## 1. Engines, runtimes and what one runtime can serve
| Engine plugin | Runtime / build | Plugin DLL (Windows) | Extra runtime pack | Model packs it runs | Licence of engine |
|---|---|---|---|---|---|
| `tinyasr` | Rust cdylib over the tinyasr crate @ `70dc778` (unmodified), MSVC, static CRT | 1.23 MB | none | **A tinyasr en-fa, B Shenava v1.5, C Shenava v1.6 — all three, unchanged TZF files** | GPL-3.0-or-later |
| `tract-ctc` | Rust cdylib, `tract-onnx` 0.23.11 + Blueberry NeMo log-mel featurizer + greedy CTC | 17.6 MB | none | D Rizeh tract INT4, F INT8, FP32 reference, E Pizeh INT4 | MIT OR Apache-2.0 |
| `vosk` | C plugin, loads `libvosk.dll` 0.3.45 at run time | 0.09 MB | `engine.vosk-runtime-win64` 14.9 MB download / 70.3 MB installed | G Vosk small-fa 0.42 | Apache-2.0 |
| `whisper` | C plugin, whisper.cpp v1.9.6 CPU ggml, static | 5.33 MB | none | H large-v3-turbo q5_0 | MIT |

**Single runtime for tinyasr + Shenava: confirmed by execution.** The same `bb_engine_tinyasr.dll` loads the original en-fa model and
both Shenava fine-tunes; switching is a model-pack switch, not a runtime switch. Shenava's published engine patch (against tinyasr
`bcf0eb10`) is not required at `70dc778`. The tract Shenava models are a **different architecture** (NeMo FastConformer cache-aware
streaming CTC) and cannot run in tinyasr; supporting them means a second runtime.

## 2. Capabilities as reported through the provider-independent API (`bb_asr_caps`)
| Capability | tinyasr | tract-ctc | vosk | whisper.cpp |
|---|---|---|---|---|
| full-file | yes | yes | yes | yes |
| streaming | yes (320 ms chunks, commit/replace events) | yes (160 ms steps, cache-aware) | yes | **no** (`unsupported`) |
| segment timestamps | yes | yes | yes | yes |
| word timestamps (`word_ts`) | `native` | `ctc_aggregated` | `native` | `token` (approximate) |
| confidence | **no** (`unsupported`; engine exposes none) | no | yes (lattice posterior) | yes (mean token p) |
| punctuation in output | yes | yes | **no** | yes |
| beam / greedy | both | greedy only | own lattice decoder | greedy (beam available) |
| cancellation + progress | yes | yes | yes | yes |
| thread control | yes | yes (no gain measured) | no | yes |

## 3. Measured comparison (main variant per model)
<!-- GEN:Headline -->
<!-- /GEN -->

<!-- GEN:Normalized WER -->
<!-- /GEN -->

## 4. Ranking against the owner's selection policy
RANKING_PLACEHOLDER

## 5. Integration simplicity and maintainability
* **tinyasr**: one small DLL, no runtime dependency, upstream crate used as is; model format (TZF) shared by en-fa and Shenava →
  language expansion = new TZF pack for the same engine as soon as upstream publishes other language models. Risk: single maintainer
  upstream, GPL-3.0-or-later code **and** weights (ADR-R-A06).
* **tract-ctc**: needs Blueberry-owned code (featurizer port, chunk schedule, CTC decoding) and is sensitive to the exact export
  geometry (the published card's 121-frame chunking produced garbage; 25-frame steps required). 17.6 MB DLL; INT4 graph has a slow cold load.
* **vosk**: thin C loader but a 70 MB native runtime pack plus a 101 MB installed model; no punctuation; ~1 GB peak private bytes.
* **whisper.cpp**: mature, but 574 MB model and slower than real time on the 4-vCPU VM; kept only as the Phase 01A comparison baseline.
