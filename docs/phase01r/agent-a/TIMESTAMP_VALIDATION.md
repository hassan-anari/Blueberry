# Timestamp validation — Phase 01R-A

Evidence class: **CI execution, real model inference** (Windows CI VM, run 47573513113 at `6150097`; reference alignment on
the Linux CI `align` job of the same run). Machine-readable: `results/timing.json`. Tooling: `spikes/persian_asr/bench/timing.py`,
`bench/align_mms.py`. Owner-hardware / human-annotated word timing: **NOT RUN** (gate T-02).

## 1. What is measured and against what
| Check | Reference | Set | Method |
|---|---|---|---|
| Word onset/offset error | **MMS-FA forced alignment** (torchaudio 2.8 `MMS_FA` + uroman over the *reference* transcript; machine reference, dev-only, weights CC-BY-NC-4.0, never shipped) | `fleurs_core` (120 FLEURS test clips, 32 min, 3,039 reference words, 34 aligned with score < 0.3) | hypothesis and reference words normalised identically (bb_norm base), Levenshtein-aligned; **only exactly matching words are timed**; absolute error median / p90 and share ≤100 / ≤200 ms |
| Long-form drift | same alignment, shifted by the exact concatenation offsets | `fleurs_long` (8 files of 30/60/180 s built from core clips) | as above — shows whether error grows over 3 minutes |
| Utterance boundaries | **human** ELAN utterance tiers (HamBam, CC BY 4.0, spontaneous colloquial Iranian Persian) | `hambam_long` (6 recordings, 8.8 min, 212 utterances) | first word start / last word end of the hypothesis words whose midpoint lies inside each human utterance |
| Sanity | — | every run that returns words | monotonic order, start ≤ end, inside the audio, overlap > 50 ms, zero-length words |

The MMS-FA reference itself has alignment error (typically a few tens of ms); it is part of the reported numbers, so the
figures are an upper bound on engine error relative to the audio, not a human-verified ground truth.

**Provenance of the word times per engine** (declared by each plugin through `bb_asr_caps.word_ts`, never synthesised):
* tinyasr (A/B/C): `native` — the word objects produced by the tinyasr library itself (transducer emission frames on its
  40 ms grid); the plugin only converts them to JSON (`engines/tinyasr/src/lib.rs`, `words_json`).
* tract-ctc (D/E/F): `ctc_aggregated` — greedy CTC path; a word = the run of non-blank tokens between ▁ markers; onset = first
  non-blank frame of the word, offset = last non-blank frame + 1 (80 ms frames after 8× subsampling). Blank frames between words
  are not assigned to either word.
* Vosk (G): `native` — Kaldi lattice word alignment (`result` array with `start`/`end`/`conf`).
* whisper.cpp (H): `token` — whisper.cpp token timestamps (`token_timestamps=true`), approximate by design.
No engine has its word times interpolated from segment times.

## 2. Word timing vs forced alignment (fleurs_core)
<!-- GEN:Word timing -->
_Word timing vs MMS-FA forced alignment (fleurs_core, machine reference)_

| model | variant | word_ts | matched words | onset median/p90 ms | onset <=100/<=200 ms | offset median/p90 ms | signed onset bias ms | bias-removed onset median/p90 ms (in-sample) | bias-removed <=100/<=200 | sanity issues |
|---|---|---|---|---|---|---|---|---|---|---|
| tinyasr en-fa | t1b4 | native | 2870 | 72/232 | 0.62/0.86 | 76/210 | 48.0 | 61/206 | 0.70/0.89 | 0 |
| tinyasr en-fa | t2b4 | native | 2870 | 72/232 | 0.62/0.86 | 76/210 | 48.0 | 61/206 | 0.70/0.89 | 0 |
| tinyasr en-fa | t4b1 | native | 2864 | 72/233 | 0.62/0.86 | 74/207 | 50.0 | 61/207 | 0.70/0.89 | 0 |
| tinyasr en-fa | t4b4 | native | 2870 | 72/232 | 0.62/0.86 | 76/210 | 48.0 | 61/206 | 0.70/0.89 | 0 |
| Shenava v1.5 | t1b4 | native | 2887 | 72/235 | 0.63/0.86 | 77/212 | 47.0 | 62/216 | 0.69/0.88 | 0 |
| Shenava v1.5 | t2b4 | native | 2887 | 72/235 | 0.63/0.86 | 77/212 | 47.0 | 62/216 | 0.69/0.88 | 0 |
| Shenava v1.5 | t4b1 | native | 2879 | 72/243 | 0.62/0.86 | 76/210 | 49.0 | 61/218 | 0.69/0.88 | 0 |
| Shenava v1.5 | t4b4 | native | 2887 | 72/235 | 0.63/0.86 | 77/212 | 47.0 | 62/216 | 0.69/0.88 | 0 |
| Shenava v1.6 | t1b4 | native | 2890 | 72/243 | 0.63/0.86 | 82/211 | 45.0 | 62/216 | 0.69/0.88 | 0 |
| Shenava v1.6 | t2b4 | native | 2890 | 72/243 | 0.63/0.86 | 82/211 | 45.0 | 62/216 | 0.69/0.88 | 0 |
| Shenava v1.6 | t4b1 | native | 2878 | 72/245 | 0.62/0.85 | 77/210 | 49.0 | 62/218 | 0.69/0.88 | 0 |
| Shenava v1.6 | t4b4 | native | 2890 | 72/243 | 0.63/0.86 | 82/211 | 45.0 | 62/216 | 0.69/0.88 | 0 |
| Rizeh tract INT4 | t1 | ctc_aggregated | 2677 | 286/371 | 0.01/0.10 | 369/778 | 286.0 | 42/112 | 0.86/0.99 | 0 |
| Rizeh tract INT4 | t2 | ctc_aggregated | 2677 | 286/371 | 0.01/0.10 | 369/778 | 286.0 | 42/112 | 0.86/0.99 | 0 |
| Rizeh tract INT4 | t4 | ctc_aggregated | 2677 | 286/371 | 0.01/0.10 | 369/778 | 286.0 | 42/112 | 0.86/0.99 | 0 |
| Rizeh tract INT8 | t1 | ctc_aggregated | 2685 | 285/370 | 0.01/0.10 | 369/775 | 285.0 | 43/115 | 0.86/0.98 | 0 |
| Rizeh tract INT8 | t2 | ctc_aggregated | 2685 | 285/370 | 0.01/0.10 | 369/775 | 285.0 | 43/115 | 0.86/0.98 | 0 |
| Rizeh tract INT8 | t4 | ctc_aggregated | 2685 | 285/370 | 0.01/0.10 | 369/775 | 285.0 | 43/115 | 0.86/0.98 | 0 |
| Rizeh tract FP32 | t1 | ctc_aggregated | 2690 | 285/370 | 0.01/0.10 | 369/778 | 285.0 | 43/114 | 0.86/0.99 | 0 |
| Rizeh tract FP32 | t2 | ctc_aggregated | 2690 | 285/370 | 0.01/0.10 | 369/778 | 285.0 | 43/114 | 0.86/0.99 | 0 |
| Rizeh tract FP32 | t4 | ctc_aggregated | 2690 | 285/370 | 0.01/0.10 | 369/778 | 285.0 | 43/114 | 0.86/0.99 | 0 |
| Pizeh INT4 | t1 | ctc_aggregated | 2314 | 264/353 | 0.00/0.16 | 364/768 | 264.0 | 46/108 | 0.87/0.99 | 0 |
| Pizeh INT4 | t2 | ctc_aggregated | 2314 | 264/353 | 0.00/0.16 | 364/768 | 264.0 | 46/108 | 0.87/0.99 | 0 |
| Pizeh INT4 | t4 | ctc_aggregated | 2314 | 264/353 | 0.00/0.16 | 364/768 | 264.0 | 46/108 | 0.87/0.99 | 0 |
| Vosk small-fa | t1 | native | 2769 | 42/114 | 0.88/0.95 | 51/152 | -42.0 | 19/73 | 0.93/0.95 | 0 |
| Whisper turbo q5_0 | t4b1 | token | 2492 | 354/1243 | 0.19/0.33 | 214/956 | -327.5 | 246/986 | 0.19/0.39 | 37 |
<!-- /GEN -->

"signed onset bias" = median of (hypothesis − reference) onset; positive = the engine reports words late. The
"bias-removed" columns subtract each run's own median bias (in-sample, *indicative only*, not a held-out calibration) to
separate a constant emission delay from jitter.

## 3. Long-form (30 / 60 / 180 s) — no drift
For every engine with word times the `fleurs_long` errors match the short-clip errors (see `results/timing.json`,
`set = fleurs_long`); e.g. tinyasr en-fa t4b4: onset median 72 ms, ≤200 ms 0.86, offset median 73 ms, signed onset bias
+51 ms on 1,055 timed words across 30–180 s files, identical to `fleurs_core`. No cumulative drift was observed in the 3-minute files.

## 4. Utterance boundaries vs human annotation (HamBam, colloquial)
<!-- GEN:Utterance boundaries -->
_Utterance boundaries vs HUMAN annotation (HamBam colloquial, 6 recordings)_

| model | variant | utterances | without words | onset median/p90 ms | onset <=200 ms | offset median/p90 ms | offset <=200 ms | signed onset/offset median ms |
|---|---|---|---|---|---|---|---|---|
| tinyasr en-fa | t4b1 | 212 | 3 | 160/867 | 0.56 | 137/367 | 0.67 | 160.0/-133.0 |
| tinyasr en-fa | t4b4 | 212 | 3 | 150/835 | 0.56 | 136/367 | 0.66 | 150.0/-133.0 |
| Shenava v1.5 | t4b1 | 212 | 3 | 163/835 | 0.56 | 133/352 | 0.69 | 160.0/-128.0 |
| Shenava v1.5 | t4b4 | 212 | 3 | 150/835 | 0.57 | 140/367 | 0.68 | 144.0/-136.0 |
| Shenava v1.6 | t4b1 | 212 | 3 | 162/826 | 0.55 | 137/367 | 0.69 | 160.0/-132.0 |
| Shenava v1.6 | t4b4 | 212 | 3 | 158/786 | 0.56 | 137/362 | 0.67 | 150.0/-133.0 |
| Rizeh tract INT4 | t4 | 212 | 1 | 190/511 | 0.54 | 190/499 | 0.54 | -67.0/-90.0 |
| Rizeh tract INT8 | t4 | 212 | 2 | 187/533 | 0.54 | 193/533 | 0.52 | -70.0/-87.0 |
| Pizeh INT4 | t4 | 212 | 1 | 152/499 | 0.62 | 152/453 | 0.62 | -41.0/-73.0 |
| Vosk small-fa | t1 | 212 | 3 | 101/700 | 0.60 | 60/296 | 0.79 | 68.0/-26.0 |
<!-- /GEN -->

Spontaneous speech with overlapping talk, laughter and hesitations; the human utterance boundary includes breath / hesitation
margins, so the systematic "late onset / early offset" (positive signed onset, negative signed offset) of all engines is partly
annotation convention. The p90 tail comes from utterances that start with fillers the engines do not transcribe.

## 5. Sanity
All tinyasr, Vosk and tract runs: 0 non-monotonic words, 0 end-before-start, 0 outside-audio, 0 overlaps > 50 ms, 0 zero-length words; Whisper: 37 zero-length words (fleurs_core)
(column "sanity issues" above; full counts per run in `results/timing.json`).

## 6. Interpretation for professional subtitles
Acceptance criterion used in this phase (proposal, ADR-R-A05): **after a documented constant per-pack offset, median word-onset
error ≤ 100 ms and ≥ 80 % of words within 200 ms of the reference**, with zero sanity violations. A subtitle cue starts at the
first word of a line, so word-onset accuracy is what determines whether cues appear with the speech; ±100 ms is about 2–3 video
frames at 25 fps, and the 200 ms share bounds the visibly early/late cues.

| Engine / pack | Verdict | Basis |
|---|---|---|
| tinyasr en-fa, Shenava v1.5, v1.6 | **PASS without calibration** | onset median 72 ms, 86 % ≤ 200 ms, constant bias only +45…+50 ms; identical across threads, beam/greedy and the three packs (timing is a property of the shared runtime), no drift over 180 s, 0 sanity issues. The small late bias can be removed by a per-pack constant (in-sample: median 61 ms, 89 % ≤ 200 ms). |
| Vosk small-fa | PASS (best timing measured) | onset median 42 ms, 95 % ≤ 200 ms; also closest to the human utterance boundaries on HamBam. Not selected because of recognition quality (WER 0.125 vs 0.071) and no punctuation. |
| Rizeh tract INT4 / INT8 / FP32, Pizeh INT4 | **FAIL raw; conditional after calibration** | constant late onset bias +264…+286 ms (only 10–16 % of onsets ≤ 200 ms); after removing the in-sample bias: median 42–46 ms, 98–99 % ≤ 200 ms. But the signed bias on HamBam utterances is −41…−70 ms, i.e. the offset is not a single constant across material → a per-pack held-out calibration and owner check are required before subtitle use (T-03). Identical across INT4/INT8/FP32 and thread counts. Offsets (CTC peaks) are less precise: median 364–369 ms raw. |
| Whisper turbo q5_0 | **FAIL** | token timestamps: onset median 354 ms, only 33 % ≤ 200 ms, 37 zero-length words on 120 clips. |

Conclusion: the recommended tinyasr runtime provides word timing adequate for professional subtitle cue placement on read speech,
measured against a machine reference; confirmation on the owner's own colloquial recordings against human-checked timing is still open (O-01, T-02).

## 7. Not done / limits
* Human word-level annotation of Persian: **NOT RUN** (no rights-cleared corpus with human word boundaries available; T-02).
* Owner recordings: **NOT RUN** (O-01).
* The bias-removed figures are in-sample; a held-out per-pack calibration is required before a constant offset is applied in a
  product (T-03).
