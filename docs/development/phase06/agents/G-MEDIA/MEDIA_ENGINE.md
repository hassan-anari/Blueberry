# Blueberry Media Engine — `media@1` implementation (G-MEDIA, PH06-G01)

Product implementation of the optional native Media Engine against the accepted interop contract. Engine
development only: the product host does not load it, and activation stays blocked until N-12 and the native interop
CR are accepted.

## 1. Shape

| Item | Value |
|---|---|
| Module | `bb_media.dll`, descriptor id `bb.media` (= `engine_manifest.json` `module_id`, fixture `manifest-media.json`), version `1.0.0` |
| ABI | module ABI 1 (`bbf_module_entry`, the only export), core API 1..1, `BBF_MODULE_DESC_MIN_SIZE` honoured |
| Capability | `media@1` → `bbf_media_v1`, `abi = BBF_INTEROP_ABI (1)`, `size = 64` (= `BBF_MEDIA_V1_MIN_SIZE` on x64); `query()` returns NULL for anything else |
| Language / build | C99, MinGW-w64 UCRT64 GCC, `-Wall -Wextra -Werror -Wshadow -Wstrict-prototypes -Wmissing-prototypes`, `-static-libgcc` (no MinGW runtime DLLs) |
| Imports | `avformat-62`, `avcodec-62`, `avutil-60`, `swresample-6`, `swscale-9` from `runtime.ffmpeg-min`; Windows system DLLs. **Not** `avfilter` (render/subtitle territory) — CI-gated |
| Headers | `include/bbf/*.h` and `contracts/v1/native/bbf_interop_v1.h` used directly, unmodified |
| Sources | `engines/media/src/{bbm_module,bbm_ff,bbm_probe,bbm_reader}.c` |

The core executable never links FFmpeg; the engine has its own CMake project (`engines/media/CMakeLists.txt`) outside
the root build.

## 2. Behaviour by call

### probe(m, local_path, &json, err, errcap)
* Opens `file:<path>` with `protocol_whitelist=file`, `enable_drefs=0` (no external MOV references), an interrupt
  callback tied to `cancel_all()`. Defence in depth before FFmpeg: UNC/device (`\\`, `//`, `\\?\`), URL/protocol prefixes
  (`http:`, `concat:` …) → `BBF_E_FORBIDDEN`; empty/NULL/control characters → `BBF_E_ARG`.
* Emits `blueberry.media_info.v1` exactly per `media.v1.json#/$defs/MediaInfo`: container, `duration_us`, `size`,
  streamed SHA-256 `fingerprint` (1 MiB chunks, cancellable), video and audio streams (stream index, codec, rational
  timebase/start, `frame_count` or null, SAR, clockwise rotation from the display matrix with rotated display size,
  pixel format, bit depth, colour primaries/transfer/matrix/range mapped to the schema vocabulary), audio sample rate,
  channels, sample format and layout (`mono|stereo|5.1|7.1|unknown`).
* VFR (PR #4 rule): sorted presentation-time intervals of up to 300 packets per video stream; spread > 15 % + 1 ms ⇒
  `vfr: true`, `frame_rate: null`; otherwise the declared rate. Fewer than 3 packets: declared rate if valid, else VFR.
* Only streams this build can decode are reported. None decodable but streams present ⇒ `BBF_E_UNSUPPORTED` with the
  codec names; no streams ⇒ `BBF_E_FORMAT`; partially decodable files list the decodable streams and log the rest.
* Containers deliberately outside the minimal build (MP3, Ogg, FLAC, AVI, FLV, ASF/WMV, MPEG-PS/TS, CAF, AIFF, AMR) are
  recognised by signature and answer `BBF_E_UNSUPPORTED` (not "corrupt").
* No path, file name or directory ever appears in the JSON (tested on every fixture and schema-validated in CI).

### open / close
* `open` picks the best decodable video and audio stream, opens the first decoder immediately (unsupported or corrupt
  streams fail at `open`, not at the first read) and counts one reader in `active_work()`.
* Audio and video each get their **own demuxer context** (opened lazily, every other stream `AVDISCARD_ALL`). Reading
  only audio never queues video packets — no unbounded queues, never the whole recording in memory.
* `close` frees the reader; delivered buffers stay valid (§4).

### seek(r, t)
* `t` is rational (`bbf_time`), converted with round-down; `den <= 0` or `num <= 0` ⇒ `BBF_E_ARG`; negative ⇒ start.
* Video: key-frame seek at or before `t`, decode forward; the next `read_video` returns the **frame displayed at `t`**
  (last frame with pts ≤ t; the first frame when `t` precedes it); a decoded look-ahead frame is kept so sequential
  reads continue without re-decoding.
* Audio: demuxer seek 200 ms before `t` (decoder priming lands before the target), then exact trim on output samples:
  the next buffer starts at `floor(t · rate)`.
* `t` ≥ duration ⇒ accepted; the following reads return end of stream (`BBF_E_NOT_FOUND`).

### read_audio(r, want, max_frames, out)
* `want` must have `abi == 1`, `size >= sizeof(bbf_audio_format)` (else `BBF_E_ARG`); sample rate 8 000–384 000 Hz,
  1–16 channels, any `bbf_sample_format` (else `BBF_E_UNSUPPORTED`). `max_frames` 0 ⇒ `BBF_E_ARG`; capped at 480 000
  (= `BBF_ASR_PCM_MAX_PULL_FRAMES`) per call.
* Decode → swresample (rate, channel count with default layouts, sample format; `rematrix_maxval = 1` so stereo→mono
  is the average and nothing clips) → bounded FIFO (≤ request + one decoded frame).
* Time: `out->time = {sample index, {1, rate}}`; consecutive buffers are contiguous. Timestamp gaps > 20 ms and ≤ 10 s
  are filled with silence after flushing the resampler, so the PCM timeline equals media time (ASR word times stay
  aligned). Overlaps are not rewritten.
* Changing `want` between calls is allowed: the reader re-seeks to the next sample's time and continues with a new
  converter — no discontinuity (test M07).
* Frames with invalid parameters (e.g. after a damaged packet) are skipped like decode errors; more than 64
  consecutive decode errors ⇒ `BBF_E_FORMAT`.
* End of stream ⇒ `BBF_E_NOT_FOUND`; no audio stream ⇒ `BBF_E_UNAVAILABLE`.
* **ASR PCM** (`asr@1` transport): `want = {16000, 1, BBF_SAMPLE_F32}` is exactly the ASR input. The host-side
  `bbf_pcm_source_v1` reference adapter (`harness/bbm_tests.c`, `pcm_read`) pulls ≤ 30 s, copies into the engine-owned
  `dst`, decodes at most one pull ahead, honours the host cancel flag with `BBF_CANCELLED` and signals end with
  `BBF_OK` + `got == 0`. It is the template for the host integration (§6).

### read_video(r, want_pixel_format, out)
* Any `bbf_pixel_format` (`bgra8_premul`, `rgba8_premul`, `rgba8`, `nv12`, `i420`, `p010`); others ⇒
  `BBF_E_UNSUPPORTED`. Video is opaque (alpha 255), so premultiplied equals straight alpha.
* Colour conversion with swscale (`SWS_BILINEAR | SWS_FULL_CHR_H_INT`) using the stream's matrix (BT.709 / BT.601 /
  BT.2020; unspecified ≥ 720 lines ⇒ BT.709) and range; RGB output is full range, YUV output keeps the source range.
* **Zero copy** when the decoded layout already equals the request and no rotation is applied (e.g. `i420` from 8-bit
  4:2:0, `nv12` from hardware decode): the frame is a refcounted `AVFrame` reference.
* `apply_rotation` (set at `open`) rotates every plane clockwise (RGBA, NV12, I420, P010; odd sizes handled);
  `rotation` always reports the stream's clockwise rotation.
* `time = {pts, stream timebase}`, `duration` = packet duration or 0 when unknown.
* Hardware decode (PR #4 policy): D3D11VA, then DXVA2, when the build and device provide it; the decoder's `get_format`
  falls back to software per stream; a hardware path that fails on the first packets is reopened in software. Frames
  are downloaded to system memory. `BBF_MEDIA_HWDEC=off|auto|require` (default `auto`) is an engineering/diagnostic
  switch; each reader logs frames by path, device and fallback reason on close.

### free_mem
`free()` for JSON returned by `probe`.

## 3. Status mapping

| Situation | Status |
|---|---|
| success | `BBF_OK` |
| file missing | `BBF_E_NOT_FOUND` (probe/open) |
| end of stream | `BBF_E_NOT_FOUND` (read_*) |
| reader lacks the stream type | `BBF_E_UNAVAILABLE` |
| corrupt / not media / empty | `BBF_E_FORMAT` |
| codec/container not in this build, unsupported format request | `BBF_E_UNSUPPORTED` (never emulated) |
| UNC/device/URL/protocol path | `BBF_E_FORBIDDEN` |
| bad argument (NULL, abi, den 0, max_frames 0) | `BBF_E_ARG` |
| read I/O error | `BBF_E_IO` |
| `cancel_all()` | `BBF_CANCELLED` (any failure of a call that was cancelled is reported as cancelled) |
| allocation failure | `BBF_E_INTERNAL` |

## 4. Ownership, lifecycle, threading

* **Producer-owned buffers.** Each audio buffer / video frame is a payload independent of the reader (own allocation or
  refcounted AVFrame). `release(self)` uses `self->producer`, so it works on any copy of the struct, from any thread.
  Audio: exactly once (a second release of the same struct is a harmless no-op because `producer` is cleared). Video:
  once per delivery plus once per `retain`.
* **After close.** Outstanding buffers stay valid and readable after `close()` (test M16 hashes the pixels/samples).
* **active_work()** = open readers + live audio buffers + live video frames + table calls in flight. A host that
  unloads only at zero can never unmap the code a release would run; the test host refuses unload while non-zero.
* **resources()**: `open_handles` = readers + buffers, `bytes_reserved` = bytes held by outstanding buffers, no module
  threads (FFmpeg decoder threads exist only inside calls), `rendering = 0`.
* **Instances.** One instance per load (a second `create` ⇒ `BBF_E_STATE`); counters are per DLL load.
* **Threads.** Table functions are "any"; a reader is used by one thread at a time (contract: `thread: owner`);
  different readers run concurrently (test M18: 4 threads). No UI, no network, no process spawn, no downloads.
* **Cancellation.** `cancel_all()` (host main thread) bumps an epoch; every reader/probe started earlier returns
  `BBF_CANCELLED` at the next packet boundary; the FFmpeg interrupt callback aborts blocking reads; partial packets
  from an interrupted read are never decoded. Measured latency in M17 is far below 250 ms. Readers opened afterwards
  work normally.
* **FFmpeg logging.** `av_log_set_level(AV_LOG_FATAL)` at create (process-wide but harmless; no callback is installed,
  so nothing dangles after unload). `BBF_MEDIA_FFLOG=1` keeps FFmpeg's default for debugging.

## 5. Frozen-requirement boundaries (not duplicated here)

| Requirement | Media Engine provides | Belongs to |
|---|---|---|
| BB-MEDIA-001 probing/validation | `probe` + clear status/err text | — (done) |
| BB-MEDIA-002 playback, A/V sync | frame-accurate `seek`, `read_video`/`read_audio` with media timestamps | Host/UI playback clock and presentation (UI, Phase 06 host) |
| BB-MEDIA-003 frame/timebase | rational timing, VFR, rotation | — (done) |
| BB-MEDIA-004 preview = export | decoded frames in any UI pixel format | Subtitle compositor / `render@1` (same graph) |
| BB-MEDIA-005 proxy preview | full-resolution frames; scaling is not in `bbf_media_v1` | `render@1` (proxy generation) or a later `media@1` minor (appended field) |
| BB-MEDIA-006 audio extraction/waveform | PCM at any rate/format, bounded pulls | waveform peaks computed by the host/UI from PCM |
| BB-MEDIA-007/008 volume, noise reduction | — | `render@1` (export filters) / audio processing capability |
| BB-MEDIA-009/010/011 aspect, overlays, trim | — | `render@1`, `subtitle@1` |
| BB-MEDIA-012–016 render jobs, encoders, export profiles, manifest | — | `render@1` (reuses this runtime package: `avfilter` + encoders are already in it) |
| BB-MEDIA-013 hardware decode fallback (decode part) | D3D11VA/DXVA2 with software fallback + diagnostics | encode part: `render@1` |
| ASR audio (TB-017) | 16 kHz mono f32 via `read_audio` | host `bbf_pcm_source_v1` adapter, `asr@1` |

## 6. Product integration obligations (documented, not implemented here)

1. **N-12 and the interop CR** must be accepted before the host enables any engine package.
2. **DLL search for shared runtimes** (A-CORE host, D-PACKAGES): before `LoadLibraryExW(entry,
   LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS)` the host must `AddDllDirectory(<active
   runtime.ffmpeg-min payload>\bin)` for every installed dependency of kind `runtime` (PR #9 `native_search_dirs`
   design), with `SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_DEFAULT_DIRS)` at process start, and remove it after
   unload. The engineering host (`harness/bbm_host.c`) and `g_media_pkg_import` do exactly this.
3. **Package schema 1 and runtime packages** (D-PACKAGES): schema 1 requires `entry` + `module_abi` for every native
   class package, so `runtime.ffmpeg-min` names `bin/avutil-60.dll` as entry. The runtime is never a module; the host
   must not call `bbf_pkg_native_entry`/`LoadLibrary` on a `kind: runtime` package. Proposed schema change (owner/D):
   optional `entry` for `kind: runtime`, plus `native_search_dirs` or an equivalent dependency-based rule.
4. **Package catalogue** (D-PACKAGES, release): add `runtime.ffmpeg-min 8.1.4-bb.2` and `module.media 1.0.0`
   (dependency `=8.1.4-bb.2`), signed by the future production native key; explicit user installation only.
5. **Host jobs** (A-CORE): run `probe` and `read_*` loops on host jobs; route job cancellation to `cancel_all()` (or a
   future per-reader cancel appended to `bbf_media_v1`); unload only at `active_work() == 0`.
6. **ASR wiring** (Phase 06 host): implement `bbf_pcm_source_v1` over `read_audio(16000/1/F32)` as in
   `harness/bbm_tests.c` `pcm_read`; `total_frames = duration_us · 16000 / 10^6` when known, else -1.
7. **Asset metadata** (C-STORAGE): store the probe JSON in `asset.media_info`; the fingerprint is the file SHA-256.
8. **UI**: playback clock, A/V sync, waveform drawing, error presentation (localised UI text from status codes; the
   engine's `err` text is diagnostics only).
9. **Runtime pinning** (A-CORE host): once `runtime.ffmpeg-min` has been loaded, keep its DLLs mapped for the process
   lifetime and unload only engine modules when idle. Every full unload/reload of the FFmpeg DLL set retains
   ≈ 0.2–0.36 MiB on Windows (TEST_EVIDENCE.md §2); with the runtime pinned the module reload cycle is flat.
10. **Physical hardware acceptance**: owner runs `hw_diagnostics.cmd` on NVIDIA/AMD/Intel machines (CI VMs are NOT RUN).

## 7. Known limitations

* Containers: MP4/MOV/M4A, Matroska/WebM, WAV only (frozen minimal build). MP3/Ogg/FLAC/AVI/TS etc. answer
  `BBF_E_UNSUPPORTED`; adding one is a runtime package change (new version), not an engine change.
* Video codecs: H.264, HEVC, VP8, VP9, AV1 (dav1d). MPEG-4 Part 2, ProRes, etc. ⇒ `BBF_E_UNSUPPORTED`.
* Interlaced material is delivered as decoded fields/frames (no deinterlacing in `media@1`).
* Per-reader cancellation is not in `bbf_media_v1`; `cancel_all()` cancels every reader started before it.
