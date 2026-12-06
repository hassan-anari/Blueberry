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
TRACT_DEV40_ROWS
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
FINDINGS_PLACEHOLDER

## 7. Not run / limitations
* Owner hardware, owner speech, real correction minutes: **NOT RUN**.
* Colloquial speech is measured only by an approximate skeleton CER (Latin-script reference).
* No dedicated names / prices / technical-term / code-switching corpus; FLEURS/CV subsets only.
* Common Voice taken from a Hugging Face mirror (content-pinned, identity with Mozilla's release unverified).
* GPU: not run (CPU-first scope).
