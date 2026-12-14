# Media→ASR PCM adapter — interface (PH06-GH01)

Source: `integrations/media_asr/include/bb_media_pcm.h`, `integrations/media_asr/src/bb_media_pcm.c` (C11, no
dependencies beyond the accepted `contracts/v1/native/bbf_interop_v1.h` and `include/bbf/bbf_module.h`). Host-side
library code: not a module, not a shared contract, no new ABI. Reusable by the Core job host and the future Subtitle
Studio job host as is.

## 1. Purpose

Turn one `media@1` reader (`bbf_media_v1.read_audio`, module.media 1.0.2) into one `asr@1` `bbf_pcm_source_v1` for one
`transcribe()` call, implementing the host-adapter obligations of Media `MEDIA_ENGINE.md` §6.6/§8 and the asr@1 PCM
transport rules of `bbf_interop_v1.h`. No FFmpeg, no decoding, no resampling and no ASR logic in the adapter: media@1
decodes and resamples to 16 kHz mono f32, the adapter only places buffers on one continuous timeline.

## 2. API

```c
void bb_mpcm_config_init(bb_mpcm_config *c);
int  bb_mpcm_open(const bbf_media_v1 *media, bbf_media_reader *reader, const bb_mpcm_config *config, bb_mpcm **out,
                  char *err, size_t errcap);
const bbf_pcm_source_v1 *bb_mpcm_source(bb_mpcm *a);
void bb_mpcm_get_stats(const bb_mpcm *a, bb_mpcm_stats *out);
void bb_mpcm_close(bb_mpcm *a);
int64_t bb_mpcm_time_to_sample(bbf_time t, int *exact);   /* floor(t * 16000), exact rational arithmetic */
int64_t bb_mpcm_sample_to_us(int64_t sample);             /* floor(sample * 10^6 / 16000) */
int64_t bb_mpcm_us_to_sample(int64_t us);                 /* floor(us * 16000 / 10^6) */
```

| Config field | Meaning | Default |
|---|---|---|
| `range_start_us` | ≥ 0: `seek({us, 1/10^6})` before priming (media@1 lands on `floor(t·16000)`); < 0: reader's current position | −1 |
| `range_end_us` | ≥ 0: exclusive end (media time); samples at or after it are discarded and the stream ends | −1 |
| `duration_us` | the host's probed duration; only used for the `total_frames` hint | −1 |
| `media_pull_frames` | 0: each `read_audio` asks for what the engine's pull still needs; else at most this (≤ 480 000) | 0 |
| `max_gap_us` | forward gaps longer than this end the stream with `BBF_E_FORMAT` (broken timeline guard); < 0 unlimited | 6 h |
| `cancel` | the job's cancel flag — the same flag the host passes as `progress->cancel` | NULL |
| `diag`, `diag_user` | optional synchronous discontinuity callback (gap, overlap, non-integral time, gap too long) | NULL |

`bb_mpcm_open` returns `BBF_OK`, `BBF_E_ARG` (bad table/config: no media call is made), `BBF_E_UNAVAILABLE` (no audio
stream), `BBF_CANCELLED`, `BBF_E_INTERNAL` (allocation), or the reader's seek/read status. After `BBF_OK`,
`bb_mpcm_source()->start_us` and `->total_frames` are final and the host copies them into the request
(`input.audio.start_us`, `input.audio.total_frames` — the ASR engine refuses a mismatch, A20).

## 3. Behaviour

**Format.** The adapter asks media@1 for `{16000 Hz, 1 channel, BBF_SAMPLE_F32}` and refuses any delivered buffer
with another format (`BBF_E_FORMAT`).

**start_us.** The media time of the first delivered sample (the first buffer is read in `bb_mpcm_open`, before the
source is handed to ASR), as `floor(sample · 10^6 / 16000)` µs — exact for even sample indices, ≤ 31.25 µs below the
sample for odd ones (the request carries whole microseconds). Never 0 by assumption (audio may start after the
container start or after a range start). An empty stream/range anchors at the range start (or 0) with
`total_frames` 0.

**Continuous timeline.** Delivered sample k is media time `start_us + k/16000` s:

| Buffer time vs. next expected sample | Action | Diagnostic |
|---|---|---|
| equal | copy | — |
| later (forward gap) | emit `gap` frames of 0.0f first, written lazily into the engine's `dst` across as many pulls as needed (O(1) memory for any gap) | `gaps`, `silence_frames`, `max_gap_frames`, event `GAP` |
| later by more than `max_gap_us` | stop: `BBF_E_FORMAT` (after delivering what precedes it) | event `GAP_TOO_LONG` |
| earlier (overlap) | drop the samples whose time is already delivered; never relabel them | `overlaps`, `dropped_frames`, event `OVERLAP` |
| not an integral 16 kHz index | floor, continue | `nonintegral`, event `NONINTEGRAL` |

Since module.media 1.0.2 media@1 itself removes overlaps (N1) and fills gaps ≤ 10 s with exact silence; the adapter
fills the jumps media@1 leaves for gaps > 10 s and keeps the overlap branch as defence in depth (other producers).
Samples are never moved in time to hide a discontinuity: a forward gap becomes silence at its true media time; an
overlap loses the repeated samples.

**Ranges.** The first delivered sample is ≥ `floor(range_start·16000)`; the stream ends exactly at
`floor(range_end·16000)` (end reason `eos = 2`). A trailing gap that reaches past the range end is not padded.

**total_frames** (hint only, Media §6.6): `floor(min(duration_us, range_end_us)·16000/10^6) − first_sample` when
either is known (never negative), 0 for an empty source, else −1. The engine ends on `BBF_OK` + `got == 0`, whatever
the hint said.

**Bounds.** At most one media@1 buffer is held at any time, of at most `min(engine request, media_pull_frames, 480 000)`
frames; the adapter allocates nothing per pull and never buffers the recording.

**read() results.** `BBF_OK` with `*got` frames (≤ request); `BBF_OK` + `got == 0` at end of stream / range (also on
every later call); `BBF_CANCELLED` + `got == 0` once `*cancel != 0` (held buffer released first) or when the reader
returns `BBF_CANCELLED` (after media `cancel_all`); any other media@1 status is returned unchanged with `got == 0`. If an
error occurs after part of a pull was already filled, those samples are returned with `BBF_OK` and the error on the
next call (nothing delivered is lost; cancellation is never deferred). Errors and cancellation are sticky.

**Ownership.** The adapter borrows the media table and reader; each media@1 buffer is released exactly once, by the
adapter (on the read() thread or in `bb_mpcm_close`). `bb_mpcm_close` never closes the reader; the host closes it
afterwards. Outstanding buffers count in media `active_work()` until released.

**Threading.** `bb_mpcm_open`/`close` on any thread; `read()` only on the thread running `transcribe()` (asr@1 rule);
the reader is used only by that thread while the adapter lives (media@1 reader rule "thread: owner").

## 4. Statistics (`bb_mpcm_stats`)

`start_us`, `first_sample`, `total_frames_hint`, `delivered` (= `media_frames + silence_frames`), `dropped_frames`,
`range_trimmed`, `gaps`, `overlaps`, `nonintegral`, `max_gap_frames`, `media_calls`, `media_ns` (time inside
`read_audio` = decode + resample), `reads`, `max_held_frames`, `max_media_request`, `eos` (1 stream, 2 range),
`status` (sticky), `buffers_live`, `buffers_released`. Hosts log them with the job (diagnostics only; never shown as
user text).

## 5. Host sequence (one job)

1. Runtime: once per process, before the first engine that needs it — `SetDefaultDllDirectories`,
   `AddDllDirectory(<runtime.ffmpeg-min payload>\bin)`, map its DLLs and keep them mapped for the process lifetime.
2. Modules: load `module.media` and `module.asr` (`LoadLibraryExW`, `bbf_module_entry`, negotiate, `create`, `query`).
3. Job thread: `media->open` → `bb_mpcm_open(config with the job's cancel flag, range, probed duration)` → request with
   `start_us`/`total_frames` from the source → `asr->transcribe(…, pcm, progress{cancel = same flag})`.
4. `bb_mpcm_close` → `media->close` → free the result with `asr->free_mem`.
5. Cancel a job: set its flag (both the adapter and the ASR engine watch it). `media cancel_all()` cancels every reader
   in the process (use only for process-wide stop; see INTEGRATION_REQUIREMENTS.md §6).
6. Unload engines only when `active_work()` is 0 for both, on the main thread; never unload the runtime.

The engineering host `integrations/media_asr/host/gh_e2e.c` implements exactly this sequence (test host only).
