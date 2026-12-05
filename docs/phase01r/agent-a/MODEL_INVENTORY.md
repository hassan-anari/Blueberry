# Model inventory — Phase 01R-A

All revisions verified 2026-12-05 against upstream (GitHub commit / Hugging Face revision). Every file is pinned by URL at a
fixed revision + SHA-256 + byte size in `spikes/persian_asr/packs/catalog.json` (generator `packs/make_catalog.py`).
**No weights are committed or bundled**; the lab downloads them from upstream on request or imports a local copy.

## 1. Candidates
| # | Candidate | Upstream @ revision | File (SHA-256 prefix, bytes) | Architecture / format | Precision | Engine plugin | Licence (as published) |
|---|---|---|---|---|---|---|---|
| A | tinyasr en-fa | github.com/dkaraush/tinyasr @ `70dc7786290e6481693242ab9f296b6e446576e1` | `en-fa.tzf.gz` 026ec5da9f9e…, 30,111,631 (+ `silero_vad.onnx.gz` 1,936,861) | Zipformer2 RNN-T (~60M), TZF | int4 | tinyasr | GPL-3.0-or-later (code **and** weights) |
| B | Shenava Rizeh v1.5 | hf Reza2kn/Shenava-Rizeh-v1.5 @ `1ffa079afe0f093ce9074f1a5cebf8b7101d9813` | `shenava-rizeh-v1.5.tzf` e04254685527…, 34,619,127 (+ `silero_vad.onnx` 2,204,103) | fine-tune of A (50/50 weight average), TZF3 | int4 | tinyasr | GPL-3.0 |
| C | Shenava Rizeh v1.6 | hf Reza2kn/Shenava-Rizeh-v1.6 @ `ba40e475ebb59484ef5ffbfdd7cb030848525e34` | `shenava-rizeh-v1.6.tzf` df181fd76645…, 34,619,127 | as B, + Ganjoor recitations per card | int4 | tinyasr | GPL-3.0 |
| D | Shenava Rizeh v1.0 tract-streaming **INT4** | hf Reza2kn/Shenava-Rizeh-v1.0-tract-streaming @ `a13172bd81cbed1319b92034f4703731334a6340` | `model.int4.onnx` 2cbebb39be53…, 40,031,087 (+ `tokens.txt` 12,236) | NeMo FastConformer cache-aware streaming CTC (32M parent), ONNX, att-context [70,1] | int4 weight-only (MatMulNBits Q4_0) | tract-ctc | Apache-2.0 on card since d0b1f55 (2026-08-03); **CC-BY-NC-4.0 before** (b343d3f) |
| F | Shenava Rizeh v1.0 tract **INT8** | same repo/revision | `model.int8.onnx` a28e1de1d53d…, 48,980,059 | as D | int8 (MatMulInteger) | tract-ctc | as D |
| (ref) | Rizeh v1.0 tract FP32 | same repo/revision | `model.onnx` b85e38bb247e…, 116,760,182 | as D | fp32 (quantisation parity reference only) | tract-ctc | as D |
| E | Shenava Rizeh-Pizeh INT4 | hf Reza2kn/Shenava-Rizeh-Pizeh-v1.0-tract-streaming @ `c117db9bdefffcb4b522917e57a5f9338ce80e78` | `model.int4.onnx` ec25ee0bab9a…, 14,481,231 | as D, 6.9M parent | int4 | tract-ctc | Apache-2.0 per card |
| G | Vosk small Persian 0.42 | alphacephei.com/vosk/models (`vosk-model-small-fa-0.42.zip`, Last-Modified 2024-10-26; pinned by SHA-256) | 977cb5faa538…, 53,431,220 | Kaldi nnet3 + dynamic graph | float | vosk (+ runtime pack libvosk 0.3.45 win64 zip f1dcc9cca460…, 14,882,445) | Apache-2.0 |
| H | whisper.cpp large-v3-turbo q5_0 (Phase 01A baseline) | hf ggerganov/whisper.cpp @ `5359861c739e955e79d9a303bcbc70fb988958b1`; engine whisper.cpp v1.9.6 `96ec4d9823e9d0211944172da35f9f29134af990` | `ggml-large-v3-turbo-q5_0.bin` 394221709cd5…, 574,041,195 | encoder-decoder transformer, ggml | q5_0 | whisper.cpp | MIT |

Newer Persian tinyasr fine-tunes: none found beyond v1.6 on the Hugging Face Reza2kn namespace at verification time
(2026-12-05). Re-check before Phase 02.

## 2. Runtime compatibility findings (verified by execution, not assumed)
* **A, B, C share one runtime.** The tinyasr plugin (Rust, tinyasr crate @ 70dc778, unmodified) loads all three TZF files.
  Shenava's published engine patch (against tinyasr bcf0eb10) is not needed at 70dc778.
* **D, F, E are a different architecture** (CTC, not transducer) and cannot run in tinyasr. They run natively in the
  tract-ctc plugin (Rust, `tract-onnx` 0.23.11 from crates.io, includes sonos/tract#2441, which the card names as the
  required fix) with a Rust port of the NeMo log-mel featurizer.
* **Chunk geometry finding (D/E/F):** the model card describes 121-frame chunks; the published graphs declare
  `audio_signal [1,80,25]` and their cache update is hard-wired to the NeMo [70,1] schedule. Feeding 121-frame chunks yields
  2 output frames per step while the cache advances 14 → garbage output. The plugin uses 25-frame steps
  (9-frame pre-encode cache + 16 new frames = 160 ms shift; first step 9 frames). Documented in `engines/tract_ctc/src/lib.rs`.
* **INT8 ≠ INT4 output** on 2 of 3 sanity clips locally, although the card claims INT4 transcripts are byte-identical to FP32;
  see PERSIAN_BENCHMARK_REPORT for full-set WER of INT4 / INT8 / FP32.
* **INT4 cold load is slow** (~20 s locally on aarch64; tract graph optimisation of MatMulNBits), INT8 ~5 s, Pizeh ~2.6 s;
  tinyasr ~3 s (Windows CI numbers in the benchmark report).
* tract `threads=2` gave no speed-up locally (small matmuls); see thread scaling in the benchmark report.

## 3. Training-data provenance and overlap risk (disclosed, not resolved)
| Model | Training data per card/README | FLEURS overlap | Common Voice overlap |
|---|---|---|---|
| A tinyasr en-fa | YODAS v3 (CC BY 3.0) primarily | none declared | none declared |
| B/C Shenava v1.5/1.6 | ~149 h teacher-labelled Persian (Telegram audiobooks, Tarjoman, NasleMana); v1.6 + Ganjoor | none declared | none declared |
| D/E/F Shenava tract | parent card lists `visualears-persian-asr-16k`, `visualears-golden-6669`, **`fleurs-fa-benchmark`** | **RISK** — FLEURS-based results of D/E/F may be optimistic | unknown (visualears corpora not inspected) |
| G Vosk small-fa | not documented in detail | unknown | unknown (Vosk fa models historically used CV) |
| H Whisper | OpenAI undisclosed web data | unknown | unknown |
Consequence: the ranking is cross-checked on Common Voice 26 fa test, noise, long-form and colloquial (HamBam) sets.

## 4. Evaluation data (benchmark preparation only, never shipped)
| Set | Source @ revision | Licence | Use |
|---|---|---|---|
| FLEURS fa_ir test (871 rec.), core120, dev40 | hf google/fleurs @ 70bb2e84b976b7e960aa89f1c648e09c59f894dd | CC BY 4.0 | read speech; dev40 = exact Phase 01A Whisper subset |
| Common Voice 26 fa test (400 clips, 1/speaker) | hf mirror aliyzd95/common_voice_26_0_fa @ 842a58201a36b4618d9e1ed42f2ed88af59e57f3 (`test.parquet` 1d814f2b…) | CC0 (CV) | crowd read speech, many speakers/accents. **Mirror provenance gate** (not Mozilla's official download) |
| DEMAND PCAFETER / STRAFFIC | zenodo 1227121 | CC BY 4.0 | cafeteria / street noise mixed at 10 and 5 dB SNR |
| HamBam (Univ. Bamberg fd-repo v80bg-h0243) | | CC BY 4.0 | spontaneous colloquial Iranian Persian, human utterance boundaries; **Latin-script transcription only** → approximate skeleton CER, no WER |
| fleurs_long 30/60/180 s | concatenated core120 clips | CC BY 4.0 | long-form, exact clip boundaries |
Aligner for reference word timings: torchaudio 2.8 `MMS_FA` (weights CC-BY-NC-4.0, used only in CI to *produce reference timings*; never distributed).
