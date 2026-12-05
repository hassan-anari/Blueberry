/* Blueberry ASR plugin: Vosk (Kaldi) through libvosk's C API, loaded at run time from an engine-runtime package.
 * libvosk is NOT linked: the plugin opens <packs>/<runtime_package>/<runtime_subdir>/libvosk.(dll|so) when the first
 * model is loaded, so the base application carries no Vosk/Kaldi code (and no 50 MB runtime) until a Vosk pack is
 * installed. Word times and confidences are Vosk's own (lattice word alignment, posterior "conf"). */
#include "../../include/bb_asr_plugin.h"
#include "../../src/bb_platform.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#define EXPORT __declspec(dllexport)
#else
#define EXPORT __attribute__((visibility("default")))
#endif

typedef struct VoskModel VoskModel;
typedef struct VoskRecognizer VoskRecognizer;
static struct {
    void *lib;
    VoskModel *(*model_new)(const char *);
    void (*model_free)(VoskModel *);
    VoskRecognizer *(*rec_new)(VoskModel *, float);
    void (*rec_free)(VoskRecognizer *);
    void (*set_words)(VoskRecognizer *, int);
    int (*accept_f)(VoskRecognizer *, const float *, int);
    const char *(*result)(VoskRecognizer *);
    const char *(*final_result)(VoskRecognizer *);
    void (*set_log_level)(int);
    int refs;
} V;

typedef struct { VoskModel *m; char info[512]; } model;

static int load_runtime(const char *dir, char *err, size_t el) {
    if (V.lib) { V.refs++; return 0; }
    char p[2048];
    bb_path_join(p, sizeof p, dir, "libvosk" BB_DLL_EXT);
    V.lib = bb_dl_open(p, err, el);
    if (!V.lib) return -1;
#define S(f, n) *(void **)&V.f = bb_dl_sym(V.lib, n)
    S(model_new, "vosk_model_new"); S(model_free, "vosk_model_free"); S(rec_new, "vosk_recognizer_new");
    S(rec_free, "vosk_recognizer_free"); S(set_words, "vosk_recognizer_set_words"); S(accept_f, "vosk_recognizer_accept_waveform_f");
    S(result, "vosk_recognizer_result"); S(final_result, "vosk_recognizer_final_result"); S(set_log_level, "vosk_set_log_level");
#undef S
    if (!V.model_new || !V.rec_new || !V.accept_f || !V.final_result) { snprintf(err, el, "%s: missing vosk symbols", p); bb_dl_close(V.lib); V.lib = NULL; return -1; }
    if (V.set_log_level) V.set_log_level(-1);
    V.refs = 1;
    return 0;
}

EXPORT uint32_t bbp_abi(void) { return BB_ASR_PLUGIN_ABI; }
EXPORT const char *bbp_engine_info(void) {
    return "{\"engine\":\"vosk\",\"engine_version\":\"Vosk libvosk 0.3.45 (alphacep/vosk-api release v0.3.45, loaded from engine-runtime pack)\","
           "\"runtime\":\"c++ (Kaldi) via C API\",\"abi\":1,\"license\":\"Apache-2.0\","
           "\"caps\":{\"full_file\":true,\"streaming\":true,\"segment_ts\":true,\"word_ts\":\"native\",\"confidence\":true,"
           "\"punctuation\":false,\"cancel\":true,\"progress\":true,\"beam\":false,\"threads\":false}}";
}

/* tiny extraction of a "key":"value" string from flat JSON config */
static void cfg_str(const char *js, const char *key, char *out, size_t cap, const char *def) {
    char pat[128]; snprintf(pat, sizeof pat, "\"%s\"", key);
    const char *p = js ? strstr(js, pat) : NULL;
    snprintf(out, cap, "%s", def);
    if (!p) return;
    p = strchr(p + strlen(pat), ':'); if (!p) return;
    p = strchr(p, '"'); if (!p) return; p++;
    size_t n = 0; while (p[n] && p[n] != '"' && n + 1 < cap) n++;
    memcpy(out, p, n); out[n] = 0;
}

EXPORT void *bbp_model_load(const char *dir, const char *cfg, char *err, size_t el) {
    char rp[256], rs[256], md[256], rt[2048], sub[1024];
#ifdef _WIN32
    cfg_str(cfg, "runtime_package_windows", rp, sizeof rp, "engine.vosk-runtime-win64");
    cfg_str(cfg, "runtime_subdir_windows", rs, sizeof rs, "vosk-win64-0.3.45");
#else
    cfg_str(cfg, "runtime_package_linux", rp, sizeof rp, "engine.vosk-runtime-linux-aarch64");
    cfg_str(cfg, "runtime_subdir_linux", rs, sizeof rs, "vosk-linux-aarch64-0.3.45");
#endif
    cfg_str(cfg, "model_subdir", md, sizeof md, "");
    char packs[2048]; snprintf(packs, sizeof packs, "%s", dir);
    char *s = strrchr(packs, '/'), *s2 = strrchr(packs, '\\'); if (s2 > s) s = s2; if (s) *s = 0;
    bb_path_join(sub, sizeof sub, packs, rp);
    bb_path_join(rt, sizeof rt, sub, rs);
    if (load_runtime(rt, err, el)) {
        size_t l = strlen(err); snprintf(err + l, el - l, " (install package %s)", rp);
        return NULL;
    }
    char mpath[2048];
    if (md[0]) bb_path_join(mpath, sizeof mpath, dir, md); else snprintf(mpath, sizeof mpath, "%s", dir);
    VoskModel *vm = V.model_new(mpath);
    if (!vm) { snprintf(err, el, "vosk_model_new(%s) failed", mpath); if (--V.refs == 0) { bb_dl_close(V.lib); V.lib = NULL; } return NULL; }
    model *m = (model *)calloc(1, sizeof *m); m->m = vm;
    snprintf(m->info, sizeof m->info, "{\"model\":\"%s\",\"languages\":[\"fa\"],\"runtime_dir\":\"%s\"}", md[0] ? md : "vosk", rs);
    return m;
}
EXPORT const char *bbp_model_info(void *m) { return m ? ((model *)m)->info : NULL; }
EXPORT void bbp_model_free(void *mv) {
    model *m = (model *)mv; if (!m) return;
    V.model_free(m->m); free(m);
    if (--V.refs == 0) { bb_dl_close(V.lib); memset(&V, 0, sizeof V); }
}

/* Vosk result JSON: {"result":[{"conf":1.0,"end":1.2,"start":0.9,"word":"..."}...],"text":"..."}
 * -> Blueberry segment JSON with time offset; no JSON library needed for this fixed shape */
static void emit(const char *res, double off, const bbp_callbacks *cb) {
    const char *p = strstr(res, "\"result\"");
    if (!p) return;
    size_t cap = strlen(res) * 2 + 256; char *o = (char *)malloc(cap), *t = (char *)malloc(cap);
    size_t n = 0, tn = 0; double s0 = -1, e1 = 0; int nw = 0;
    n += (size_t)snprintf(o + n, cap - n, "{\"words\":[");
    t[0] = 0;
    for (;;) {
        const char *b = strchr(p, '{'); if (!b) break;
        const char *e = strchr(b, '}'); if (!e) break;
        double conf = 0, st = 0, en = 0; char w[512] = {0};
        const char *q;
        if ((q = strstr(b, "\"conf\"")) && q < e) conf = atof(strchr(q, ':') + 1);
        if ((q = strstr(b, "\"start\"")) && q < e) st = atof(strchr(q, ':') + 1);
        if ((q = strstr(b, "\"end\"")) && q < e) en = atof(strchr(q, ':') + 1);
        if ((q = strstr(b, "\"word\"")) && q < e) { q = strchr(strchr(q, ':'), '"') + 1; size_t k = 0; while (q[k] && q[k] != '"' && k + 1 < sizeof w) { w[k] = q[k]; k++; } w[k] = 0; }
        st += off; en += off;
        if (s0 < 0) s0 = st;
        e1 = en;
        n += (size_t)snprintf(o + n, cap - n, "%s{\"w\":\"%s\",\"s\":%.3f,\"e\":%.3f,\"c\":%.3f}", nw ? "," : "", w, st, en, conf);
        tn += (size_t)snprintf(t + tn, cap - tn, "%s%s", nw ? " " : "", w);
        nw++;
        p = e + 1;
        if (*p == ']' || (*p == ',' && p[1] != '{' && p[1] != ' ')) { /* end of array */ }
        const char *close = strchr(p, ']'), *nextb = strchr(p, '{');
        if (!nextb || (close && close < nextb)) break;
    }
    if (nw) {
        n += (size_t)snprintf(o + n, cap - n, "],\"start\":%.3f,\"end\":%.3f,\"text\":\"%s\"}", s0, e1, t);
        if (cb && cb->on_segment) cb->on_segment(cb->user, o);
    }
    free(o); free(t);
}

static int run(VoskRecognizer *r, const float *pcm, size_t n, const bbp_callbacks *cb, double total) {
    const size_t chunk = 8000; /* 0.5 s */
    float *buf = (float *)malloc(sizeof(float) * chunk);
    for (size_t i = 0; i < n; i += chunk) {
        if (cb && cb->should_abort && cb->should_abort(cb->user)) { free(buf); return 1; }
        size_t k = n - i < chunk ? n - i : chunk;
        for (size_t j = 0; j < k; j++) buf[j] = pcm[i + j] * 32768.0f; /* libvosk float API expects 16-bit scale */
        if (V.accept_f(r, buf, (int)k)) emit(V.result(r), 0, cb);
        if (cb && cb->on_progress) cb->on_progress(cb->user, (i + k) / 16000.0, total);
    }
    free(buf);
    return 0;
}

EXPORT int bbp_transcribe(void *mv, const float *pcm, size_t n, const char *opts, const bbp_callbacks *cb, char *err, size_t el) {
    (void)opts;
    model *m = (model *)mv;
    if (!m) { snprintf(err, el, "null model"); return -1; }
    VoskRecognizer *r = V.rec_new(m->m, 16000.0f);
    if (!r) { snprintf(err, el, "vosk_recognizer_new failed"); return -2; }
    V.set_words(r, 1);
    int rc = run(r, pcm, n, cb, n / 16000.0);
    if (rc == 0) emit(V.final_result(r), 0, cb);
    V.rec_free(r);
    return rc;
}

typedef struct { VoskRecognizer *r; } stream;
EXPORT void *bbp_stream_new(void *mv, const char *opts, char *err, size_t el) {
    (void)opts; model *m = (model *)mv;
    if (!m) { snprintf(err, el, "null model"); return NULL; }
    stream *s = (stream *)calloc(1, sizeof *s);
    s->r = V.rec_new(m->m, 16000.0f); V.set_words(s->r, 1);
    return s;
}
EXPORT int bbp_stream_push(void *sv, const float *pcm, size_t n, const bbp_callbacks *cb) { return sv ? run(((stream *)sv)->r, pcm, n, cb, 0) : -1; }
EXPORT int bbp_stream_finish(void *sv, const bbp_callbacks *cb) { if (!sv) return -1; emit(V.final_result(((stream *)sv)->r), 0, cb); return 0; }
EXPORT void bbp_stream_free(void *sv) { if (!sv) return; V.rec_free(((stream *)sv)->r); free(sv); }
