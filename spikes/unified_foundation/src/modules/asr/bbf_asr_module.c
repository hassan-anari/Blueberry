/* ASR module (bbf_asr.dll): adapter from the module ABI to the PR #7 provider-independent ASR runtime
 * (bb_asr_core.c, bb_pack.c, bb_audio.c ... compiled unchanged from 03a0212). The tinyasr engine plugin
 * (bb_engine_tinyasr.dll) is its own package (engine.tinyasr), the Persian model is a model package.
 *
 * Shared-FFmpeg change: PR #7 converted non-WAV input by running ffmpeg.exe from an 81 MB generic FFmpeg pack.
 * Here non-WAV input is decoded in-process through the media@1 capability (minimal FFmpeg, PR #4), so no second
 * FFmpeg is installed. bb_audio_load16k is called with ffmpeg=NULL (WAV path only). */
#include "bbf/bbf_module.h"
#include "bbf/bbf_caps.h"
#include "bb_asr.h"
#include "bb_audio.h"
#include "bb_platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>

/* active-work counter is touched by host job threads (transcribe) and read by the registry on the UI thread */
#if defined(_MSC_VER)
#include <intrin.h>
#define ACT_ADD(p, v) _InterlockedExchangeAdd((volatile long *)(p), (long)(v))
#define ACT_GET(p) _InterlockedExchangeAdd((volatile long *)(p), 0L)
#else
#define ACT_ADD(p, v) __atomic_fetch_add((p), (v), __ATOMIC_SEQ_CST)
#define ACT_GET(p) __atomic_load_n((p), __ATOMIC_SEQ_CST)
#endif
struct bbf_module_inst {
    const bbf_host_api *host;
    bb_asr_runtime *rt; bb_asr_model *model;
    char engine_dir[1024], model_dir[1024], info[2048];
    long active;                         /* atomic: transcriptions in flight */
    const bbf_media_v1 *media;          /* resolved lazily through the host */
    bbf_module_inst *media_inst;
};

static void lg(bbf_module_inst *m, int lv, const char *fmt, ...) {
    char b[600]; va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof b, fmt, ap); va_end(ap);
    m->host->log(lv, "asr", b);
}
static int load_model(bbf_module_inst *m, const char *engine_dir, const char *model_dir, char *err, size_t el) {
    bb_asr_error e; char parent[1024], base[256]; const char *s; size_t n;
    if (m->model) { bb_asr_model_unload(m->model); m->model = NULL; }
    if (m->rt) { bb_asr_runtime_free(m->rt); m->rt = NULL; }
    /* PR #7 runtime layout: <packs_dir>/<package_id>/bbpack.json. The unified store keeps <id>/<version>/ and writes the
     * bbpack.json view at install, so packs_dir = <store>/<id> and the PR #7 "package id" is the version folder. */
    s = strrchr(model_dir, '/'); { const char *s2 = strrchr(model_dir, '\\'); if (s2 > s) s = s2; }
    if (!s) { snprintf(err, el, "bad model dir"); return -1; }
    n = (size_t)(s - model_dir); if (n >= sizeof parent) n = sizeof parent - 1;
    memcpy(parent, model_dir, n); parent[n] = 0; snprintf(base, sizeof base, "%s", s + 1);
    m->rt = bb_asr_runtime_new(engine_dir, parent, &e);
    if (!m->rt || bb_asr_engine_count(m->rt) == 0) { snprintf(err, el, "no ASR engine plugin in %s", engine_dir); return -3; }
    m->model = bb_asr_model_load(m->rt, base, &e);
    if (!m->model) { snprintf(err, el, "%s", e.message); return -4; }
    snprintf(m->engine_dir, sizeof m->engine_dir, "%s", engine_dir); snprintf(m->model_dir, sizeof m->model_dir, "%s", model_dir);
    { const bb_asr_engine_info *ei = bb_asr_model_engine(m->model);
      snprintf(m->info, sizeof m->info, "{\"engine\":\"%s\",\"version\":\"%s\",\"license\":\"%s\",\"library_bytes\":%llu,\"model_load_s\":%.3f,\"model\":%s}",
               ei->id, ei->version, ei->license, (unsigned long long)ei->library_bytes, bb_asr_model_load_seconds(m->model), bb_asr_model_info_json(m->model)); }
    lg(m, 1, "model loaded from %s (%.2f s)", model_dir, bb_asr_model_load_seconds(m->model));
    /* Resolve media@1 here, on the host (UI) thread: the registry is a main-thread object, so transcribe() (which
     * runs on a host job thread) must not call host->require. Unavailable media = WAV-only, reported per file. */
    if (!m->media) m->media = (const bbf_media_v1 *)m->host->require("asr", BBF_CAP_MEDIA, &m->media_inst);
    return 0;
}
static void unload_model(bbf_module_inst *m) {
    if (m->model) { bb_asr_model_unload(m->model); m->model = NULL; }   /* unloads the engine DLL when unused */
    if (m->rt) { bb_asr_runtime_free(m->rt); m->rt = NULL; }
    m->info[0] = 0;
}
static int model_loaded(bbf_module_inst *m) { return m->model != NULL; }

typedef struct pctx { const bbf_progress *p; } pctx;
static void on_prog(void *u, double d, double t) { pctx *c = (pctx *)u; if (c->p && c->p->report && t > 0) c->p->report(c->p->user, 0.1 + 0.9 * d / t, "transcribe"); }
static int on_cancel(void *u) { pctx *c = (pctx *)u; return c->p && c->p->cancel && *c->p->cancel; }
static int ends_with(const char *s, const char *e) { size_t a = strlen(s), b = strlen(e); return a >= b && !strcmp(s + a - b, e); }

static void json_str(char **o, size_t *u, size_t *cap, const char *s) {
    size_t need = strlen(s) * 6 + 4;
    if (*u + need >= *cap) { *cap = (*cap + need) * 2; *o = (char *)realloc(*o, *cap); }
    (*o)[(*u)++] = '"';
    for (; *s; s++) {
        unsigned char ch = (unsigned char)*s;
        if (ch == '"' || ch == '\\') { (*o)[(*u)++] = '\\'; (*o)[(*u)++] = (char)ch; }
        else if (ch < 0x20) { *u += (size_t)sprintf(*o + *u, "\\u%04x", ch); }
        else (*o)[(*u)++] = (char)ch;
    }
    (*o)[(*u)++] = '"'; (*o)[*u] = 0;
}
static void app(char **o, size_t *u, size_t *cap, const char *fmt, ...) {
    va_list ap; int n;
    for (;;) {
        va_start(ap, fmt); n = vsnprintf(*o + *u, *cap - *u, fmt, ap); va_end(ap);
        if (n >= 0 && (size_t)n < *cap - *u) { *u += (size_t)n; return; }
        *cap = *cap * 2 + (size_t)(n > 0 ? n : 256); *o = (char *)realloc(*o, *cap);
    }
}
static const char *tsname(bb_word_ts_kind k) { switch (k) { case BB_WORD_TS_NATIVE: return "native"; case BB_WORD_TS_CTC_AGGREGATED: return "ctc_aggregated"; case BB_WORD_TS_TOKEN: return "token"; default: return "none"; } }

static int transcribe(bbf_module_inst *m, const char *media_path, const char *language, int beam, int threads, const bbf_progress *p,
                      char **json_out, char *err, size_t el) {
    float *pcm = NULL; size_t n = 0; char wav[1200]; int rc, i, k; bb_asr_opts o; bb_asr_result r; bb_asr_error e; pctx c;
    bb_asr_progress_cb cb; char *out; size_t u = 0, cap = 4096;
    if (!m->model) { snprintf(err, el, "no model loaded"); return -11; }
    ACT_ADD(&m->active, 1);
    wav[0] = 0;
    if (!ends_with(media_path, ".wav") && !ends_with(media_path, ".WAV")) {
        if (!m->media) { ACT_ADD(&m->active, -1); snprintf(err, el, "this file needs the media module (shared minimal FFmpeg) to extract audio; install it"); return -8; }
        snprintf(wav, sizeof wav, "%s%casr_%p_%lld.wav", m->host->path(5 /* BBF_ROOT_TEMP */), BB_SEP, (void *)m, (long long)(bb_now() * 1000));
        if (p && p->report) p->report(p->user, 0.02, "extract audio");
        rc = m->media->extract_audio_wav(m->media_inst, media_path, wav, 16000, p, err, el);
        if (rc) { ACT_ADD(&m->active, -1); remove(wav); return rc; }
    }
    rc = bb_audio_load16k(wav[0] ? wav : media_path, NULL, m->host->path(5), &pcm, &n, err, el);
    if (wav[0]) remove(wav);
    if (rc) { ACT_ADD(&m->active, -1); return -2; }
    memset(&o, 0, sizeof o); o.language = language ? language : "fa"; o.beam = beam; o.threads = threads;
    c.p = p; cb.user = &c; cb.progress = on_prog; cb.cancelled = on_cancel;
    memset(&r, 0, sizeof r);
    rc = bb_asr_transcribe(m->model, pcm, n, &o, &cb, &r, &e);
    free(pcm);
    if (rc == BB_ASR_CANCELLED) { bb_asr_result_free(&r); ACT_ADD(&m->active, -1); snprintf(err, el, "cancelled"); return 1; }
    if (rc) { bb_asr_result_free(&r); ACT_ADD(&m->active, -1); snprintf(err, el, "%s", e.message); return -8; }
    out = (char *)malloc(cap); out[0] = 0;
    app(&out, &u, &cap, "{\"engine\":"); json_str(&out, &u, &cap, r.engine);
    app(&out, &u, &cap, ",\"package_id\":"); json_str(&out, &u, &cap, r.package_id);
    app(&out, &u, &cap, ",\"package_version\":"); json_str(&out, &u, &cap, r.package_version);
    app(&out, &u, &cap, ",\"word_ts\":\"%s\",\"audio_s\":%.3f,\"infer_s\":%.3f,\"segments\":[", tsname(r.word_ts), r.audio_s, r.infer_s);
    for (i = 0; i < r.n_segs; i++) {
        bb_asr_segment *s = &r.segs[i];
        app(&out, &u, &cap, "%s{\"start_us\":%lld,\"end_us\":%lld,\"text\":", i ? "," : "", (long long)(s->start * 1e6), (long long)(s->end * 1e6));
        json_str(&out, &u, &cap, s->text ? s->text : "");
        app(&out, &u, &cap, ",\"words\":[");
        for (k = 0; k < s->n_words; k++) {
            app(&out, &u, &cap, "%s{\"start_us\":%lld,\"end_us\":%lld,\"text\":", k ? "," : "", (long long)(s->words[k].start * 1e6), (long long)(s->words[k].end * 1e6));
            json_str(&out, &u, &cap, s->words[k].text ? s->words[k].text : "");
            app(&out, &u, &cap, "}");
        }
        app(&out, &u, &cap, "]}");
    }
    app(&out, &u, &cap, "]}");
    bb_asr_result_free(&r);
    *json_out = out;
    ACT_ADD(&m->active, -1);
    return 0;
}
static const char *engine_info(bbf_module_inst *m) { return m->info[0] ? m->info : "{}"; }
static void free_mem(void *p) { free(p); }
static const bbf_asr_v1 ASR = { 1, sizeof(bbf_asr_v1), load_model, unload_model, model_loaded, transcribe, engine_info, free_mem };

static int create(const bbf_host_api *host, const char *dir, bbf_module_inst **out, char *err, size_t el) {
    bbf_module_inst *m;
    (void)dir;
    if (!host || host->abi != BBF_MODULE_ABI) { snprintf(err, el, "host ABI mismatch"); return -7; }
    m = (bbf_module_inst *)calloc(1, sizeof *m);
    m->host = host;
    *out = m;
    return 0;
}
static void destroy(bbf_module_inst *m) { unload_model(m); free(m); }
static const void *query(bbf_module_inst *m, const char *cap) { (void)m; return !strcmp(cap, BBF_CAP_ASR) ? &ASR : NULL; }
static int active_work(bbf_module_inst *m) { return (int)ACT_GET(&m->active); }
static void cancel_all(bbf_module_inst *m) { (void)m; /* transcriptions run on host jobs whose cancel flag is the progress->cancel */ }
static void resources(bbf_module_inst *m, bbf_mod_resources *r) {
    r->open_handles = (m->rt ? 1 : 0) + (m->model ? 1 : 0);
    r->worker_threads = 0;   /* inference runs on the host job thread; the engine's own threads exist only inside transcribe() */
    r->bytes_reserved = 0;
    r->rendering = ACT_GET(&m->active) > 0;
}
static const bbf_module_desc DESC = { BBF_MODULE_ABI, sizeof(bbf_module_desc), "asr", "0.1.0", 1, 1,
    BBF_CAP_ASR, BBF_CAP_MEDIA, create, destroy, query, active_work, cancel_all, resources };
BBF_MODULE_EXPORT const bbf_module_desc *bbf_module_entry(uint32_t host_abi) { return host_abi == BBF_MODULE_ABI ? &DESC : NULL; }
