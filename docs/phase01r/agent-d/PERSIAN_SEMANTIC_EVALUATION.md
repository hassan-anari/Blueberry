# Persian semantic emphasis evaluation

Dataset: 115 Persian caption texts in 11 categories (`eval/`), committed with per-word scores of every provider (`results/semantic/scores_*.jsonl`).

**Reference kind: machine-assisted.** The sentences and the "words a caption editor would emphasise" were authored with AI assistance
by the previous agent. They are **not** independent native-speaker annotations, so P@K below measures agreement with a plausible
machine reference, not human preference. `results/semantic/owner_review_dataset.csv` exists for the owner (or Persian editors) to produce a real human reference.

## Providers

| Provider | What it is | Model download |
|---|---|---|
| rules | built-in heuristics: numbers/prices, names, Latin terms, question words, stop-word and filler suppression, length | none |
| frequency | inverse corpus frequency baseline | none |
| tract_fp32 / int8 / int4 | ShenavaSanj-v1.0 token regression head on native tract | optional pack |
| hybrid_int8 | INT8 model + rules boosts for prices/numbers/names | optional pack |
| shenavasanj_fp32_pytorch | upstream PyTorch reference | dev-time only |

## Results (previous agent, Linux aarch64, re-checked from committed files)

| Provider | word align | Pearson vs FP32 | top-30 % agree | P@K vs machine ref | false emphasis on function/filler words |
|---|---|---|---|---|---|
| rules | 115/115 | 0.769 | 0.630 | 0.596 | 0.061 |
| frequency | 115/115 | 0.810 | 0.565 | 0.522 | 0.003 |
| tract_fp32 | 115/115 | 1.000 | 1.000 | 0.741 | 0.009 |
| **tract_int8** | 115/115 | 0.9999 | 0.9835 | **0.749** | 0.009 |
| tract_int4 | 115/115 | 0.9997 | 0.9832 | 0.756 | 0.009 |
| hybrid_int8 | 115/115 | 0.997 | 0.967 | 0.754 | 0.003 |

Per category (P@K): the model is strongest on names (0.88), tech (0.82), education (0.81) and prices (0.78); weakest on calls-to-action (0.62) and Q&A (0.64).
Rules are competitive on names (0.74) and CTA (0.73) and poor on long texts (0.30). The INT8–INT4–FP32 P@K differences (≤ 0.015) are within noise for 115 texts.

Windows: the INT8, FP32 and hybrid providers ran on the 115 texts in CI (run 47660968279: 115 examples each, mean 61.3 ms INT8 / hybrid 62.0 ms with 2 threads,
rules 0.01 ms). The parity summary printer crashed on a non-ASCII character before writing its table; the fixed run's parity numbers are in GATE_REGISTER.md.

## Integrity guarantees (tested)

- Scores are stored in `analysis` only; words and timestamps never change (`SEM-NEVER-CHANGES-WORDS-OR-TIMES`).
- ASR confidence (`asr_conf`) and user emphasis (`overrides`) are separate fields and never mixed (`SEM-SEPARATE-FROM-CONF`, `SEM-RECOMPUTE-KEEPS-OVERRIDES`).
- Long texts are windowed (≤ 64 tokens incl. specials, 16-token overlap) — the upstream max_length=64 would score only 55 of 203 words in the long reference text; windowing scores all 203.

## Recommendation

Default: **rules** (instant, no download). Optional pack: **ShenavaSanj INT8, hybrid mode** (best false-emphasis rate, prices/names always boosted).
Before product decisions, collect a real human reference with the owner review dataset.
