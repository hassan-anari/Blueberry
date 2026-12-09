/* bb_media_pcm.c — media@1 -> asr@1 bbf_pcm_source_v1 host adapter (PH06-GH01). See include/bb_media_pcm.h. */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "bb_media_pcm.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#include <windows.h>
static int64_t now_ns(void) {
    static LARGE_INTEGER f;
    LARGE_INTEGER c;
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (int64_t)((double)c.QuadPart * 1e9 / (double)f.QuadPart);
}
#else
#include <time.h>
static int64_t now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000000000 + ts.tv_nsec;
}
#endif

#define SR BBF_ASR_PCM_SAMPLE_RATE
#define NO_END INT64_MAX

struct bb_mpcm {
    bbf_pcm_source_v1 src;      /* first: the pcm source handed to the engine */
    const bbf_media_v1 *media;
    bbf_media_reader *reader;
    bb_mpcm_config cfg;
    bbf_audio_format want;
    bbf_audio_buffer held;      /* valid when have_held */
    int have_held;
    uint32_t held_off;          /* frames of `held` already consumed or dropped */
    int64_t held_idx;           /* media sample index of held frame 0 */
    int64_t next_idx;           /* media sample index of the next sample to deliver */
    int64_t pending_silence;    /* silence frames still to emit before `held` */
    int64_t end_idx;            /* exclusive range end (media sample index) or NO_END */
    int64_t max_gap;            /* frames, or -1 unlimited */
    int status;                 /* sticky */
    int eos;                    /* 1 end of stream, 2 end of range */
    bb_mpcm_stats st;
};

static void seterr(char *err, size_t cap, const char *fmt, const char *s, long long v) {
    if (err && cap) snprintf(err, cap, fmt, s ? s : "", v);
}

/* floor(a * b / c) for a >= any, b >= 0, c > 0 without overflow for |a| < 2^62 and b, c < 2^31 * 16000 */
static int64_t muldiv_floor(int64_t a, int64_t b, int64_t c, int *exact) {
    int64_t q = a / c, r = a % c, t, rr;
    if (r < 0) { r += c; q -= 1; }
    /* a = q*c + r, 0 <= r < c  ->  a*b/c = q*b + r*b/c */
    t = r * b;              /* r < c, so r*b < c*b: callers keep c*b < 2^63 */
    rr = t % c;
    if (exact) *exact = rr == 0;
    return q * b + t / c;
}

int64_t bb_mpcm_time_to_sample(bbf_time t, int *exact) {
    int64_t num = t.timebase.num, den = t.timebase.den;
    if (exact) *exact = 1;
    if (den <= 0) { if (exact) *exact = 0; return 0; }
    if (num == 1 && den == SR) return t.pts;
    /* pts * num / den seconds * 16000 = pts * (num * 16000) / den */
    return muldiv_floor(t.pts, num * SR, den, exact);
}
int64_t bb_mpcm_sample_to_us(int64_t sample) { return muldiv_floor(sample, 1000000, SR, NULL); }
int64_t bb_mpcm_us_to_sample(int64_t us) { return muldiv_floor(us, SR, 1000000, NULL); }

void bb_mpcm_config_init(bb_mpcm_config *c) {
    memset(c, 0, sizeof *c);
    c->abi = BB_MPCM_ABI;
    c->size = (uint32_t)sizeof *c;
    c->range_start_us = -1;
    c->range_end_us = -1;
    c->duration_us = -1;
    c->media_pull_frames = 0;
    c->max_gap_us = BB_MPCM_DEFAULT_MAX_GAP_US;
}

static void diag(bb_mpcm *a, int kind, int64_t at, int64_t frames) {
    bb_mpcm_event ev;
    if (!a->cfg.diag) return;
    ev.kind = kind;
    ev.at = at;
    ev.frames = frames;
    ev.delivered = a->st.delivered;
    a->cfg.diag(a->cfg.diag_user, &ev);
}

static void release_held(bb_mpcm *a) {
    if (!a->have_held) return;
    a->have_held = 0;
    if (a->held.release) a->held.release(&a->held);
    a->st.buffers_live = 0;
    a->st.buffers_released++;
}

static int fail(bb_mpcm *a, int status) {
    release_held(a);
    a->pending_silence = 0;
    if (!a->status) a->status = status;
    a->st.status = a->status;
    return a->status;
}

/* Pull the next media buffer into `held` (time-checked). Returns BBF_OK (held or eos set) or an error status. */
static int pull(bb_mpcm *a, uint32_t want_frames) {
    bbf_audio_buffer b;
    int rc, exact = 1;
    int64_t t0, idx;
    uint32_t req = want_frames;
    if (a->cfg.media_pull_frames && req > a->cfg.media_pull_frames) req = a->cfg.media_pull_frames;
    if (req > BBF_ASR_PCM_MAX_PULL_FRAMES) req = BBF_ASR_PCM_MAX_PULL_FRAMES;
    if (req == 0) req = 1;
    memset(&b, 0, sizeof b);
    b.abi = 1;
    b.size = (uint32_t)sizeof b;
    t0 = now_ns();
    rc = a->media->read_audio(a->reader, &a->want, req, &b);
    a->st.media_ns += now_ns() - t0;
    a->st.media_calls++;
    if (req > a->st.max_media_request) a->st.max_media_request = req;
    if (rc == BBF_E_NOT_FOUND) {        /* media@1 end of stream */
        if (b.release) b.release(&b);   /* defensive: an end status carries no buffer */
        a->eos = 1;
        a->st.eos = 1;
        return BBF_OK;
    }
    if (rc != BBF_OK) {
        if (b.release) b.release(&b);
        return rc;
    }
    if (b.format.sample_rate != SR || b.format.channels != 1 || b.format.sample_format != BBF_SAMPLE_F32 ||
        (b.frames && !b.planes[0]) || b.frames > req) {
        if (b.release) b.release(&b);
        return BBF_E_FORMAT;
    }
    if (b.frames == 0) {                 /* empty buffer: nothing to place on the timeline */
        if (b.release) b.release(&b);
        a->st.buffers_released++;
        return BBF_OK;
    }
    idx = bb_mpcm_time_to_sample(b.time, &exact);
    if (!exact) {
        a->st.nonintegral++;
        diag(a, BB_MPCM_EV_NONINTEGRAL, idx, b.frames);
    }
    a->held = b;
    a->have_held = 1;
    a->held_off = 0;
    a->held_idx = idx;
    a->st.buffers_live = 1;
    if (b.frames > a->st.max_held_frames) a->st.max_held_frames = b.frames;
    return BBF_OK;
}

/* Place `held` on the timeline relative to next_idx: overlap drop, gap silence, range end. BBF_OK or error. */
static int place(bb_mpcm *a) {
    int64_t idx = a->held_idx + a->held_off, avail = (int64_t)a->held.frames - a->held_off;
    if (idx < a->next_idx) {             /* time moved backwards: drop the overlapping samples (never relabel) */
        int64_t drop = a->next_idx - idx;
        if (drop > avail) drop = avail;
        a->st.overlaps++;
        a->st.dropped_frames += drop;
        diag(a, BB_MPCM_EV_OVERLAP, idx, drop);
        a->held_off += (uint32_t)drop;
        if (drop == avail) { release_held(a); return BBF_OK; }
        idx += drop;
    }
    if (idx >= a->end_idx) {             /* range end reached */
        a->st.range_trimmed += (int64_t)a->held.frames - a->held_off;
        release_held(a);
        a->eos = 2;
        a->st.eos = 2;
        return BBF_OK;
    }
    if (idx > a->next_idx) {             /* forward gap: emit silence lazily */
        int64_t gap = idx - a->next_idx;
        if (a->max_gap >= 0 && gap > a->max_gap) {
            diag(a, BB_MPCM_EV_GAP_TOO_LONG, a->next_idx, gap);
            return BBF_E_FORMAT;
        }
        a->st.gaps++;
        if (gap > a->st.max_gap_frames) a->st.max_gap_frames = gap;
        diag(a, BB_MPCM_EV_GAP, a->next_idx, gap);
        a->pending_silence = gap;
    }
    return BBF_OK;
}

static int is_cancelled(const bb_mpcm *a) { return a->cfg.cancel && *a->cfg.cancel; }

static int pcm_read(void *ctx, float *dst, uint32_t max_frames, uint32_t *got) {
    bb_mpcm *a = (bb_mpcm *)ctx;
    uint32_t n = 0;
    int rc;
    if (got) *got = 0;
    if (!a || !got || (!dst && max_frames)) return BBF_E_ARG;
    a->st.reads++;
    if (a->status) return a->status;
    if (is_cancelled(a)) return fail(a, BBF_CANCELLED);
    if (max_frames > BBF_ASR_PCM_MAX_PULL_FRAMES) max_frames = BBF_ASR_PCM_MAX_PULL_FRAMES;
    while (n < max_frames) {
        if (a->pending_silence > 0) {
            int64_t z = a->pending_silence, room = (int64_t)(max_frames - n);
            if (z > room) z = room;
            memset(dst + n, 0, (size_t)z * sizeof(float));
            n += (uint32_t)z;
            a->pending_silence -= z;
            a->next_idx += z;
            a->st.silence_frames += z;
            a->st.delivered += z;
            continue;
        }
        if (!a->have_held) {
            if (a->eos) break;
            if (is_cancelled(a)) return fail(a, BBF_CANCELLED);
            rc = pull(a, max_frames - n);
            if (rc == BBF_OK && a->have_held) rc = place(a);
            if (rc != BBF_OK) {
                /* a source error after some samples of this pull: hand those samples over first, report the error on
                 * the next call (nothing delivered is lost). Cancellation is reported at once with got 0. */
                if (n > 0 && rc != BBF_CANCELLED) {
                    fail(a, rc);
                    break;
                }
                return fail(a, rc);
            }
            continue;                        /* silence first, if a gap was found */
        }
        {
            int64_t avail = (int64_t)a->held.frames - a->held_off, c = (int64_t)(max_frames - n);
            if (c > avail) c = avail;
            if (a->end_idx != NO_END && a->next_idx + c > a->end_idx) c = a->end_idx - a->next_idx;
            if (c > 0) {
                memcpy(dst + n, (const float *)a->held.planes[0] + a->held_off, (size_t)c * sizeof(float));
                n += (uint32_t)c;
                a->held_off += (uint32_t)c;
                a->next_idx += c;
                a->st.media_frames += c;
                a->st.delivered += c;
            }
            if (a->end_idx != NO_END && a->next_idx >= a->end_idx) {
                a->st.range_trimmed += (int64_t)a->held.frames - a->held_off;
                release_held(a);
                a->eos = 2;
                a->st.eos = 2;
                break;
            }
            if (a->held_off >= a->held.frames) release_held(a);
        }
    }
    *got = n;
    return BBF_OK;
}

int bb_mpcm_open(const bbf_media_v1 *media, bbf_media_reader *reader, const bb_mpcm_config *config, bb_mpcm **out,
                 char *err, size_t errcap) {
    bb_mpcm *a;
    int rc;
    int64_t end_hint_us;
    if (out) *out = NULL;
    if (!media || !reader || !out || !config || config->abi != BB_MPCM_ABI || config->size < sizeof(bb_mpcm_config)) {
        seterr(err, errcap, "%sinvalid adapter arguments%lld", "", 0);
        return BBF_E_ARG;
    }
    if (media->abi != BBF_INTEROP_ABI || media->size < BBF_MEDIA_V1_MIN_SIZE || !media->read_audio || !media->seek) {
        seterr(err, errcap, "%smedia@1 table rejected (size %lld)", "", (long long)media->size);
        return BBF_E_ARG;
    }
    if (config->media_pull_frames > BBF_ASR_PCM_MAX_PULL_FRAMES ||
        (config->range_end_us >= 0 && config->range_start_us >= 0 && config->range_end_us < config->range_start_us)) {
        seterr(err, errcap, "%sinvalid range or pull size%lld", "", 0);
        return BBF_E_ARG;
    }
    a = (bb_mpcm *)calloc(1, sizeof *a);
    if (!a) return BBF_E_INTERNAL;
    a->media = media;
    a->reader = reader;
    a->cfg = *config;
    a->cfg.size = (uint32_t)sizeof a->cfg;
    a->want.abi = 1;
    a->want.size = (uint32_t)sizeof a->want;
    a->want.sample_rate = SR;
    a->want.channels = BBF_ASR_PCM_CHANNELS;
    a->want.sample_format = BBF_SAMPLE_F32;
    a->end_idx = config->range_end_us >= 0 ? bb_mpcm_us_to_sample(config->range_end_us) : NO_END;
    a->max_gap = config->max_gap_us >= 0 ? bb_mpcm_us_to_sample(config->max_gap_us) : -1;
    a->st.abi = BB_MPCM_ABI;
    a->st.size = (uint32_t)sizeof a->st;
    if (is_cancelled(a)) { free(a); return BBF_CANCELLED; }
    if (config->range_start_us >= 0) {
        bbf_time t;
        t.pts = config->range_start_us;
        t.timebase.num = 1;
        t.timebase.den = 1000000;
        rc = media->seek(reader, t);
        if (rc != BBF_OK) {
            seterr(err, errcap, "%smedia@1 seek failed: status %lld", "", rc);
            free(a);
            return rc;
        }
    }
    /* prime: start_us is the media time of the first delivered buffer (Media MEDIA_ENGINE.md §6.6) */
    for (;;) {
        rc = pull(a, config->media_pull_frames ? config->media_pull_frames : BBF_ASR_PCM_MAX_PULL_FRAMES);
        if (rc != BBF_OK) {
            seterr(err, errcap, "%smedia@1 read_audio failed: status %lld", "", rc);
            release_held(a);
            free(a);
            return rc;
        }
        if (a->have_held || a->eos) break;
    }
    if (a->have_held) {
        int64_t first = a->held_idx;
        int64_t lo = config->range_start_us >= 0 ? bb_mpcm_us_to_sample(config->range_start_us) : INT64_MIN;
        if (first < lo) {               /* defensive: a producer that delivered before the requested start */
            int64_t skip = lo - first;
            if (skip >= (int64_t)a->held.frames) skip = a->held.frames;   /* cannot happen with media@1 seek */
            a->held_off = (uint32_t)skip;
            a->st.range_trimmed += skip;
            first += skip;
        }
        a->next_idx = first;
        if (first >= a->end_idx) {
            a->st.range_trimmed += (int64_t)a->held.frames - a->held_off;
            release_held(a);
            a->eos = 2;
            a->st.eos = 2;
        }
    } else {
        /* empty stream: no audio sample exists; anchor at the requested start (or 0) */
        a->next_idx = config->range_start_us >= 0 ? bb_mpcm_us_to_sample(config->range_start_us) : 0;
    }
    a->st.first_sample = a->next_idx;
    a->src.abi = BBF_INTEROP_ABI;
    a->src.size = (uint32_t)sizeof a->src;
    a->src.start_us = bb_mpcm_sample_to_us(a->next_idx);
    a->src.read = pcm_read;
    a->src.ctx = a;
    /* total_frames: progress hint from the known end (range end and/or probed duration), else -1 */
    end_hint_us = -1;
    if (config->duration_us >= 0) end_hint_us = config->duration_us;
    if (config->range_end_us >= 0 && (end_hint_us < 0 || config->range_end_us < end_hint_us)) end_hint_us = config->range_end_us;
    if (a->eos && !a->have_held) a->src.total_frames = 0;
    else if (end_hint_us >= 0) {
        int64_t f = bb_mpcm_us_to_sample(end_hint_us) - a->next_idx;
        a->src.total_frames = f > 0 ? f : 0;
    } else a->src.total_frames = -1;
    a->st.start_us = a->src.start_us;
    a->st.total_frames_hint = a->src.total_frames;
    *out = a;
    return BBF_OK;
}

const bbf_pcm_source_v1 *bb_mpcm_source(bb_mpcm *a) { return a ? &a->src : NULL; }

void bb_mpcm_get_stats(const bb_mpcm *a, bb_mpcm_stats *out) {
    if (!out) return;
    if (!a) { memset(out, 0, sizeof *out); return; }
    *out = a->st;
}

void bb_mpcm_close(bb_mpcm *a) {
    if (!a) return;
    release_held(a);
    free(a);
}
