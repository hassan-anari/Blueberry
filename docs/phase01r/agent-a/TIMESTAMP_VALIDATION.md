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
<!-- /GEN -->

Spontaneous speech with overlapping talk, laughter and hesitations; the human utterance boundary includes breath / hesitation
margins, so the systematic "late onset / early offset" (positive signed onset, negative signed offset) of all engines is partly
annotation convention. The p90 tail comes from utterances that start with fillers the engines do not transcribe.

## 5. Sanity
All runs with words: 0 non-monotonic words, 0 end-before-start, 0 outside-audio, 0 overlaps > 50 ms, 0 zero-length words
(column "sanity issues" above; full counts per run in `results/timing.json`).

## 6. Interpretation for professional subtitles
Acceptance criterion used in this phase (proposal, ADR-R-A05): **after a documented constant per-pack offset, median word-onset
error ≤ 100 ms and ≥ 80 % of words within 200 ms of the reference**, with zero sanity violations. A subtitle cue starts at the
first word of a line, so word-onset accuracy is what determines whether cues appear with the speech; ±100 ms is about 2–3 video
frames at 25 fps, and the 200 ms share bounds the visibly early/late cues.

TIMESTAMP_VERDICT_PLACEHOLDER

## 7. Not done / limits
* Human word-level annotation of Persian: **NOT RUN** (no rights-cleared corpus with human word boundaries available; T-02).
* Owner recordings: **NOT RUN** (O-01).
* The bias-removed figures are in-sample; a held-out per-pack calibration is required before a constant offset is applied in a
  product (T-03).
