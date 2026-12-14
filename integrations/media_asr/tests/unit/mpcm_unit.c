/* mpcm_unit.c — adapter unit tests against a scripted fake media@1 producer (portable: Linux + Windows).
 * Every delivered sample is checked against an independent per-sample oracle of the expected continuous timeline. */
#include "bb_media_pcm.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>

#define MAXSEG 64
typedef struct { int64_t start; int64_t frames; } seg;   /* media sample index (16 kHz) of the first sample, count */

typedef struct fake {
    seg s[MAXSEG];
    int n, cur;
    int64_t off;
    int calls, fail_at, fail_status, first_status;
    uint32_t chunk;               /* max frames the producer returns per call (0 = as requested) */
    int tb_den;                   /* time base denominator for delivered times (16000 default; 44100: non-integral) */
    int bad_format_at;
    int cancelled;                /* simulated cancel_all */
    int live, delivered_bufs, released_bufs, double_release;
    uint32_t max_req;
} fake;

static fake *g_fake;

static float val(int64_t idx) { return (float)((idx % 30011) + 1) / 32768.0f; }

typedef struct { fake *f; float *data; int released; } prod;
static void rel(bbf_audio_buffer *b) {
    prod *p = (prod *)b->producer;
    if (!p) return;
    if (p->released) { p->f->double_release++; return; }
    p->released = 1;
    p->f->live--;
    p->f->released_bufs++;
    b->producer = NULL;
    free(p->data);
    free(p);
}

static int f_read(bbf_media_reader *r, const bbf_audio_format *w, uint32_t max_frames, bbf_audio_buffer *out) {
    fake *f = (fake *)r;
    seg *g;
    uint32_t k, n;
    prod *p;
    f->calls++;
    if (max_frames > f->max_req) f->max_req = max_frames;
    if (!w || w->sample_rate != 16000 || w->channels != 1 || w->sample_format != BBF_SAMPLE_F32 || max_frames == 0) return BBF_E_ARG;
    if (f->calls == 1 && f->first_status) return f->first_status;
    if (f->cancelled) return BBF_CANCELLED;
    if (f->fail_at && f->calls == f->fail_at) return f->fail_status;
    while (f->cur < f->n && f->off >= f->s[f->cur].frames) { f->cur++; f->off = 0; }
    if (f->cur >= f->n) return BBF_E_NOT_FOUND;
    g = &f->s[f->cur];
    n = max_frames;
    if (f->chunk && n > f->chunk) n = f->chunk;
    if ((int64_t)n > g->frames - f->off) n = (uint32_t)(g->frames - f->off);
    p = (prod *)calloc(1, sizeof *p);
    p->f = f;
    p->data = (float *)malloc(n * sizeof(float));
    for (k = 0; k < n; k++) p->data[k] = val(g->start + f->off + k);
    memset(out, 0, sizeof *out);
    out->abi = 1;
    out->size = sizeof *out;
    out->format = *w;
    if (f->bad_format_at && f->calls == f->bad_format_at) out->format.sample_rate = 48000;
    out->frames = n;
    out->planes[0] = p->data;
    if (f->tb_den && f->tb_den != 16000) {
        /* time in another base: pts = round(idx * den / 16000) is generally not an integral 16 kHz index */
        out->time.pts = ((g->start + f->off) * f->tb_den + 8000) / 16000;
        out->time.timebase.num = 1;
        out->time.timebase.den = f->tb_den;
    } else {
        out->time.pts = g->start + f->off;
        out->time.timebase.num = 1;
        out->time.timebase.den = 16000;
    }
    out->release = rel;
    out->producer = p;
    f->off += n;
    f->live++;
    f->delivered_bufs++;
    return BBF_OK;
}
static int f_seek(bbf_media_reader *r, bbf_time t) {
    fake *f = (fake *)r;
    int exact;
    int64_t idx = bb_mpcm_time_to_sample(t, &exact);
    int i;
    for (i = 0; i < f->n; i++) {
        if (idx < f->s[i].start + f->s[i].frames) {
            f->cur = i;
            f->off = idx > f->s[i].start ? idx - f->s[i].start : 0;
            return BBF_OK;
        }
    }
    f->cur = f->n;
    f->off = 0;
    return BBF_OK;
}
static bbf_media_v1 g_tab;
static void tab_init(void) {
    memset(&g_tab, 0, sizeof g_tab);
    g_tab.abi = BBF_INTEROP_ABI;
    g_tab.size = sizeof g_tab;
    g_tab.read_audio = f_read;
    g_tab.seek = f_seek;
}

/* oracle: expected continuous output for the script, from the media sample `from` (seek) to `end` (exclusive) */
typedef struct { float *v; int64_t n; int64_t first; int64_t silence, dropped, gaps, overlaps; } oracle;
static void oracle_build(const fake *f, int64_t from, int64_t end, oracle *o) {
    int i;
    int64_t next = INT64_MIN, cap = 1 << 16;
    memset(o, 0, sizeof *o);
    o->v = (float *)malloc((size_t)cap * sizeof(float));
    for (i = 0; i < f->n; i++) {
        int64_t k, ov = 0;
        int counted_gap = 0;
        for (k = 0; k < f->s[i].frames; k++) {
            int64_t idx = f->s[i].start + k;
            if (idx < from) continue;
            if (idx >= end) break;
            if (next == INT64_MIN) { next = idx; o->first = idx; }
            if (idx < next) { ov++; continue; }
            if (idx > next) {
                if (!counted_gap) o->gaps++;
                counted_gap = 1;
                while (next < idx) {
                    if (o->n == cap) { cap *= 2; o->v = (float *)realloc(o->v, (size_t)cap * sizeof(float)); }
                    o->v[o->n++] = 0.0f;
                    o->silence++;
                    next++;
                }
            }
            if (o->n == cap) { cap *= 2; o->v = (float *)realloc(o->v, (size_t)cap * sizeof(float)); }
            o->v[o->n++] = val(idx);
            next++;
        }
        if (ov) { o->overlaps++; o->dropped += ov; }
    }
    if (next == INT64_MIN) o->first = from > 0 ? from : 0;
}

static int g_pass, g_fail;
static void record(const char *id, int ok, const char *fmt, ...) {
    va_list ap;
    printf("%s %s  ", ok ? "PASS" : "FAIL", id);
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    printf("\n");
    if (ok) g_pass++; else g_fail++;
}

typedef struct { int rc_open, rc_end; int64_t got_total; int64_t mismatches; int64_t first_mismatch; bb_mpcm_stats st;
                 int64_t start_us, total; int max_read_got_ok; int reads_after_end_ok; } runres;

static void run(fake *f, const bb_mpcm_config *c, uint32_t asr_pull, const oracle *o, runres *r, volatile int *cancel_at_flag,
                int64_t cancel_after) {
    bb_mpcm *a = NULL;
    char err[200];
    float *buf = (float *)malloc((size_t)asr_pull * sizeof(float));
    memset(r, 0, sizeof *r);
    r->first_mismatch = -1;
    r->max_read_got_ok = 1;
    r->rc_open = bb_mpcm_open(&g_tab, (bbf_media_reader *)f, c, &a, err, sizeof err);
    if (r->rc_open != BBF_OK) { free(buf); return; }
    r->start_us = bb_mpcm_source(a)->start_us;
    r->total = bb_mpcm_source(a)->total_frames;
    for (;;) {
        uint32_t got = 12345, k;
        const bbf_pcm_source_v1 *s = bb_mpcm_source(a);
        int rc = s->read(s->ctx, buf, asr_pull, &got);
        if (rc != BBF_OK) {
            r->rc_end = rc;
            if (got != 0) r->max_read_got_ok = 0;
            break;
        }
        if (got > asr_pull) r->max_read_got_ok = 0;
        if (got == 0) {
            uint32_t g2 = 1;
            r->reads_after_end_ok = s->read(s->ctx, buf, asr_pull, &g2) == BBF_OK && g2 == 0;
            break;
        }
        for (k = 0; k < got; k++) {
            int64_t p = r->got_total + k;
            if (!o || p >= o->n || buf[k] != o->v[p]) {
                if (r->first_mismatch < 0) r->first_mismatch = p;
                r->mismatches++;
            }
        }
        r->got_total += got;
        if (cancel_at_flag && r->got_total >= cancel_after) *cancel_at_flag = 1;
    }
    bb_mpcm_get_stats(a, &r->st);
    bb_mpcm_close(a);
    free(buf);
}

static fake *mk(void) {
    fake *f = (fake *)calloc(1, sizeof *f);
    f->tb_den = 16000;
    g_fake = f;
    return f;
}
static void addseg(fake *f, int64_t start, int64_t frames) { f->s[f->n].start = start; f->s[f->n].frames = frames; f->n++; }

static int ok_identity(const runres *r, const oracle *o) {
    return r->rc_open == 0 && r->rc_end == 0 && r->mismatches == 0 && r->got_total == o->n && r->max_read_got_ok &&
           r->reads_after_end_ok;
}
static int ok_release(const fake *f) { return f->live == 0 && f->double_release == 0 && f->released_bufs == f->delivered_bufs; }

int main(void) {
    static const uint32_t asr_pulls[] = { 1, 7, 160, 4800, 480000 };
    static const uint32_t media_pulls[] = { 0, 1, 333, 4800, 480000 };
    bb_mpcm_config c;
    oracle o;
    runres r;
    fake *f;
    size_t i, j;
    tab_init();

    /* U01 contiguous stream, every ASR pull x media pull combination */
    {
        int bad = 0, combos = 0;
        for (i = 0; i < 5; i++) for (j = 0; j < 5; j++) {
            if (asr_pulls[i] == 1 && media_pulls[j] > 333) continue;   /* 1-frame pulls only for small media pulls */
            f = mk();
            addseg(f, 0, 50000);
            addseg(f, 50000, 30000);
            oracle_build(f, INT64_MIN, INT64_MAX, &o);
            bb_mpcm_config_init(&c);
            c.media_pull_frames = media_pulls[j];
            run(f, &c, asr_pulls[i], &o, &r, NULL, 0);
            combos++;
            if (!ok_identity(&r, &o) || !ok_release(f) || r.start_us != 0 || r.st.gaps || r.st.overlaps ||
                (media_pulls[j] && f->max_req > media_pulls[j]) || f->max_req > 480000 || r.st.max_held_frames > asr_pulls[i] + 0u * 0 + 480000)
                bad++;
            free(o.v); free(f);
        }
        record("U01", !bad, "contiguous 80000 frames: identity for %d ASR-pull x media-pull combinations (bad %d)", combos, bad);
    }
    /* U02 nonzero first sample (audio starts after the container start, Media QA av_offset 0.478 s) */
    f = mk(); addseg(f, 7648, 40000);
    oracle_build(f, INT64_MIN, INT64_MAX, &o);
    bb_mpcm_config_init(&c); c.duration_us = 3000000;
    run(f, &c, 4800, &o, &r, NULL, 0);
    record("U02", ok_identity(&r, &o) && r.start_us == 478000 && r.st.first_sample == 7648 && r.total == 48000 - 7648 && ok_release(f),
           "start_us %lld (expect 478000), total_frames hint %lld (expect %d)", (long long)r.start_us, (long long)r.total, 48000 - 7648);
    free(o.v); free(f);
    /* U03 small forward gap: exact silence */
    f = mk(); addseg(f, 0, 16000); addseg(f, 17000, 16000);
    oracle_build(f, INT64_MIN, INT64_MAX, &o);
    bb_mpcm_config_init(&c);
    run(f, &c, 997, &o, &r, NULL, 0);
    record("U03", ok_identity(&r, &o) && r.st.silence_frames == 1000 && r.st.gaps == 1 && ok_release(f),
           "gap 1000 frames -> silence %lld, gaps %lld", (long long)r.st.silence_frames, (long long)r.st.gaps);
    free(o.v); free(f);
    /* U04 long discontinuity (> 10 s, re-based by media@1): 60 s silence generated lazily, one buffer held at most */
    f = mk(); addseg(f, 0, 32000); addseg(f, 32000 + 960000, 32000);
    oracle_build(f, INT64_MIN, INT64_MAX, &o);
    bb_mpcm_config_init(&c); c.media_pull_frames = 4800;
    run(f, &c, 480000, &o, &r, NULL, 0);
    record("U04", ok_identity(&r, &o) && r.st.silence_frames == 960000 && r.st.max_gap_frames == 960000 && r.st.max_held_frames <= 4800 &&
           ok_release(f), "60 s gap: silence %lld frames, max held media buffer %u frames, delivered %lld",
           (long long)r.st.silence_frames, r.st.max_held_frames, (long long)r.got_total);
    free(o.v); free(f);
    /* U05 partial overlap: 80 samples repeated with true timestamps */
    f = mk(); addseg(f, 0, 16000); addseg(f, 15920, 16000);
    oracle_build(f, INT64_MIN, INT64_MAX, &o);
    bb_mpcm_config_init(&c);
    run(f, &c, 333, &o, &r, NULL, 0);
    record("U05", ok_identity(&r, &o) && r.st.dropped_frames == 80 && r.st.overlaps == 1 && r.got_total == 31920 && ok_release(f),
           "partial overlap: dropped %lld (expect 80), delivered %lld", (long long)r.st.dropped_frames, (long long)r.got_total);
    free(o.v); free(f);
    /* U06 a segment entirely inside the produced span is dropped; several overlaps */
    f = mk(); addseg(f, 0, 48000); addseg(f, 16000, 8000); addseg(f, 44000, 20000); addseg(f, 63990, 100);
    oracle_build(f, INT64_MIN, INT64_MAX, &o);
    bb_mpcm_config_init(&c); c.media_pull_frames = 1000;
    run(f, &c, 4800, &o, &r, NULL, 0);
    record("U06", ok_identity(&r, &o) && r.st.dropped_frames == o.dropped && r.st.overlaps >= 3 && ok_release(f),
           "contained + partial overlaps: dropped %lld (oracle %lld), overlap events %lld", (long long)r.st.dropped_frames,
           (long long)o.dropped, (long long)r.st.overlaps);
    free(o.v); free(f);
    /* U07 requested subrange [1.0 s, 2.5 s) */
    f = mk(); addseg(f, 0, 80000);
    oracle_build(f, 16000, 40000, &o);
    bb_mpcm_config_init(&c); c.range_start_us = 1000000; c.range_end_us = 2500000; c.duration_us = 5000000;
    run(f, &c, 4800, &o, &r, NULL, 0);
    record("U07", ok_identity(&r, &o) && r.start_us == 1000000 && r.got_total == 24000 && r.total == 24000 && r.st.eos == 2 && ok_release(f),
           "range: start_us %lld, delivered %lld (expect 24000), hint %lld, eos %d", (long long)r.start_us, (long long)r.got_total,
           (long long)r.total, r.st.eos);
    free(o.v); free(f);
    /* U08 range ending inside a gap; range after the end of media */
    {
        int ok1, ok2;
        f = mk(); addseg(f, 0, 16000); addseg(f, 48000, 16000);
        oracle_build(f, 0, 32000, &o);
        bb_mpcm_config_init(&c); c.range_start_us = 0; c.range_end_us = 2000000;
        run(f, &c, 4800, &o, &r, NULL, 0);
        ok1 = r.rc_end == 0 && r.got_total == 16000 && r.mismatches == 0 && ok_release(f);
        free(o.v); free(f);
        f = mk(); addseg(f, 0, 16000);
        bb_mpcm_config_init(&c); c.range_start_us = 5000000; c.range_end_us = 6000000;
        run(f, &c, 4800, NULL, &r, NULL, 0);
        ok2 = r.rc_open == 0 && r.got_total == 0 && r.total == 0 && r.start_us == 5000000 && ok_release(f);
        free(f);
        record("U08", ok1 && ok2, "range ending inside a gap stops at the last media sample (no trailing silence); range after media end: empty, hint 0");
    }
    /* U09 immediate end of stream */
    f = mk();
    bb_mpcm_config_init(&c); c.duration_us = 1000000;
    run(f, &c, 4800, NULL, &r, NULL, 0);
    record("U09", r.rc_open == 0 && r.got_total == 0 && r.total == 0 && r.reads_after_end_ok && ok_release(f),
           "empty stream: open OK, total_frames 0, end on first read");
    free(f);
    /* U10 no audio stream */
    f = mk(); addseg(f, 0, 100); f->first_status = BBF_E_UNAVAILABLE;
    bb_mpcm_config_init(&c);
    run(f, &c, 4800, NULL, &r, NULL, 0);
    record("U10", r.rc_open == BBF_E_UNAVAILABLE && ok_release(f), "no audio stream -> open returns BBF_E_UNAVAILABLE (rc %d)", r.rc_open);
    free(f);
    /* U11 source error mid-stream: propagated unchanged, got 0, sticky, held buffer released */
    f = mk(); addseg(f, 0, 100000); f->fail_at = 4; f->fail_status = BBF_E_IO;
    oracle_build(f, INT64_MIN, INT64_MAX, &o);
    bb_mpcm_config_init(&c); c.media_pull_frames = 4800;
    run(f, &c, 3000, &o, &r, NULL, 0);
    record("U11", r.rc_end == BBF_E_IO && r.max_read_got_ok && r.mismatches == 0 && r.st.status == BBF_E_IO && ok_release(f),
           "BBF_E_IO at media call 4 -> read returns %d with got 0 after %lld frames; buffers live %d", r.rc_end,
           (long long)r.got_total, f->live);
    free(o.v); free(f);
    /* U12 job cancel flag: next read releases the held buffer and returns BBF_CANCELLED with got 0 */
    {
        volatile int cancel = 0;
        f = mk(); addseg(f, 0, 200000);
        oracle_build(f, INT64_MIN, INT64_MAX, &o);
        bb_mpcm_config_init(&c); c.cancel = (volatile int *)&cancel; c.media_pull_frames = 48000;
        run(f, &c, 4800, &o, &r, (volatile int *)&cancel, 9600);
        record("U12", r.rc_end == BBF_CANCELLED && r.max_read_got_ok && r.mismatches == 0 && r.got_total == 9600 && ok_release(f),
               "cancel after 9600 frames -> BBF_CANCELLED, got 0, held 48000-frame buffer released (live %d)", f->live);
        free(o.v); free(f);
    }
    /* U13 the reader's own BBF_CANCELLED (media cancel_all) is propagated */
    f = mk(); addseg(f, 0, 100000); f->fail_at = 3; f->fail_status = BBF_CANCELLED;
    oracle_build(f, INT64_MIN, INT64_MAX, &o);
    bb_mpcm_config_init(&c); c.media_pull_frames = 4800;
    run(f, &c, 4800, &o, &r, NULL, 0);
    record("U13", r.rc_end == BBF_CANCELLED && r.max_read_got_ok && ok_release(f), "reader BBF_CANCELLED -> read returns %d, got 0", r.rc_end);
    free(o.v); free(f);
    /* U14 delivered format other than 16 kHz mono f32 is refused */
    f = mk(); addseg(f, 0, 100000); f->bad_format_at = 2;
    bb_mpcm_config_init(&c); c.media_pull_frames = 4800;
    run(f, &c, 4800, NULL, &r, NULL, 0);
    record("U14", r.rc_end == BBF_E_FORMAT && ok_release(f), "48 kHz buffer -> BBF_E_FORMAT (rc %d), released", r.rc_end);
    free(f);
    /* U15 non-integral buffer time (44.1 kHz time base): floored, diagnosed, still continuous */
    f = mk(); addseg(f, 0, 30000); f->tb_den = 44100;
    bb_mpcm_config_init(&c); c.media_pull_frames = 777;
    run(f, &c, 4800, NULL, &r, NULL, 0);
    record("U15", r.rc_end == 0 && r.st.nonintegral > 0 && ok_release(f) && r.got_total + r.st.dropped_frames - r.st.silence_frames == 30000,
           "non-integral times: %lld diagnostics, silence %lld, dropped %lld (sub-sample rounding only)", (long long)r.st.nonintegral,
           (long long)r.st.silence_frames, (long long)r.st.dropped_frames);
    free(f);
    /* U16 gap longer than max_gap_us -> BBF_E_FORMAT */
    f = mk(); addseg(f, 0, 16000); addseg(f, 16000 + 320000, 16000);
    bb_mpcm_config_init(&c); c.max_gap_us = 10000000;
    run(f, &c, 4800, NULL, &r, NULL, 0);
    record("U16", r.rc_end == BBF_E_FORMAT && r.got_total == 16000 && ok_release(f), "20 s gap with max_gap 10 s -> BBF_E_FORMAT after %lld frames",
           (long long)r.got_total);
    free(f);
    /* U17 total_frames hint */
    {
        int64_t h1, h2, h3;
        f = mk(); addseg(f, 8000, 16000); bb_mpcm_config_init(&c); run(f, &c, 4800, NULL, &r, NULL, 0); h1 = r.total; free(f);
        f = mk(); addseg(f, 8000, 16000); bb_mpcm_config_init(&c); c.duration_us = 1000000; run(f, &c, 4800, NULL, &r, NULL, 0); h2 = r.total; free(f);
        f = mk(); addseg(f, 8000, 160000); bb_mpcm_config_init(&c); c.duration_us = 9000000; c.range_end_us = 2000000;
        run(f, &c, 4800, NULL, &r, NULL, 0); h3 = r.total; free(f);
        record("U17", h1 == -1 && h2 == 8000 && h3 == 24000, "hint unknown %lld (-1), duration 1 s from 0.5 s %lld (8000), range end 2 s %lld (24000)",
               (long long)h1, (long long)h2, (long long)h3);
    }
    /* U18 close with a held buffer releases it; a NULL close is ignored */
    {
        bb_mpcm *a = NULL;
        char err[100];
        f = mk(); addseg(f, 0, 100000);
        bb_mpcm_config_init(&c);
        bb_mpcm_open(&g_tab, (bbf_media_reader *)f, &c, &a, err, sizeof err);
        bb_mpcm_close(a);
        bb_mpcm_close(NULL);
        record("U18", ok_release(f) && f->delivered_bufs == 1, "close after prime releases the held buffer (live %d, released %d)",
               f->live, f->released_bufs);
        free(f);
    }
    /* U19 exact time helpers */
    {
        int e1, e2, e3, e4;
        bbf_time t1 = { 48000, { 1, 48000 } }, t2 = { 1, { 1, 44100 } }, t3 = { 478000, { 1, 1000000 } }, t4 = { -3, { 1, 16000 } };
        int64_t a1 = bb_mpcm_time_to_sample(t1, &e1), a2 = bb_mpcm_time_to_sample(t2, &e2), a3 = bb_mpcm_time_to_sample(t3, &e3),
                a4 = bb_mpcm_time_to_sample(t4, &e4);
        record("U19", a1 == 16000 && e1 && a2 == 0 && !e2 && a3 == 7648 && e3 && a4 == -3 && e4 && bb_mpcm_sample_to_us(7649) == 478062 &&
               bb_mpcm_us_to_sample(-1) == -1 && bb_mpcm_sample_to_us(16000LL * 3600 * 10) == 36000000000LL,
               "floor(t*16000) on rational times; sample<->us floor");
    }
    /* U20 invalid configuration */
    {
        bb_mpcm *a = (bb_mpcm *)1;
        char err[100];
        int r1, r2, r3;
        f = mk(); addseg(f, 0, 100);
        bb_mpcm_config_init(&c); c.media_pull_frames = 480001;
        r1 = bb_mpcm_open(&g_tab, (bbf_media_reader *)f, &c, &a, err, sizeof err);
        bb_mpcm_config_init(&c); c.range_start_us = 2; c.range_end_us = 1;
        r2 = bb_mpcm_open(&g_tab, (bbf_media_reader *)f, &c, &a, err, sizeof err);
        bb_mpcm_config_init(&c); c.size = 8;
        r3 = bb_mpcm_open(&g_tab, (bbf_media_reader *)f, &c, &a, err, sizeof err);
        record("U20", r1 == BBF_E_ARG && r2 == BBF_E_ARG && r3 == BBF_E_ARG && a == NULL && f->calls == 0,
               "pull > 480000, end < start, short config -> BBF_E_ARG, no media call");
        free(f);
    }
    /* U21 randomised timelines (gaps, contained and partial overlaps, odd chunking) against the oracle */
    {
        unsigned seed = 12345;
        int t, bad = 0;
        for (t = 0; t < 300; t++) {
            int k, nseg;
            int64_t pos = 0;
            uint32_t ap;
#define RND() (seed = seed * 1103515245u + 12345u, (seed >> 8) & 0xFFFFF)
            f = mk();
            nseg = 1 + (int)(RND() % 12);
            pos = (int64_t)(RND() % 20000);
            for (k = 0; k < nseg; k++) {
                int64_t len = 1 + (int64_t)(RND() % 30000), mode = RND() % 4;
                addseg(f, pos, len);
                if (mode == 0) pos += len;                                   /* contiguous */
                else if (mode == 1) pos += len + 1 + (int64_t)(RND() % 20000); /* gap */
                else if (mode == 2) pos += len - (int64_t)(RND() % (len + 1)); /* partial overlap */
                else pos = pos > 5000 ? pos - (int64_t)(RND() % 5000) : 0;    /* jump back */
            }
            f->chunk = (uint32_t)(RND() % 3 ? 0 : 1 + RND() % 5000);
            oracle_build(f, INT64_MIN, INT64_MAX, &o);
            bb_mpcm_config_init(&c);
            c.media_pull_frames = (uint32_t)(RND() % 2 ? 0 : 1 + RND() % 9000);
            ap = (uint32_t)(1 + RND() % 12000);
            run(f, &c, ap, &o, &r, NULL, 0);
            if (!ok_identity(&r, &o) || !ok_release(f) || r.st.silence_frames != o.silence || r.st.dropped_frames != o.dropped ||
                r.st.first_sample != o.first) {
                if (bad < 3) printf("  case %d: rc %d/%d got %lld oracle %lld mism %lld first %lld\n", t, r.rc_open, r.rc_end,
                                    (long long)r.got_total, (long long)o.n, (long long)r.mismatches, (long long)r.first_mismatch);
                bad++;
            }
            free(o.v); free(f);
        }
        record("U21", bad == 0, "300 random timelines x random pulls: sample-exact vs oracle (bad %d)", bad);
    }
    printf("mpcm_unit: %d PASS, %d FAIL\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
