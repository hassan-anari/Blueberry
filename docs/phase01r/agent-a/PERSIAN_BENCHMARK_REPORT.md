# Persian benchmark report — Phase 01R-A

## 0. Evidence classes (kept separate throughout)
| Class | What | Where |
|---|---|---|
| **CI execution + real model inference** | every number in §3–§6 unless marked otherwise | GitHub Actions `windows-2025` VM: AMD EPYC 9V74, 2 cores / 4 logical, 16 GB, Windows Server 2025 10.0.26100; run **47573513113** (head `6150097`), jobs "Bench tinyasr / tract / vosk / whisper_a / whisper_b"; scoring reproduced from the uploaded run outputs with `bench/score.py` + `bench/timing.py` |
| Real model inference, developer machine | early sanity numbers (Linux aarch64, 2 cores) — **not** used for the recommendation | `results/local_aarch64/` |
| Synthetic tests | 32 contract tests with a fake engine, normaliser cross-check 15/15 (no real model) | build job, `evidence/bb_asr_tests.txt` |
| Owner hardware / owner speech | **NOT RUN** | WINDOWS_VALIDATION_GUIDE §5 (gates O-01, O-02, O-03) |

Upstream benchmark figures quoted by model cards were **not** reproduced and are not used. The only cross-phase comparison is
Whisper large-v3-turbo q5_0 on the identical Phase 01A `fleurs_dev40` subset (§4).

Machine-readable results (committed): `docs/phase01r/agent-a/results/results.json` (one record per set × model × variant, all
metrics), `results/timing.json`, `results/results.md` (full table), `results/headline.md` (tables below), `results/runs/` (per-file
hypotheses, word timings, timings and memory of every run as produced by `bbasr`).

## 1. Corpus (all natural human speech; no synthetic speech)
| Set | Files | Audio | Source / licence | Purpose |
|---|---:|---:|---|---|
| fleurs_test | 871 | 222 min | FLEURS fa_ir **test** @ `70bb2e84` (CC BY 4.0) | main read-speech set, many speakers |
| fleurs_core | 120 | 32 min | subset of fleurs_test: first recording of the first 120 sentence ids (numeric order) | thread scaling, beam vs greedy, word timing (MMS-FA) |
| fleurs_dev40 | 40 | 10.6 min | FLEURS fa_ir **dev**, first 40 = exact Phase 01A subset | matched comparison with the Phase 01A Whisper baseline |
| cv_test400 | 400 | 33 min | Common Voice 26 fa test, 1 clip per speaker (mirror `aliyzd95/common_voice_26_0_fa` @ `842a582`, CC0; gate D-01) | crowd-sourced read speech, accents, microphones |
| noise_cafe10 / cafe5 / street10 / street5 | 4 × 120 | 4 × 32 min | fleurs_core + DEMAND PCAFETER / STRAFFIC (zenodo 1227121, CC BY 4.0) channel 1, mixed at 10 / 5 dB SNR (speech RMS over the clip) | realistic background noise (real recordings mixed, speech untouched) |
| fleurs_long | 8 | 12 min | fleurs_core clips concatenated to 30 / 60 / 180 s files | long-form, segmentation, timing drift |
| hambam_long | 6 | 8.8 min | HamBam (Univ. Bamberg, CC BY 4.0) spontaneous colloquial Iranian Persian | colloquial speech; reference is Latin-script → **skeleton CER only** (gate D-03) |

Preprocessing identical for every engine: FFmpeg (LGPL media pack, `ffmpeg -ac 1 -ar 16000 -c:a pcm_s16le`) → 16 kHz mono WAV,
read by the same host code and handed to every plugin as float PCM. Reference texts: FLEURS raw transcription column (cased, punctuated);
CV `sentence`. Split provenance and training overlap: MODEL_INVENTORY §3 — **FLEURS may be in the training data of the Rizeh tract
models (D/E/F)**, so their FLEURS numbers may be optimistic; CV/noise/HamBam are the cross-check. Names / prices / code-switching:
no dedicated rights-cleared corpus; measured only through FLEURS/CV sentences containing digits or Latin-script words (gate D-04).

## 2. Procedure and metrics
`bench/run_bench.py` runs the native `bbasr.exe run` once per (set, model, variant) in a **fresh process**, so model load (cold start),
peak working set and peak private bytes (Windows `GetProcessMemoryInfo`) are per model. Variant `t<N>` = N threads, `b1` = greedy,
`b4` = beam 4 (tinyasr only; tract-ctc is greedy CTC, Vosk uses its own lattice decoder, Whisper greedy as in Phase 01A).
* **WER norm** (primary): bb_norm normalisation (Arabic→Persian letters, diacritics/tatweel removed, ZWNJ→space, digits→ASCII,
  punctuation removed) + spoken-number ITN, applied identically to reference and hypothesis. **WER raw**: untouched whitespace tokens
  (punctuation and ZWNJ variants count as errors). **CER**: characters of the normalised text without spaces.
* **omission** = deletions / reference words; **insertion** = insertions / reference words; hallucination indicator = clips with a run of
  ≥ 4 consecutive inserted words; empty outputs.
* **RTF** = summed inference time / audio time (model already loaded). **cold load s** = model load in a fresh process;
  **first result s** = process start → first transcript (load + first file); warm latency = RTF × duration.
* Number-token recall, Latin-word recall, punctuation precision/recall, ZWNJ handling: see score.py docstring.
* **word edits / audio min** = (S + D + I) per minute of audio — measurable proxy for manual correction effort (real correction minutes
  need owner sessions: NOT RUN).

## 3. Results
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

<!-- GEN:Text details -->
_Text details on FLEURS test 871 (main variant; Whisper: fleurs_core 120)_

| model | set | punct P | punct R | ref ZWNJ words written with ZWNJ | number-token recall | Latin-word recall (n) | WER on clips with digits/Latin (n clips) | clips with >=4 inserted words in a row | empty outputs |
|---|---|---|---|---|---|---|---|---|---|
| tinyasr en-fa | fleurs_test | 0.920 | 0.752 | 0.82 (1170/1421) | 0.909 | 0.192 (26) | 0.093 (181) | 7 | 0 |
| Shenava v1.5 | fleurs_test | 0.901 | 0.755 | 0.83 (1183/1421) | 0.904 | 0.154 (26) | 0.089 (181) | 7 | 0 |
| Shenava v1.6 | fleurs_test | 0.884 | 0.698 | 0.83 (1175/1421) | 0.892 | 0.115 (26) | 0.092 (181) | 9 | 0 |
| Rizeh tract INT4 | fleurs_test | 0.855 | 0.687 | 0.00 (0/1421) | 0.805 | 0.000 (26) | 0.185 (181) | 14 | 0 |
| Rizeh tract INT8 | fleurs_test | 0.852 | 0.702 | 0.00 (0/1421) | 0.807 | 0.038 (26) | 0.183 (181) | 14 | 0 |
| Rizeh tract FP32 | fleurs_core | 0.857 | 0.726 | 0.00 (0/198) | 0.714 | 0.000 (10) | 0.218 (30) | 3 | 0 |
| Pizeh INT4 | fleurs_test | 0.887 | 0.439 | 0.00 (0/1421) | 0.695 | 0.000 (26) | 0.322 (181) | 15 | 0 |
| Vosk small-fa | fleurs_test | - | 0.000 | 0.77 (1090/1421) | 0.827 | 0.000 (26) | 0.165 (181) | 15 | 0 |
| Whisper turbo q5_0 | fleurs_core | 0.917 | 0.362 | 0.00 (0/198) | 0.753 | 0.000 (10) | 0.259 (30) | 2 | 0 |
<!-- /GEN -->

### 3.1 Thread scaling and decoding
<!-- GEN:Thread scaling -->
_Thread scaling and decoding (fleurs_core 120 clips)_

| model | variant | WER | CER | RTF | load s | peak WS MB |
|---|---|---|---|---|---|---|
| tinyasr en-fa | t1b4 | 0.080 | 0.026 | 0.0313 | 0.30 | 100 |
| tinyasr en-fa | t2b4 | 0.080 | 0.026 | 0.0196 | 0.30 | 104 |
| tinyasr en-fa | t4b4 | 0.080 | 0.026 | 0.0186 | 0.30 | 105 |
| tinyasr en-fa | t4b1 | 0.080 | 0.026 | 0.0157 | 0.30 | 114 |
| Shenava v1.5 | t1b4 | 0.072 | 0.026 | 0.0309 | 0.17 | 100 |
| Shenava v1.5 | t2b4 | 0.072 | 0.026 | 0.0192 | 0.16 | 104 |
| Shenava v1.5 | t4b4 | 0.072 | 0.026 | 0.0184 | 0.16 | 105 |
| Shenava v1.5 | t4b1 | 0.075 | 0.027 | 0.0155 | 0.16 | 108 |
| Shenava v1.6 | t1b4 | 0.070 | 0.029 | 0.0307 | 0.16 | 100 |
| Shenava v1.6 | t2b4 | 0.070 | 0.029 | 0.0191 | 0.16 | 103 |
| Shenava v1.6 | t4b4 | 0.070 | 0.029 | 0.0182 | 0.16 | 105 |
| Shenava v1.6 | t4b1 | 0.076 | 0.029 | 0.0153 | 0.16 | 111 |
| Rizeh tract INT4 | t1 | 0.157 | 0.062 | 0.1032 | 20.62 | 102 |
| Rizeh tract INT4 | t2 | 0.157 | 0.062 | 0.1056 | 20.61 | 102 |
| Rizeh tract INT4 | t4 | 0.157 | 0.062 | 0.1021 | 20.43 | 102 |
| Rizeh tract INT8 | t1 | 0.154 | 0.061 | 0.1698 | 2.80 | 119 |
| Rizeh tract INT8 | t2 | 0.154 | 0.061 | 0.1643 | 2.76 | 119 |
| Rizeh tract INT8 | t4 | 0.154 | 0.061 | 0.1651 | 2.79 | 119 |
| Rizeh tract FP32 | t1 | 0.152 | 0.060 | 0.1059 | 1.20 | 248 |
| Rizeh tract FP32 | t2 | 0.152 | 0.060 | 0.1067 | 1.20 | 248 |
| Rizeh tract FP32 | t4 | 0.152 | 0.060 | 0.1003 | 1.21 | 248 |
| Pizeh INT4 | t1 | 0.284 | 0.117 | 0.0529 | 0.77 | 53 |
| Pizeh INT4 | t2 | 0.284 | 0.117 | 0.0536 | 0.77 | 53 |
| Pizeh INT4 | t4 | 0.284 | 0.117 | 0.0535 | 0.78 | 53 |
| Vosk small-fa | t1 | 0.128 | 0.053 | 0.0873 | 0.49 | 251 |
| Whisper turbo q5_0 | t4b1 | 0.216 | 0.076 | 1.9992 | 0.18 | 787 |
<!-- /GEN -->

<!-- GEN:Greedy vs beam -->
_Greedy vs beam (tinyasr family, t4)_

| model | set | WER beam4 | WER greedy | RTF beam4 | RTF greedy |
|---|---|---|---|---|---|
| tinyasr en-fa | fleurs_dev40 | 0.075 | 0.076 | 0.0193 | 0.0165 |
| tinyasr en-fa | fleurs_test | 0.075 | 0.077 | 0.0190 | 0.0161 |
| tinyasr en-fa | fleurs_core | 0.080 | 0.080 | 0.0186 | 0.0157 |
| tinyasr en-fa | cv_test400 | 0.213 | 0.210 | 0.0215 | 0.0184 |
| tinyasr en-fa | noise_cafe10 | 0.081 | 0.082 | 0.0193 | 0.0165 |
| tinyasr en-fa | noise_street10 | 0.076 | 0.077 | 0.0183 | 0.0155 |
| tinyasr en-fa | noise_cafe5 | 0.097 | 0.099 | 0.0201 | 0.0172 |
| tinyasr en-fa | noise_street5 | 0.079 | 0.082 | 0.0182 | 0.0155 |
| tinyasr en-fa | fleurs_long | 0.097 | 0.095 | 0.0138 | 0.0110 |
| tinyasr en-fa | hambam_long | skelCER 0.168 | skelCER 0.168 | 0.0189 | 0.0185 |
| Shenava v1.5 | fleurs_dev40 | 0.075 | 0.077 | 0.0191 | 0.0165 |
| Shenava v1.5 | fleurs_test | 0.071 | 0.073 | 0.0189 | 0.0161 |
| Shenava v1.5 | fleurs_core | 0.072 | 0.075 | 0.0184 | 0.0155 |
| Shenava v1.5 | cv_test400 | 0.209 | 0.208 | 0.0213 | 0.0185 |
| Shenava v1.5 | noise_cafe10 | 0.081 | 0.082 | 0.0194 | 0.0163 |
| Shenava v1.5 | noise_street10 | 0.074 | 0.075 | 0.0182 | 0.0153 |
| Shenava v1.5 | noise_cafe5 | 0.099 | 0.101 | 0.0205 | 0.0174 |
| Shenava v1.5 | noise_street5 | 0.082 | 0.083 | 0.0179 | 0.0152 |
| Shenava v1.5 | fleurs_long | 0.095 | 0.091 | 0.0137 | 0.0109 |
| Shenava v1.5 | hambam_long | skelCER 0.168 | skelCER 0.165 | 0.0180 | 0.0162 |
| Shenava v1.6 | fleurs_dev40 | 0.073 | 0.081 | 0.0192 | 0.0164 |
| Shenava v1.6 | fleurs_test | 0.070 | 0.072 | 0.0188 | 0.0158 |
| Shenava v1.6 | fleurs_core | 0.070 | 0.076 | 0.0182 | 0.0153 |
| Shenava v1.6 | cv_test400 | 0.210 | 0.214 | 0.0219 | 0.0185 |
| Shenava v1.6 | noise_cafe10 | 0.079 | 0.085 | 0.0191 | 0.0191 |
| Shenava v1.6 | noise_street10 | 0.075 | 0.077 | 0.0181 | 0.0154 |
| Shenava v1.6 | noise_cafe5 | 0.095 | 0.103 | 0.0244 | 0.0170 |
| Shenava v1.6 | noise_street5 | 0.078 | 0.081 | 0.0183 | 0.0154 |
| Shenava v1.6 | fleurs_long | 0.084 | 0.088 | 0.0136 | 0.0109 |
| Shenava v1.6 | hambam_long | skelCER 0.166 | skelCER 0.166 | 0.0176 | 0.0162 |
<!-- /GEN -->

## 4. Matched comparison with the Phase 01A Whisper baseline
Phase 01A (PR #4 @ `1718d50`, BENCHMARK_REPORT §4.1, run 47332005488, same VM class, 4 threads, greedy):
large-v3-turbo-q5_0 on fleurs_dev40 **WER 0.240 / CER 0.070 / RTF 1.903 / 759 MB**. This phase, same model file, same 40 files,
whisper.cpp v1.9.6 inside the new plugin: **WER 0.239 / CER 0.068 / RTF 1.98 / peak working set 759 MB**. The baseline is reproduced within noise, so the comparison below is matched.

Matched fleurs_dev40 (40 files, 10.6 min), Windows CI VM, 4 threads:
| Model | WER norm | CER | RTF | peak WS MB |
|---|---:|---:|---:|---:|
| Whisper turbo q5_0 (this phase) | 0.239 | 0.068 | 1.984 | 759 |
| Whisper turbo q5_0 (Phase 01A, run 47332005488) | 0.240 | 0.070 | 1.903 | 759 (RSS) |
| tinyasr en-fa (beam 4) | 0.075 | 0.024 | 0.019 | 99 |
| Shenava v1.5 (beam 4) | 0.075 | 0.027 | 0.019 | 99 |
| Shenava v1.6 (beam 4) | 0.073 | 0.028 | 0.019 | 98 |
| Vosk small-fa | 0.113 | 0.052 | 0.093 | 237 |
| Rizeh tract INT4 | 0.139 | 0.057 | 0.105 | 102 |
| Rizeh tract INT8 | 0.131 | 0.053 | 0.166 | 119 |
| Pizeh INT4 | 0.268 | 0.106 | 0.054 | 53 |
On the identical files the tinyasr family has about one third of Whisper's word errors at about 1/100 of its processing time.

## 5. Footprint
Sizes from the CI artifact (`SHA256SUMS.txt`, `evidence/engines.jsonl`) and `packs/catalog.json`; installed bytes confirmed by
`bbasr packs install` on the CI VM (`evidence/packs_*.txt`). Host = `bb_asr_lab.exe` 0.76 MB + `bbasr.exe` 0.19 MB + fonts
(Vazirmatn + Inter, 4 weights each) 2.16 MB + catalog/README ≈ 3.1 MB, identical for every engine.

| Model | Model download | Model installed | Engine plugin | Extra runtime | Total installed (host + plugin + runtime + model) |
|---|---:|---:|---:|---:|---:|
| tinyasr en-fa | 32.0 MB | 32.0 MB | 1.29 MB | – | ≈ 36.4 MB |
| Shenava v1.5 / v1.6 | 36.8 MB | 36.8 MB | 1.29 MB (same DLL) | – | ≈ 41.2 MB (all three tinyasr packs in one runtime: ≈ 110 MB) |
| Rizeh tract INT4 | 40.0 MB | 40.0 MB | 18.5 MB | – | ≈ 61.6 MB |
| Rizeh tract INT8 | 49.0 MB | 49.0 MB | 18.5 MB | – | ≈ 70.6 MB |
| Pizeh INT4 | 14.5 MB | 14.5 MB | 18.5 MB | – | ≈ 36.1 MB |
| Vosk small-fa 0.42 | 53.4 MB | 101.5 MB | 0.09 MB | 14.9 MB download / 70.3 MB installed | ≈ 175 MB |
| Whisper turbo q5_0 | 574.0 MB | 574.0 MB | 5.59 MB | – | ≈ 583 MB |
Optional media pack for video input (all engines): 81.6 MB download / 202.3 MB installed (FFmpeg LGPL). (MB = 10^6 bytes here.)

## 6. Findings
1. **Ranking is identical on every natural-speech set** (FLEURS test/dev/core, CV, four noise conditions, long-form, colloquial skeleton
   CER): tinyasr family < Vosk ≈ Rizeh tract INT4/INT8 < Pizeh INT4; Whisper turbo is far behind on the matched subsets. The FLEURS-overlap
   risk of the tract models therefore does not change the ranking (they are behind even on FLEURS).
2. **Shenava v1.5 / v1.6 vs original en-fa:** small, mostly consistent gains (FLEURS test 0.071 / 0.070 vs 0.075; fleurs_core 0.072 / 0.070 vs
   0.080; CV 0.209 / 0.210 vs 0.213); no gain in noise; equal speed, memory and timing. v1.6 is best on long-form (0.084) but has the lowest
   punctuation recall (0.70) and degrades most with greedy decoding.
3. **Speed:** tinyasr RTF 0.019 (beam 4) / 0.016 (greedy) on 4 threads; 1 → 2 threads gives 1.6×, 2 → 4 threads only ~5 %. Long-form files
   run faster (RTF 0.014). tract-ctc RTF 0.10–0.17 regardless of threads (INT8 slower than INT4; FP32 as fast as INT4); Vosk 0.095 single-thread;
   Whisper 1.98.
4. **Cold start:** tinyasr 0.16–0.30 s; Rizeh tract INT4 **20.3 s** (graph optimisation of MatMulNBits), INT8 2.8 s, FP32 1.2 s, Pizeh 0.8 s;
   Vosk 0.5 s; Whisper 0.2 s load but 31 s to the first result.
5. **Memory:** tinyasr ≈ 100–115 MB peak working set, ≈ 100–130 MB peak private; tract INT4 102 / 103 MB; Vosk ≈ 250 MB WS but ≈ 0.8–1.1 GB
   private; Whisper ≈ 0.8 GB WS / 1.3 GB private.
6. **Quantisation (tract):** INT4, INT8 and FP32 give nearly the same WER on fleurs_core (0.157 / 0.154 / 0.152) — the card's claim of
   byte-identical INT4/FP32 transcripts is not confirmed (outputs differ), but the quality difference is small.
7. **Text:** only the tinyasr family writes ZWNJ (82–83 % of reference ZWNJ words; tract and Whisper 0 %, Vosk 77 %); tinyasr and tract
   output punctuation (P ≈ 0.85–0.92), Vosk none. Number-token recall: tinyasr ≈ 0.90, Vosk 0.83, tract 0.80, Whisper 0.75. Latin-script
   words inside Persian sentences are mostly missed by every engine (≤ 0.19 recall on 26 words).
8. **Correction-effort proxy:** word edits per audio minute on FLEURS test ≈ 6.8 (Shenava v1.5) / 7.3 (en-fa) vs 13.9 (tract INT4), 12.1
   (Vosk), ≈ 21–23 (Whisper, core/dev40).
9. **Hallucination indicator:** clips with ≥ 4 consecutive inserted words on 871 FLEURS test clips: 7–9 (tinyasr family), 14 (tract), 15 (Vosk);
   no empty outputs from any engine.

## 7. Not run / limitations
* Owner hardware, owner speech, real correction minutes: **NOT RUN**.
* Colloquial speech is measured only by an approximate skeleton CER (Latin-script reference).
* No dedicated names / prices / technical-term / code-switching corpus; FLEURS/CV subsets only.
* Common Voice taken from a Hugging Face mirror (content-pinned, identity with Mozilla's release unverified).
* GPU: not run (CPU-first scope).
