/* Media module (bbf_media.dll): thin adapter from the module ABI to the PR #4 media engine (bb_media.c, compiled
 * unchanged from 0aa0039) over the minimal LGPL FFmpeg runtime package (runtime.ffmpeg-min, shared). */
#include "bbf/bbf_module.h"
#include "bbf/bbf_caps.h"
#include "bbf/bbf_core.h"
#include "media/bb_media.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct bbf_module_inst { const bbf_host_api *host; volatile int active; volatile int cancel; int ops; };
static bbf_module_inst *g_inst;   /* the engine has process-wide counters; one instance per load */

static int job_from(const bbf_progress *p, bb_job *j) { memset(j, 0, sizeof *j); return 0; (void)p; }
typedef struct relay { const bbf_progress *p; bb_job *j; } relay;
static int map_rc(int rc) {
    switch (rc) { case BB_OK: return 0; case BB_ERR_CANCELLED: return 1; case BB_ERR_IO: return -2; case BB_ERR_FORMAT: return -4; case BB_ERR_ARG: return -1; default: return -99; }
}
/* bb_job is polled by the engine; a watcher copies the host cancel flag in and the progress out */
typedef struct watch { bb_job *j; const bbf_progress *p; volatile int stop; } watch;
static void watcher(void *u) {
    watch *w = (watch *)u;
    while (!w->stop) {
        if (w->p && w->p->cancel && *w->p->cancel) w->j->cancel = 1;
        if (w->p && w->p->report) w->p->report(w->p->user, w->j->progress, "media");
        bbf_sleep_ms(20);
    }
}
static int with_job(bbf_module_inst *m, const bbf_progress *p, int (*fn)(void *, bb_job *), void *arg, char *err, size_t el) {
    bb_job j; watch w; bbf_thread *t; int rc;
    job_from(p, &j);
    w.j = &j; w.p = p; w.stop = 0;
    bbf_atomic_add(&m->active, 1);
    t = bbf_thread_start(watcher, &w);
    rc = fn(arg, &j);
    w.stop = 1; bbf_thread_join(t);
    bbf_atomic_add(&m->active, -1);
    if (rc && err) snprintf(err, el, "%s: %s", bb_err_name(rc), j.error);
    m->ops++;
    return map_rc(rc);
}

static int probe_json(bbf_module_inst *m, const char *path, char **out, char *err, size_t el) {
    bb_media_info mi; char buf[8192]; int rc;
    bbf_atomic_add(&m->active, 1);
    rc = bb_media_probe(path, &mi, err, el);
    if (!rc) { bb_media_info_json(&mi, buf, sizeof buf); *out = bbf_strdup(buf); }
    bbf_atomic_add(&m->active, -1);
    m->ops++;
    return map_rc(rc);
}
typedef struct xa { const char *src, *dst; int rate; } xa;
static int do_extract(void *a, bb_job *j) { xa *x = (xa *)a; return bb_audio_extract_wav(x->src, x->dst, x->rate, j); }
static int extract_audio_wav(bbf_module_inst *m, const char *src, const char *dst, int rate, const bbf_progress *p, char *err, size_t el) {
    xa x; x.src = src; x.dst = dst; x.rate = rate;
    return with_job(m, p, do_extract, &x, err, el);
}
typedef struct wf { const char *src; float *peaks; int count; } wf;
static int do_wave(void *a, bb_job *j) { wf *x = (wf *)a; return bb_audio_waveform(x->src, x->peaks, x->count, j); }
static int waveform(bbf_module_inst *m, const char *src, float *peaks, int count, const bbf_progress *p, char *err, size_t el) {
    wf x; x.src = src; x.peaks = peaks; x.count = count;
    return with_job(m, p, do_wave, &x, err, el);
}
static int frame_rgba(bbf_module_inst *m, const char *src, int64_t t_us, int max_w, int max_h, uint8_t **rgba, int *w, int *h, char *err, size_t el) {
    bb_decode_opts o; bb_decoder *d; bb_frame f; int rc; size_t sz;
    memset(&o, 0, sizeof o); o.max_width = max_w; o.max_height = max_h; o.apply_rotation = true;
    bbf_atomic_add(&m->active, 1);
    d = bb_decoder_open(src, &o, err, el);
    if (!d) { bbf_atomic_add(&m->active, -1); return -4; }
    rc = bb_decoder_seek(d, t_us);
    if (!rc) rc = bb_decoder_next(d, &f) == 1 ? 0 : -1;
    if (!rc) {
        sz = (size_t)f.width * (size_t)f.height * 4; *rgba = (uint8_t *)malloc(sz);
        { int y; for (y = 0; y < f.height; y++) memcpy(*rgba + (size_t)y * f.width * 4, f.rgba + (size_t)y * f.stride, (size_t)f.width * 4); }
        *w = f.width; *h = f.height;
    }
    bb_decoder_close(d);
    bbf_atomic_add(&m->active, -1);
    m->ops++;
    return rc ? -4 : 0;
}
typedef struct ex { const char *src, *dst, *ass, *fonts; int w, h; } ex;
static int do_export(void *a, bb_job *j) {
    ex *x = (ex *)a; bb_render_desc d; bb_render_result r;
    memset(&d, 0, sizeof d); memset(&r, 0, sizeof r);
    d.src = x->src; d.dst = x->dst; d.ass_path = x->ass; d.fonts_dir = x->fonts; d.out_w = x->w; d.out_h = x->h; d.fit_pad = true;
    return bb_render_export(&d, j, &r);
}
static int export_mp4(bbf_module_inst *m, const char *src, const char *dst, const char *ass, const char *fonts, int w, int h, const bbf_progress *p, char *err, size_t el) {
    ex x; x.src = src; x.dst = dst; x.ass = ass; x.fonts = fonts; x.w = w; x.h = h;
    return with_job(m, p, do_export, &x, err, el);
}
static const char *ffver(bbf_module_inst *m) { (void)m; return bb_ffmpeg_version(); }
static void free_mem(void *p) { free(p); }

static const bbf_media_v1 MEDIA = { 1, sizeof(bbf_media_v1), probe_json, extract_audio_wav, waveform, frame_rgba, ffver, free_mem, export_mp4 };

static int create(const bbf_host_api *host, const char *dir, bbf_module_inst **out, char *err, size_t el) {
    (void)dir;
    if (g_inst) { snprintf(err, el, "media module already instantiated"); return -10; }
    if (!host || host->abi != BBF_MODULE_ABI) { snprintf(err, el, "host ABI mismatch"); return -7; }
    g_inst = (bbf_module_inst *)calloc(1, sizeof *g_inst);
    g_inst->host = host;
    { char msg[256]; snprintf(msg, sizeof msg, "media module ready: %s", bb_ffmpeg_version()); host->log(1, "media", msg); }
    *out = g_inst;
    return 0;
}
static void destroy(bbf_module_inst *m) { if (m == g_inst) g_inst = NULL; free(m); }
static const void *query(bbf_module_inst *m, const char *cap) { (void)m; return !strcmp(cap, BBF_CAP_MEDIA) ? &MEDIA : NULL; }
static int active_work(bbf_module_inst *m) {
    bb_live_counts c; bb_live_get(&c);
    return bbf_atomic_get(&m->active) + c.decoders + c.previews + c.exports + c.graphs;
}
static void cancel_all(bbf_module_inst *m) { m->cancel = 1; }
static void resources(bbf_module_inst *m, bbf_mod_resources *r) {
    bb_live_counts c; bb_live_get(&c);
    r->open_handles = c.decoders + c.previews + c.sources + c.graphs + c.exports;
    r->worker_threads = bbf_atomic_get(&m->active);   /* watcher threads exist only during an operation */
    r->bytes_reserved = 0; r->rendering = 0;
}
static const bbf_module_desc DESC = { BBF_MODULE_ABI, sizeof(bbf_module_desc), "media", "0.1.0", 1, 1,
    BBF_CAP_MEDIA, "", create, destroy, query, active_work, cancel_all, resources };
BBF_MODULE_EXPORT const bbf_module_desc *bbf_module_entry(uint32_t host_abi) { return host_abi == BBF_MODULE_ABI ? &DESC : NULL; }
