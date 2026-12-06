# ADR proposals — Phase 01R-A (proposed, not accepted; owner decides)

Numbers referenced here are in PERSIAN_BENCHMARK_REPORT.md / `results/` (Windows CI VM unless stated otherwise).

## ADR-R-A01 — Primary Persian ASR engine: tinyasr runtime with a Shenava/tinyasr model pack
**Status:** proposed. **Decision (proposed):** one engine, `tinyasr` (plugin `bb_engine_tinyasr.dll`, tinyasr @ `70dc778`), with
**Shenava Rizeh v1.5** (`asr.fa.shenava-rizeh-v1.5-tzf`) as the default Persian pack, beam 4, 4 threads; the original tinyasr en-fa and
Shenava v1.6 remain interchangeable packs for the same runtime (owner A/B on own speech, gate O-01). No second ASR runtime in V1.
**Evidence:** Windows CI, run 47573513113 — FLEURS test 871: WER 0.071 / CER 0.020 / RTF 0.019 / peak working set 106 MB / cold load
0.16 s; Common Voice 400: WER 0.209; 5 dB cafe noise: 0.099; word onset vs forced alignment median 72 ms, 86 % ≤ 200 ms, no drift over
180 s. Every alternative is worse on quality *and* slower (tract-ctc, Vosk, Whisper; ASR_ENGINE_COMPARISON §4).
**Fallback:** the en-fa pack in the same runtime (owner-validated, WER +0.4 pt). A second-engine fallback is **not justified** by the
measurements; if the GPL-3.0 posture (ADR-R-A06) is rejected, the only measured non-GPL Persian path is tract-ctc + Rizeh tract INT8/INT4,
at about twice the WER, ~5× the RTF and with a calibrated timing offset required (T-03).
**Context:** owner requirement = fastest engine that meets Persian quality and professional subtitle timing; owner found
tinyasr en-fa very good. **Consequences:** one ~1.3 MB Rust plugin DLL + ~35 MB model pack; GPL-3.0-or-later code and weights
(see ADR-R-A06).

## ADR-R-A02 — Provider-independent C ASR interface + engine plugins as DLLs
**Status:** proposed (validated in spike). `include/bb_asr.h` (host API, C99) and `include/bb_asr_plugin.h` (plugin ABI v1,
plain C functions + JSON strings for config/info). Engines are discovered as `engines/bb_engine_<id>.dll`, loaded lazily per
model and unloaded when unused. The API covers discovery, capability reporting (explicit `unsupported`), load/unload,
16 kHz PCM full-file, async job with progress + cancellation, streaming where supported, segment and word timestamps with a
declared `word_ts` kind (`none` / `native` / `ctc_aggregated` / `token`), confidence only where the engine really provides it,
structured error codes and engine/model version strings. The subtitle data model consumes `bb_asr_result` only; it never sees
an engine type. **Alternative rejected:** linking engines statically into the app (couples licences and the app binary to one engine);
out-of-process worker (heavier; kept as an option for crash isolation, the ABI is already message-shaped).

## ADR-R-A03 — Rust engines behind a C ABI built with MSVC, C host built with MinGW-w64 GCC
**Status:** proposed. Rust plugins (`cdylib`, static CRT, `panic=abort`) only exchange C types/UTF-8 JSON across the boundary,
so toolchains do not mix at the ABI level. CI verifies no MSYS2/MinGW runtime DLL remains (fully static MinGW link).

## ADR-R-A04 — Model / language packs separate from the application
**Status:** proposed (proof of concept, LANGUAGE_PACK_CONTRACT.md). Base app carries no weights; a pack = manifest + pinned
upstream files + SHA-256; install / verify / import-offline / remove; future languages = new packs for an existing engine.

## ADR-R-A05 — Word timestamps are reported with their provenance and never synthesised
**Status:** proposed. Engines that have no word timing return `BB_WORD_TS_NONE`; CTC word times are aggregated from token
frames (`ctc_aggregated`) and must carry a calibrated constant offset per model pack before subtitle use; attention-decoder
token times (`token`) are marked approximate. No interpolation of word times from segment times.

## ADR-R-A06 — Licence posture
**Status:** proposed, needs owner decision. tinyasr and Shenava TZF weights are GPL-3.0-or-later → Blueberry (open source)
must be GPL-3.0-compatible if it ships or auto-installs these packs as part of the product. Tract Shenava graphs: Apache-2.0 on
the current card but CC-BY-NC-4.0 earlier and training-data rights unverified → not shipped by default until L-01 closes.

## ADR-R-A07 — Video input through an isolated FFmpeg worker pack
**Status:** proposed (reuses Phase 01A decision). `ffmpeg.exe` from an LGPL media pack is spawned to produce 16 kHz mono PCM;
WAV input needs no media pack.
