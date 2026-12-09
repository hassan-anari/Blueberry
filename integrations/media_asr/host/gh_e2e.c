/* gh_e2e.c — Media→ASR end-to-end engineering host (PH06-GH01). Test host only (not the product host).
 *
 *   gh_e2e transcribe [options]       one job: media@1 reader -> bb_mpcm adapter -> asr@1 transcribe (on a job thread)
 *   gh_e2e reference  [options]       the same request over a clean 16 kHz mono WAV read directly (no Media)
 *   gh_e2e cycles     [options]       N x (load media + asr, transcribe, unload) in one process (runtime stays pinned)
 *   gh_e2e concurrent [options]       two jobs on two readers at once; job A cancelled by its own flag, B must finish
 *
 * Options: --media DLL --runtime DIR --asr DLL --packages ROOT --model ID --file PATH --out JSON
 *          [--asset-sha HEX] [--range START_US:END_US] [--duration-us N] [--pull N] [--max-gap-us N]
 *          [--ramp16] [--compare-wav WAV --compare-at FRAMES] [--dump-pcm PATH]
 *          [--cancel-after-frames N | --cancel-after-ms N] [--media-cancel-all-after-frames N] [--fail-after-calls N]
 *          [--cycles N] [--file-b PATH] [--start-us N (reference)] [--timing preferred|none] [--log PATH]
 * Writes one JSON report (--out); exit code 0 when the run itself completed (the report holds the statuses). */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "gh_plat.h"
#include "bb_media_pcm.h"
#include "bbf/bbf_platform.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define UUID_R "7d1f2a10-0000-4000-8000-00000000a001"
#define UUID_T "7d1f2a10-0000-4000-8000-00000000a002"
#define UUID_C "7d1f2a10-0000-4000-8000-00000000a003"
#define UUID_A "7d1f2a10-0000-4000-8000-00000000a004"

typedef struct opts {
    const char *mode, *media, *runtime, *asr, *packages, *model, *file, *file_b, *out, *asset_sha, *compare_wav, *dump_pcm,
        *timing, *log;
    int64_t range_start, range_end, duration_us, max_gap_us, compare_at, cancel_after_frames, cancel_after_ms,
        media_cancel_after_frames, start_us;
    uint32_t pull;
    int ramp16, fail_after_calls, cycles, adapter_cancel_only;
    int64_t ramp_offset;
} opts;

/* ------------------------------------------------------------------ small JSON writer */
typedef struct jb { char *p; size_t n, cap; } jb;
static void jput(jb *b, const char *s, size_t n) {
    if (b->n + n + 1 > b->cap) {
        b->cap = (b->n + n + 1) * 2 + 4096;
        b->p = (char *)realloc(b->p, b->cap);
    }
    memcpy(b->p + b->n, s, n);
    b->n += n;
    b->p[b->n] = 0;
}
static void jf(jb *b, const char *fmt, ...) {
    char tmp[2048];
    va_list ap;
    int n;
    va_start(ap, fmt);
    n = vsnprintf(tmp, sizeof tmp, fmt, ap);
    va_end(ap);
    if (n > 0) jput(b, tmp, (size_t)(n < (int)sizeof tmp ? n : (int)sizeof tmp - 1));
}
#define JL(b, lit) jput((b), (lit), sizeof(lit) - 1)
static void jstr(jb *b, const char *s) {
    JL(b, "\"");
    for (; s && *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') { char e[2] = { '\\', (char)c }; jput(b, e, 2); }
        else if (c < 0x20) jf(b, "\\u%04x", c);
        else jput(b, (const char *)&c, 1);
    }
    JL(b, "\"");
}

/* ------------------------------------------------------------------ WAV (16 kHz mono s16/f32), streamed */
typedef struct wavr { FILE *f; int fmt; int64_t frames, pos; } wavr;   /* fmt 1 = s16, 3 = f32 */
static int wav_open(wavr *w, const char *path) {
    unsigned char h[12], ck[8];
    memset(w, 0, sizeof *w);
    w->f = fopen(path, "rb");
    if (!w->f || fread(h, 1, 12, w->f) != 12 || memcmp(h, "RIFF", 4) || memcmp(h + 8, "WAVE", 4)) return -1;
    while (fread(ck, 1, 8, w->f) == 8) {
        uint32_t sz = ck[4] | ck[5] << 8 | ck[6] << 16 | (uint32_t)ck[7] << 24;
        if (!memcmp(ck, "fmt ", 4)) {
            unsigned char fm[40];
            if (sz < 16 || sz > 40 || fread(fm, 1, sz, w->f) != sz) return -1;
            {
                int tag = fm[0] | fm[1] << 8, ch = fm[2] | fm[3] << 8, bits = fm[14] | fm[15] << 8;
                uint32_t rate = fm[4] | fm[5] << 8 | fm[6] << 16 | (uint32_t)fm[7] << 24;
                if (tag == 0xFFFE && sz >= 26) tag = fm[24] | fm[25] << 8;
                if (rate != 16000 || ch != 1) return -2;
                w->fmt = (tag == 1 && bits == 16) ? 1 : (tag == 3 && bits == 32) ? 3 : 0;
                if (!w->fmt) return -2;
            }
            if (sz & 1) fseek(w->f, 1, SEEK_CUR);
        } else if (!memcmp(ck, "data", 4)) {
            w->frames = sz / (w->fmt == 1 ? 2 : 4);
            return w->fmt ? 0 : -1;
        } else fseek(w->f, (long)(sz + (sz & 1)), SEEK_CUR);
    }
    return -1;
}
static uint32_t wav_read(wavr *w, float *dst, uint32_t n) {
    uint32_t k, got = 0;
    if (w->pos + n > w->frames) n = (uint32_t)(w->frames - w->pos);
    if (w->fmt == 1) {
        static int16_t tmp[8192];
        while (got < n) {
            uint32_t c = n - got > 8192 ? 8192 : n - got, r = (uint32_t)fread(tmp, 2, c, w->f);
            for (k = 0; k < r; k++) dst[got + k] = (float)tmp[k] / 32768.0f;
            got += r;
            if (r < c) break;
        }
    } else got = (uint32_t)fread(dst, 4, n, w->f);
    w->pos += got;
    return got;
}
static void wav_close(wavr *w) { if (w->f) fclose(w->f); w->f = NULL; }

/* ------------------------------------------------------------------ fault-injecting media@1 table wrapper */
static const bbf_media_v1 *g_real_media;
static bbf_media_v1 g_fault_media;
static int g_fault_after, g_fault_calls;
static int fault_read_audio(bbf_media_reader *r, const bbf_audio_format *w, uint32_t mx, bbf_audio_buffer *out) {
    if (++g_fault_calls > g_fault_after) return BBF_E_IO;
    return g_real_media->read_audio(r, w, mx, out);
}

/* ------------------------------------------------------------------ tap over the pcm source */
typedef struct tap {
    const bbf_pcm_source_v1 *inner;
    bbf_pcm_source_v1 outer;
    int64_t frames, reads, zero_reads_after_end, max_got;
    int ramp16;
    int64_t ramp_first, ramp_offset;           /* media sample index of output sample 0 */
    int64_t ramp_bad, ramp_silence, ramp_first_bad;
    wavr cmp;                     /* compare against a WAV placed at compare_at output frames */
    int cmp_on;
    int64_t cmp_at, cmp_bad, cmp_first_bad, cmp_nonzero_outside;
    FILE *dump;
    double t_first_read, t0;
    volatile int *cancel;
    int64_t cancel_after_frames;
    volatile int64_t *shared_frames;
    int last_rc;
} tap;
static float ramp_val(int64_t idx) { return (float)((idx % 30011) + 1) / 32768.0f; }
static int tap_read(void *ctx, float *dst, uint32_t mx, uint32_t *got) {
    tap *t = (tap *)ctx;
    int rc;
    uint32_t k;
    if (!t->reads) t->t_first_read = gh_now_ms() - t->t0;
    t->reads++;
    rc = t->inner->read(t->inner->ctx, dst, mx, got);
    t->last_rc = rc;
    if (rc != BBF_OK) return rc;
    if (*got > t->max_got) t->max_got = *got;
    if (t->ramp16) {
        for (k = 0; k < *got; k++) {
            float v = dst[k];
            if (v == 0.0f) { t->ramp_silence++; continue; }
            if (v != ramp_val(t->ramp_first + t->frames + k - t->ramp_offset)) {
                if (!t->ramp_bad) t->ramp_first_bad = t->frames + k;
                t->ramp_bad++;
            }
        }
    }
    if (t->cmp_on) {
        static float ref[480000];
        for (k = 0; k < *got;) {
            int64_t p = t->frames + k;
            if (p < t->cmp_at || t->cmp.pos >= t->cmp.frames) {
                if (dst[k] != 0.0f) t->cmp_nonzero_outside++;
                k++;
                continue;
            }
            {
                uint32_t want = *got - k, r, j;
                if ((int64_t)want > t->cmp.frames - t->cmp.pos) want = (uint32_t)(t->cmp.frames - t->cmp.pos);
                r = wav_read(&t->cmp, ref, want);
                if (!r) { k++; continue; }
                for (j = 0; j < r; j++)
                    if (dst[k + j] != ref[j]) {
                        if (!t->cmp_bad) t->cmp_first_bad = p + j;
                        t->cmp_bad++;
                    }
                k += r;
            }
        }
    }
    if (t->dump && *got) fwrite(dst, sizeof(float), *got, t->dump);
    t->frames += *got;
    if (t->shared_frames) *t->shared_frames = t->frames;
    if (t->cancel && t->cancel_after_frames >= 0 && t->frames >= t->cancel_after_frames) *t->cancel = 1;
    return BBF_OK;
}

/* ------------------------------------------------------------------ progress */
typedef struct prog { double t0, t_first_progress; double last; int reports; } prog;
static void on_progress(void *u, double f, const char *stage) {
    prog *p = (prog *)u;
    (void)stage;
    if (f > 0 && p->t_first_progress < 0) p->t_first_progress = gh_now_ms() - p->t0;
    p->last = f;
    p->reports++;
}

/* ------------------------------------------------------------------ one job */
typedef struct job {
    /* in */
    const opts *o;
    const char *file;
    const bbf_media_v1 *media;
    gh_module *mm, *am;
    volatile int cancel, adapter_cancel;   /* adapter_cancel: separate flag seen only by the adapter (test) */
    int64_t cancel_after_frames;
    volatile int64_t frames_now;
    /* out */
    int rc_open_reader, rc_adapter, rc_transcribe;
    char err[1024], adapter_err[256], reader_err[256];
    char *result;
    bb_mpcm_stats st;
    tap tp;
    prog pg;
    double ms_open, ms_adapter, ms_transcribe, ms_total;
    int64_t start_us, total_frames;
    int done;
} job;

static void build_request(char *buf, size_t cap, const opts *o, int64_t total, int64_t start_us) {
    char tot[32], range[96];
    if (total < 0) snprintf(tot, sizeof tot, "null"); else snprintf(tot, sizeof tot, "%lld", (long long)total);
    if (o->range_start >= 0 && o->range_end >= 0)
        snprintf(range, sizeof range, "{\"start_us\":%lld,\"end_us\":%lld}", (long long)o->range_start, (long long)o->range_end);
    else snprintf(range, sizeof range, "null");
    snprintf(buf, cap,
             "{\"schema\":\"blueberry.engine_request.v1\",\"request_id\":\"" UUID_R "\",\"capability\":\"asr@1\","
             "\"operation\":\"transcribe\",\"input\":{\"schema\":\"blueberry.asr_transcribe_request.v1\","
             "\"transcript_id\":\"" UUID_T "\",\"content_id\":\"" UUID_C "\",\"source\":{\"asset_id\":\"" UUID_A "\","
             "\"asset_sha256\":\"%s\",\"audio_stream\":1,\"range_us\":%s},\"audio\":{\"transport\":\"host_pcm_stream\","
             "\"sample_rate\":16000,\"channels\":1,\"sample_format\":\"f32\",\"total_frames\":%s,\"start_us\":%lld},"
             "\"language\":\"fa\",\"model_package_id\":\"%s\",\"word_timing\":\"%s\"},\"deadline_ms\":null}",
             o->asset_sha ? o->asset_sha : "0000000000000000000000000000000000000000000000000000000000000000", range, tot,
             (long long)start_us, o->model, o->timing ? o->timing : "preferred");
}

static void tap_init(tap *t, const opts *o, const bbf_pcm_source_v1 *inner, int64_t first_sample, volatile int *cancel,
                     int64_t cancel_after_frames, volatile int64_t *shared) {
    memset(t, 0, sizeof *t);
    t->inner = inner;
    t->outer = *inner;
    t->outer.read = tap_read;
    t->outer.ctx = t;
    t->ramp16 = o->ramp16;
    t->ramp_first = first_sample;
    t->ramp_offset = o->ramp_offset;
    t->ramp_first_bad = -1;
    t->cmp_first_bad = -1;
    if (o->compare_wav) {
        t->cmp_on = wav_open(&t->cmp, o->compare_wav) == 0;
        t->cmp_at = o->compare_at;
    }
    if (o->dump_pcm) t->dump = fopen(o->dump_pcm, "wb");
    t->cancel = cancel;
    t->cancel_after_frames = cancel_after_frames;
    t->shared_frames = shared;
    t->t0 = gh_now_ms();
}

static void job_run(void *arg) {
    job *j = (job *)arg;
    const opts *o = j->o;
    const bbf_asr_v1 *asr = (const bbf_asr_v1 *)j->am->table;
    bbf_media_reader *r = NULL;
    bb_mpcm *a = NULL;
    bb_mpcm_config c;
    bbf_progress p;
    char *req_local = (char *)malloc(4096);
    double t0 = gh_now_ms(), t1;
    j->rc_adapter = j->rc_transcribe = -1000;
    j->rc_open_reader = j->media->open(j->mm->inst, j->file, 0, &r, j->reader_err, sizeof j->reader_err);
    j->ms_open = gh_now_ms() - t0;
    if (j->rc_open_reader != BBF_OK) goto out;
    bb_mpcm_config_init(&c);
    c.range_start_us = o->range_start;
    c.range_end_us = o->range_end;
    c.duration_us = o->duration_us;
    c.media_pull_frames = o->pull;
    if (o->max_gap_us != -2) c.max_gap_us = o->max_gap_us;
    c.cancel = o->adapter_cancel_only ? &j->adapter_cancel : &j->cancel;
    t1 = gh_now_ms();
    j->rc_adapter = bb_mpcm_open(j->media, r, &c, &a, j->adapter_err, sizeof j->adapter_err);
    j->ms_adapter = gh_now_ms() - t1;
    if (j->rc_adapter != BBF_OK) goto out;
    j->start_us = bb_mpcm_source(a)->start_us;
    j->total_frames = bb_mpcm_source(a)->total_frames;
    {
        bb_mpcm_stats s0;
        bb_mpcm_get_stats(a, &s0);
        tap_init(&j->tp, o, bb_mpcm_source(a), s0.first_sample, o->adapter_cancel_only ? &j->adapter_cancel : &j->cancel,
                 j->cancel_after_frames, &j->frames_now);
    }
    build_request(req_local, 4096, o, j->total_frames, j->start_us);
    memset(&p, 0, sizeof p);
    j->pg.t0 = gh_now_ms();
    j->pg.t_first_progress = -1;
    p.user = &j->pg;
    p.report = on_progress;
    p.cancel = &j->cancel;
    t1 = gh_now_ms();
    j->rc_transcribe = asr->transcribe(j->am->inst, req_local, &j->tp.outer, &p, &j->result, j->err, sizeof j->err);
    j->ms_transcribe = gh_now_ms() - t1;
    if (j->tp.dump) fclose(j->tp.dump);
    wav_close(&j->tp.cmp);
out:
    if (a) { bb_mpcm_get_stats(a, &j->st); bb_mpcm_close(a); }
    if (r) j->media->close(r);
    j->ms_total = gh_now_ms() - t0;
    free(req_local);
    j->done = 1;
}

/* reference: the same request over a clean WAV (no Media, no adapter) */
typedef struct wsrc { wavr w; bbf_pcm_source_v1 src; } wsrc;
static int wsrc_read(void *ctx, float *dst, uint32_t mx, uint32_t *got) {
    wsrc *s = (wsrc *)ctx;
    *got = wav_read(&s->w, dst, mx);
    return BBF_OK;
}

static void report_job(jb *b, const char *name, const job *j, const opts *o) {
    const bb_mpcm_stats *s = &j->st;
    jf(b, "\"%s\":{\"file\":", name);
    jstr(b, j->file);
    jf(b, ",\"rc_open_reader\":%d,\"reader_err\":", j->rc_open_reader);
    jstr(b, j->reader_err);
    jf(b, ",\"rc_adapter\":%d,\"adapter_err\":", j->rc_adapter);
    jstr(b, j->adapter_err);
    jf(b, ",\"rc_transcribe\":%d,\"err\":", j->rc_transcribe);
    jstr(b, j->err);
    jf(b, ",\"start_us\":%lld,\"total_frames_hint\":%lld,", (long long)j->start_us, (long long)j->total_frames);
    jf(b, "\"ms\":{\"open_reader\":%.3f,\"adapter_open\":%.3f,\"transcribe\":%.3f,\"total\":%.3f,\"media_decode\":%.3f,"
          "\"first_read\":%.3f,\"first_progress\":%.3f},",
       j->ms_open, j->ms_adapter, j->ms_transcribe, j->ms_total, (double)s->media_ns / 1e6, j->tp.t_first_read, j->pg.t_first_progress);
    jf(b, "\"adapter\":{\"first_sample\":%lld,\"delivered\":%lld,\"media_frames\":%lld,\"silence_frames\":%lld,\"dropped_frames\":%lld,"
          "\"range_trimmed\":%lld,\"gaps\":%lld,\"overlaps\":%lld,\"nonintegral\":%lld,\"max_gap_frames\":%lld,\"media_calls\":%lld,"
          "\"reads\":%lld,\"max_held_frames\":%u,\"max_media_request\":%u,\"eos\":%d,\"status\":%d,\"buffers_live\":%lld,"
          "\"buffers_released\":%lld},",
       (long long)s->first_sample, (long long)s->delivered, (long long)s->media_frames, (long long)s->silence_frames,
       (long long)s->dropped_frames, (long long)s->range_trimmed, (long long)s->gaps, (long long)s->overlaps, (long long)s->nonintegral,
       (long long)s->max_gap_frames, (long long)s->media_calls, (long long)s->reads, s->max_held_frames, s->max_media_request, s->eos,
       s->status, (long long)s->buffers_live, (long long)s->buffers_released);
    jf(b, "\"engine_reads\":{\"reads\":%lld,\"frames\":%lld,\"max_got\":%lld,\"last_rc\":%d},", (long long)j->tp.reads,
       (long long)j->tp.frames, (long long)j->tp.max_got, j->tp.last_rc);
    if (o->ramp16) jf(b, "\"ramp16\":{\"mismatches\":%lld,\"first_mismatch\":%lld,\"silence\":%lld},", (long long)j->tp.ramp_bad,
                      (long long)j->tp.ramp_first_bad, (long long)j->tp.ramp_silence);
    if (o->compare_wav) jf(b, "\"compare\":{\"opened\":%d,\"ref_frames\":%lld,\"ref_used\":%lld,\"mismatches\":%lld,\"first_mismatch\":%lld,"
                              "\"nonzero_outside\":%lld},", j->tp.cmp_on, (long long)j->tp.cmp.frames, (long long)j->tp.cmp.pos,
                           (long long)j->tp.cmp_bad, (long long)j->tp.cmp_first_bad, (long long)j->tp.cmp_nonzero_outside);
    jf(b, "\"progress_reports\":%d,\"result\":", j->pg.reports);
    if (j->result) jput(b, j->result, strlen(j->result)); else JL(b, "null");
    JL(b, "}");
}

static void mem_json(jb *b, const char *name, const gh_mem *m) {
    jf(b, "\"%s\":{\"working_set\":%lld,\"peak_working_set\":%lld,\"private\":%lld,\"peak_private\":%lld,\"handles\":%lld}", name,
       (long long)m->working_set, (long long)m->peak_working_set, (long long)m->private_bytes, (long long)m->peak_private,
       (long long)m->handles);
}

static int64_t argi(const char *s) { return strtoll(s, NULL, 10); }

int main(int argc, char **argv) {
    opts o;
    jb b = { 0 };
    gh_module mm, am;
    char err[1024] = "";
    int i, rc, pinned = 0, cyc;
    gh_mem m0, m1;
    double t0;
    FILE *logf = NULL;
    memset(&o, 0, sizeof o);
    o.range_start = o.range_end = o.duration_us = -1;
    o.max_gap_us = -2;
    o.cancel_after_frames = o.cancel_after_ms = o.media_cancel_after_frames = -1;
    o.fail_after_calls = -1;
    o.cycles = 1;
    if (argc < 2) { fprintf(stderr, "usage: see source header\n"); return 2; }
    o.mode = argv[1];
    for (i = 2; i + 1 < argc; i += 2) {
        const char *k = argv[i], *v = argv[i + 1];
        if (!strcmp(k, "--media")) o.media = v;
        else if (!strcmp(k, "--runtime")) o.runtime = v;
        else if (!strcmp(k, "--asr")) o.asr = v;
        else if (!strcmp(k, "--packages")) o.packages = v;
        else if (!strcmp(k, "--model")) o.model = v;
        else if (!strcmp(k, "--file")) o.file = v;
        else if (!strcmp(k, "--file-b")) o.file_b = v;
        else if (!strcmp(k, "--out")) o.out = v;
        else if (!strcmp(k, "--asset-sha")) o.asset_sha = v;
        else if (!strcmp(k, "--range")) { o.range_start = argi(v); o.range_end = argi(strchr(v, ':') ? strchr(v, ':') + 1 : "-1"); }
        else if (!strcmp(k, "--duration-us")) o.duration_us = argi(v);
        else if (!strcmp(k, "--pull")) o.pull = (uint32_t)argi(v);
        else if (!strcmp(k, "--max-gap-us")) o.max_gap_us = argi(v);
        else if (!strcmp(k, "--ramp16")) o.ramp16 = (int)argi(v);
        else if (!strcmp(k, "--ramp-offset")) o.ramp_offset = argi(v);
        else if (!strcmp(k, "--compare-wav")) o.compare_wav = v;
        else if (!strcmp(k, "--compare-at")) o.compare_at = argi(v);
        else if (!strcmp(k, "--dump-pcm")) o.dump_pcm = v;
        else if (!strcmp(k, "--cancel-after-frames")) o.cancel_after_frames = argi(v);
        else if (!strcmp(k, "--cancel-after-ms")) o.cancel_after_ms = argi(v);
        else if (!strcmp(k, "--media-cancel-all-after-frames")) o.media_cancel_after_frames = argi(v);
        else if (!strcmp(k, "--fail-after-calls")) o.fail_after_calls = (int)argi(v);
        else if (!strcmp(k, "--cycles")) o.cycles = (int)argi(v);
        else if (!strcmp(k, "--adapter-cancel-only")) o.adapter_cancel_only = (int)argi(v);
        else if (!strcmp(k, "--start-us")) o.start_us = argi(v);
        else if (!strcmp(k, "--timing")) o.timing = v;
        else if (!strcmp(k, "--log")) o.log = v;
        else { fprintf(stderr, "unknown option %s\n", k); return 2; }
    }
    if (!o.out || !o.model || !o.asr || !o.packages) { fprintf(stderr, "missing --out/--model/--asr/--packages\n"); return 2; }
    if (o.log) { logf = fopen(o.log, "a"); gh_set_log(logf); }
    gh_mem_now(&m0);
    jf(&b, "{\"mode\":");
    jstr(&b, o.mode);
    JL(&b, ",");
    mem_json(&b, "mem_start", &m0);

    if (!strcmp(o.mode, "reference")) {
        wsrc ws;
        const bbf_asr_v1 *asr;
        char *res = NULL;
        static char req[4096];
        double ms;
        t0 = gh_now_ms();
        rc = gh_module_load(&am, o.asr, "", o.packages, BBF_CAP_ASR_V1, sizeof(bbf_asr_v1), err, sizeof err);
        jf(&b, ",\"rc_load_asr\":%d,\"ms_load_asr\":%.3f", rc, gh_now_ms() - t0);
        if (rc == BBF_OK) {
            memset(&ws, 0, sizeof ws);
            asr = (const bbf_asr_v1 *)am.table;
            if (!o.file || wav_open(&ws.w, o.file) != 0) { jf(&b, ",\"error\":\"cannot open reference WAV\"}"); goto write; }
            ws.src.abi = BBF_INTEROP_ABI;
            ws.src.size = sizeof ws.src;
            ws.src.total_frames = ws.w.frames;
            ws.src.start_us = o.start_us;
            ws.src.read = wsrc_read;
            ws.src.ctx = &ws;
            build_request(req, sizeof req, &o, ws.w.frames, o.start_us);
            t0 = gh_now_ms();
            rc = asr->transcribe(am.inst, req, &ws.src, NULL, &res, err, sizeof err);
            ms = gh_now_ms() - t0;
            wav_close(&ws.w);
            jf(&b, ",\"rc_transcribe\":%d,\"ms_transcribe\":%.3f,\"frames\":%lld,\"err\":", rc, ms, (long long)ws.w.frames);
            jstr(&b, err);
            JL(&b, ",\"result\":");
            if (res) { jput(&b, res, strlen(res)); asr->free_mem(res); } else JL(&b, "null");
            {
                int sm;
                int ru = gh_module_unload(&am, &sm);
                jf(&b, ",\"rc_unload_asr\":%d", ru);
            }
        } else { JL(&b, ",\"err\":"); jstr(&b, err); }
        JL(&b, "}");
        goto write;
    }

    if (!o.media || !o.runtime || !o.file) { fprintf(stderr, "missing --media/--runtime/--file\n"); return 2; }
    t0 = gh_now_ms();
    rc = gh_runtime_pin(o.runtime, &pinned, err, sizeof err);
    jf(&b, ",\"rc_runtime_pin\":%d,\"runtime_dlls_pinned\":%d,\"ms_runtime_pin\":%.3f", rc, pinned, gh_now_ms() - t0);
    if (rc != BBF_OK) { JL(&b, ",\"err\":"); jstr(&b, err); JL(&b, "}"); goto write; }
    JL(&b, ",\"cycles\":[");
    for (cyc = 0; cyc < o.cycles; cyc++) {
        job ja, jbj;
        memset(&jbj, 0, sizeof jbj);
        gh_thread *ta, *tb = NULL;
        int ua, um, sma = 0, smm = 0, aw_m, aw_a;
        double tl = gh_now_ms(), ms_load_media, ms_load_asr;
        gh_mem mc0, mc1;
        gh_mem_now(&mc0);
        rc = gh_module_load(&mm, o.media, "", o.packages, BBF_CAP_MEDIA_V1, BBF_MEDIA_V1_MIN_SIZE, err, sizeof err);
        ms_load_media = gh_now_ms() - tl;
        if (cyc) JL(&b, ",");
        jf(&b, "{\"cycle\":%d,\"rc_load_media\":%d,\"ms_load_media\":%.3f", cyc, rc, ms_load_media);
        if (rc != BBF_OK) { JL(&b, ",\"err\":"); jstr(&b, err); JL(&b, "}"); break; }
        tl = gh_now_ms();
        rc = gh_module_load(&am, o.asr, "", o.packages, BBF_CAP_ASR_V1, sizeof(bbf_asr_v1), err, sizeof err);
        ms_load_asr = gh_now_ms() - tl;
        jf(&b, ",\"rc_load_asr\":%d,\"ms_load_asr\":%.3f", rc, ms_load_asr);
        if (rc != BBF_OK) { JL(&b, ",\"err\":"); jstr(&b, err); JL(&b, "}"); gh_module_unload(&mm, NULL); break; }
        g_real_media = (const bbf_media_v1 *)mm.table;
        if (o.fail_after_calls >= 0) {
            g_fault_media = *g_real_media;
            g_fault_media.read_audio = fault_read_audio;
            g_fault_after = o.fail_after_calls;
            g_fault_calls = 0;
        }
        memset(&ja, 0, sizeof ja);
        ja.o = &o;
        ja.file = o.file;
        ja.media = o.fail_after_calls >= 0 ? &g_fault_media : g_real_media;
        ja.mm = &mm;
        ja.am = &am;
        ja.cancel_after_frames = o.cancel_after_frames;
        ta = gh_thread_start(job_run, &ja);
        if (!strcmp(o.mode, "concurrent") && o.file_b) {
            memset(&jbj, 0, sizeof jbj);
            jbj.o = &o;
            jbj.file = o.file_b;
            jbj.media = g_real_media;
            jbj.mm = &mm;
            jbj.am = &am;
            jbj.cancel_after_frames = -1;
            tb = gh_thread_start(job_run, &jbj);
        }
        /* main thread: job cancellation by time; media cancel_all (process-wide) by delivered frames */
        {
            double ts = gh_now_ms();
            int cancelled_all = 0;
            while (!ja.done || (tb && !jbj.done)) {
                if (o.cancel_after_ms >= 0 && !ja.cancel && gh_now_ms() - ts >= (double)o.cancel_after_ms) ja.cancel = 1;
                if (o.media_cancel_after_frames >= 0 && !cancelled_all && ja.frames_now >= o.media_cancel_after_frames) {
                    mm.desc->cancel_all(mm.inst);
                    cancelled_all = 1;
                }
                gh_sleep_ms(1);
            }
            jf(&b, ",\"media_cancel_all_called\":%d", cancelled_all);
        }
        gh_thread_join(ta);
        gh_thread_join(tb);
        JL(&b, ",");
        report_job(&b, "job", &ja, &o);
        if (tb) { JL(&b, ","); report_job(&b, "job_b", &jbj, &o); }
        if (ja.result) ((const bbf_asr_v1 *)am.table)->free_mem(ja.result);
        if (tb && jbj.result) ((const bbf_asr_v1 *)am.table)->free_mem(jbj.result);
        gh_mem_now(&mc1);
        {   /* lifecycle accounting: both modules idle once the jobs are over (waits for exiting decode workers) */
            double tw = gh_now_ms();
            while ((mm.desc->active_work(mm.inst) || am.desc->active_work(am.inst)) && gh_now_ms() - tw < 5000) gh_sleep_ms(2);
            aw_m = mm.desc->active_work(mm.inst);
            aw_a = am.desc->active_work(am.inst);
        }
        jf(&b, ",\"active_work_after\":{\"media\":%d,\"asr\":%d}", aw_m, aw_a);
        ua = gh_module_unload(&am, &sma);
        um = gh_module_unload(&mm, &smm);
        jf(&b, ",\"rc_unload_asr\":%d,\"asr_still_mapped\":%d,\"rc_unload_media\":%d,\"media_still_mapped\":%d", ua, sma, um, smm);
        jf(&b, ",\"runtime_still_mapped\":%d,", gh_dll_is_loaded("avutil-60.dll"));
        mem_json(&b, "mem_cycle_start", &mc0);
        JL(&b, ",");
        mem_json(&b, "mem_after_jobs", &mc1);
        JL(&b, "}");
    }
    JL(&b, "]");
    gh_mem_now(&m1);
    JL(&b, ",");
    mem_json(&b, "mem_end", &m1);
    JL(&b, "}");
write:
    {
        FILE *f = fopen(o.out, "wb");
        if (!f) { fprintf(stderr, "cannot write %s\n", o.out); return 3; }
        fwrite(b.p, 1, b.n, f);
        fclose(f);
    }
    if (logf) fclose(logf);
    free(b.p);
    return 0;
}
