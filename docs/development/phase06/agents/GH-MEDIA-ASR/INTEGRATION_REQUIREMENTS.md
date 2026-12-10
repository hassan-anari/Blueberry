# Media→ASR — future host requirements (PH06-GH01, GH7)

Requirements the product host (A-CORE job host, later the Subtitle Studio job host) must meet to run Media→ASR with the
adapter of [ADAPTER_INTERFACE.md](ADAPTER_INTERFACE.md). Nothing here is implemented in the product; activation stays
disabled (N-12 + interop CR / CR-002). Each item names the evidence that the engineering host
(`integrations/media_asr/host/gh_e2e.c`) already exercises it on Windows x64 ([TEST_EVIDENCE.md](TEST_EVIDENCE.md)).

## 1. Job Center (A-CORE)

1. One transcription = one host job: `media->open` → `bb_mpcm_open` → `asr->transcribe` → `bb_mpcm_close` →
   `media->close`, all on the job's worker thread (the reader is "thread: owner"; `read()` runs on the transcribe
   thread). Probe (`media->probe`) may run earlier on any job thread; its duration feeds `duration_us` (hint only).
2. The job owns one cancel flag; it is passed both as `bb_mpcm_config.cancel` and as `progress->cancel`. The ASR engine
   checks it between pulls and at least every 250 ms; the adapter checks it on every `read()` and before every media
   call (E17, E18).
3. Progress: `progress->report` from the ASR engine (fraction from `total_frames` when known). `total_frames` is a hint;
   the UI must tolerate a stream ending earlier or later (Media §6.6, ASR P13/P14).
4. Result: `engine_result.v1` with the canonical `blueberry.transcript.v1` output, freed with `asr->free_mem`. Status
   mapping: `BBF_CANCELLED` → job cancelled (no result); `BBF_E_UNAVAILABLE` from `bb_mpcm_open` → "no audio stream"
   (E13); media `BBF_E_FORMAT`/`BBF_E_IO` → source error (E14–E16, E20); ASR statuses as in ASR_ENGINE.md.
5. ASR runs one decode at a time per process (module.asr serialises concurrent calls, L04); the Job Center should queue
   transcription jobs rather than start parallel ones (E21 shows parallel calls are safe, not faster).
6. No persistent job manager is introduced here; resumption after a host restart re-runs the job from the start (or
   from a range start, §4).

## 2. Local media grants (C-STORAGE / host sandbox)

1. media@1 opens a host-validated local path; the ASR engine never sees a path or file (PCM transport only).
2. The request's `source.asset_id` / `asset_sha256` / `audio_stream` / `range_us` are host facts (asset record, probe
   fingerprint = file SHA-256); the engine copies them into the transcript unchanged. The engineering host passes a
   fixed asset id and the fixture's SHA-256.
3. A grant must cover the whole job duration (the reader stays open until `transcribe()` returns).

## 3. Native activation (N-12, interop CR, CR-002)

1. Both packages stay installable-but-inactive until N-12 and the interop CR are accepted; nothing in this branch
   enables them.
2. **CR-002 per-reader cancellation requirement** (recorded, not implemented; no new public API here): media@1 1.0.2
   only has process-wide `cancel_all()`. A job cancel today stops (a) the ASR engine within ≤ 250 ms via the flag and
   (b) the adapter at its next `read()`, but a `read_audio` already inside the decoder runs to the end of that pull
   (≤ one media pull: bounded by `media_pull_frames`; a host that needs faster source cancellation sets it, e.g.
   48 000 frames = 3 s of audio per call). CR-002 should adopt the Media proposal (MEDIA_ENGINE.md §4: append
   `int (*cancel)(bbf_media_reader *r)` to `bbf_media_v1`, min size 72 for media@1 minor 1, negotiated by table size,
   thread "any") so the host can interrupt exactly one job's decoder. Until then the host must **not** call
   `cancel_all()` to cancel a single job (E19 shows it cancels every reader; E21 shows the flag-only path leaves the
   other job intact).
3. Engine-level `cancel_all()` of module.asr is likewise process-wide; one ASR instance per process is the module rule
   (second `create` → `BBF_E_STATE`), and per-call cancellation goes through `progress->cancel`, which the contract
   already provides. Sharing the single Media instance and the single ASR instance between jobs is therefore safe only
   with per-job flags (as implemented); never with `cancel_all` as the job cancel path.

## 4. Transcript persistence (C-STORAGE)

1. Store the canonical transcript as returned (no re-timing): word/segment times are absolute media microseconds
   (`start_us` + position), so a transcript of a subrange or of a file whose audio starts late lines up with the
   video without any offset bookkeeping (E03, E04, E09, E10).
2. Persist with it the adapter statistics as diagnostics (gaps, silence frames, overlaps, dropped frames, non-integral
   times): a transcript produced across a > 10 s gap contains silence-filled time; subtitles must not be generated
   inside it from interpolation.
3. Transcript ids are host-issued (request `transcript_id`/`content_id`); word ids are stable for the subtitle
   document (transcript.v1 description).

## 5. Subtitle composition (later Subtitle Studio)

1. Consume `transcript.v1` words/segments only; no competing format. Times are media time; the compositor converts to
   the edit timeline itself.
2. `confidence` is always null with module.asr 1.0.0 (ASR open item); `low_confidence_threshold` must not drive UI yet.
3. Latin-word recall of the pinned models is low (model limitation, ASR TEST_EVIDENCE): mixed-script content needs
   manual review UI.

## 6. Cancellation ownership

| Who | Cancels | How |
|---|---|---|
| Job (user cancel, deadline) | that job only | set the job flag (adapter + `progress->cancel`) |
| Host shutdown / module unload | everything | set every job flag, then `cancel_all()` on both modules, wait for `active_work()` = 0 on the main thread |
| media@1 `cancel_all()` | every reader of the process | only for shutdown; readers of unrelated jobs must be re-opened afterwards (Media §6.5) |

After a cancelled or failed job the host closes the adapter (releases a held buffer) and the reader; both modules
return to `active_work() == 0` (E17–E21). Unload only then, on the main thread, never from another thread the moment
the count reaches 0 (Media §6.5).

## 7. Package dependency resolution (D-PACKAGES)

1. `module.media 1.0.2` depends on `runtime.ffmpeg-min =8.1.4-bb.3`; `module.asr 1.0.0` has no dependency on the
   FFmpeg runtime (no decoder in ASR) and needs at least one `asr-model` package (default
   `bb.asr.fa.shenava-rizeh-v1.5`, fallback `bb.asr.fa.tinyasr-en-fa`, optional `bb.asr.fa.shenava-rizeh-v1.6`).
2. Media→ASR transcription is available only when all of: module.media + its runtime, module.asr, and the requested
   model package are installed and verified. The engineering store layout used here is the package manager's
   (`<root>/store/<id>/<version>/{manifest.json, manifest.sig, payload}`); the ASR engine finds models through
   `host->path(BBF_ROOT_PACKAGES)`.
3. Runtime packages are not modules: never `LoadLibrary` their `entry` as a module (Media §6.3).
4. Production catalogue entries, production keys and the schema change for `kind: runtime` are separate owner/D items;
   QA-N4 (two `8.1.4-bb.3` runtime packages with different NOTICE text) must be resolved by publishing exactly one
   (this branch uses the run 48328783730 package as the engineering reference and publishes nothing).

## 8. Runtime pinning (A-CORE host)

1. At process start `SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_DEFAULT_DIRS)`; before the first engine that
   needs FFmpeg, `AddDllDirectory(<runtime payload>\bin)` and map the runtime DLLs; never free them and keep the
   directory on the search path for the process lifetime (Media §6.9). Apply runtime updates only at restart.
2. Engine modules (`bb_media.dll`, `bb_asr.dll`) load with `LoadLibraryExW(…, DLL_LOAD_DIR | DEFAULT_DIRS)` and may be
   unloaded/reloaded when idle; E22 verifies 5 cycles with both modules unmapped after each and the runtime still mapped.
