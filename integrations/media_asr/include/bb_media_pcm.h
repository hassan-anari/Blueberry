/* bb_media_pcm.h — reusable host adapter: media@1 read_audio  ->  asr@1 bbf_pcm_source_v1 (PH06-GH01).
 *
 * Host-side code (Core/job host, Subtitle Studio job host later). Not a module, not part of any shared contract: it uses
 * the frozen interop types from contracts/v1/native/bbf_interop_v1.h unchanged and adds no ABI.
 *
 * One adapter = one transcription job over one media@1 reader:
 *
 *     bbf_media_reader *r;  media->open(minst, path, 0, &r, err, sizeof err);
 *     bb_mpcm_config c;     bb_mpcm_config_init(&c);  c.duration_us = probe_duration;  c.cancel = &job->cancel;
 *     bb_mpcm *a;           bb_mpcm_open(media, r, &c, &a, err, sizeof err);    // seeks, primes the first buffer
 *     const bbf_pcm_source_v1 *pcm = bb_mpcm_source(a);                       // start_us / total_frames now known
 *     ... request "audio": {"start_us": pcm->start_us, "total_frames": pcm->total_frames (or null if -1), ...}
 *     asr->transcribe(ainst, request, pcm, &progress (cancel = &job->cancel), &result, err, sizeof err);
 *     bb_mpcm_stats st; bb_mpcm_get_stats(a, &st);  bb_mpcm_close(a);  media->close(r);
 *
 * Guarantees to the ASR engine (asr@1 PCM transport):
 *   - 16 kHz mono f32 only (the adapter requests exactly that from media@1 and refuses any other delivered format);
 *   - one continuous timeline: delivered sample k is media time start_us + k / 16000 s (start_us exact to the
 *     microsecond floor of the first sample); forward timestamp gaps are filled with digital silence generated
 *     lazily in the caller's dst (no allocation, O(1) memory for any gap length); samples that would move time
 *     backwards (overlaps) are dropped, never relabelled;
 *   - bounded: at most one media@1 buffer held (<= min(request, media_pull_frames) <= 480000 frames); nothing else is
 *     buffered and the recording is never materialised;
 *   - end: BBF_OK with *got == 0 once the reader reports end of stream (BBF_E_NOT_FOUND) or the requested range ends;
 *   - errors: any other media@1 status is returned unchanged with *got == 0 (and again on every later call);
 *   - cancellation: once *config.cancel != 0, the next read() releases the held buffer and returns BBF_CANCELLED with
 *     *got == 0 (and the reader's own BBF_CANCELLED after media cancel_all() is propagated the same way);
 *   - every media@1 buffer is released exactly once (by the adapter, on the thread calling read() or close()).
 *
 * Threading: open/close on any thread; read() on one thread at a time (the thread running transcribe()). The media@1
 * reader is used only by that thread while the adapter lives (reader contract "thread: owner").
 * Ownership: the adapter borrows the media table and reader; the caller closes the reader after bb_mpcm_close().
 */
#ifndef BB_MEDIA_PCM_H
#define BB_MEDIA_PCM_H

#include <stdint.h>
#include <stddef.h>
#include "bbf/bbf_interop.h"   /* native contract 1.5.0: frozen interop v1 + minor 1 */

#ifdef __cplusplus
extern "C" {
#endif

#define BB_MPCM_ABI 1
/* default: forward gaps up to 6 h are filled; a larger jump is treated as a broken timeline (BBF_E_FORMAT) */
#define BB_MPCM_DEFAULT_MAX_GAP_US (6LL * 3600 * 1000000)

typedef enum bb_mpcm_event_kind {
    BB_MPCM_EV_GAP = 1,        /* forward jump: `frames` of silence inserted before media sample `at` */
    BB_MPCM_EV_OVERLAP = 2,    /* time moved backwards: `frames` samples dropped, first dropped at media sample `at` */
    BB_MPCM_EV_NONINTEGRAL = 3,/* buffer time is not an integral 16 kHz sample index: floored to `at` (diagnostic) */
    BB_MPCM_EV_GAP_TOO_LONG = 4/* forward jump of `frames` > max_gap: stream stopped with BBF_E_FORMAT */
} bb_mpcm_event_kind;

typedef struct bb_mpcm_event {
    int kind;                  /* bb_mpcm_event_kind */
    int64_t at;                /* media sample index (16 kHz units, media timeline) */
    int64_t frames;
    int64_t delivered;         /* adapter output position (frames already delivered) when the event happened */
} bb_mpcm_event;

typedef struct bb_mpcm_config {
    uint32_t abi, size;        /* BB_MPCM_ABI, sizeof(bb_mpcm_config) (set by bb_mpcm_config_init) */
    int64_t range_start_us;    /* < 0: from the reader's current position (start of media for a fresh reader); else seek */
    int64_t range_end_us;      /* < 0: to end of stream; else exclusive end (media time) */
    int64_t duration_us;       /* < 0: unknown; else the host's probed duration (total_frames hint only) */
    uint32_t media_pull_frames;/* 0: follow each ASR request; else at most this many frames per read_audio (<= 480000) */
    int64_t max_gap_us;        /* < 0: unlimited; forward gaps longer than this stop the stream with BBF_E_FORMAT */
    volatile int *cancel;      /* job cancel flag (the same flag the host passes as progress->cancel); may be NULL */
    void (*diag)(void *user, const bb_mpcm_event *ev);   /* optional, called synchronously on the read() thread */
    void *diag_user;
} bb_mpcm_config;

typedef struct bb_mpcm_stats {
    uint32_t abi, size;
    int64_t start_us;          /* as published in the pcm source */
    int64_t first_sample;      /* media sample index (16 kHz) of delivered sample 0 */
    int64_t total_frames_hint; /* as published (-1 unknown) */
    int64_t delivered;         /* frames handed to the engine (media + silence) */
    int64_t media_frames;      /* of which media samples */
    int64_t silence_frames;    /* of which inserted silence */
    int64_t dropped_frames;    /* overlap samples dropped */
    int64_t range_trimmed;     /* media samples after range_end discarded */
    int64_t gaps, overlaps, nonintegral;
    int64_t max_gap_frames;
    int64_t media_calls;       /* read_audio calls */
    int64_t media_ns;          /* wall time inside read_audio (decode + resample) */
    int64_t reads;             /* pcm read() calls */
    uint32_t max_held_frames;  /* largest media buffer held */
    uint32_t max_media_request;/* largest max_frames passed to read_audio */
    int32_t eos;               /* 1 end of stream, 2 end of range */
    int32_t status;            /* sticky status (0 while healthy) */
    int64_t buffers_live;      /* media buffers currently held by the adapter (0 or 1) */
    int64_t buffers_released;  /* media buffers released by the adapter */
} bb_mpcm_stats;

typedef struct bb_mpcm bb_mpcm;

void bb_mpcm_config_init(bb_mpcm_config *c);

/* Seeks to range_start_us when given, reads the first buffer (so start_us is known) and builds the pcm source.
 * Returns BBF_OK, BBF_E_ARG (bad config/table), BBF_E_UNAVAILABLE (no audio stream), BBF_CANCELLED, or the reader's
 * error. An empty stream/range is BBF_OK with total_frames 0 and an immediately ending source. */
int bb_mpcm_open(const bbf_media_v1 *media, bbf_media_reader *reader, const bb_mpcm_config *config, bb_mpcm **out,
                 char *err, size_t errcap);
const bbf_pcm_source_v1 *bb_mpcm_source(bb_mpcm *a);
void bb_mpcm_get_stats(const bb_mpcm *a, bb_mpcm_stats *out);
/* Releases the held buffer (if any) and frees the adapter. Never closes the reader. NULL is ignored. */
void bb_mpcm_close(bb_mpcm *a);

/* exact helpers (exposed for tests and hosts) */
int64_t bb_mpcm_time_to_sample(bbf_time t, int *exact);   /* floor(t * 16000) */
int64_t bb_mpcm_sample_to_us(int64_t sample);              /* floor(sample * 10^6 / 16000) */
int64_t bb_mpcm_us_to_sample(int64_t us);                  /* floor(us * 16000 / 10^6) */

#ifdef __cplusplus
}
#endif
#endif
