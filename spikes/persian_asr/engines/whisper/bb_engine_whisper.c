/* Blueberry ASR plugin: whisper.cpp v1.9.6 (ggml) - the Phase 01A comparison baseline behind the same plugin ABI.
 * Segment times are Whisper's timestamp tokens; word times are whisper.cpp token timestamps ("token", approximate)
 * aggregated to words at tokens that start with a space. Token probabilities are model posteriors of the decoded
 * token, reported as per-word confidence = mean token p (this is a genuine model output, not calibrated). */
#include "../../include/bb_asr_plugin.h"
#include "whisper.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#define EXPORT __declspec(dllexport)
#else
#define EXPORT __attribute__((visibility("default")))
#endif

typedef struct { struct whisper_context *ctx; char info[512]; } model;

EXPORT uint32_t bbp_abi(void) { return BB_ASR_PLUGIN_ABI; }
EXPORT const char *bbp_engine_info(void) {
    return "{\"engine\":\"whisper.cpp\",\"engine_version\":\"whisper.cpp v1.9.6 (96ec4d9823e9d0211944172da35f9f29134af990), CPU ggml\","
           "\"runtime\":\"c++ (ggml) via C API\",\"abi\":1,\"license\":\"MIT\","
           "\"caps\":{\"full_file\":true,\"streaming\":false,\"segment_ts\":true,\"word_ts\":\"token\",\"confidence\":true,"
           "\"punctuation\":true,\"cancel\":true,\"progress\":true,\"beam\":true,\"threads\":true}}";
}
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
static int cfg_int(const char *js, const char *key, int def) {
    char pat[128]; snprintf(pat, sizeof pat, "\"%s\"", key);
    const char *p = js ? strstr(js, pat) : NULL;
    if (!p) return def;
    p = strchr(p + strlen(pat), ':');
    return p ? atoi(p + 1) : def;
}
static void quiet(enum ggml_log_level l, const char *t, void *u) { (void)l; (void)t; (void)u; }

EXPORT void *bbp_model_load(const char *dir, const char *cfg, char *err, size_t el) {
    char f[256], p[2048];
    cfg_str(cfg, "ggml", f, sizeof f, "model.bin");
    snprintf(p, sizeof p, "%s/%s", dir, f);
    whisper_log_set(quiet, NULL);
    struct whisper_context_params cp = whisper_context_default_params();
    cp.use_gpu = false;
    struct whisper_context *ctx = whisper_init_from_file_with_params(p, cp);
    if (!ctx) { snprintf(err, el, "whisper_init_from_file(%s) failed", p); return NULL; }
    model *m = (model *)calloc(1, sizeof *m); m->ctx = ctx;
    snprintf(m->info, sizeof m->info, "{\"model\":\"%s\",\"languages\":[\"fa\"],\"type\":\"%s\"}", f, whisper_model_type_readable(ctx));
    return m;
}
EXPORT const char *bbp_model_info(void *m) { return m ? ((model *)m)->info : NULL; }
EXPORT void bbp_model_free(void *m) { if (m) { whisper_free(((model *)m)->ctx); free(m); } }

typedef struct { const bbp_callbacks *cb; double total; } uctx;
static bool on_abort(void *u) { uctx *c = (uctx *)u; return c->cb && c->cb->should_abort && c->cb->should_abort(c->cb->user); }
static void on_prog(struct whisper_context *ctx, struct whisper_state *st, int pct, void *u) {
    (void)ctx; (void)st; uctx *c = (uctx *)u;
    if (c->cb && c->cb->on_progress) c->cb->on_progress(c->cb->user, c->total * pct / 100.0, c->total);
}
static void jesc(char *o, size_t cap, size_t *n, const char *s) {
    for (; *s && *n + 8 < cap; s++) {
        unsigned char ch = (unsigned char)*s;
        if (ch == '"' || ch == '\\') { o[(*n)++] = '\\'; o[(*n)++] = (char)ch; }
        else if (ch < 0x20) *n += (size_t)snprintf(o + *n, cap - *n, "\\u%04x", ch);
        else o[(*n)++] = (char)ch;
    }
    o[*n] = 0;
}

EXPORT int bbp_transcribe(void *mv, const float *pcm, size_t n, const char *opts, const bbp_callbacks *cb, char *err, size_t el) {
    model *m = (model *)mv;
    if (!m) { snprintf(err, el, "null model"); return -1; }
    int beam = cfg_int(opts, "beam", 1), threads = cfg_int(opts, "threads", 1);
    char lang[16]; cfg_str(opts, "language", lang, sizeof lang, "fa");
    struct whisper_full_params p = whisper_full_default_params(beam > 1 ? WHISPER_SAMPLING_BEAM_SEARCH : WHISPER_SAMPLING_GREEDY);
    p.n_threads = threads; p.language = lang; p.translate = false; p.print_progress = false; p.print_realtime = false;
    p.print_timestamps = false; p.print_special = false; p.token_timestamps = true; p.no_context = true;
    if (beam > 1) p.beam_search.beam_size = beam;
    uctx u = {cb, n / 16000.0};
    p.abort_callback = on_abort; p.abort_callback_user_data = &u;
    p.progress_callback = on_prog; p.progress_callback_user_data = &u;
    int rc = whisper_full(m->ctx, p, pcm, (int)n);
    if (on_abort(&u)) return 1;
    if (rc != 0) { snprintf(err, el, "whisper_full failed (%d)", rc); return -2; }
    int ns = whisper_full_n_segments(m->ctx);
    whisper_token eot = whisper_token_eot(m->ctx);
    for (int i = 0; i < ns; i++) {
        size_t cap = 1 << 16, o = 0; char *js = (char *)malloc(cap);
        double t0 = whisper_full_get_segment_t0(m->ctx, i) * 0.01, t1 = whisper_full_get_segment_t1(m->ctx, i) * 0.01;
        o += (size_t)snprintf(js + o, cap - o, "{\"start\":%.3f,\"end\":%.3f,\"text\":\"", t0, t1);
        const char *txt = whisper_full_get_segment_text(m->ctx, i);
        while (*txt == ' ') txt++;
        jesc(js, cap, &o, txt);
        o += (size_t)snprintf(js + o, cap - o, "\",\"words\":[");
        /* words: tokens that are not special; a token starting with ' ' opens a word. Byte-level BPE can split one
         * UTF-8 character over tokens, so the word text is accumulated as bytes and emitted at the next boundary. */
        char word[1024]; size_t wl = 0; double ws = 0, we = 0, psum = 0; int pn = 0, nw = 0;
        int nt = whisper_full_n_tokens(m->ctx, i);
        for (int k = 0; k <= nt; k++) {
            const char *tt = NULL; whisper_token_data d; memset(&d, 0, sizeof d);
            if (k < nt) {
                d = whisper_full_get_token_data(m->ctx, i, k);
                if (d.id >= eot) continue; /* special / timestamp tokens */
                tt = whisper_full_get_token_text(m->ctx, i, k);
            }
            if (k == nt || (tt[0] == ' ' && wl > 0)) {
                if (wl > 0) {
                    word[wl] = 0;
                    o += (size_t)snprintf(js + o, cap - o, "%s{\"w\":\"", nw ? "," : "");
                    jesc(js, cap, &o, word);
                    o += (size_t)snprintf(js + o, cap - o, "\",\"s\":%.3f,\"e\":%.3f,\"c\":%.3f}", ws, we, pn ? psum / pn : 0);
                    nw++;
                }
                wl = 0; psum = 0; pn = 0;
                if (k == nt) break;
            }
            const char *q = tt; if (wl == 0) while (*q == ' ') q++;
            if (wl == 0) ws = d.t0 * 0.01;
            we = d.t1 * 0.01;
            size_t ql = strlen(q); if (wl + ql < sizeof word - 1) { memcpy(word + wl, q, ql); wl += ql; }
            psum += d.p; pn++;
        }
        o += (size_t)snprintf(js + o, cap - o, "]}");
        if (cb && cb->on_segment) cb->on_segment(cb->user, js);
        free(js);
    }
    return 0;
}
