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
_Headline (FLEURS test 871 where run; Whisper: matched Phase 01A dev40 + core120 only)_

| model | variant | set | files | WER norm | WER raw | CER | omission | insertion | num recall | RTF | cold load s | first result s | peak WS MB | peak priv MB | engine lib MB | word edits / audio min |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| tinyasr en-fa | t4b4 | fleurs_test | 871 | 0.075 | 0.160 | 0.019 | 0.011 | 0.020 | 0.909 | 0.0190 | 0.30 | 1.40 | 109 | 127 | 1.23 | 7.3 |
| tinyasr en-fa | t4b4 | fleurs_dev40 | 40 | 0.075 | 0.168 | 0.024 | 0.007 | 0.028 | 0.920 | 0.0193 | 0.30 | 0.67 | 99 | 127 | 1.23 | 7.3 |
| Shenava v1.5 | t4b4 | fleurs_test | 871 | 0.071 | 0.158 | 0.020 | 0.009 | 0.020 | 0.904 | 0.0189 | 0.16 | 0.68 | 106 | 106 | 1.23 | 6.8 |
| Shenava v1.5 | t4b4 | fleurs_dev40 | 40 | 0.075 | 0.168 | 0.027 | 0.007 | 0.031 | 0.920 | 0.0191 | 0.16 | 0.53 | 99 | 97 | 1.23 | 7.3 |
| Shenava v1.6 | t4b4 | fleurs_test | 871 | 0.070 | 0.163 | 0.022 | 0.009 | 0.020 | 0.892 | 0.0188 | 0.17 | 0.68 | 112 | 115 | 1.23 | 6.8 |
| Shenava v1.6 | t4b4 | fleurs_dev40 | 40 | 0.073 | 0.171 | 0.028 | 0.006 | 0.031 | 0.920 | 0.0192 | 0.16 | 0.53 | 98 | 96 | 1.23 | 7.1 |
| Rizeh tract INT4 | t4 | fleurs_test | 871 | 0.144 | 0.346 | 0.052 | 0.012 | 0.034 | 0.805 | 0.1056 | 20.34 | 23.73 | 102 | 103 | 17.65 | 13.9 |
| Rizeh tract INT4 | t4 | fleurs_dev40 | 40 | 0.139 | 0.342 | 0.057 | 0.005 | 0.047 | 0.880 | 0.1047 | 20.42 | 22.18 | 102 | 102 | 17.65 | 13.4 |
| Rizeh tract INT8 | t4 | fleurs_test | 871 | 0.141 | 0.343 | 0.051 | 0.011 | 0.034 | 0.807 | 0.1659 | 2.81 | 8.13 | 119 | 120 | 17.65 | 13.6 |
| Rizeh tract INT8 | t4 | fleurs_dev40 | 40 | 0.131 | 0.334 | 0.053 | 0.005 | 0.046 | 0.880 | 0.1657 | 2.83 | 5.63 | 119 | 120 | 17.65 | 12.7 |
| Pizeh INT4 | t4 | fleurs_test | 871 | 0.277 | 0.466 | 0.112 | 0.027 | 0.045 | 0.695 | 0.0549 | 0.79 | 2.61 | 53 | 46 | 17.65 | 26.8 |
| Pizeh INT4 | t4 | fleurs_dev40 | 40 | 0.268 | 0.458 | 0.106 | 0.021 | 0.049 | 0.800 | 0.0538 | 0.77 | 1.68 | 53 | 46 | 17.65 | 25.9 |
| Vosk small-fa | t1 | fleurs_test | 871 | 0.125 | 0.289 | 0.047 | 0.013 | 0.036 | 0.827 | 0.0947 | 0.50 | 2.71 | 243 | 1023 | 0.09 | 12.1 |
| Vosk small-fa | t1 | fleurs_dev40 | 40 | 0.113 | 0.275 | 0.052 | 0.007 | 0.043 | 0.840 | 0.0934 | 0.51 | 1.99 | 237 | 883 | 0.09 | 11.0 |
| Whisper turbo q5_0 | t4b1 | fleurs_dev40 | 40 | 0.239 | 0.398 | 0.068 | 0.026 | 0.035 | 0.800 | 1.9843 | 0.17 | 31.32 | 759 | 1259 | 5.33 | 23.1 |
| Whisper turbo q5_0 | t4b1 | fleurs_core | 120 | 0.216 | 0.364 | 0.076 | 0.027 | 0.033 | 0.753 | 1.9992 | 0.18 | 30.57 | 787 | 1321 | 5.33 | 20.8 |
<!-- /GEN -->

<!-- GEN:Normalized WER -->
_Normalized WER by set (main variant per model; skelCER for HamBam)_

| model | variant | fleurs_dev40 | fleurs_test | fleurs_core | cv_test400 | noise_cafe10 | noise_street10 | noise_cafe5 | noise_street5 | fleurs_long | hambam_long |
|---|---|---|---|---|---|---|---|---|---|---|---|
| tinyasr en-fa | t4b4 | 0.075 | 0.075 | 0.080 | 0.213 | 0.081 | 0.076 | 0.097 | 0.079 | 0.097 | skelCER 0.168 |
| Shenava v1.5 | t4b4 | 0.075 | 0.071 | 0.072 | 0.209 | 0.081 | 0.074 | 0.099 | 0.082 | 0.095 | skelCER 0.168 |
| Shenava v1.6 | t4b4 | 0.073 | 0.070 | 0.070 | 0.210 | 0.079 | 0.075 | 0.095 | 0.078 | 0.084 | skelCER 0.166 |
| Rizeh tract INT4 | t4 | 0.139 | 0.144 | 0.157 | 0.274 | 0.181 | 0.168 | 0.257 | 0.185 | 0.150 | skelCER 0.188 |
| Rizeh tract INT8 | t4 | 0.131 | 0.141 | 0.154 | 0.275 | 0.178 | 0.170 | 0.261 | 0.181 | 0.146 | skelCER 0.189 |
| Rizeh tract FP32 | t4 | NOT RUN | NOT RUN | 0.152 | NOT RUN | NOT RUN | NOT RUN | NOT RUN | NOT RUN | NOT RUN | NOT RUN |
| Pizeh INT4 | t4 | 0.268 | 0.277 | 0.284 | 0.418 | 0.357 | 0.316 | 0.498 | 0.368 | 0.268 | skelCER 0.231 |
| Vosk small-fa | t1 | 0.113 | 0.125 | 0.128 | 0.282 | 0.160 | 0.143 | 0.232 | 0.167 | 0.148 | skelCER 0.216 |
| Whisper turbo q5_0 | t4b1 | 0.239 | NOT RUN | 0.216 | NOT RUN | NOT RUN | NOT RUN | NOT RUN | NOT RUN | NOT RUN | NOT RUN |
<!-- /GEN -->

## 4. Ranking against the owner's selection policy
| Policy criterion (owner order) | tinyasr + Shenava v1.5 / v1.6 / en-fa | tract-ctc + Rizeh / Pizeh | Vosk small-fa | Whisper turbo q5_0 |
|---|---|---|---|---|
| 1 Persian recognition quality | **best** (FLEURS test 0.070–0.075, CV 0.209–0.213, robust in noise) | 2nd (Rizeh INT4 0.144 / INT8 0.141 FLEURS test, CV 0.274; Pizeh 0.277 / 0.418) — ~2× tinyasr; FLEURS possibly in training data; never writes ZWNJ | 2nd–3rd (0.125 / 0.282; weak in 5 dB noise) | worst on the matched subset (0.239) |
| 2 Subtitle timing | **pass** (72 ms median, 86 % ≤ 200 ms) | fails raw (+286 ms constant late bias, 10 % ≤ 200 ms); after removing the bias 42 ms / 99 % in-sample, but the bias is not stable across material (HamBam: −67 ms signed) → needs calibration (T-03) | best (42 ms, 95 %) | fail (354 ms, 33 %) |
| 3 CPU speed | **fastest** (RTF 0.019 beam / 0.016 greedy) | RTF 0.106 INT4, 0.166 INT8, 0.100 FP32, 0.055 Pizeh; no thread scaling; INT4 cold load 20.3 s | RTF 0.095 single-thread | RTF 1.98 (slower than real time) |
| 4 Footprint | ≈ 41 MB installed, ≈ 110 MB peak WS | ≈ 62 MB installed (INT4), ≈ 102 MB peak WS; Pizeh ≈ 36 MB / 53 MB | ≈ 175 MB installed, ≈ 1 GB peak private | ≈ 583 MB installed, 1.3 GB peak private |
| 5 Integration simplicity | one DLL, upstream crate unchanged | Blueberry-owned featurizer + chunk schedule | runtime pack + loader | mature, heavy |
| 6 Maintainability / languages | one runtime, model = pack; single upstream maintainer; GPL | second runtime; export-geometry fragile | many languages but separate runtime | many languages, too slow |

**Result:** tinyasr is first on criteria 1, 3, 4 and passes 2; no candidate that is faster or lighter exists, and none that beats it on
quality. Selection: **tinyasr runtime, Shenava Rizeh v1.5 default pack** (v1.5 vs v1.6 are within ±0.2 WER points on FLEURS/CV; v1.6 is
better on the 8 long-form files but has lower punctuation recall 0.70 vs 0.75, lower number recall and degrades more with greedy decoding;
v1.5 vs en-fa: −0.4 points FLEURS test, −0.8 on fleurs_core, −0.4 CV, equal speed and timing). Because the three packs share the runtime,
the default can be changed after the owner's own-speech test at zero engineering cost.

## 5. Integration simplicity and maintainability
* **tinyasr**: one small DLL, no runtime dependency, upstream crate used as is; model format (TZF) shared by en-fa and Shenava →
  language expansion = new TZF pack for the same engine as soon as upstream publishes other language models. Risk: single maintainer
  upstream, GPL-3.0-or-later code **and** weights (ADR-R-A06).
* **tract-ctc**: needs Blueberry-owned code (featurizer port, chunk schedule, CTC decoding) and is sensitive to the exact export
  geometry (the published card's 121-frame chunking produced garbage; 25-frame steps required). 17.6 MB DLL; INT4 graph has a slow cold load.
* **vosk**: thin C loader but a 70 MB native runtime pack plus a 101 MB installed model; no punctuation; ~1 GB peak private bytes.
* **whisper.cpp**: mature, but 574 MB model and slower than real time on the 4-vCPU VM; kept only as the Phase 01A comparison baseline.
