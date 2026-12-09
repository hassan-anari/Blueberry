# PH06-J01 — Persian semantic engine (`engines/semantic`)

Component-private, optional, offline. **Rules is the default provider (F07).** The ShenavaSanj model provider is optional; its Tract INT8 runtime is **provisional**. Semantic recommendations are independent of subtitle rendering: the component emits per-word recommendations and never styles, re-times or rewrites anything.

## Layout

| Path | Role |
|---|---|
| `include/bbsem.h` | Component-private interface (see INTERFACE_PROPOSAL.md P1) |
| `src/bbsem_input.c` | J1 canonical transcript projection, validation, projection digest |
| `src/bbsem_text.c` | Persian text helpers (normalisation key, flags: ZWNJ, Arabic variants, digits, mixed script, emoji) |
| `src/bbsem_rules.c` | J2 Rules provider (PR #8 base score + documented R1–R4) |
| `src/bbsem_wordpiece.c` | J4 native BERT WordPiece tokenizer with token→word map |
| `src/bbsem_model.c` | J3 model discovery, pin/hash verification, plugin loading, window plan, alignment, interrupt |
| `src/bbsem_core.c` | J1/J5/J7 analysis job, recommendations, overrides, provenance, lifecycle, cancel, stale-result slot, JSON |
| `src/bbsem_pins.h` | Frozen model identity and hashes (production) / fixture hashes (tests only, `BBSEM_TEST_PINS`) |
| `providers/tract/` | Tract provider plugin (Rust cdylib, `tract-onnx =0.23.11`, `Cargo.lock`, `bbss` ABI 2) |
| `providers/ort/bbss_ort.c` | ONNX Runtime 1.32.0 plugin, TB-016 comparison only |
| `tools/bbsem_cli.c` | `bbsem info / analyze / tokenize / eval / bench / cycles / lifecycle` |
| `tests/` | 19 component tests (fake provider + 112-byte fake model fixture), package-manager probe |
| `ci/` | parity, comparison, metrics, DLL closure and licence-inventory scripts |
| `model/` | `PIN.txt` (upstream snapshot hashes), PR #8 `reference.py` (dev-time conversion only) |
| `packaging/` | model data package (test-signed) + runtime engineering ZIP / proposal |

## Rules provider (J2, `bbsem-rules-1.0.0`)

Base importance is the PR #8 `rule_score()` with price context, verified 115/115 against PR #8 Windows output (`eval/pr8_win_rules.jsonl`). Documented deterministic additions:

- **R1 repetition** — an immediate repeat of the same analysis key is flagged `repeat` and its importance halved; words are never dropped.
- **R2 quantity** — a number followed within two words by a unit/currency/percent word marks both `quantity`, and boundaries keep them together.
- **R3 intensifier target** — the first non-function word after an intensifier gains +0.08.
- **R4** — negation keeps +0.10; question words keep the 0.62 floor; `!` and final `؟`/`?` are flagged (`exclamation`, `question_end`) without changing scores.

21 of the 115 evaluation examples change because of R1–R4; base score and tag parity is 115/115 with 0 mismatches. Rules output is deterministic (50 repeats, identical digest) and needs no model, plugin, runtime or network.

Boundaries: phrase break after pauses ≥ 280 ms, punctuation and segment changes; sentence break after ≥ 700 ms or sentence punctuation. Highlights: emphasis ≥ 0.62, at most 34% of words per phrase (minimum 1), fillers suppressed, the same word never highlighted twice in a phrase.

Confidence is a fixed per-class certainty for Rules and `|2·score − 1|` for the model. **Both are uncalibrated** and are not ASR confidence (the result says so explicitly).

## Model provider (J3, optional)

- Model: `Reza2kn/ShenavaSanj-v1.0` @ `c1f2c771b50e3febf38c095d2c2093063128e195` (Apache-2.0 upstream licence; redistribution of converted weights not authorised here, G11).
- Converted dev-time on Linux CI with the unchanged PR #8 `reference.py`. Frozen pins, reproduced in runs 48350987070 and later:
  - FP32 ONNX `189cd1a588b9c7c18bb564a51638d0a5c65646d6d3aa4342a75e3eee89e3f6c2`
  - INT8 ONNX `ae0fce4fb1f818bac30efeaa7af2a2c3ecc1bd47947c69a8a7e71380a3694168`
  - vocab `8d960672ac78c1c4c7adcf44dcfe0a4a4073f24ae575fd4ad6b8c7c8d5493a3c` (1 215 509 bytes)
- A model package is accepted only when `bbsem-model.json` and every file's size and SHA-256 match the pins **before** the runtime sees the file. Missing → `E_MISSING`, wrong identity/ABI → `E_INCOMPATIBLE`, truncated/flipped → `E_CORRUPT`. Rules stays available after every failure.
- Tokenizer: native WordPiece (BERT uncased), parity with the upstream HF tokenizer 115/115 + 36/36 J4 regressions. Normalisation chooses ids only; stored text is untouched.
- Windows: ≤ 62 sub-words per window + [CLS]/[SEP] (max_len 64), 16 sub-words of left context; a word is scored once, by its **first sub-word** in the first window where it is not context. Zero-token words stay `unavailable` and never borrow a neighbour's score. The PH06 window planner also terminates when a single long word would fill a window with context.
- Inference on one loaded model is serialised; parallelism comes from the plugin's intra-op threads.
- Cancellation: ABI 2 `bbss_interrupt` is checked before every graph node (Tract) or via `RunOptionsSetTerminate` (ORT).

## Overrides (J5)

Host-owned values; the component never persists them. An override sets emphasis, highlight and/or break; `approved` locks every set field. Overrides win over Rules and model, survive re-analysis and provider changes, are labelled `override`, and overrides naming unknown word ids are kept and counted as orphans.

## Lifecycle (J7)

Thread-safe context, blocking job bodies refused on the UI thread, concurrency limit 2 (excess `E_BUSY`), cancellation before load and before/during analysis (< 250 ms with the plugin interrupt), unload refused while work or leased model results exist, bounded `cancel_and_unload`, `bbsem_slot` stale-result guard (generation + projection digest).

## Windows build

- C99 component, CLI, tests and plugins: MinGW-w64 UCRT64 GCC (locked MSYS2 toolchain), fully static (no libgcc/winpthread DLLs).
- Tract plugin: Rust 1.100.1 MSVC, `+crt-static`, `cargo build --release --locked`.
- PH06-J01 continuation fix: `bail!` is imported from `tract_onnx::prelude::tract_data::internal` (tract 0.23.11 keeps the anyhow macros out of the public prelude). No dependency or version change.

Evidence: TEST_EVIDENCE.md. Runtime comparison: RUNTIME_COMPARISON.md. Licences: DEPENDENCY_LICENSE_INVENTORY.md.
