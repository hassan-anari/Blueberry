#ifndef BBM_TESTS_H
#define BBM_TESTS_H
#include "bbm_host.h"
#include <stdio.h>

typedef struct bbm_pcm_stats { int64_t frames; int pulls; uint32_t max_pull; double ms; int64_t first_pts; int discontinuities; int64_t start_us, zeros, dropped; } bbm_pcm_stats;

/* Host-side reference bbf_pcm_source_v1 over media@1 (the asr@1 transport, bbf_interop_v1.h): decodes with
 * read_audio(want = 16000 Hz, 1 ch, F32), copies into the engine-owned dst, at most one pull ahead, cancel-aware. */
typedef struct bbm_pcm_ctx {
    const bbf_media_v1 *media;
    bbf_media_reader *reader;
    volatile int *cancel;
    bbf_audio_buffer cur;
    uint32_t off;
    int have, eof;
    int64_t next_pts;           /* continuity: media time (16 kHz samples) of the next sample the consumer receives */
    int discontinuities;
    int64_t first_pts;
    int64_t zeros;              /* silence still owed for a forward time jump (generated lazily: bounded memory) */
    int64_t zero_total, dropped_total;
    int primed;                 /* first buffer already read by init */
} bbm_pcm_ctx;
/* Host obligations (MEDIA_ENGINE.md section 6.6, PH06-G02 R3):
 *  - start_us = media time of the FIRST buffer delivered by read_audio (not 0: audio may start after the container start)
 *  - the PCM handed to asr@1 is one continuous timeline: sample k of the source is at start_us + k/16000 s. When
 *    bbf_audio_buffer.time jumps forward (gap > 10 s re-based by the engine), the adapter inserts the missing samples as
 *    silence (lazily, never buffered); when it moves backwards (overlapping timestamps), the overlapping samples are
 *    dropped. Each such event counts as a discontinuity.
 *  - total_frames = -1 unless the host knows the duration (duration_us > 0): then the media span after start_us at
 *    16 kHz, a progress hint (the stream ends at BBF_OK + got == 0). */
int bbm_pcm_source_init2(bbm_pcm_ctx *c, bbf_pcm_source_v1 *src, const bbf_media_v1 *media, bbf_media_reader *r, volatile int *cancel,
                         int64_t duration_us);
int bbm_pcm_source_init(bbm_pcm_ctx *c, bbf_pcm_source_v1 *src, const bbf_media_v1 *media, bbf_media_reader *r, volatile int *cancel);
void bbm_pcm_source_done(bbm_pcm_ctx *c);

int bbm_pcm_to_file(bbm_host *h, const char *file, const char *outp, double secs, bbm_pcm_stats *st, char *err, size_t cap);
void bbm_write_frame(FILE *o, const bbf_video_frame *f);
int bbm_pix_from_name(const char *s);
void bbm_default_paths(char *module, size_t mcap, char *runtime, size_t rcap);

int bbm_hwdiag(const char *mod, const char *rt, const char *file, FILE *out);
int bbm_selftest(const char *mod, const char *rt, const char *fixtures, const char *evidence);
int bbm_bench(const char *mod, const char *rt, const char *fixtures, const char *evidence);
int bbm_soak(const char *mod, const char *rt, const char *fixtures, int n, FILE *out);
#endif
