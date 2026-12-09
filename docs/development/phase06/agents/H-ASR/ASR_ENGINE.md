# H-ASR — native Persian ASR engine `asr@1` (PH06-H01)

Status: implementation complete for H1–H5 pending independent review; Windows x64 acceptance evidence in
TEST_EVIDENCE.md. Engine activation in the product is **disabled** (N-12 / CR-002); nothing here is wired into Core.

## 1. Frozen architecture (unchanged)

* One optional native module `bb.asr` 1.0.0 (`engines/asr/`, Rust `cdylib` → `bb_asr.dll`) behind module ABI 1
  (`include/bbf/bbf_module.h`) providing exactly `asr@1` through the frozen `bbf_asr_v1` table
  (`contracts/v1/native/bbf_interop_v1.h`, table ABI 1, size 40 = `BBF_ASR_V1_MIN_SIZE`). No shared contract file is
  changed; schemas `engine`, `operations`, `transcript` v1 are used as accepted.
* Inference runtime: tinyasr `70dc7786290e6481693242ab9f296b6e446576e1` (F05), linked statically and used unmodified.
  No alternative engine, no network code, no media decoder inside the module: input is host-supplied PCM only.
* Models (`packaging/models.lock.json`, pinned from the accepted PR #7 catalogue): default Shenava Rizeh v1.5, fallback
  tinyasr en-fa, optional Shenava Rizeh v1.6. Decode configuration shipped in each pack descriptor: 4 threads, beam 4
  (the PR #7 `t4b4` configuration). Models are separate optional packages; none is downloaded automatically.

## 2. Module surface

| Entry | Behaviour |
|---|---|
| `bbf_module_entry(1)` | descriptor `bb.asr` 1.0.0, provides `asr@1`, requires nothing, core API 1..1; any other ABI → NULL |
| `create` | refuses a host ABI mismatch (`BBF_E_INCOMPATIBLE`); one instance per process (second → `BBF_E_STATE`); reads `BBF_ROOT_PACKAGES` from the host API |
| `describe` | `blueberry.engine_manifest.v1` (identical to `packaging/engine_manifest.json`); features `word_timing_native`, `cancel`, `progress`; `max_concurrent_jobs` 1, no GPU |
| `run(list_models)` | validated `engine_request.v1` → `engine_result.v1` with `asr_models.v1`: installed packs that pass the cheap checks (descriptor schema, engine id, engine ABI, all files present at signed size), optional language filter, max 64 |
| `run(transcribe)` | `BBF_E_UNSUPPORTED` (needs the PCM table call) |
| `transcribe(req, pcm, progress)` | validated request; resolves the requested pack, verifies every model file's SHA-256 against the signed inventory, loads it (one resident model; switching unloads the previous one), pulls PCM, returns `engine_result.v1` with `transcript.v1` |
| `free_mem` | releases only strings this module returned (tracked set); NULL / foreign / double free are ignored and logged |
| `cancel_all` | bumps an epoch: every running transcribe returns `BBF_CANCELLED` |
| `active_work` | running calls + unreleased result strings + decode workers not yet exited |
| `destroy` | refused while `active_work > 0`; otherwise joins workers, drops the model (joins tinyasr pool threads) |

Every FFI entry point catches panics (`panic = "unwind"`) and reports `BBF_E_INTERNAL` / `BBF_E_FORMAT` instead of
aborting the host. Requests are validated strictly (unknown keys refused, as the schemas say); malformed JSON →
`BBF_E_FORMAT` with no result; invalid request → `BBF_E_ARG` with an error result (output null).

Error mapping: pack not installed → `BBF_E_UNAVAILABLE`; pack for another engine / newer pack ABI / descriptor
language absent from the model → `BBF_E_INCOMPATIBLE`; size or SHA-256 mismatch → `BBF_E_VERIFY`; missing file →
`BBF_E_UNAVAILABLE`; data tinyasr rejects → `BBF_E_FORMAT`; language the model lacks → `BBF_E_UNSUPPORTED`; request
audio header disagreeing with the source (`total_frames`, `start_us`) → `BBF_E_ARG` before any read; source read error
→ propagated status with an error result and no further reads; cancellation → `BBF_CANCELLED`, no result.

## 3. PCM transport (accepted pull-source contract)

* Input: `bbf_pcm_source_v1`, 16 000 Hz, mono, float32, pulled on the calling (host job) thread in reads of at most
  `BBF_ASR_PCM_MAX_PULL_FRAMES` (480 000 = 30 s); partial reads of any size accepted; end of stream = `BBF_OK` with
  0 frames; the source is never touched after `transcribe` returns.
* `total_frames` is a progress hint: −1/null = unknown; a stream shorter or longer than declared is decoded exactly as
  delivered (selftest P13/P14). `start_us` offsets every output time (media-relative timing, P04/T04 exact).
* Bounded memory: engine-owned windows of ≤ 120 s, cut inside the longest Silero-VAD pause of the last 20 s (no word
  straddles a cut; continuous speech falls back to the quietest point and is counted); one decode worker decodes a
  window while the caller reads the next (≤ 1 window ahead). Memory is independent of recording length (P12: 30 min
  in CI). `BB_ASR_WINDOW_S` (30..600) exists only so tests can exercise many windows; unset in the product.
* Cancellation: `progress->cancel` and `cancel_all` polled at least every 20 ms while waiting and between pulls;
  return within 250 ms (H01/H02), the worker drains at the next piece boundary and stays in `active_work` until it
  exits.

## 4. Transcript output (`blueberry.transcript.v1`)

Text is kept exactly as recognised: Persian letters, ZWNJ (U+200C) inside words, Persian digits, punctuation, Latin
tokens; no normalisation, no rewriting, no provider. One segment per recogniser piece (sentence-sized, full context);
one word per recognised word with stable ids `w000001…` and `segment_id`; `direction` `rtl` for fa; `confidence`
null (tinyasr computes none and the contract forbids synthesising one); `created_at` RFC 3339 UTC. `check_outputs.py`
validates every output against the schema and checks id uniqueness, word ⊂ segment, monotonic timing, word order in
segment text, NFC, no control / bidi characters, Persian letters (no Arabic yeh/kaf), one digit script per token.

## 5. Packaging (H5)

`packaging/make_packages.py` produces, separately from Core and from each other:

* `module.asr` 1.0.0 — class **native**, signing class `native` (`test-h-asr-native`): `bb_asr.dll`,
  `engine_manifest.json`, NOTICE; capability `asr@1`, module ABI 1.
* one package per model pack — class **model** (`kind` `asr-model`), signing class `model` (`test-h-asr-model`): the
  model files and the engine descriptor `bb-asr-model.json`; data only (no executable — checked by the builder and by
  the package manager's class rules).
* Manifests follow `packaging/manifests/package-manifest.v1.md` (schema 1) with Ed25519 test signatures over the
  domain-separated manifest bytes. Test keys are refused by every production build (F-04). `SIZES.json` and
  `SHA256SUMS.txt` record archive / installed sizes and hashes.

The real package manager (`src/packages`, test-trust build, storage-bound registry) imports, verifies and removes
these packages in CI (`tests/pkgprobe`), and the engine loads from the store it produces (TEST_EVIDENCE.md §4).

## 6. Media integration boundary

Isolated ASR validation only; integrated Media→ASR acceptance is **not claimed**. Reviewed against Media PR #39
executable `6ebd27563a33ffc22982e16e3e2cb33ba3c5ca59` (`MEDIA_ENGINE.md` §6.6, D3 corrected, delta acceptance pending):

| Media host obligation (reference adapter `bbm_pcm_source_init2`) | ASR behaviour | Evidence |
|---|---|---|
| `read_audio(16000/1/F32)`, pulls ≤ 30 s (= `BBF_ASR_PCM_MAX_PULL_FRAMES`) | accepts any read size ≤ requested; requests ≤ 480 000 | P01–P03 |
| `start_us` = media time of the first buffer, never 0 by assumption | every time offset by exactly `start_us` | P04 / T04 |
| one continuous timeline; forward gaps emitted as silence, overlaps dropped | silence produces no words; timeline taken as given | P09, P12 / T07 |
| `total_frames` = duration-derived hint or −1 | hint only; shorter / longer streams decoded as delivered | P05, P13, P14 / T03 |
| end = `BBF_OK` + 0 frames | EOS | P10 |
| cancellation = `BBF_CANCELLED`, 0 frames | propagated, no result, no later reads | P07 |
| request `audio.total_frames` / `start_us` must equal the source's | mismatch refused before any read (`BBF_E_ARG`) — the host must copy the adapter's values into the request | A20 |

No Media file was modified. Open for the integrating host (A-CORE / Phase 06 host): build the request's `audio`
object from the adapter after its first buffer; route job cancellation to `progress->cancel`.

## 7. Known limits

* `confidence` is always null (engine limit; low-confidence UI cannot use it).
* Per-pack content corruption (hash, garbage, language absent) is detected at load, not by `list_models` (by design:
  listing must not hash ~35 MB per pack).
* One resident model and `max_concurrent_jobs` 1: concurrent `transcribe` calls are serialised (L04).
* GPL-3.0-or-later combined licence and unverified model training-data rights: see DEPENDENCY_LICENSE_INVENTORY.md.
