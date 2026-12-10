/* G-MEDIA regression suite, benchmarks, soak and hardware diagnostics over the real module DLL (see bbm_harness.c).
 * Every test loads the module through bbm_host (the product host's load rules) and talks to it only through
 * bbf_module_desc + bbf_media_v1. Results: PASS / FAIL / NOT_RUN with a reason; results.json in the evidence dir. */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "bbm_tests.h"
#include <math.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ PCM pull source (asr@1 transport reference) */
static int pcm_fetch(bbm_pcm_ctx *c, uint32_t want_frames) {
    bbf_audio_format want;
    int rc;
    want.abi = BBF_INTEROP_ABI; want.size = sizeof want;
    want.sample_rate = BBF_ASR_PCM_SAMPLE_RATE; want.channels = BBF_ASR_PCM_CHANNELS; want.sample_format = BBF_SAMPLE_F32;
    rc = c->media->read_audio(c->reader, &want, want_frames, &c->cur);
    if (rc == BBF_E_NOT_FOUND) { c->eof = 1; return BBF_OK; }
    if (rc != BBF_OK) return rc;
    if (c->cur.format.sample_rate != 16000 || c->cur.format.channels != 1 || c->cur.format.sample_format != BBF_SAMPLE_F32 ||
        c->cur.time.timebase.den != 16000 || c->cur.time.timebase.num != 1) { c->cur.release(&c->cur); return BBF_E_FORMAT; }
    c->have = 1;
    c->off = 0;
    if (c->first_pts == INT64_MIN) { c->first_pts = c->cur.time.pts; c->next_pts = c->cur.time.pts; }
    if (c->cur.time.pts > c->next_pts) {            /* forward jump: owe silence up to the buffer's media time */
        c->discontinuities++;
        c->zeros = c->cur.time.pts - c->next_pts;
    } else if (c->cur.time.pts < c->next_pts) {     /* overlap: drop samples already delivered for that time */
        int64_t drop = c->next_pts - c->cur.time.pts;
        c->discontinuities++;
        if (drop >= c->cur.frames) { c->dropped_total += c->cur.frames; c->cur.release(&c->cur); c->have = 0; }
        else { c->off = (uint32_t)drop; c->dropped_total += drop; }
    }
    return BBF_OK;
}
static int pcm_read(void *ctx, float *dst, uint32_t max_frames, uint32_t *got) {
    bbm_pcm_ctx *c = (bbm_pcm_ctx *)ctx;
    *got = 0;
    if (!dst || max_frames == 0 || max_frames > BBF_ASR_PCM_MAX_PULL_FRAMES) return BBF_E_ARG;
    while (*got < max_frames) {
        uint32_t n;
        if (c->cancel && *c->cancel) { if (c->have) { c->cur.release(&c->cur); c->have = 0; } *got = 0; return BBF_CANCELLED; }
        if (!c->have && c->zeros == 0) {
            int rc;
            if (c->eof) break;
            if ((rc = pcm_fetch(c, max_frames - *got)) != BBF_OK) return rc;
            if (!c->have && c->zeros == 0) continue;   /* end, or a buffer dropped entirely as overlap */
        }
        if (c->zeros > 0) {
            n = c->zeros > (int64_t)(max_frames - *got) ? max_frames - *got : (uint32_t)c->zeros;
            memset(dst + *got, 0, (size_t)n * sizeof(float));
            *got += n;
            c->zeros -= n;
            c->zero_total += n;
            c->next_pts += n;
            continue;
        }
        n = c->cur.frames - c->off;
        if (n > max_frames - *got) n = max_frames - *got;
        memcpy(dst + *got, (const float *)c->cur.planes[0] + c->off, (size_t)n * sizeof(float));
        *got += n;
        c->off += n;
        c->next_pts += n;
        if (c->off == c->cur.frames) { c->cur.release(&c->cur); c->have = 0; }
    }
    return BBF_OK;
}
int bbm_pcm_source_init2(bbm_pcm_ctx *c, bbf_pcm_source_v1 *src, const bbf_media_v1 *media, bbf_media_reader *r, volatile int *cancel,
                         int64_t duration_us) {
    int rc;
    memset(c, 0, sizeof *c);
    c->media = media; c->reader = r; c->cancel = cancel; c->next_pts = INT64_MIN; c->first_pts = INT64_MIN;
    memset(src, 0, sizeof *src);
    src->abi = BBF_INTEROP_ABI; src->size = sizeof *src;
    src->read = pcm_read; src->ctx = c;
    /* start_us comes from the first buffer: read it now (it is handed out by the first pull) */
    rc = pcm_fetch(c, 16000);
    if (rc != BBF_OK) return rc;
    src->start_us = c->first_pts == INT64_MIN ? 0 : c->first_pts * 1000000 / BBF_ASR_PCM_SAMPLE_RATE;
    src->total_frames = -1;
    if (duration_us > 0) {
        int64_t span = duration_us - src->start_us;
        src->total_frames = span > 0 ? span * BBF_ASR_PCM_SAMPLE_RATE / 1000000 : 0;
    }
    return BBF_OK;
}
int bbm_pcm_source_init(bbm_pcm_ctx *c, bbf_pcm_source_v1 *src, const bbf_media_v1 *media, bbf_media_reader *r, volatile int *cancel) {
    return bbm_pcm_source_init2(c, src, media, r, cancel, -1);
}
void bbm_pcm_source_done(bbm_pcm_ctx *c) { if (c->have) { c->cur.release(&c->cur); c->have = 0; } }

/* consumer modelled on the future ASR engine: pulls 30 s chunks into its own buffer */
int bbm_pcm_to_file(bbm_host *h, const char *file, const char *outp, double secs, bbm_pcm_stats *st, char *err, size_t cap) {
    bbf_media_reader *r = NULL;
    bbm_pcm_ctx c;
    bbf_pcm_source_v1 src;
    float *buf;
    FILE *o = outp ? fopen(outp, "wb") : NULL;
    double t0 = bbm_now_ms();
    int rc;
    memset(st, 0, sizeof *st);
    rc = h->media->open(h->inst, file, 0, &r, err, cap);
    if (rc) { if (o) fclose(o); return rc; }
    buf = (float *)malloc(sizeof(float) * BBF_ASR_PCM_MAX_PULL_FRAMES);
    bbm_pcm_source_init(&c, &src, h->media, r, NULL);
    for (;;) {
        uint32_t got = 0;
        rc = src.read(src.ctx, buf, BBF_ASR_PCM_MAX_PULL_FRAMES, &got);
        if (rc != BBF_OK || got == 0) break;
        st->pulls++;
        if (got > st->max_pull) st->max_pull = got;
        if (o) fwrite(buf, sizeof(float), got, o);
        st->frames += got;
        if (secs > 0 && st->frames >= (int64_t)(secs * 16000)) break;
    }
    st->first_pts = c.first_pts;
    st->discontinuities = c.discontinuities;
    st->start_us = src.start_us;
    st->zeros = c.zero_total;
    st->dropped = c.dropped_total;
    bbm_pcm_source_done(&c);
    h->media->close(r);
    free(buf);
    if (o) fclose(o);
    st->ms = bbm_now_ms() - t0;
    return rc;
}

void bbm_write_frame(FILE *o, const bbf_video_frame *f) {
    int y, p, rows, bytes;
    for (p = 0; p < 4 && f->planes[p]; p++) {
        rows = f->height;
        bytes = f->width;
        switch (f->pixel_format) {
        case BBF_PIX_BGRA8_PREMUL: case BBF_PIX_RGBA8_PREMUL: case BBF_PIX_RGBA8: bytes = f->width * 4; break;
        case BBF_PIX_NV12: if (p) { rows = (f->height + 1) / 2; bytes = ((f->width + 1) / 2) * 2; } break;
        case BBF_PIX_I420: if (p) { rows = (f->height + 1) / 2; bytes = (f->width + 1) / 2; } break;
        case BBF_PIX_P010: bytes = f->width * 2; if (p) { rows = (f->height + 1) / 2; bytes = ((f->width + 1) / 2) * 4; } break;
        }
        for (y = 0; y < rows; y++) fwrite(f->planes[p] + (size_t)y * f->strides[p], 1, (size_t)bytes, o);
    }
}

/* ------------------------------------------------------------------ test framework */
typedef struct tctx {
    const char *mod, *rt, *fx, *ev;
    bbm_host h;
    int minimal;              /* 1 = minimal product FFmpeg build expected (CI), 0 = developer FFmpeg */
    FILE *results;
    int n_pass, n_fail, n_notrun, first;
    char msg[1024];
    int fail;
} tctx;

static void note(tctx *t, const char *fmt, ...) {
    va_list ap;
    size_t l = strlen(t->msg);
    va_start(ap, fmt);
    vsnprintf(t->msg + l, sizeof t->msg - l, fmt, ap);
    va_end(ap);
}
#define CHECK(t, cond, ...) do { if (!(cond)) { (t)->fail = 1; note((t), "FAIL[%s:%d] ", __func__, __LINE__); note((t), __VA_ARGS__); note((t), "; "); } } while (0)

static void fxp(const tctx *t, const char *name, char *out, size_t cap) {
#ifdef _WIN32
    snprintf(out, cap, "%s\\%s", t->fx, name);
#else
    snprintf(out, cap, "%s/%s", t->fx, name);
#endif
}
static void evp(const tctx *t, const char *name, char *out, size_t cap) {
#ifdef _WIN32
    snprintf(out, cap, "%s\\%s", t->ev, name);
#else
    snprintf(out, cap, "%s/%s", t->ev, name);
#endif
}
static int have_fx(const tctx *t, const char *name) { char p[1024]; fxp(t, name, p, sizeof p); return bbm_file_exists(p); }

static void jesc(FILE *f, const char *s) {
    for (; *s; s++) {
        if (*s == '"' || *s == '\\') fprintf(f, "\\%c", *s);
        else if ((unsigned char)*s < 0x20) fprintf(f, " ");
        else fputc(*s, f);
    }
}

typedef int (*test_fn)(tctx *t);   /* returns 1 ran, 0 NOT RUN (reason in msg) */
static void run_test(tctx *t, const char *id, const char *title, test_fn fn) {
    double t0 = bbm_now_ms();
    int ran, aw;
    const char *res;
    t->msg[0] = 0;
    t->fail = 0;
    ran = fn(t);
    aw = t->h.desc ? t->h.desc->active_work(t->h.inst) : 0;
    if (ran && aw != 0) {
        bbf_mod_resources mr;
        memset(&mr, 0, sizeof mr); mr.abi = 1; mr.size = sizeof mr;
        t->h.desc->resources(t->h.inst, &mr);
        t->fail = 1;
        note(t, "active_work()=%d after test (open handles %d, %llu bytes held); ", aw, mr.open_handles, (unsigned long long)mr.bytes_reserved);
    }
    res = !ran ? "NOT_RUN" : t->fail ? "FAIL" : "PASS";
    if (!ran) t->n_notrun++; else if (t->fail) t->n_fail++; else t->n_pass++;
    printf("%-8s %-4s %-58s %7.0f ms  %s\n", res, id, title, bbm_now_ms() - t0, t->msg);
    fflush(stdout);
    fprintf(t->results, "%s  {\"id\":\"%s\",\"title\":\"", t->first ? "" : ",\n", id);
    jesc(t->results, title);
    fprintf(t->results, "\",\"result\":\"%s\",\"ms\":%.0f,\"detail\":\"", res, bbm_now_ms() - t0);
    jesc(t->results, t->msg);
    fprintf(t->results, "\"}");
    fflush(t->results);
    t->first = 0;
}

/* helpers */
static int open_fx(tctx *t, const char *name, int rot, bbf_media_reader **r) {
    char p[1024], err[512] = "";
    int rc;
    fxp(t, name, p, sizeof p);
    rc = t->h.media->open(t->h.inst, p, rot, r, err, sizeof err);
    if (rc) note(t, "open(%s)=%d %s; ", name, rc, err);
    return rc;
}
static int probe_fx(tctx *t, const char *name, char **json, char *err, size_t cap) {
    char p[1024];
    fxp(t, name, p, sizeof p);
    *json = NULL;
    return t->h.media->probe(t->h.inst, p, json, err, cap);
}
static bbf_audio_format afmt(int rate, int ch, int sf) {
    bbf_audio_format f;
    f.abi = BBF_INTEROP_ABI; f.size = sizeof f; f.sample_rate = rate; f.channels = ch; f.sample_format = sf;
    return f;
}
static bbf_time us_time(int64_t us) { bbf_time t; t.pts = us; t.timebase.num = 1; t.timebase.den = 1000000; return t; }
static int64_t json_int(const char *j, const char *key) {   /* first occurrence, good enough for flat checks */
    const char *p = strstr(j, key);
    return p ? strtoll(p + strlen(key), NULL, 10) : INT64_MIN;
}

/* ------------------------------------------------------------------ tests */
static int t_load(tctx *t) {
    bbf_mod_resources res;
    CHECK(t, !strcmp(t->h.desc->id, "module.media") && !strcmp(t->h.desc->version, "1.1.0"), "id %s", t->h.desc->id);
    CHECK(t, t->h.desc->core_api_min == 1 && t->h.desc->core_api_max == 1, "core api");
    CHECK(t, !strcmp(t->h.desc->provides, BBF_CAP_MEDIA_V1), "provides %s", t->h.desc->provides);
    CHECK(t, t->h.media->abi == BBF_INTEROP_ABI, "table abi");
    CHECK(t, t->h.media->size >= BBF_MEDIA_V1_MIN_SIZE && BBF_MEDIA_V1_MIN_SIZE == 64, "table size %u min %u", t->h.media->size, (unsigned)BBF_MEDIA_V1_MIN_SIZE);
    CHECK(t, t->h.media->probe && t->h.media->open && t->h.media->seek && t->h.media->read_audio && t->h.media->read_video &&
             t->h.media->close && t->h.media->free_mem, "null table entry");
    CHECK(t, t->h.desc->query(t->h.inst, "asr@1") == NULL && t->h.desc->query(t->h.inst, "media@2") == NULL, "unexpected capability");
    CHECK(t, t->h.desc->active_work(t->h.inst) == 0, "idle active_work");
    memset(&res, 0, sizeof res); res.abi = 1; res.size = sizeof res;
    t->h.desc->resources(t->h.inst, &res);
    CHECK(t, res.open_handles == 0 && res.worker_threads == 0 && res.rendering == 0, "idle resources");
    {   /* a second create in the same process is refused (one instance per load) */
        bbf_module_inst *i2 = NULL;
        char e[128];
        CHECK(t, t->h.desc->create(&t->h.api, "", &i2, e, sizeof e) == BBF_E_STATE && !i2, "second create accepted");
    }
    note(t, "load %.1f ms create %.1f ms", t->h.load_ms, t->h.create_ms);
    return 1;
}

static int t_probe_all(tctx *t) {
    static const char *names[] = { "cfr_h264_aac.mp4", "video_only_h264.mp4", "audio_only_aac.m4a", "audio_only_s16.wav", "audio_51_aac.m4a",
                                   "vfr_h264.mp4", "vfr_h264.mkv", "rotated90_h264.mp4", "rotated180_h264.mp4", "rotated270_h264.mp4",
                                   "hevc_aac.mp4", "av1_10bit.mkv", "vp9_opus.webm", "audio_gap.mkv", "truncated.mp4", "corrupt_mid.mp4",
                                   "cfr_1080p_h264.mp4", "long_audio_aac.m4a", "long_video_h264.mp4", "ویدیو آزمایشی.mp4", NULL };
    int i, n = 0;
    for (i = 0; names[i]; i++) {
        char *j = NULL, err[512] = "", out[1024], p[1024];
        int rc;
        FILE *f;
        if (!have_fx(t, names[i])) continue;
        rc = probe_fx(t, names[i], &j, err, sizeof err);
        CHECK(t, rc == BBF_OK, "%s probe %d %s", names[i], rc, err);
        if (rc) continue;
        fxp(t, names[i], p, sizeof p);
        CHECK(t, !strstr(j, t->fx) && !strstr(j, names[i]) && !strchr(j, '\\'), "%s: path leaked into JSON", names[i]);
        CHECK(t, strstr(j, "\"schema\":\"blueberry.media_info.v1\"") != NULL, "schema id");
        snprintf(out, sizeof out, "probe_%d.json", i);
        evp(t, out, p, sizeof p);
        if ((f = fopen(p, "wb"))) { fprintf(f, "%s\n", j); fclose(f); }
        t->h.media->free_mem(j);
        n++;
    }
    note(t, "%d files probed (schema/semantic validation: validate_outputs.py)", n);
    return n > 0;
}

static int t_probe_props(tctx *t) {
    char *j = NULL, err[256];
    if (!have_fx(t, "cfr_h264_aac.mp4")) { note(t, "fixture missing"); return 0; }
    CHECK(t, probe_fx(t, "cfr_h264_aac.mp4", &j, err, sizeof err) == 0, "probe");
    if (j) {
        CHECK(t, strstr(j, "\"vfr\":false") && strstr(j, "\"frame_rate\":{\"num\":30000,\"den\":1001}"), "CFR 30000/1001 expected: %.300s", j);
        CHECK(t, strstr(j, "\"layout\":\"stereo\"") && strstr(j, "\"sample_rate\":48000"), "audio stereo 48k");
        CHECK(t, json_int(j, "\"duration_us\":") > 5900000 && json_int(j, "\"duration_us\":") < 6200000, "duration");
        CHECK(t, strstr(j, "\"codec\":\"h264\"") && strstr(j, "\"codec\":\"aac\""), "codecs");
        t->h.media->free_mem(j);
    }
    if (have_fx(t, "vfr_h264.mp4")) {
        CHECK(t, probe_fx(t, "vfr_h264.mp4", &j, err, sizeof err) == 0, "probe vfr");
        if (j) { CHECK(t, strstr(j, "\"vfr\":true") && strstr(j, "\"frame_rate\":null"), "VFR expected: %.300s", j); t->h.media->free_mem(j); }
    }
    if (have_fx(t, "rotated90_h264.mp4")) {
        CHECK(t, probe_fx(t, "rotated90_h264.mp4", &j, err, sizeof err) == 0, "probe rot");
        if (j) {
            CHECK(t, strstr(j, "\"rotation\":90") && strstr(j, "\"width\":320,\"height\":180") &&
                     strstr(j, "\"display_width\":180,\"display_height\":320"), "rotation 90 + swapped display size: %.300s", j);
            t->h.media->free_mem(j);
        }
    }
    if (have_fx(t, "video_only_h264.mp4")) {
        CHECK(t, probe_fx(t, "video_only_h264.mp4", &j, err, sizeof err) == 0, "probe video-only");
        if (j) { CHECK(t, strstr(j, "\"audio\":[]") != NULL, "missing audio must be []"); t->h.media->free_mem(j); }
    }
    if (have_fx(t, "audio_only_aac.m4a")) {
        CHECK(t, probe_fx(t, "audio_only_aac.m4a", &j, err, sizeof err) == 0, "probe audio-only");
        if (j) { CHECK(t, strstr(j, "\"video\":[]") && strstr(j, "\"layout\":\"mono\""), "audio-only"); t->h.media->free_mem(j); }
    }
    if (have_fx(t, "audio_51_aac.m4a")) {
        CHECK(t, probe_fx(t, "audio_51_aac.m4a", &j, err, sizeof err) == 0, "probe 5.1");
        if (j) { CHECK(t, strstr(j, "\"channels\":6") && strstr(j, "\"layout\":\"5.1\""), "5.1 layout"); t->h.media->free_mem(j); }
    }
    if (have_fx(t, "av1_10bit.mkv")) {
        CHECK(t, probe_fx(t, "av1_10bit.mkv", &j, err, sizeof err) == 0, "probe av1");
        if (j) { CHECK(t, strstr(j, "\"bit_depth\":10") && strstr(j, "\"codec\":\"av1\""), "AV1 10-bit"); t->h.media->free_mem(j); }
    }
    return 1;
}

static int t_errors(tctx *t) {
    char *j = (char *)1, err[512], p[1024];
    bbf_media_reader *r = (bbf_media_reader *)1;
    int rc;
    fxp(t, "does-not-exist.mp4", p, sizeof p);
    rc = t->h.media->probe(t->h.inst, p, &j, err, sizeof err);
    CHECK(t, rc == BBF_E_NOT_FOUND && j == NULL, "missing file probe=%d", rc);
    rc = t->h.media->open(t->h.inst, p, 0, &r, err, sizeof err);
    CHECK(t, rc == BBF_E_NOT_FOUND && r == NULL, "missing file open=%d", rc);
    rc = probe_fx(t, "garbage.mp4", &j, err, sizeof err);
    CHECK(t, rc == BBF_E_FORMAT && !j, "garbage=%d (%s)", rc, err);
    rc = probe_fx(t, "empty.mp4", &j, err, sizeof err);
    CHECK(t, rc == BBF_E_FORMAT && !j, "empty=%d (%s)", rc, err);
    CHECK(t, t->h.media->probe(t->h.inst, "\\\\server\\share\\a.mp4", &j, err, sizeof err) == BBF_E_FORBIDDEN, "UNC accepted");
    CHECK(t, t->h.media->probe(t->h.inst, "//?/C:/a.mp4", &j, err, sizeof err) == BBF_E_FORBIDDEN, "device path accepted");
    CHECK(t, t->h.media->probe(t->h.inst, "http://example.com/a.mp4", &j, err, sizeof err) == BBF_E_FORBIDDEN, "URL accepted");
    CHECK(t, t->h.media->probe(t->h.inst, "concat:a.mp4|b.mp4", &j, err, sizeof err) == BBF_E_FORBIDDEN, "protocol accepted");
    CHECK(t, t->h.media->probe(t->h.inst, "", &j, err, sizeof err) == BBF_E_ARG, "empty path");
    CHECK(t, t->h.media->probe(t->h.inst, NULL, &j, err, sizeof err) == BBF_E_ARG, "NULL path");
    CHECK(t, t->h.media->open(t->h.inst, "C:", 0, NULL, err, sizeof err) == BBF_E_ARG, "NULL out");
    {
        static const char *unsup[] = { "unsupported_mpeg4.mp4", "unsupported.mp3", "unsupported.ogg", NULL };
        int i;
        for (i = 0; unsup[i]; i++) {
            if (!have_fx(t, unsup[i])) { note(t, "%s NOT RUN (no fixture); ", unsup[i]); continue; }
            j = NULL;
            rc = probe_fx(t, unsup[i], &j, err, sizeof err);
            if (t->minimal) CHECK(t, rc == BBF_E_UNSUPPORTED && !j, "%s=%d (%s)", unsup[i], rc, err);
            else note(t, "%s=%d (developer FFmpeg: informational); ", unsup[i], rc);
            if (j) t->h.media->free_mem(j);
            if (t->minimal) {
                r = NULL;
                rc = open_fx(t, unsup[i], 0, &r);
                CHECK(t, rc == BBF_E_UNSUPPORTED && !r, "open %s=%d", unsup[i], rc);
            }
        }
    }
    return 1;
}

static int t_audio_asr_pcm(tctx *t) {
    char err[256], p[1024];
    bbm_pcm_stats st;
    int rc;
    if (!have_fx(t, "cfr_h264_aac.mp4")) { note(t, "fixture missing"); return 0; }
    fxp(t, "cfr_h264_aac.mp4", p, sizeof p);
    {
        char o[1024];
        evp(t, "cfr_16k_mono.f32", o, sizeof o);
        rc = bbm_pcm_to_file(&t->h, p, o, -1, &st, err, sizeof err);
    }
    CHECK(t, rc == BBF_OK, "pcm rc %d %s", rc, err);
    CHECK(t, st.frames > 6 * 16000 - 1600 && st.frames < 6 * 16000 + 1600, "frames %lld (expect ~96000)", (long long)st.frames);
    CHECK(t, st.discontinuities == 0, "%d discontinuities", st.discontinuities);
    CHECK(t, st.max_pull <= BBF_ASR_PCM_MAX_PULL_FRAMES, "pull bound");
    CHECK(t, st.first_pts >= 0 && st.first_pts < 1600, "first pts %lld", (long long)st.first_pts);
    {   /* content check: mono = (440 Hz + 660 Hz)/2 -> bounded amplitude, non-silent, no clipping */
        bbf_media_reader *r = NULL;
        bbf_audio_buffer b;
        bbf_audio_format w = afmt(16000, 1, BBF_SAMPLE_F32);
        if (open_fx(t, "cfr_h264_aac.mp4", 0, &r) == 0) {
            CHECK(t, t->h.media->seek(r, us_time(2000000)) == 0, "seek");
            if (t->h.media->read_audio(r, &w, 16000, &b) == 0) {
                const float *s = (const float *)b.planes[0];
                double peak = 0, rms = 0;
                uint32_t i;
                for (i = 0; i < b.frames; i++) { double v = fabs(s[i]); if (v > peak) peak = v; rms += s[i] * s[i]; }
                rms = sqrt(rms / b.frames);
                CHECK(t, b.frames == 16000, "frames %u", b.frames);
                CHECK(t, b.time.pts == 32000 && b.time.timebase.den == 16000, "seek time %lld", (long long)b.time.pts);
                CHECK(t, peak > 0.2 && peak <= 0.75 && rms > 0.1, "level peak %.3f rms %.3f", peak, rms);
                note(t, "peak %.3f rms %.3f; ", peak, rms);
                b.release(&b);
            } else CHECK(t, 0, "read_audio");
            t->h.media->close(r);
        }
    }
    note(t, "%lld frames, %d pulls, %.0f ms", (long long)st.frames, st.pulls, st.ms);
    return 1;
}

static int t_audio_formats(tctx *t) {
    static const int fmts[] = { BBF_SAMPLE_S16, BBF_SAMPLE_S32, BBF_SAMPLE_F32, BBF_SAMPLE_S16P, BBF_SAMPLE_S32P, BBF_SAMPLE_F32P };
    static const int rates[] = { 8000, 16000, 22050, 44100, 48000, 96000 };
    static const int chans[] = { 1, 2, 6 };
    static const char *files[] = { "cfr_h264_aac.mp4", "audio_only_s16.wav", "audio_51_aac.m4a", "audio_only_aac.m4a", "vp9_opus.webm", "hevc_aac.mp4", NULL };
    int fi, i, k, c, cases = 0;
    for (fi = 0; files[fi]; fi++) {
        bbf_media_reader *r = NULL;
        if (!have_fx(t, files[fi])) continue;
        if (open_fx(t, files[fi], 0, &r)) { t->fail = 1; continue; }
        for (i = 0; i < 6; i++) for (k = 0; k < 6; k += 1) for (c = 0; c < 3; c++) {
            bbf_audio_format w = afmt(rates[k], chans[c], fmts[i]);
            bbf_audio_buffer b;
            int rc, planar = fmts[i] >= BBF_SAMPLE_S16P, p;
            if ((i + k + c) % 3) continue;   /* a deterministic subset per file keeps the run short */
            rc = t->h.media->seek(r, us_time(500000));
            rc = rc ? rc : t->h.media->read_audio(r, &w, (uint32_t)rates[k] / 10, &b);
            CHECK(t, rc == BBF_OK, "%s fmt %d rate %d ch %d rc %d", files[fi], fmts[i], rates[k], chans[c], rc);
            if (rc) continue;
            cases++;
            CHECK(t, b.frames == (uint32_t)rates[k] / 10, "frames %u", b.frames);
            CHECK(t, b.format.sample_rate == rates[k] && b.format.channels == chans[c] && b.format.sample_format == fmts[i], "format echo");
            CHECK(t, b.time.timebase.num == 1 && b.time.timebase.den == rates[k] && b.time.pts == rates[k] / 2, "time %lld/%d", (long long)b.time.pts, b.time.timebase.den);
            for (p = 0; p < (planar ? chans[c] : 1); p++) CHECK(t, b.planes[p] != NULL, "plane %d", p);
            CHECK(t, planar ? (chans[c] == 16 || b.planes[chans[c]] == NULL) : b.planes[1] == NULL, "extra planes");
            b.release(&b);
            b.release(&b);   /* second release of the same struct: must be a harmless no-op */
        }
        {   /* invalid formats */
            bbf_audio_format w = afmt(16000, 1, 9);
            bbf_audio_buffer b;
            CHECK(t, t->h.media->read_audio(r, &w, 100, &b) == BBF_E_UNSUPPORTED, "bad sample format");
            w = afmt(4000, 1, BBF_SAMPLE_F32);
            CHECK(t, t->h.media->read_audio(r, &w, 100, &b) == BBF_E_UNSUPPORTED, "rate below 8000");
            w = afmt(16000, 17, BBF_SAMPLE_F32);
            CHECK(t, t->h.media->read_audio(r, &w, 100, &b) == BBF_E_UNSUPPORTED, "17 channels");
            w = afmt(16000, 1, BBF_SAMPLE_F32); w.abi = 7;
            CHECK(t, t->h.media->read_audio(r, &w, 100, &b) == BBF_E_ARG, "bad abi");
            w = afmt(16000, 1, BBF_SAMPLE_F32);
            CHECK(t, t->h.media->read_audio(r, &w, 0, &b) == BBF_E_ARG, "max_frames 0");
        }
        t->h.media->close(r);
    }
    note(t, "%d format/rate/layout cases", cases);
    return cases > 0;
}

/* format change mid-stream keeps time continuous */
static int t_audio_reformat(tctx *t) {
    bbf_media_reader *r = NULL;
    bbf_audio_buffer b;
    bbf_audio_format w1 = afmt(48000, 2, BBF_SAMPLE_F32P), w2 = afmt(16000, 1, BBF_SAMPLE_F32);
    int64_t end_us;
    if (!have_fx(t, "cfr_h264_aac.mp4") || open_fx(t, "cfr_h264_aac.mp4", 0, &r)) return 0;
    CHECK(t, t->h.media->read_audio(r, &w1, 24000, &b) == 0, "read 1");
    end_us = (b.time.pts + b.frames) * 1000000LL / 48000;
    b.release(&b);
    CHECK(t, t->h.media->read_audio(r, &w2, 8000, &b) == 0, "read 2");
    CHECK(t, b.time.pts * 1000000LL / 16000 == end_us, "continuity after format change: %lld us vs %lld us",
          (long long)(b.time.pts * 1000000LL / 16000), (long long)end_us);
    b.release(&b);
    t->h.media->close(r);
    return 1;
}

static int t_audio_gap(tctx *t) {
    char err[256], p[1024];
    bbm_pcm_stats st;
    int rc;
    bbf_media_reader *r = NULL;
    if (!have_fx(t, "audio_gap.mkv")) return 0;
    fxp(t, "audio_gap.mkv", p, sizeof p);
    rc = bbm_pcm_to_file(&t->h, p, NULL, -1, &st, err, sizeof err);
    CHECK(t, rc == 0, "rc %d", rc);
    CHECK(t, st.frames > 3 * 16000 - 800 && st.frames < 3 * 16000 + 800, "timeline not continuous across the gap: %lld frames", (long long)st.frames);
    if (open_fx(t, "audio_gap.mkv", 0, &r) == 0) {
        bbf_audio_format w = afmt(16000, 1, BBF_SAMPLE_F32);
        bbf_audio_buffer b;
        CHECK(t, t->h.media->seek(r, us_time(1100000)) == 0, "seek");
        if (t->h.media->read_audio(r, &w, 4800, &b) == 0) {   /* 1.1..1.4 s lies inside the gap: silence */
            double peak = 0;
            uint32_t i;
            for (i = 0; i < b.frames; i++) if (fabs(((const float *)b.planes[0])[i]) > peak) peak = fabs(((const float *)b.planes[0])[i]);
            CHECK(t, peak < 1e-4, "gap not silent: peak %f", peak);
            CHECK(t, b.time.pts == 17600, "gap time %lld", (long long)b.time.pts);
            b.release(&b);
        }
        t->h.media->close(r);
    }
    note(t, "%lld frames for 3.0 s with a 0.5 s timestamp gap", (long long)st.frames);
    return 1;
}

static int count_video(tctx *t, const char *name, int fmt, int64_t *last_pts, int *nonmono, int *errors) {
    bbf_media_reader *r = NULL;
    int n = 0, rc;
    int64_t prev = INT64_MIN;
    *nonmono = 0;
    *errors = 0;
    if (open_fx(t, name, 0, &r)) return -1;
    for (;;) {
        bbf_video_frame f;
        rc = t->h.media->read_video(r, fmt, &f);
        if (rc == BBF_E_NOT_FOUND) break;
        if (rc) { (*errors)++; if (rc != BBF_E_FORMAT) note(t, "%s read_video %d; ", name, rc); break; }
        if (f.time.pts <= prev) (*nonmono)++;
        prev = f.time.pts;
        n++;
        f.release(&f);
    }
    if (last_pts) *last_pts = prev;
    t->h.media->close(r);
    return n;
}

static int t_video_decode(tctx *t) {
    static const char *files[] = { "cfr_h264_aac.mp4", "video_only_h264.mp4", "hevc_aac.mp4", "av1_10bit.mkv", "vp9_opus.webm", "vfr_h264.mkv", NULL };
    static const int expect[] = { 179, 75, 48, 24, 60, -1 };   /* 6 s at 30000/1001 = 179 frames */
    int i, nm, er, ran = 0;
    for (i = 0; files[i]; i++) {
        int n;
        if (!have_fx(t, files[i])) { note(t, "%s NOT RUN; ", files[i]); continue; }
        n = count_video(t, files[i], BBF_PIX_I420, NULL, &nm, &er);
        ran++;
        CHECK(t, n > 0 && !er && !nm, "%s: %d frames, %d non-monotonic, %d errors", files[i], n, nm, er);
        if (expect[i] > 0) CHECK(t, n == expect[i], "%s: %d frames, expected %d", files[i], n, expect[i]);
        note(t, "%s=%d; ", files[i], n);
    }
    return ran > 0;
}

static uint32_t crc_frame(const bbf_video_frame *f, int bpp) {
    uint32_t h = 2166136261u;
    int y, x;
    for (y = 0; y < f->height; y++)
        for (x = 0; x < f->width * bpp; x++) { h ^= f->planes[0][(size_t)y * f->strides[0] + x]; h *= 16777619u; }
    return h;
}

static int t_pixel_formats(tctx *t) {
    static const int fmts[] = { BBF_PIX_BGRA8_PREMUL, BBF_PIX_RGBA8_PREMUL, BBF_PIX_RGBA8, BBF_PIX_NV12, BBF_PIX_I420, BBF_PIX_P010 };
    static const char *files[] = { "cfr_h264_aac.mp4", "av1_10bit.mkv", NULL };
    int fi, i, cases = 0;
    for (fi = 0; files[fi]; fi++) {
        bbf_media_reader *r = NULL;
        if (!have_fx(t, files[fi])) continue;
        if (open_fx(t, files[fi], 0, &r)) { t->fail = 1; continue; }
        for (i = 0; i < 6; i++) {
            bbf_video_frame f;
            int rc;
            CHECK(t, t->h.media->seek(r, us_time(400000)) == 0, "seek");
            rc = t->h.media->read_video(r, fmts[i], &f);
            CHECK(t, rc == 0, "%s fmt %d rc %d", files[fi], fmts[i], rc);
            if (rc) continue;
            cases++;
            CHECK(t, f.pixel_format == fmts[i] && f.width > 0 && f.height > 0, "desc");
            CHECK(t, f.planes[0] && f.strides[0] >= f.width * (fmts[i] <= 3 ? 4 : fmts[i] == BBF_PIX_P010 ? 2 : 1), "plane 0");
            if (fmts[i] == BBF_PIX_NV12 || fmts[i] == BBF_PIX_P010) CHECK(t, f.planes[1] && !f.planes[2], "2 planes");
            if (fmts[i] == BBF_PIX_I420) CHECK(t, f.planes[1] && f.planes[2] && !f.planes[3], "3 planes");
            if (fmts[i] <= 3) {
                int x, y, opaque = 1;
                for (y = 0; y < f.height && opaque; y += 7) for (x = 0; x < f.width; x += 5) if (f.planes[0][(size_t)y * f.strides[0] + x * 4 + 3] != 255) { opaque = 0; break; }
                CHECK(t, opaque, "alpha must be 255 (opaque video, premultiplied == straight)");
            }
            if (!strcmp(files[fi], "cfr_h264_aac.mp4") && (fmts[i] == BBF_PIX_BGRA8_PREMUL || fmts[i] == BBF_PIX_RGBA8)) {
                /* BGRA and RGBA are the same pixels with R/B swapped */
                static uint8_t keep[16];
                int k;
                if (fmts[i] == BBF_PIX_BGRA8_PREMUL) for (k = 0; k < 16; k++) keep[k] = f.planes[0][(size_t)(f.height / 2) * f.strides[0] + 4 * 100 + k];
                else for (k = 0; k < 16; k += 4) CHECK(t, keep[k] == f.planes[0][(size_t)(f.height / 2) * f.strides[0] + 4 * 100 + k + 2] &&
                                                         keep[k + 1] == f.planes[0][(size_t)(f.height / 2) * f.strides[0] + 4 * 100 + k + 1], "BGRA/RGBA swap");
            }
            f.release(&f);
        }
        {
            bbf_video_frame f;
            CHECK(t, t->h.media->read_video(r, 0, &f) == BBF_E_UNSUPPORTED && t->h.media->read_video(r, 7, &f) == BBF_E_UNSUPPORTED, "bad pixel format");
        }
        t->h.media->close(r);
    }
    note(t, "%d cases", cases);
    return cases > 0;
}

/* frame displayed at t: last frame with pts <= t (CFR 30000/1001 -> 1001/30000 s per frame) */
static int t_video_seek(tctx *t) {
    bbf_media_reader *r = NULL;
    static const double secs[] = { 0.0, 0.5, 1.0, 1.001, 1.0343, 2.5, 3.003, 5.9, 0.034, 4.2 };
    int i;
    if (!have_fx(t, "cfr_h264_aac.mp4") || open_fx(t, "cfr_h264_aac.mp4", 0, &r)) return 0;
    for (i = 0; i < 10; i++) {
        bbf_video_frame f;
        int64_t us = (int64_t)(secs[i] * 1e6 + 0.5), k = us * 30000 / (1001 * 1000000LL), rc;
        CHECK(t, t->h.media->seek(r, us_time(us)) == 0, "seek %f", secs[i]);
        rc = t->h.media->read_video(r, BBF_PIX_NV12, &f);
        CHECK(t, rc == 0, "read after seek %f: %d", secs[i], (int)rc);
        if (rc) continue;
        {   /* stream time base: pts * tb -> frame index */
            int64_t idx = (f.time.pts * f.time.timebase.num * 30000LL) / ((int64_t)f.time.timebase.den * 1001);
            CHECK(t, idx == k, "t=%.4f: got frame %lld, expected %lld (pts %lld tb %d/%d)", secs[i], (long long)idx, (long long)k,
                  (long long)f.time.pts, f.time.timebase.num, f.time.timebase.den);
        }
        f.release(&f);
        if (i == 3) {   /* sequential read after a seek continues with the next frame */
            bbf_video_frame g;
            if (t->h.media->read_video(r, BBF_PIX_NV12, &g) == 0) {
                int64_t idx = (g.time.pts * g.time.timebase.num * 30000LL) / ((int64_t)g.time.timebase.den * 1001);
                CHECK(t, idx == k + 1, "next frame %lld expected %lld", (long long)idx, (long long)k + 1);
                g.release(&g);
            }
        }
    }
    {   /* boundaries */
        bbf_video_frame f;
        bbf_time tt = us_time(-500000);
        CHECK(t, t->h.media->seek(r, tt) == 0 && t->h.media->read_video(r, BBF_PIX_NV12, &f) == 0 && f.time.pts == 0, "negative -> first frame");
        if (f.release) f.release(&f);
        CHECK(t, t->h.media->seek(r, us_time(10000000)) == 0, "seek beyond end accepted");
        CHECK(t, t->h.media->read_video(r, BBF_PIX_NV12, &f) == BBF_E_NOT_FOUND, "beyond end -> end of stream");
        tt.timebase.den = 0;
        CHECK(t, t->h.media->seek(r, tt) == BBF_E_ARG, "den 0");
        CHECK(t, t->h.media->seek(r, us_time(5972000)) == 0 && t->h.media->read_video(r, BBF_PIX_NV12, &f) == 0, "last frame");
        if (!t->fail) {
            int64_t idx = (f.time.pts * f.time.timebase.num * 30000LL) / ((int64_t)f.time.timebase.den * 1001);
            CHECK(t, idx == 178 || idx == 179, "last frame index %lld", (long long)idx);
            f.release(&f);
        }
    }
    t->h.media->close(r);
    /* audio seek accuracy at odd times */
    if (open_fx(t, "cfr_h264_aac.mp4", 0, &r) == 0) {
        static const int64_t at[] = { 1234567, 3, 2999999, 5000000 };
        for (i = 0; i < 4; i++) {
            bbf_audio_format w = afmt(16000, 1, BBF_SAMPLE_F32);
            bbf_audio_buffer b;
            CHECK(t, t->h.media->seek(r, us_time(at[i])) == 0, "aseek");
            if (t->h.media->read_audio(r, &w, 1000, &b) == 0) {
                CHECK(t, b.time.pts == at[i] * 16000 / 1000000, "audio seek %lld us: pts %lld expected %lld", (long long)at[i], (long long)b.time.pts,
                      (long long)(at[i] * 16000 / 1000000));
                b.release(&b);
            } else CHECK(t, 0, "aread");
        }
        t->h.media->close(r);
    }
    return 1;
}

static int t_rotation(tctx *t) {
    static const char *files[] = { "rotated90_h264.mp4", "rotated180_h264.mp4", "rotated270_h264.mp4" };
    static const int deg[] = { 90, 180, 270 };
    int i, ran = 0;
    for (i = 0; i < 3; i++) {
        bbf_media_reader *a = NULL, *b = NULL;
        bbf_video_frame fa, fb;
        if (!have_fx(t, files[i])) continue;
        if (open_fx(t, files[i], 0, &a) || open_fx(t, files[i], 1, &b)) { t->fail = 1; if (a) t->h.media->close(a); continue; }
        ran++;
        CHECK(t, t->h.media->read_video(a, BBF_PIX_RGBA8, &fa) == 0 && t->h.media->read_video(b, BBF_PIX_RGBA8, &fb) == 0, "read");
        if (!t->fail) {
            int x, y, mism = 0;
            CHECK(t, fa.rotation == deg[i] && fb.rotation == deg[i], "rotation field %d/%d", fa.rotation, fb.rotation);
            CHECK(t, fa.width == 320 && fa.height == 180, "unrotated dims %dx%d", fa.width, fa.height);
            if (deg[i] == 180) CHECK(t, fb.width == 320 && fb.height == 180, "180 dims");
            else CHECK(t, fb.width == 180 && fb.height == 320, "rotated dims %dx%d", fb.width, fb.height);
            for (y = 0; y < fa.height; y += 3) for (x = 0; x < fa.width; x += 3) {
                int dx, dy;
                if (deg[i] == 90) { dx = fa.height - 1 - y; dy = x; }
                else if (deg[i] == 180) { dx = fa.width - 1 - x; dy = fa.height - 1 - y; }
                else { dx = y; dy = fa.width - 1 - x; }
                if (memcmp(fa.planes[0] + (size_t)y * fa.strides[0] + x * 4, fb.planes[0] + (size_t)dy * fb.strides[0] + dx * 4, 4)) mism++;
            }
            CHECK(t, mism == 0, "%s: %d pixels differ from the clockwise rotation", files[i], mism);
            {   /* NV12 / I420 / P010 rotation keeps plane geometry */
                bbf_video_frame g;
                if (t->h.media->read_video(b, BBF_PIX_NV12, &g) == 0) {
                    CHECK(t, g.width == fb.width && g.height == fb.height && g.planes[1], "nv12 rotated dims");
                    g.release(&g);
                }
            }
            fa.release(&fa);
            fb.release(&fb);
        }
        t->h.media->close(a);
        t->h.media->close(b);
    }
    return ran > 0;
}

static int t_vfr(tctx *t) {
    static const char *files[] = { "vfr_h264.mp4", "vfr_h264.mkv" };
    int i, ran = 0;
    for (i = 0; i < 2; i++) {
        bbf_media_reader *r = NULL;
        int64_t prev = INT64_MIN, dmin = INT64_MAX, dmax = 0;
        int n = 0;
        if (!have_fx(t, files[i]) || open_fx(t, files[i], 0, &r)) continue;
        ran++;
        for (;;) {
            bbf_video_frame f;
            int rc = t->h.media->read_video(r, BBF_PIX_I420, &f);
            if (rc) { CHECK(t, rc == BBF_E_NOT_FOUND, "rc %d", rc); break; }
            if (prev != INT64_MIN) {
                int64_t d = (f.time.pts - prev) * 1000000LL * f.time.timebase.num / f.time.timebase.den;
                CHECK(t, d > 0, "non-increasing pts");
                if (d < dmin) dmin = d;
                if (d > dmax) dmax = d;
            }
            prev = f.time.pts;
            n++;
            f.release(&f);
        }
        /* pattern drops frames n%5==2 and n%7==3 from 120 -> 120 - 24 - 17 + 3 = 82 frames, intervals 33..100 ms */
        CHECK(t, n == 82, "%s: %d frames (expected 82)", files[i], n);
        CHECK(t, dmin < 40000 && dmax > 60000, "%s: intervals %lld..%lld us not variable", files[i], (long long)dmin, (long long)dmax);
        note(t, "%s %d frames, %lld..%lld us; ", files[i], n, (long long)dmin, (long long)dmax);
        t->h.media->close(r);
    }
    return ran > 0;
}

static int t_missing_streams(tctx *t) {
    bbf_media_reader *r = NULL;
    bbf_video_frame f;
    bbf_audio_buffer b;
    bbf_audio_format w = afmt(16000, 1, BBF_SAMPLE_F32);
    int ran = 0;
    if (have_fx(t, "video_only_h264.mp4") && open_fx(t, "video_only_h264.mp4", 0, &r) == 0) {
        ran++;
        CHECK(t, t->h.media->read_audio(r, &w, 100, &b) == BBF_E_UNAVAILABLE, "audio on video-only");
        CHECK(t, t->h.media->read_video(r, BBF_PIX_I420, &f) == 0, "video on video-only");
        if (!t->fail) f.release(&f);
        t->h.media->close(r);
    }
    if (have_fx(t, "audio_only_aac.m4a") && open_fx(t, "audio_only_aac.m4a", 0, &r) == 0) {
        ran++;
        CHECK(t, t->h.media->read_video(r, BBF_PIX_I420, &f) == BBF_E_UNAVAILABLE, "video on audio-only");
        CHECK(t, t->h.media->read_audio(r, &w, 100, &b) == 0, "audio on audio-only");
        if (!t->fail) b.release(&b);
        t->h.media->close(r);
    }
    return ran > 0;
}

static int t_damaged(tctx *t) {
    static const char *files[] = { "truncated.mp4", "corrupt_mid.mp4" };
    int i, ran = 0;
    for (i = 0; i < 2; i++) {
        bbf_media_reader *r = NULL;
        int nv = 0, na = 0, rc = 0, guard = 0;
        if (!have_fx(t, files[i])) continue;
        rc = open_fx(t, files[i], 0, &r);
        if (rc) { CHECK(t, rc == BBF_E_FORMAT, "%s open %d", files[i], rc); ran++; continue; }
        ran++;
        for (guard = 0; guard < 100000; guard++) {
            bbf_video_frame f;
            rc = t->h.media->read_video(r, BBF_PIX_I420, &f);
            if (rc) break;
            nv++;
            f.release(&f);
        }
        CHECK(t, rc == BBF_E_NOT_FOUND || rc == BBF_E_FORMAT, "%s video end %d", files[i], rc);
        for (guard = 0; guard < 100000; guard++) {
            bbf_audio_format w = afmt(16000, 1, BBF_SAMPLE_F32);
            bbf_audio_buffer b;
            rc = t->h.media->read_audio(r, &w, 16000, &b);
            if (rc) break;
            na += (int)b.frames;
            b.release(&b);
        }
        CHECK(t, rc == BBF_E_NOT_FOUND || rc == BBF_E_FORMAT, "%s audio end %d", files[i], rc);
        note(t, "%s: %d frames, %d samples, ended with %d; ", files[i], nv, na, rc);
        t->h.media->close(r);
    }
    return ran > 0;
}

static int t_retained(tctx *t) {
    bbf_media_reader *r = NULL;
    bbf_audio_format w = afmt(16000, 1, BBF_SAMPLE_F32);
    bbf_audio_buffer b, copy;
    bbf_video_frame f, keep;
    uint32_t crc;
    float s0;
    bbf_mod_resources res;
    if (!have_fx(t, "cfr_h264_aac.mp4") || open_fx(t, "cfr_h264_aac.mp4", 0, &r)) return 0;
    CHECK(t, t->h.media->read_audio(r, &w, 8000, &b) == 0, "audio");
    CHECK(t, t->h.media->read_video(r, BBF_PIX_BGRA8_PREMUL, &f) == 0, "video");
    if (t->fail) { t->h.media->close(r); return 1; }
    crc = crc_frame(&f, 4);
    s0 = ((const float *)b.planes[0])[1234];
    keep = f;
    f.retain(&f);                               /* refs = 2 */
    CHECK(t, t->h.desc->active_work(t->h.inst) == 3, "active_work %d (reader + 2 buffers)", t->h.desc->active_work(t->h.inst));
    t->h.media->close(r);                       /* buffers outlive the reader */
    CHECK(t, t->h.desc->active_work(t->h.inst) == 2, "after close %d", t->h.desc->active_work(t->h.inst));
    memset(&res, 0, sizeof res); res.abi = 1; res.size = sizeof res;
    t->h.desc->resources(t->h.inst, &res);
    CHECK(t, res.open_handles == 2 && res.bytes_reserved > 0, "resources %d %llu", res.open_handles, (unsigned long long)res.bytes_reserved);
    CHECK(t, crc_frame(&keep, 4) == crc && ((const float *)b.planes[0])[1234] == s0, "buffer contents changed after close");
    CHECK(t, bbm_host_unload(&t->h, NULL) == BBF_E_BUSY && t->h.dll, "unload must be refused while buffers are retained");
    f.release(&f);                              /* delivery reference */
    CHECK(t, t->h.desc->active_work(t->h.inst) == 2 && crc_frame(&keep, 4) == crc, "frame freed while retained");
    keep.release(&keep);                        /* retain reference (released through a copy of the struct, any thread) */
    copy = b;
    copy.release(&copy);
    CHECK(t, t->h.desc->active_work(t->h.inst) == 0, "after release %d", t->h.desc->active_work(t->h.inst));
    t->h.desc->resources(t->h.inst, &res);
    CHECK(t, res.open_handles == 0 && res.bytes_reserved == 0, "resources after release");
    return 1;
}

typedef struct thr_arg { tctx *t; const char *name; int rc; int64_t frames; double cancel_latency_ms; volatile int *go; double t_cancel; } thr_arg;
static void reader_thread(void *p) {
    thr_arg *a = (thr_arg *)p;
    bbf_media_reader *r = NULL;
    char path[1024], err[256];
    bbf_audio_format w = afmt(16000, 1, BBF_SAMPLE_F32);
    fxp(a->t, a->name, path, sizeof path);
    a->rc = a->t->h.media->open(a->t->h.inst, path, 0, &r, err, sizeof err);
    if (a->rc) return;
    if (a->go) *a->go = 1;
    for (;;) {
        bbf_audio_buffer b;
        a->rc = a->t->h.media->read_audio(r, &w, 4800, &b);
        if (a->rc) break;
        a->frames += b.frames;
        b.release(&b);
    }
    if (a->t_cancel > 0) a->cancel_latency_ms = bbm_now_ms() - a->t_cancel;
    a->t->h.media->close(r);
}

static int t_cancel(tctx *t) {
    const char *name = have_fx(t, "long_audio_aac.m4a") ? "long_audio_aac.m4a" : "cfr_h264_aac.mp4";
    thr_arg a;
    volatile int go = 0;
    bbm_thread *th;
    memset(&a, 0, sizeof a);
    a.t = t; a.name = name; a.go = &go;
    th = bbm_thread_start(reader_thread, &a);
    while (!go && !a.rc) bbm_sleep_ms(1);
    bbm_sleep_ms(30);
    a.t_cancel = bbm_now_ms();
    t->h.desc->cancel_all(t->h.inst);           /* host job boundary: main thread cancels */
    bbm_thread_join(th);
    CHECK(t, a.rc == BBF_CANCELLED || (a.rc == BBF_E_NOT_FOUND && !strcmp(name, "cfr_h264_aac.mp4")), "reader rc %d", a.rc);
    CHECK(t, a.cancel_latency_ms < 250.0, "cancel latency %.1f ms (limit 250)", a.cancel_latency_ms);
    {   /* readers opened after cancel_all work normally */
        bbf_media_reader *r = NULL;
        bbf_audio_format w = afmt(16000, 1, BBF_SAMPLE_F32);
        bbf_audio_buffer b;
        int ok = open_fx(t, "cfr_h264_aac.mp4", 0, &r) == 0 && t->h.media->read_audio(r, &w, 100, &b) == 0;
        CHECK(t, ok, "post-cancel reader");
        if (ok) b.release(&b);
        if (r) t->h.media->close(r);
    }
    {   /* PCM pull source honours the host cancel flag with BBF_CANCELLED */
        bbf_media_reader *r = NULL;
        bbm_pcm_ctx c;
        bbf_pcm_source_v1 src;
        volatile int cancel = 0;
        float *buf = (float *)malloc(sizeof(float) * 16000);
        uint32_t got = 0;
        if (open_fx(t, name, 0, &r) == 0) {
            bbm_pcm_source_init(&c, &src, t->h.media, r, &cancel);
            CHECK(t, src.read(src.ctx, buf, 16000, &got) == 0 && got == 16000, "pull");
            cancel = 1;
            CHECK(t, src.read(src.ctx, buf, 16000, &got) == BBF_CANCELLED && got == 0, "cancelled pull");
            CHECK(t, src.read(src.ctx, buf, BBF_ASR_PCM_MAX_PULL_FRAMES + 1, &got) == BBF_E_ARG, "pull bound");
            bbm_pcm_source_done(&c);
            t->h.media->close(r);
        }
        free(buf);
    }
    note(t, "%s: cancelled after %lld frames, latency %.1f ms", name, (long long)a.frames, a.cancel_latency_ms);
    return 1;
}

static int t_concurrency(tctx *t) {
    thr_arg a[4];
    bbm_thread *th[4];
    int i;
    for (i = 0; i < 4; i++) {
        memset(&a[i], 0, sizeof a[i]);
        a[i].t = t;
        a[i].name = i % 2 ? "audio_only_aac.m4a" : "cfr_h264_aac.mp4";
        th[i] = bbm_thread_start(reader_thread, &a[i]);
    }
    for (i = 0; i < 4; i++) bbm_thread_join(th[i]);
    for (i = 0; i < 4; i++) CHECK(t, a[i].rc == BBF_E_NOT_FOUND && a[i].frames > 70000, "thread %d rc %d frames %lld", i, a[i].rc, (long long)a[i].frames);
    return 1;
}

static int t_unicode(tctx *t) {
    char *j = NULL, err[256];
    if (!have_fx(t, "ویدیو آزمایشی.mp4")) return 0;
    CHECK(t, probe_fx(t, "ویدیو آزمایشی.mp4", &j, err, sizeof err) == 0, "probe UTF-8 path: %s", err);
    if (j) t->h.media->free_mem(j);
    return 1;
}

static int t_reload(tctx *t) {
    int i, n = 30;
    bbm_mem m0, m1;
    char err[256];
    double load = 0, td_sum = 0;
    if (bbm_host_unload(&t->h, NULL) != BBF_OK) { CHECK(t, 0, "unload busy"); return 1; }
    bbm_heap_trim();
    bbm_mem_now(&m0);
    for (i = 0; i < n && !t->fail; i++) {
        bbf_media_reader *r = NULL;
        double td;
        CHECK(t, bbm_host_load(&t->h, t->mod, t->rt, err, sizeof err) == 0, "load %d: %s", i, err);
        if (t->fail) break;
        load += t->h.load_ms + t->h.create_ms;
        if (open_fx(t, "cfr_h264_aac.mp4", 0, &r) == 0) {
            bbf_video_frame f;
            bbf_audio_buffer b;
            bbf_audio_format w = afmt(16000, 1, BBF_SAMPLE_F32);
            if (t->h.media->read_video(r, BBF_PIX_BGRA8_PREMUL, &f) == 0) f.release(&f);
            if (t->h.media->read_audio(r, &w, 16000, &b) == 0) b.release(&b);
            t->h.media->close(r);
        }
        CHECK(t, t->h.desc->active_work(t->h.inst) == 0, "active work before unload");
        CHECK(t, bbm_host_unload(&t->h, &td) == BBF_OK, "unload %d", i);
        td_sum += td;
    }
    bbm_heap_trim();
    bbm_mem_now(&m1);
    if (!t->h.dll) CHECK(t, bbm_host_load(&t->h, t->mod, t->rt, err, sizeof err) == 0, "reload for later tests");
    note(t, "%d cycles: load+create avg %.2f ms, teardown avg %.2f ms, private bytes %+lld KiB", n, load / n, td_sum / n,
         (long long)(m1.private_bytes - m0.private_bytes) / 1024);
    CHECK(t, m1.private_bytes - m0.private_bytes < 64LL * 1024 * 1024, "private bytes grew %lld", (long long)(m1.private_bytes - m0.private_bytes));
    return 1;
}

static int t_hw_fallback(tctx *t) {
    bbf_media_reader *r = NULL;
    char err[256];
    int n = 0;
    /* forced software path */
    bbm_host_unload(&t->h, NULL);
    bbm_setenv("BBF_MEDIA_HWDEC", "off");
    CHECK(t, bbm_host_load(&t->h, t->mod, t->rt, err, sizeof err) == 0, "load");
    bbm_host_log_clear();
    if (!t->fail && open_fx(t, "cfr_h264_aac.mp4", 0, &r) == 0) {
        bbf_video_frame f;
        while (n < 30 && t->h.media->read_video(r, BBF_PIX_NV12, &f) == 0) { n++; f.release(&f); }
        t->h.media->close(r);
        CHECK(t, n == 30 && bbm_host_log_contains("hw=0 sw=30"), "software decode with hwdec=off: %d frames", n);
    }
    bbm_host_unload(&t->h, NULL);
    bbm_setenv("BBF_MEDIA_HWDEC", NULL);
    CHECK(t, bbm_host_load(&t->h, t->mod, t->rt, err, sizeof err) == 0, "reload auto");
    /* auto: hardware when present, otherwise software with a diagnosed reason; both deliver identical frame counts */
    bbm_host_log_clear();
    n = 0;
    if (!t->fail && open_fx(t, "cfr_h264_aac.mp4", 0, &r) == 0) {
        bbf_video_frame f;
        while (t->h.media->read_video(r, BBF_PIX_NV12, &f) == 0) { n++; f.release(&f); }
        t->h.media->close(r);
        CHECK(t, n == 179, "auto mode frames %d", n);
        note(t, "auto: %s", bbm_host_log_contains("hw=0 sw=179") ? "software (fallback reason logged)" : "hardware frames present");
    }
    return 1;
}

static int t_bounded_long(tctx *t) {
    char err[256], p[1024];
    bbm_pcm_stats st;
    bbm_mem m0, m1;
    int rc, ran = 0;
    if (have_fx(t, "long_audio_aac.m4a")) {
        ran++;
        fxp(t, "long_audio_aac.m4a", p, sizeof p);
        bbm_mem_now(&m0);
        rc = bbm_pcm_to_file(&t->h, p, NULL, -1, &st, err, sizeof err);
        bbm_mem_now(&m1);
        CHECK(t, rc == 0 && st.frames > 600 * 16000 - 2000 && st.frames < 600 * 16000 + 2000, "600 s -> %lld frames rc %d", (long long)st.frames, rc);
        CHECK(t, st.discontinuities == 0, "discontinuities %d", st.discontinuities);
        /* the whole 10-minute recording at 16 kHz f32 would be 38.4 MB; at source rate 230 MB: never resident */
        CHECK(t, m1.peak_working_set - m0.working_set < 96LL * 1024 * 1024, "working set grew to %lld MiB",
              (long long)(m1.peak_working_set - m0.working_set) / 1048576);
        note(t, "audio 600 s: %.0f ms (%.1fx realtime), peak WS +%lld MiB; ", st.ms, 600000.0 / st.ms,
             (long long)(m1.peak_working_set - m0.working_set) / 1048576);
    }
    if (have_fx(t, "long_video_h264.mp4")) {
        int nm, er, n;
        double t0 = bbm_now_ms();
        ran++;
        bbm_mem_now(&m0);
        n = count_video(t, "long_video_h264.mp4", BBF_PIX_BGRA8_PREMUL, NULL, &nm, &er);
        bbm_mem_now(&m1);
        CHECK(t, n == 3600 && !nm && !er, "video %d frames", n);
        note(t, "video 3600 frames %.0f ms, WS delta %+lld MiB", bbm_now_ms() - t0, (long long)(m1.working_set - m0.working_set) / 1048576);
    }
    if (!ran) note(t, "long fixtures not generated (--quick)");
    return ran > 0;
}

/* ------------------------------------------------------------------ selftest */

/* ==================================================================== PH06-G02 regression tests (QA findings D1-D5) */
/* M23 (D1/R1): cancel_all() during sequential video reads, accurate seeks and mixed concurrent readers */
typedef struct vthr { tctx *t; const char *name; int mode; int fmt; int rc; int64_t iters; volatile int started; double t_cancel, latency; } vthr;
static void video_thread(void *p) {
    vthr *a = (vthr *)p;
    bbf_media_reader *r = NULL;
    char path[1024], err[256];
    int64_t dur = 0;
    fxp(a->t, a->name, path, sizeof path);
    a->rc = a->t->h.media->open(a->t->h.inst, path, 0, &r, err, sizeof err);
    if (a->rc) { a->started = 1; return; }
    a->started = 1;
    for (;;) {
        bbf_video_frame f;
        if (a->mode == 1) {   /* accurate seeks to the last frame of a GOP (longest decode-forward) */
            bbf_time tt;
            tt.pts = (int64_t)((a->iters % 50) * 2 + 1) * 1000000 + 1966667; tt.timebase.num = 1; tt.timebase.den = 1000000;
            a->rc = a->t->h.media->seek(r, tt);
            if (a->rc) break;
        } else if (a->mode == 2) {   /* audio reader among video readers */
            bbf_audio_format w = afmt(16000, 1, BBF_SAMPLE_F32);
            bbf_audio_buffer b;
            a->rc = a->t->h.media->read_audio(r, &w, 1600, &b);
            if (a->rc == BBF_E_NOT_FOUND) { bbf_time z; z.pts = 0; z.timebase.num = 1; z.timebase.den = 1; a->t->h.media->seek(r, z); a->rc = 0; continue; }
            if (a->rc) break;
            b.release(&b);
            a->iters++;
            continue;
        }
        a->rc = a->t->h.media->read_video(r, a->fmt, &f);
        if (a->rc == BBF_E_NOT_FOUND) { bbf_time z; z.pts = 0; z.timebase.num = 1; z.timebase.den = 1; a->t->h.media->seek(r, z); a->rc = 0; continue; }
        if (a->rc) break;
        dur += f.width > 0;
        f.release(&f);
        a->iters++;
    }
    if (a->t_cancel > 0) a->latency = bbm_now_ms() - a->t_cancel;
    a->t->h.media->close(r);
    (void)dur;
}
static int t_video_cancel(tctx *t) {
    static const int delays[] = { 40, 120, 260, 530 };
    const char *vid = have_fx(t, "cfr_1080p_h264.mp4") ? "cfr_1080p_h264.mp4" : "cfr_h264_aac.mp4";
    const char *gop = have_fx(t, "long_video_h264.mp4") ? "long_video_h264.mp4" : vid;
    int fi, di, runs = 0, ok = 0;
    double worst = 0;
    for (fi = 0; fi < 2; fi++) {
        int fmt = fi ? BBF_PIX_BGRA8_PREMUL : BBF_PIX_I420;
        for (di = 0; di < 4; di++) {
            int mode;
            for (mode = 0; mode < 2; mode++) {
                vthr a;
                bbm_thread *th;
                memset(&a, 0, sizeof a);
                a.t = t; a.name = mode ? gop : vid; a.mode = mode; a.fmt = fmt;
                th = bbm_thread_start(video_thread, &a);
                while (!a.started) bbm_sleep_ms(1);
                bbm_sleep_ms(delays[di]);
                a.t_cancel = bbm_now_ms();
                t->h.desc->cancel_all(t->h.inst);
                bbm_thread_join(th);
                runs++;
                if (a.latency > worst) worst = a.latency;
                CHECK(t, a.rc == BBF_CANCELLED, "%s fmt %d delay %d: rc %d after %lld iterations", mode ? "seek" : "read", fmt, delays[di], a.rc, (long long)a.iters);
                CHECK(t, a.latency < 250.0, "%s: cancel latency %.1f ms", mode ? "seek" : "read", a.latency);
                CHECK(t, t->h.desc->active_work(t->h.inst) == 0, "active_work %d after cancelled %s", t->h.desc->active_work(t->h.inst), mode ? "seek" : "read");
                ok += a.rc == BBF_CANCELLED && a.latency < 250.0;
            }
        }
    }
    {   /* concurrent readers: 2 video readers, 1 seeking reader, 1 audio reader, one cancel_all */
        vthr a[4];
        bbm_thread *th[4];
        int i;
        memset(a, 0, sizeof a);
        for (i = 0; i < 4; i++) {
            a[i].t = t; a[i].mode = i == 2 ? 1 : i == 3 ? 2 : 0; a[i].fmt = i ? BBF_PIX_BGRA8_PREMUL : BBF_PIX_NV12;
            a[i].name = a[i].mode == 1 ? gop : a[i].mode == 2 ? (have_fx(t, "long_audio_aac.m4a") ? "long_audio_aac.m4a" : "cfr_h264_aac.mp4") : vid;
            th[i] = bbm_thread_start(video_thread, &a[i]);
        }
        for (i = 0; i < 4; i++) while (!a[i].started) bbm_sleep_ms(1);
        bbm_sleep_ms(150);
        for (i = 0; i < 4; i++) a[i].t_cancel = bbm_now_ms();
        t->h.desc->cancel_all(t->h.inst);
        for (i = 0; i < 4; i++) bbm_thread_join(th[i]);
        for (i = 0; i < 4; i++) {
            CHECK(t, a[i].rc == BBF_CANCELLED && a[i].latency < 250.0, "concurrent reader %d: rc %d latency %.1f ms", i, a[i].rc, a[i].latency);
            if (a[i].latency > worst) worst = a[i].latency;
        }
        CHECK(t, t->h.desc->active_work(t->h.inst) == 0, "active_work after concurrent cancel");
    }
    {   /* unload / reload after the cancellations, then decode normally */
        char err[256];
        bbf_media_reader *r = NULL;
        CHECK(t, bbm_host_unload(&t->h, NULL) == 0, "unload after cancellations");
        CHECK(t, bbm_host_load(&t->h, t->mod, t->rt, err, sizeof err) == 0, "reload");
        if (!t->fail && open_fx(t, vid, 0, &r) == 0) {
            bbf_video_frame f;
            CHECK(t, t->h.media->read_video(r, BBF_PIX_BGRA8_PREMUL, &f) == 0, "decode after reload");
            if (!t->fail) f.release(&f);
            t->h.media->close(r);
        }
    }
    note(t, "%d/%d single-reader cancellations (read+seek, I420+BGRA, 4 delays) + 4 concurrent readers: BBF_CANCELLED, worst latency %.1f ms, active_work 0, unload ok", ok, runs, worst);
    return 1;
}

/* M24 (D2/R2): frame-exact accurate seek on reordered / open-GOP HEVC and B-frame streams: for every frame, seeking to
 * its pts, to its middle and to 1 tick before the next frame returns that frame (oracle: sequential decode order) */
static int seek_identity(tctx *t, const char *name, int *checked) {
    bbf_media_reader *r = NULL;
    int64_t pts[1024];
    int n = 0, k, bad = 0;
    bbf_time tb;
    if (!have_fx(t, name)) return 0;
    if (open_fx(t, name, 0, &r)) { CHECK(t, 0, "open %s", name); return 1; }
    for (;;) {
        bbf_video_frame f;
        if (t->h.media->read_video(r, BBF_PIX_I420, &f)) break;
        if (n < 1024) pts[n++] = f.time.pts;
        tb = f.time;
        f.release(&f);
    }
    for (k = 0; k < n; k++) {
        int v;
        for (v = 0; v < 3; v++) {
            bbf_time tt = tb;
            bbf_video_frame f;
            int64_t nx = k + 1 < n ? pts[k + 1] : pts[k] + (k ? pts[k] - pts[k - 1] : 1);
            tt.pts = v == 0 ? pts[k] : v == 1 ? (pts[k] + nx) / 2 : nx - 1;
            if (tt.pts < pts[k]) tt.pts = pts[k];
            if (t->h.media->seek(r, tt) || t->h.media->read_video(r, BBF_PIX_I420, &f)) { bad++; continue; }
            if (f.time.pts != pts[k]) { if (bad < 6) note(t, "%s seek %lld -> pts %lld (want %lld); ", name, (long long)tt.pts, (long long)f.time.pts, (long long)pts[k]); bad++; }
            f.release(&f);
            (*checked)++;
        }
    }
    t->h.media->close(r);
    CHECK(t, n > 20 && bad == 0, "%s: %d frames, %d wrong seeks", name, n, bad);
    note(t, "%s: %d frames x 3 targets exact; ", name, n);
    return 1;
}
static int t_seek_reordered(tctx *t) {
    int ran = 0, checked = 0;
    CHECK(t, !t->minimal || (have_fx(t, "hevc_opengop.mp4") && have_fx(t, "hevc_aac.mp4")), "HEVC seek fixtures missing (generator failure)");
    ran |= seek_identity(t, "hevc_opengop.mp4", &checked);
    ran |= seek_identity(t, "hevc_aac.mp4", &checked);
    ran |= seek_identity(t, "cfr_h264_aac.mp4", &checked);
    ran |= seek_identity(t, "vfr_h264.mp4", &checked);
    ran |= seek_identity(t, "fine_tb_h264.mp4", &checked);
    note(t, "%d seeks", checked);
    return ran;
}

/* M25 (D3/R3): > 10 s timestamp gap: buffer time jumps so time == media time; seek and sequential agree; the reference
 * PCM adapter turns the jump into silence (continuous 20 s) and takes start_us from the first buffer */
static int t_long_gap(tctx *t) {
    char p[1024], err[256];
    bbf_media_reader *r = NULL;
    int64_t next = INT64_MIN, end = 0, seq_at_17 = -1;
    int disc = 0;
    bbm_pcm_stats st;
    if (!have_fx(t, "audio_gap12.mkv")) return 0;
    fxp(t, "audio_gap12.mkv", p, sizeof p);
    if (open_fx(t, "audio_gap12.mkv", 0, &r) == 0) {
        bbf_audio_format w = afmt(16000, 1, BBF_SAMPLE_F32);
        for (;;) {
            bbf_audio_buffer b;
            if (t->h.media->read_audio(r, &w, 4000, &b)) break;
            if (next != INT64_MIN && b.time.pts != next) { disc++; CHECK(t, b.time.pts > next, "time moved backwards"); }
            if (b.time.pts <= 17 * 16000 && b.time.pts + b.frames > 17 * 16000) seq_at_17 = ((const float *)b.planes[0])[17 * 16000 - b.time.pts] * 1000000;
            next = b.time.pts + b.frames;
            b.release(&b);
        }
        end = next;
        CHECK(t, llabs(end - 20 * 16000) <= 1600, "time ends at %.3f s (media 20 s)", end / 16000.0);
        CHECK(t, disc == 1, "%d discontinuities (expected one jump at 4 s)", disc);
        {
            bbf_audio_buffer b;
            CHECK(t, t->h.media->seek(r, us_time(17000000)) == 0 && t->h.media->read_audio(r, &w, 160, &b) == 0, "seek 17 s");
            if (!t->fail) {
                CHECK(t, b.time.pts == 17 * 16000, "after seek(17 s) time %lld", (long long)b.time.pts);
                CHECK(t, (int64_t)(((const float *)b.planes[0])[0] * 1000000) == seq_at_17, "seek/sequential sample mismatch at 17 s");
                b.release(&b);
            }
        }
        t->h.media->close(r);
    }
    CHECK(t, bbm_pcm_to_file(&t->h, p, NULL, -1, &st, err, sizeof err) == 0, "pcm source");
    CHECK(t, llabs(st.frames - 20 * 16000) <= 1600 && st.zeros >= 11 * 16000 && st.start_us == 0, "adapter: %lld frames, %lld zeros, start_us %lld",
          (long long)st.frames, (long long)st.zeros, (long long)st.start_us);
    note(t, "time end %.3f s, %d jump; adapter %lld frames incl. %lld silence, start_us %lld", end / 16000.0, disc, (long long)st.frames,
         (long long)st.zeros, (long long)st.start_us);
    if (have_fx(t, "audio_gap.mkv")) {   /* short gaps still filled: no jump */
        fxp(t, "audio_gap.mkv", p, sizeof p);
        CHECK(t, bbm_pcm_to_file(&t->h, p, NULL, -1, &st, err, sizeof err) == 0 && st.discontinuities == 0 && st.zeros == 0, "0.5 s gap: %d discontinuities", st.discontinuities);
    }
    return 1;
}

/* M26 (D5/R5): seeks use the rational target: sample-unit audio seeks and fine video time bases are exact */
static int t_rational_seek(tctx *t) {
    bbf_media_reader *r = NULL;
    int ran = 0, bad = 0, n = 0;
    if (have_fx(t, "ramp48k_f32.wav") && open_fx(t, "ramp48k_f32.wav", 0, &r) == 0) {
        static const int64_t idx[] = { 1, 2, 3, 47, 48001, 23457, 47999, 72001, 95999 };
        bbf_audio_format w = afmt(48000, 1, BBF_SAMPLE_F32);
        size_t i;
        ran = 1;
        for (i = 0; i < sizeof idx / sizeof *idx; i++) {
            bbf_time tt;
            bbf_audio_buffer b;
            tt.pts = idx[i]; tt.timebase.num = 1; tt.timebase.den = 48000;
            if (t->h.media->seek(r, tt) || t->h.media->read_audio(r, &w, 4, &b)) { bad++; continue; }
            if (b.time.pts != idx[i] || fabs(((const float *)b.planes[0])[0] - idx[i] / 480000.0) > 1e-6) {
                note(t, "seek {%lld,1/48000}: pts %lld value*480000 %.1f; ", (long long)idx[i], (long long)b.time.pts, ((const float *)b.planes[0])[0] * 480000.0);
                bad++;
            }
            b.release(&b);
            n++;
        }
        {   /* 1 us before sample n (48 kHz: 20.8 us per sample) still selects sample n-1's slot floor -> n-1 */
            bbf_audio_buffer b;
            if (t->h.media->seek(r, us_time(1000000 - 1)) == 0 && t->h.media->read_audio(r, &w, 4, &b) == 0) {
                CHECK(t, b.time.pts == 47999, "seek 999999 us -> sample %lld (want 47999)", (long long)b.time.pts);
                b.release(&b);
            }
        }
        t->h.media->close(r);
    }
    CHECK(t, bad == 0, "%d of %d sample-unit seeks wrong", bad, n);
    if (have_fx(t, "fine_tb_h264.mp4")) {
        int checked = 0;
        ran = 1;
        seek_identity(t, "fine_tb_h264.mp4", &checked);
        if (open_fx(t, "fine_tb_h264.mp4", 0, &r) == 0) {   /* exact pts in 3 MHz and 1 us before a frame */
            bbf_video_frame f, g;
            if (t->h.media->read_video(r, BBF_PIX_I420, &f) == 0 && t->h.media->read_video(r, BBF_PIX_I420, &g) == 0) {
                bbf_time tt = g.time;
                bbf_video_frame x;
                CHECK(t, tt.timebase.den == 3000000, "time base %d", tt.timebase.den);
                tt.pts = g.time.pts * 1000000 / 3000000;   /* floor in us: just before frame 1 */
                if (tt.pts * 3 < g.time.pts) {
                    tt.timebase.den = 1000000;
                    if (t->h.media->seek(r, tt) == 0 && t->h.media->read_video(r, BBF_PIX_I420, &x) == 0) {
                        CHECK(t, x.time.pts == f.time.pts, "1 us-floor before frame 1 -> pts %lld (want frame 0)", (long long)x.time.pts);
                        x.release(&x);
                    }
                }
                f.release(&f); g.release(&g);
            }
            t->h.media->close(r);
        }
    }
    note(t, "%d sample-unit audio seeks exact", n - bad);
    return ran;
}

/* M27 (D4/R4): hardware device present but format refused: software decoding keeps its threads (no single-threaded
 * fallback); on hosts without a device the auto path equals off. Throughput auto vs off on the same file. */
static double fps_mode(tctx *t, const char *mode, const char *name, int *frames) {
    char err[256];
    bbf_media_reader *r = NULL;
    double t0, ms;
    int n = 0;
    bbm_host_unload(&t->h, NULL);
    bbm_setenv("BBF_MEDIA_HWDEC", mode);
    if (bbm_host_load(&t->h, t->mod, t->rt, err, sizeof err)) return -1;
    bbm_host_log_clear();
    if (open_fx(t, name, 0, &r)) return -1;
    t0 = bbm_now_ms();
    for (;;) { bbf_video_frame f; if (t->h.media->read_video(r, BBF_PIX_NV12, &f)) break; n++; f.release(&f); }
    ms = bbm_now_ms() - t0;
    t->h.media->close(r);
    *frames = n;
    return ms > 0 ? n * 1000.0 / ms : 0;
}
static int t_fallback_threads(tctx *t) {
    const char *name = have_fx(t, "cfr_1080p_h264.mp4") ? "cfr_1080p_h264.mp4" : "cfr_h264_aac.mp4";
    char err[256];
    int na = 0, no = 0, refused, hwused;
    double fa, fo, fa2, fo2;
    fo = fps_mode(t, "off", name, &no);
    fa = fps_mode(t, "auto", name, &na);
    refused = bbm_host_log_contains("re-opened with");
    hwused = !bbm_host_log_contains(" hw=0 ");
    fo2 = fps_mode(t, "off", name, &no);
    fa2 = fps_mode(t, "auto", name, &na);
    if (fo2 > fo) fo = fo2;
    if (fa2 > fa) fa = fa2;
    bbm_host_unload(&t->h, NULL);
    bbm_setenv("BBF_MEDIA_HWDEC", NULL);
    CHECK(t, bbm_host_load(&t->h, t->mod, t->rt, err, sizeof err) == 0, "reload");
    CHECK(t, na == no && na > 0, "frames auto %d off %d", na, no);
    if (!hwused) CHECK(t, fa >= 0.85 * fo, "software fallback slower than hwdec=off: %.0f vs %.0f fps", fa, fo);
    note(t, "%s: auto %.0f fps, off %.0f fps (best of 2); %s", name, fa, fo,
         hwused ? "hardware frames used (not compared)" : refused ? "device present, format refused: threaded software re-open logged" : "no device: plain software");
    return 1;
}


/* M28 (PH06-G03 N1): overlapping audio timestamps. Oracle: the fixture's samples carry their own original index n
 * (L = n & 0x7FFF, R = n >> 15) of a 48 kHz ramp whose sample n is at media time n / 48000 s. Every delivered sample
 * must satisfy index == time (no drift after repeated / partial overlaps), the timeline must stay continuous (no time
 * going backwards, no silence), seeks must land on the media time, 16 kHz mono must stay continuous with the media
 * length, and cancellation / bounded state must hold on this path. */
static int64_t ramp_idx(const int16_t *x, uint32_t i) { return (int64_t)(uint16_t)x[2 * i] | ((int64_t)(uint16_t)x[2 * i + 1] << 15); }
static int t_audio_overlap(tctx *t) {
    static const uint32_t pulls[] = { 4800, 997, 480000 };
    static const int64_t seeks[] = { 0, 143999, 144000, 144001, 192000, 239856, 240000, 240143, 312000, 383999, 384000, 479999 };
    bbf_media_reader *r = NULL;
    int64_t wrong = 0, silence = 0, disc = 0, end = 0, total = 0;
    size_t pi, i;
    if (!have_fx(t, "audio_overlap_ramp.mkv")) {
        CHECK(t, !t->minimal, "audio_overlap_ramp.mkv missing (generator failure)");
        return t->minimal;   /* CI (minimal build expected): a missing fixture is a FAIL, never a silent NOT_RUN */
    }
    for (pi = 0; pi < sizeof pulls / sizeof *pulls; pi++) {
        int64_t next = INT64_MIN;
        wrong = silence = disc = total = 0;
        if (open_fx(t, "audio_overlap_ramp.mkv", 0, &r)) { CHECK(t, 0, "open"); return 1; }
        for (;;) {
            bbf_audio_format w = afmt(48000, 2, BBF_SAMPLE_S16);
            bbf_audio_buffer b;
            uint32_t k;
            int rc = t->h.media->read_audio(r, &w, pulls[pi], &b);
            if (rc) { CHECK(t, rc == BBF_E_NOT_FOUND, "read rc %d", rc); break; }
            if (next != INT64_MIN && b.time.pts != next) disc++;
            for (k = 0; k < b.frames; k++) {
                const int16_t *x = (const int16_t *)b.planes[0];
                int64_t tt = b.time.pts + k;
                if (x[2 * k] == 0 && x[2 * k + 1] == 0 && tt != 0) silence++;
                else if (ramp_idx(x, k) != tt) { if (!wrong) note(t, "pull %u: first mismatch time %lld index %lld; ", pulls[pi], (long long)tt, (long long)ramp_idx(x, k)); wrong++; }
            }
            total += b.frames;
            next = b.time.pts + b.frames;
            b.release(&b);
        }
        end = next;
        t->h.media->close(r);
        CHECK(t, wrong == 0 && silence == 0 && disc == 0 && end == 480000 && total == 480000,
              "pull %u: %lld index!=time, %lld silence, %lld discontinuities, end %lld, total %lld", pulls[pi], (long long)wrong, (long long)silence,
              (long long)disc, (long long)end, (long long)total);
    }
    if (open_fx(t, "audio_overlap_ramp.mkv", 0, &r) == 0) {   /* exact seeks (rational sample units and a 1/3 s target) */
        int bad = 0;
        for (i = 0; i <= sizeof seeks / sizeof *seeks; i++) {
            bbf_audio_format w = afmt(48000, 2, BBF_SAMPLE_S16);
            bbf_audio_buffer b;
            bbf_time tt;
            int64_t want;
            if (i < sizeof seeks / sizeof *seeks) { tt.pts = seeks[i]; tt.timebase.num = 1; tt.timebase.den = 48000; want = seeks[i]; }
            else { tt.pts = 10; tt.timebase.num = 1; tt.timebase.den = 3; want = 160000; }   /* 10/3 s -> floor(160000) */
            if (t->h.media->seek(r, tt) || t->h.media->read_audio(r, &w, 64, &b)) { bad++; continue; }
            if (b.time.pts != want || ramp_idx((const int16_t *)b.planes[0], 0) != want) {
                note(t, "seek %lld/%d -> time %lld index %lld; ", (long long)tt.pts, tt.timebase.den, (long long)b.time.pts,
                     (long long)ramp_idx((const int16_t *)b.planes[0], 0));
                bad++;
            }
            b.release(&b);
        }
        CHECK(t, bad == 0, "%d wrong seeks", bad);
        t->h.media->close(r);
    }
    {   /* 16 kHz mono f32 (resampled): continuous, media length, PCM adapter sees no discontinuity */
        char p[1024], err[256];
        bbm_pcm_stats st;
        fxp(t, "audio_overlap_ramp.mkv", p, sizeof p);
        CHECK(t, bbm_pcm_to_file(&t->h, p, NULL, -1, &st, err, sizeof err) == 0, "pcm");
        CHECK(t, st.discontinuities == 0 && st.zeros == 0 && st.dropped == 0 && llabs(st.frames - 160000) <= 2 && st.start_us == 0,
              "16 kHz: %lld frames (media 160000), %d discontinuities, %lld zeros, %lld dropped", (long long)st.frames, st.discontinuities,
              (long long)st.zeros, (long long)st.dropped);
        note(t, "16 kHz: %lld frames, 0 discontinuities; ", (long long)st.frames);
    }
    if (have_fx(t, "audio_ramp_ref.wav")) {   /* resampling: 16 kHz mono of the overlap file == 16 kHz mono of the clean ramp */
        bbf_media_reader *ra = NULL, *rb = NULL;
        int64_t n = 0, bad = 0, ta = 0;
        double worst = 0;
        static const double edges[] = { 3.0, 5.0, 6.5, 8.0 };   /* resampler restarts at the overlap points */
        if (open_fx(t, "audio_overlap_ramp.mkv", 0, &ra) == 0 && open_fx(t, "audio_ramp_ref.wav", 0, &rb) == 0) {
            bbf_audio_format w = afmt(16000, 1, BBF_SAMPLE_F32);
            float *xa = (float *)malloc(sizeof(float) * 170000), *xb = (float *)malloc(sizeof(float) * 170000);
            int64_t na = 0, nb = 0, k;
            for (;;) {
                bbf_audio_buffer b;
                if (t->h.media->read_audio(ra, &w, 16000, &b)) break;
                if (na == 0) ta = b.time.pts;
                if (xa && na + b.frames <= 170000) memcpy(xa + na, b.planes[0], b.frames * sizeof(float));
                na += b.frames;
                b.release(&b);
            }
            for (;;) {
                bbf_audio_buffer b;
                if (t->h.media->read_audio(rb, &w, 16000, &b)) break;
                if (xb && nb + b.frames <= 170000) memcpy(xb + nb, b.planes[0], b.frames * sizeof(float));
                nb += b.frames;
                b.release(&b);
            }
            n = na < nb ? na : nb;
            for (k = 0; xa && xb && k < n && k < 170000; k++) {
                double d = fabs((double)xa[k] - xb[k]);
                size_t e;
                int near = 0;
                for (e = 0; e < sizeof edges / sizeof *edges; e++) if (llabs(k - (int64_t)(edges[e] * 16000)) <= 64) near = 1;
                if (near) continue;
                if (d > worst) worst = d;
                if (d > 1e-4) bad++;
            }
            CHECK(t, na == nb && ta == 0 && bad == 0, "16 kHz vs clean reference: %lld vs %lld frames, %lld samples differ > 1e-4 (worst %.2e) outside +-4 ms of the overlap points",
                  (long long)na, (long long)nb, (long long)bad, worst);
            note(t, "16 kHz equals the clean-ramp reference (%lld frames, worst diff %.1e outside +-4 ms of overlap points); ", (long long)n, worst);
            free(xa); free(xb);
        }
        if (ra) t->h.media->close(ra);
        if (rb) t->h.media->close(rb);
    }
    if (open_fx(t, "audio_overlap_ramp.mkv", 0, &r) == 0) {   /* cancellation on the overlap path */
        bbf_audio_format w = afmt(48000, 2, BBF_SAMPLE_S16);
        bbf_audio_buffer b;
        int rc;
        CHECK(t, t->h.media->read_audio(r, &w, 4800, &b) == 0, "read before cancel");
        if (!t->fail) b.release(&b);
        t->h.desc->cancel_all(t->h.inst);
        rc = t->h.media->read_audio(r, &w, 4800, &b);
        CHECK(t, rc == BBF_CANCELLED, "read after cancel_all: %d", rc);
        t->h.media->close(r);
        CHECK(t, t->h.desc->active_work(t->h.inst) == 0, "active_work after cancel");
    }
    CHECK(t, bbm_host_log_contains("audio overlaps"), "overlap diagnostics not logged");
    note(t, "4 overlaps (0.2 / 0.193 partial / 0.05 / 0.1 s): 480000 samples index == time at pulls 4800/997/480000, 0 silence, 0 discontinuities; %d exact seeks",
         (int)(sizeof seeks / sizeof *seeks) + 1);
    return 1;
}

int bbm_selftest(const char *mod, const char *rt, const char *fixtures, const char *evidence) {
    tctx t;
    char err[512], p[1024];
    FILE *logf;
    const char *em = getenv("BBM_EXPECT_MINIMAL");
    memset(&t, 0, sizeof t);
    t.mod = mod; t.rt = rt; t.fx = fixtures; t.ev = evidence;
    t.first = 1;
    t.minimal = em && *em == '1';
    evp(&t, "module_log.txt", p, sizeof p);
    logf = fopen(p, "w");
    bbm_host_set_log(logf, 0);
    evp(&t, "results.json", p, sizeof p);
    t.results = fopen(p, "w");
    if (!t.results) { fprintf(stderr, "cannot write %s\n", p); return 2; }
    fprintf(t.results, "{\"suite\":\"bb.media selftest\",\"expect_minimal_build\":%s,\"tests\":[\n", t.minimal ? "true" : "false");
    if (bbm_host_load(&t.h, mod, rt, err, sizeof err) != BBF_OK) {
        fprintf(stderr, "module load failed: %s\n", err);
        fprintf(t.results, "]}\n");
        fclose(t.results);
        return 1;
    }
    printf("module %s %s (load %.1f ms, create %.1f ms)\n", t.h.desc->id, t.h.desc->version, t.h.load_ms, t.h.create_ms);
    run_test(&t, "M01", "module load, negotiation, media@1 table (>=64 bytes)", t_load);
    run_test(&t, "M02", "probe every fixture (MediaInfo JSON, no paths)", t_probe_all);
    run_test(&t, "M03", "probe properties: CFR/VFR, rotation, missing streams, layouts", t_probe_props);
    run_test(&t, "M04", "invalid input, corrupt, unsupported, forbidden paths", t_errors);
    run_test(&t, "M05", "16 kHz mono f32 PCM for asr@1 (pull source, continuity)", t_audio_asr_pcm);
    run_test(&t, "M06", "sample formats x rates x channel layouts", t_audio_formats);
    run_test(&t, "M07", "output format change keeps time continuous", t_audio_reformat);
    run_test(&t, "M08", "timestamp gap filled with silence (PCM continuity)", t_audio_gap);
    run_test(&t, "M09", "video decode H.264/HEVC/AV1/VP9 frame counts", t_video_decode);
    run_test(&t, "M10", "pixel formats bgra/rgba/nv12/i420/p010", t_pixel_formats);
    run_test(&t, "M11", "accurate seek (video frame at t, audio sample at t, bounds)", t_video_seek);
    run_test(&t, "M12", "rotation 90/180/270 applied == clockwise pixels", t_rotation);
    run_test(&t, "M13", "variable frame rate timing", t_vfr);
    run_test(&t, "M14", "missing audio / missing video streams", t_missing_streams);
    run_test(&t, "M15", "truncated and corrupt files end cleanly", t_damaged);
    run_test(&t, "M16", "retained buffers outlive the reader; unload refused", t_retained);
    run_test(&t, "M17", "cancellation <= 250 ms (cancel_all, PCM source)", t_cancel);
    run_test(&t, "M18", "concurrent readers on 4 threads", t_concurrency);
    run_test(&t, "M19", "UTF-8 (Persian) file name", t_unicode);
    run_test(&t, "M20", "software fallback and hwdec modes", t_hw_fallback);
    run_test(&t, "M21", "long-running bounded memory (600 s audio, 3600 frames)", t_bounded_long);
    run_test(&t, "M22", "repeated module load/unload (30 cycles)", t_reload);
    run_test(&t, "M23", "video cancellation: reads, accurate seeks, concurrent readers (D1)", t_video_cancel);
    run_test(&t, "M24", "frame-exact seek on reordered/open-GOP HEVC and B-frames (D2)", t_seek_reordered);
    run_test(&t, "M25", "> 10 s audio gap: time == media time, PCM adapter fills (D3)", t_long_gap);
    run_test(&t, "M26", "rational seek: sample units, 3 MHz time base (D5)", t_rational_seek);
    run_test(&t, "M27", "software fallback keeps decoder threads (D4)", t_fallback_threads);
    run_test(&t, "M28", "overlapping audio timestamps: index == media time, no drift (N1)", t_audio_overlap);
    fprintf(t.results, "\n],\"pass\":%d,\"fail\":%d,\"not_run\":%d}\n", t.n_pass, t.n_fail, t.n_notrun);
    fclose(t.results);
    if (bbm_host_unload(&t.h, NULL) != BBF_OK) { printf("FAIL: module busy at exit\n"); t.n_fail++; }
    if (logf) fclose(logf);
    printf("SUMMARY pass=%d fail=%d not_run=%d\n", t.n_pass, t.n_fail, t.n_notrun);
    return t.n_fail ? 1 : 0;
}

/* ------------------------------------------------------------------ hardware diagnostics */
int bbm_hwdiag(const char *mod, const char *rt, const char *file, FILE *out) {
    bbm_host h;
    char err[512];
    int mode, rc;
    static const char *modes[] = { "auto", "off", "require" };
    fprintf(out, "{\"file_frames\":[");
    for (mode = 0; mode < 3; mode++) {
        bbf_media_reader *r = NULL;
        int n = 0;
        double t0;
        bbm_setenv("BBF_MEDIA_HWDEC", modes[mode]);   /* process environment (the module reads GetEnvironmentVariable) */
        bbm_host_log_clear();
        if (bbm_host_load(&h, mod, rt, err, sizeof err)) { fprintf(out, "%s{\"mode\":\"%s\",\"error\":\"load\"}", mode ? "," : "", modes[mode]); continue; }
        rc = h.media->open(h.inst, file, 0, &r, err, sizeof err);
        t0 = bbm_now_ms();
        if (rc == 0) {
            bbf_video_frame f;
            while ((rc = h.media->read_video(r, BBF_PIX_NV12, &f)) == 0) { n++; f.release(&f); }
            h.media->close(r);
        }
        {
            double ms = bbm_now_ms() - t0;
            const char *verdict = rc != BBF_E_NOT_FOUND && mode == 2 ? "hardware path unavailable" : "";
            char line[256] = "";
            bbm_host_log_find("reader closed", line, sizeof line);
            fprintf(out, "%s{\"mode\":\"%s\",\"status\":%d,\"frames\":%d,\"ms\":%.1f,\"fps\":%.1f,\"hardware_frames\":%s,\"note\":\"%s\",\"decoder\":\"",
                    mode ? "," : "", modes[mode], rc == BBF_E_NOT_FOUND ? 0 : rc, n, ms, ms > 0 ? n * 1000.0 / ms : 0,
                    bbm_host_log_contains(" hw=0 ") || n == 0 ? "false" : "true", verdict);
            jesc(out, line);
            fprintf(out, "\"}");
        }
        bbm_host_unload(&h, NULL);
    }
    bbm_setenv("BBF_MEDIA_HWDEC", NULL);
    fprintf(out, "],\"physical_gpu_verdict_rule\":\"PASS only when hardware_frames is true on a physical GPU; a CI VM or software "
                 "renderer is NOT RUN\"}\n");
    return 0;
}

/* ------------------------------------------------------------------ benchmarks */
static void bench_video(FILE *o, bbm_host *h, const char *path, const char *label, int fmt) {
    bbf_media_reader *r = NULL;
    char err[256];
    double t0 = bbm_now_ms(), c0 = bbm_cpu_ms(), open_ms;
    int n = 0;
    bbm_mem m0, m1;
    bbm_mem_now(&m0);
    if (h->media->open(h->inst, path, 0, &r, err, sizeof err)) { fprintf(o, ",\"%s\":{\"error\":\"%s\"}", label, err); return; }
    open_ms = bbm_now_ms() - t0;
    for (;;) { bbf_video_frame f; if (h->media->read_video(r, fmt, &f)) break; n++; f.release(&f); }
    h->media->close(r);
    bbm_mem_now(&m1);
    fprintf(o, ",\"%s\":{\"frames\":%d,\"open_ms\":%.1f,\"total_ms\":%.1f,\"fps\":%.1f,\"cpu_ms\":%.0f,\"peak_ws_mib\":%.1f}", label, n, open_ms,
            bbm_now_ms() - t0, n * 1000.0 / (bbm_now_ms() - t0), bbm_cpu_ms() - c0, m1.peak_working_set / 1048576.0);
}

int bbm_bench(const char *mod, const char *rt, const char *fixtures, const char *evidence) {
    bbm_host h;
    char err[512], p[1024], o[1024];
    bbm_mem m0, m1, m2, m3;
    double td, t0, c0;
    FILE *out;
    int i;
    snprintf(o, sizeof o, "%s/bench.json", evidence);
    out = fopen(o, "w");
    if (!out) return 2;
    bbm_heap_trim();
    bbm_mem_now(&m0);
    if (bbm_host_load(&h, mod, rt, err, sizeof err)) { fprintf(stderr, "%s\n", err); fclose(out); return 1; }
    bbm_mem_now(&m1);
    fprintf(out, "{\"startup\":{\"load_ms\":%.2f,\"create_ms\":%.2f,\"private_mib_before\":%.1f,\"private_mib_loaded\":%.1f}",
            h.load_ms, h.create_ms, m0.private_bytes / 1048576.0, m1.private_bytes / 1048576.0);
    snprintf(p, sizeof p, "%s/cfr_1080p_h264.mp4", fixtures);
    if (bbm_file_exists(p)) {
        char *j = NULL;
        t0 = bbm_now_ms();
        h.media->probe(h.inst, p, &j, err, sizeof err);
        fprintf(out, ",\"probe_1080p_ms\":%.1f", bbm_now_ms() - t0);
        if (j) h.media->free_mem(j);
        bench_video(out, &h, p, "decode_1080p_nv12", BBF_PIX_NV12);
        bench_video(out, &h, p, "decode_1080p_bgra", BBF_PIX_BGRA8_PREMUL);
        bench_video(out, &h, p, "decode_1080p_i420_zero_copy", BBF_PIX_I420);
    }
    snprintf(p, sizeof p, "%s/long_audio_aac.m4a", fixtures);
    if (bbm_file_exists(p)) {
        bbm_pcm_stats st;
        c0 = bbm_cpu_ms();
        bbm_pcm_to_file(&h, p, NULL, -1, &st, err, sizeof err);
        fprintf(out, ",\"pcm16k_600s\":{\"frames\":%lld,\"ms\":%.1f,\"x_realtime\":%.1f,\"cpu_ms\":%.0f,\"pulls\":%d}", (long long)st.frames, st.ms,
                600000.0 / st.ms, bbm_cpu_ms() - c0, st.pulls);
    }
    /* seek latency: 20 random-access frame fetches in the 1080p file */
    snprintf(p, sizeof p, "%s/cfr_1080p_h264.mp4", fixtures);
    if (bbm_file_exists(p)) {
        bbf_media_reader *r = NULL;
        double worst = 0, sum = 0;
        if (h.media->open(h.inst, p, 0, &r, err, sizeof err) == 0) {
            for (i = 0; i < 20; i++) {
                bbf_video_frame f;
                bbf_time tt;
                double s = bbm_now_ms(), d;
                tt.pts = (int64_t)((i * 7919) % 9900) * 1000; tt.timebase.num = 1; tt.timebase.den = 1000000;
                h.media->seek(r, tt);
                if (h.media->read_video(r, BBF_PIX_BGRA8_PREMUL, &f) == 0) f.release(&f);
                d = bbm_now_ms() - s;
                sum += d;
                if (d > worst) worst = d;
            }
            h.media->close(r);
            fprintf(out, ",\"seek_1080p_gop60\":{\"avg_ms\":%.1f,\"worst_ms\":%.1f}", sum / 20, worst);
        }
    }
    bbm_mem_now(&m2);
    bbm_host_unload(&h, &td);
    bbm_mem_now(&m3);
    bbm_heap_trim();
    {
        bbm_mem m4;
        bbm_mem_now(&m4);
        fprintf(out, ",\"teardown\":{\"unload_ms\":%.2f,\"private_mib_after_work\":%.1f,\"private_mib_after_unload\":%.1f,"
                     "\"private_mib_after_heap_trim\":%.1f,\"peak_ws_mib\":%.1f}}\n",
                td, m2.private_bytes / 1048576.0, m3.private_bytes / 1048576.0, m4.private_bytes / 1048576.0, m4.peak_working_set / 1048576.0);
    }
    fclose(out);
    out = fopen(o, "r");
    while (out && fgets(err, sizeof err, out)) fputs(err, stdout);
    if (out) fclose(out);
    return 0;
}

/* ------------------------------------------------------------------ soak: memory trend across cycles */
static int cmpd(const void *a, const void *b) { double x = *(const double *)a, y = *(const double *)b; return x < y ? -1 : x > y; }
static double median10(const double *v) { double t[10]; memcpy(t, v, sizeof t); qsort(t, 10, sizeof *t, cmpd); return (t[4] + t[5]) / 2; }
int bbm_soak(const char *mod, const char *rt, const char *fixtures, int n, FILE *out) {
    /* BBM_SOAK_RELOAD=0 keeps the module loaded and repeats reader work only; default 1 = full load/decode/unload */
    const char *rv = getenv("BBM_SOAK_RELOAD");
    int reload = !(rv && *rv == '0');
    char err[512], p[1024];
    int i;
    int64_t base = 0, at10 = 0, last = 0;
    bbm_host h;
    const char *pinv = getenv("BBM_SOAK_PIN_RUNTIME");
    int pin = pinv && *pinv == '1';
    double med_a, med_b;
    double *hist = (double *)calloc((size_t)(n > 0 ? n : 1), sizeof(double));
    snprintf(p, sizeof p, "%s/cfr_h264_aac.mp4", fixtures);
    if (pin) bbm_pin_runtime(rt);   /* keep the six FFmpeg DLLs mapped: isolates per-load cost of the runtime */
    if (!reload && bbm_host_load(&h, mod, rt, err, sizeof err)) { fprintf(stderr, "%s\n", err); return 1; }
    {
        char hw[16];
        bbm_getenv("BBF_MEDIA_HWDEC", hw, sizeof hw);
        fprintf(out, "{\"reload\":%s,\"runtime_pinned\":%s,\"hwdec\":\"%s\",\"cycles\":[", reload ? "true" : "false", pin ? "true" : "false", hw[0] ? hw : "auto");
    }
    for (i = 0; i < n; i++) {
        bbf_media_reader *r = NULL;
        bbm_mem m;
        if (reload && bbm_host_load(&h, mod, rt, err, sizeof err)) { fprintf(stderr, "%s\n", err); return 1; }
        if (h.media->open(h.inst, p, 1, &r, err, sizeof err) == 0) {
            bbf_video_frame f;
            bbf_audio_buffer b;
            bbf_audio_format w;
            int k;
            w.abi = 1; w.size = sizeof w; w.sample_rate = 16000; w.channels = 1; w.sample_format = BBF_SAMPLE_F32;
            for (k = 0; k < 60 && h.media->read_video(r, BBF_PIX_BGRA8_PREMUL, &f) == 0; k++) f.release(&f);
            while (h.media->read_audio(r, &w, 16000, &b) == 0) b.release(&b);
            h.media->close(r);
        }
        if (h.desc->active_work(h.inst) != 0) { fprintf(stderr, "active work after cycle\n"); return 1; }
        if (reload && bbm_host_unload(&h, NULL)) { fprintf(stderr, "busy\n"); return 1; }
        bbm_heap_trim();
        bbm_mem_now(&m);
        if (i == 0) base = m.private_bytes;
        if (i == 10) at10 = m.private_bytes;
        last = m.private_bytes;
        hist[i] = m.private_bytes / 1048576.0;
        fprintf(out, "%s%.2f", i ? "," : "", m.private_bytes / 1048576.0);
    }
    if (!reload) bbm_host_unload(&h, NULL);
    /* robust trend: median of cycles 10..19 vs median of the last 10 (allocator spikes do not count as growth) */
    med_a = n >= 20 ? median10(hist + 10) : 0;
    med_b = n >= 20 ? median10(hist + n - 10) : 0;
    fprintf(out, "],\"first_mib\":%.2f,\"after10_mib\":%.2f,\"last_mib\":%.2f,\"growth_after_warmup_kib_per_cycle\":%.2f,"
                 "\"median_10_19_mib\":%.2f,\"median_last10_mib\":%.2f,\"median_trend_kib_per_cycle\":%.2f}\n", base / 1048576.0,
            at10 / 1048576.0, last / 1048576.0, n > 11 ? (last - at10) / 1024.0 / (n - 11) : 0.0, med_a, med_b,
            n >= 30 ? (med_b - med_a) * 1024.0 / (double)(n - 20) : 0.0);
    free(hist);
    return 0;
}
