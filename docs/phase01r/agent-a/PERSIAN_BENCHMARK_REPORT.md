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
<!-- /GEN -->

<!-- GEN:Headline -->
<!-- /GEN -->

<!-- GEN:Text details -->
<!-- /GEN -->

### 3.1 Thread scaling and decoding
<!-- GEN:Thread scaling -->
<!-- /GEN -->

<!-- GEN:Greedy vs beam -->
<!-- /GEN -->

## 4. Matched comparison with the Phase 01A Whisper baseline
Phase 01A (PR #4 @ `1718d50`, BENCHMARK_REPORT §4.1, run 47332005488, same VM class, 4 threads, greedy):
large-v3-turbo-q5_0 on fleurs_dev40 **WER 0.240 / CER 0.070 / RTF 1.903 / 759 MB**. This phase, same model file, same 40 files,
whisper.cpp v1.9.6 inside the new plugin: **WHISPER_DEV40_PLACEHOLDER**. The baseline is reproduced within noise, so the comparison below is matched.

MATCHED_PLACEHOLDER

## 5. Footprint
FOOTPRINT_PLACEHOLDER

## 6. Findings
FINDINGS_PLACEHOLDER

## 7. Not run / limitations
* Owner hardware, owner speech, real correction minutes: **NOT RUN**.
* Colloquial speech is measured only by an approximate skeleton CER (Latin-script reference).
* No dedicated names / prices / technical-term / code-switching corpus; FLEURS/CV subsets only.
* Common Voice taken from a Hugging Face mirror (content-pinned, identity with Mozilla's release unverified).
* GPU: not run (CPU-first scope).
