/* Provider-independent ASR runtime: plugin discovery, lazy load/unload, jobs, streaming, results. */
#include "bb_asr.h"
#include "bb_asr_plugin.h"
#include "bb_pack.h"
#include "bb_platform.h"
#include "cJSON.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void seterr(bb_asr_error *e, bb_asr_status c, const char *fmt, ...) {
    if (!e) return;
    e->code = c;
    va_list ap; va_start(ap, fmt); vsnprintf(e->message, sizeof e->message, fmt, ap); va_end(ap);
}

typedef struct plugin {
    char path[1024];
    bb_asr_engine_info info;
    void *lib;
    int refs;
    bbp_engine_info_fn engine_info;
    bbp_model_load_fn model_load;
    bbp_model_info_fn model_info;
    bbp_model_free_fn model_free;
    bbp_transcribe_fn transcribe;
    bbp_stream_new_fn stream_new;
    bbp_stream_push_fn stream_push;
    bbp_stream_finish_fn stream_finish;
    bbp_stream_free_fn stream_free;
} plugin;

struct bb_asr_runtime {
    char engines_dir[1024], packs_dir[1024];
    plugin *pl; int n_pl;
    bb_mutex *mu;
};

struct bb_asr_model {
    bb_asr_runtime *rt;
    plugin *p;
    void *h;
    char package_id[128], version[32];
    double load_s;
    bb_mutex *busy;
};

static bb_word_ts_kind ts_kind(const char *s) {
    if (!s) return BB_WORD_TS_NONE;
    if (!strcmp(s, "native")) return BB_WORD_TS_NATIVE;
    if (!strcmp(s, "ctc_aggregated")) return BB_WORD_TS_CTC_AGGREGATED;
    if (!strcmp(s, "token")) return BB_WORD_TS_TOKEN;
    return BB_WORD_TS_NONE;
}
static int jbool(cJSON *o, const char *k) { cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k); return cJSON_IsTrue(v); }
static void jstr(cJSON *o, const char *k, char *out, size_t cap) {
    cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    snprintf(out, cap, "%s", cJSON_IsString(v) ? v->valuestring : "");
}

static int plugin_open(plugin *p, char *err, size_t el) {
    if (p->lib) return 0;
    p->lib = bb_dl_open(p->path, err, el);
    if (!p->lib) return -1;
    bbp_abi_fn abi = (bbp_abi_fn)bb_dl_sym(p->lib, "bbp_abi");
    p->engine_info = (bbp_engine_info_fn)bb_dl_sym(p->lib, "bbp_engine_info");
    p->model_load = (bbp_model_load_fn)bb_dl_sym(p->lib, "bbp_model_load");
    p->model_info = (bbp_model_info_fn)bb_dl_sym(p->lib, "bbp_model_info");
    p->model_free = (bbp_model_free_fn)bb_dl_sym(p->lib, "bbp_model_free");
    p->transcribe = (bbp_transcribe_fn)bb_dl_sym(p->lib, "bbp_transcribe");
    p->stream_new = (bbp_stream_new_fn)bb_dl_sym(p->lib, "bbp_stream_new");
    p->stream_push = (bbp_stream_push_fn)bb_dl_sym(p->lib, "bbp_stream_push");
    p->stream_finish = (bbp_stream_finish_fn)bb_dl_sym(p->lib, "bbp_stream_finish");
    p->stream_free = (bbp_stream_free_fn)bb_dl_sym(p->lib, "bbp_stream_free");
    if (!abi || abi() != BB_ASR_PLUGIN_ABI || !p->engine_info || !p->model_load || !p->model_free || !p->transcribe) {
        snprintf(err, el, "%s: not a Blueberry ASR plugin (ABI %u expected)", p->path, BB_ASR_PLUGIN_ABI);
        bb_dl_close(p->lib); p->lib = NULL;
        return -1;
    }
    return 0;
}
static void plugin_close(plugin *p) { if (p->lib && p->refs == 0) { bb_dl_close(p->lib); p->lib = NULL; } }

static void read_info(plugin *p) {
    cJSON *j = cJSON_Parse(p->engine_info());
    bb_asr_engine_info *i = &p->info;
    jstr(j, "engine", i->id, sizeof i->id);
    jstr(j, "engine_version", i->version, sizeof i->version);
    jstr(j, "runtime", i->runtime, sizeof i->runtime);
    jstr(j, "license", i->license, sizeof i->license);
    cJSON *c = cJSON_GetObjectItemCaseSensitive(j, "caps");
    i->caps.full_file = jbool(c, "full_file"); i->caps.streaming = jbool(c, "streaming");
    i->caps.segment_ts = jbool(c, "segment_ts"); i->caps.confidence = jbool(c, "confidence");
    i->caps.punctuation = jbool(c, "punctuation"); i->caps.cancel = jbool(c, "cancel");
    i->caps.progress = jbool(c, "progress"); i->caps.beam = jbool(c, "beam"); i->caps.threads = jbool(c, "threads");
    cJSON *w = cJSON_GetObjectItemCaseSensitive(c, "word_ts");
    i->caps.word_ts = ts_kind(cJSON_IsString(w) ? w->valuestring : NULL);
    if (!i->caps.streaming || !p->stream_new) i->caps.streaming = 0;
    snprintf(i->library_path, sizeof i->library_path, "%s", p->path);
    int64_t sz = bb_file_size(p->path); i->library_bytes = sz > 0 ? (uint64_t)sz : 0;
    cJSON_Delete(j);
}

static void scan_cb(const char *name, int is_dir, void *u) {
    bb_asr_runtime *rt = (bb_asr_runtime *)u;
    size_t n = strlen(name), e = strlen(BB_DLL_EXT);
    if (is_dir || n <= e || strcmp(name + n - e, BB_DLL_EXT)) return;
    if (strncmp(name, "bb_engine_", 10) && strncmp(name, "libbb_engine_", 13)) return;
    rt->pl = (plugin *)realloc(rt->pl, sizeof(plugin) * (size_t)(rt->n_pl + 1));
    plugin *p = &rt->pl[rt->n_pl]; memset(p, 0, sizeof *p);
    bb_path_join(p->path, sizeof p->path, rt->engines_dir, name);
    char err[512];
    if (plugin_open(p, err, sizeof err)) { fprintf(stderr, "skip engine %s: %s\n", name, err); return; }
    read_info(p);
    plugin_close(p);
    rt->n_pl++;
}

bb_asr_runtime *bb_asr_runtime_new(const char *engines_dir, const char *packs_dir, bb_asr_error *err) {
    if (!engines_dir || !packs_dir) { seterr(err, BB_ASR_E_ARG, "null dir"); return NULL; }
    bb_asr_runtime *rt = (bb_asr_runtime *)calloc(1, sizeof *rt);
    snprintf(rt->engines_dir, sizeof rt->engines_dir, "%s", engines_dir);
    snprintf(rt->packs_dir, sizeof rt->packs_dir, "%s", packs_dir);
    rt->mu = bb_mutex_new();
    bb_dir_list(engines_dir, scan_cb, rt);
    if (err) { err->code = BB_ASR_OK; err->message[0] = 0; }
    return rt;
}
void bb_asr_runtime_free(bb_asr_runtime *rt) {
    if (!rt) return;
    for (int i = 0; i < rt->n_pl; i++) { rt->pl[i].refs = 0; plugin_close(&rt->pl[i]); }
    free(rt->pl); bb_mutex_free(rt->mu); free(rt);
}
int bb_asr_engine_count(bb_asr_runtime *rt) { return rt ? rt->n_pl : 0; }
int bb_asr_engine_get(bb_asr_runtime *rt, int i, bb_asr_engine_info *out) {
    if (!rt || i < 0 || i >= rt->n_pl) return -1;
    *out = rt->pl[i].info; return 0;
}
static plugin *find_pl(bb_asr_runtime *rt, const char *id) {
    for (int i = 0; i < rt->n_pl; i++) if (!strcmp(rt->pl[i].info.id, id)) return &rt->pl[i];
    return NULL;
}
int bb_asr_engine_find(bb_asr_runtime *rt, const char *id, bb_asr_engine_info *out) {
    plugin *p = rt ? find_pl(rt, id) : NULL;
    if (!p) return -1;
    if (out) *out = p->info;
    return 0;
}

bb_asr_model *bb_asr_model_load(bb_asr_runtime *rt, const char *package_id, bb_asr_error *err) {
    if (!rt || !package_id) { seterr(err, BB_ASR_E_ARG, "null argument"); return NULL; }
    double t0 = bb_now();
    bb_pack_installed inst;
    char e[512];
    if (bb_pack_get_installed(rt->packs_dir, package_id, &inst, e, sizeof e)) {
        seterr(err, BB_ASR_E_NOT_FOUND, "package %s not installed: %s", package_id, e); return NULL;
    }
    plugin *p = find_pl(rt, inst.engine);
    if (!p) { seterr(err, BB_ASR_E_NOT_FOUND, "engine '%s' required by %s is not installed", inst.engine, package_id); bb_pack_installed_free(&inst); return NULL; }
    if (inst.engine_abi != BB_ASR_PLUGIN_ABI) { seterr(err, BB_ASR_E_INCOMPATIBLE, "%s needs engine ABI %d", package_id, inst.engine_abi); bb_pack_installed_free(&inst); return NULL; }
    bb_mutex_lock(rt->mu);
    if (plugin_open(p, e, sizeof e)) { bb_mutex_unlock(rt->mu); seterr(err, BB_ASR_E_ENGINE_LOAD, "%s", e); bb_pack_installed_free(&inst); return NULL; }
    p->refs++;
    bb_mutex_unlock(rt->mu);
    e[0] = 0;
    void *h = p->model_load(inst.dir, inst.engine_config_json ? inst.engine_config_json : "{}", e, sizeof e);
    if (!h) {
        bb_mutex_lock(rt->mu); p->refs--; plugin_close(p); bb_mutex_unlock(rt->mu);
        seterr(err, BB_ASR_E_MODEL_LOAD, "%s: %s", package_id, e[0] ? e : "engine refused the model");
        bb_pack_installed_free(&inst);
        return NULL;
    }
    bb_asr_model *m = (bb_asr_model *)calloc(1, sizeof *m);
    m->rt = rt; m->p = p; m->h = h; m->busy = bb_mutex_new();
    snprintf(m->package_id, sizeof m->package_id, "%s", package_id);
    snprintf(m->version, sizeof m->version, "%s", inst.version);
    m->load_s = bb_now() - t0;
    bb_pack_installed_free(&inst);
    if (err) { err->code = BB_ASR_OK; err->message[0] = 0; }
    return m;
}
void bb_asr_model_unload(bb_asr_model *m) {
    if (!m) return;
    bb_mutex_lock(m->busy); /* wait for a running transcription */
    m->p->model_free(m->h);
    bb_mutex_unlock(m->busy);
    bb_mutex_lock(m->rt->mu); m->p->refs--; plugin_close(m->p); bb_mutex_unlock(m->rt->mu);
    bb_mutex_free(m->busy); free(m);
}
const char *bb_asr_model_info_json(bb_asr_model *m) { return m && m->p->model_info ? m->p->model_info(m->h) : "{}"; }
const bb_asr_engine_info *bb_asr_model_engine(bb_asr_model *m) { return m ? &m->p->info : NULL; }
double bb_asr_model_load_seconds(bb_asr_model *m) { return m ? m->load_s : 0; }

/* ------------------------------------------------------------------ results */
static char *dupstr(const char *s) { size_t n = strlen(s); char *d = (char *)malloc(n + 1); memcpy(d, s, n + 1); return d; }

static void add_segment_json(bb_asr_result *r, const char *js) {
    cJSON *j = cJSON_Parse(js);
    if (!j) return;
    cJSON *rep = cJSON_GetObjectItemCaseSensitive(j, "replace");
    if (cJSON_IsTrue(rep)) { /* full-context replacement of all committed words (tinyasr + tinypar) */
        for (int i = 0; i < r->n_segs; i++) {
            free(r->segs[i].text);
            for (int k = 0; k < r->segs[i].n_words; k++) free(r->segs[i].words[k].text);
            free(r->segs[i].words);
        }
        r->n_segs = 0;
    }
    r->segs = (bb_asr_segment *)realloc(r->segs, sizeof(bb_asr_segment) * (size_t)(r->n_segs + 1));
    bb_asr_segment *s = &r->segs[r->n_segs++]; memset(s, 0, sizeof *s);
    cJSON *t = cJSON_GetObjectItemCaseSensitive(j, "text");
    s->text = dupstr(cJSON_IsString(t) ? t->valuestring : "");
    s->start = cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(j, "start"));
    s->end = cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(j, "end"));
    cJSON *ws = cJSON_GetObjectItemCaseSensitive(j, "words");
    if (cJSON_IsArray(ws)) {
        int n = cJSON_GetArraySize(ws);
        s->words = (bb_asr_word *)calloc((size_t)(n ? n : 1), sizeof(bb_asr_word));
        cJSON *w;
        cJSON_ArrayForEach(w, ws) {
            bb_asr_word *o = &s->words[s->n_words++];
            cJSON *wt = cJSON_GetObjectItemCaseSensitive(w, "w");
            o->text = dupstr(cJSON_IsString(wt) ? wt->valuestring : "");
            o->start = cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(w, "s"));
            o->end = cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(w, "e"));
            cJSON *c = cJSON_GetObjectItemCaseSensitive(w, "c");
            if (cJSON_IsNumber(c)) { o->confidence = (float)c->valuedouble; o->has_confidence = 1; }
        }
    }
    cJSON_Delete(j);
}

void bb_asr_result_free(bb_asr_result *r) {
    if (!r) return;
    for (int i = 0; i < r->n_segs; i++) {
        free(r->segs[i].text);
        for (int k = 0; k < r->segs[i].n_words; k++) free(r->segs[i].words[k].text);
        free(r->segs[i].words);
    }
    free(r->segs);
    memset(r, 0, sizeof *r);
}
char *bb_asr_result_text(const bb_asr_result *r) {
    size_t n = 1;
    for (int i = 0; i < r->n_segs; i++) n += strlen(r->segs[i].text) + 1;
    char *o = (char *)malloc(n); o[0] = 0;
    for (int i = 0; i < r->n_segs; i++) {
        if (!r->segs[i].text[0]) continue;
        if (o[0]) strcat(o, " ");
        strcat(o, r->segs[i].text);
    }
    return o;
}

/* ------------------------------------------------------------------ sync transcription */
typedef struct tctx {
    bb_asr_result *res;
    const bb_asr_progress_cb *cb;
    volatile int *cancel;
    volatile double *done, *total;
    bb_mutex *mu;
} tctx;
static int t_abort(void *u) {
    tctx *c = (tctx *)u;
    if (c->cancel && *c->cancel) return 1;
    return c->cb && c->cb->cancelled ? c->cb->cancelled(c->cb->user) : 0;
}
static void t_progress(void *u, double d, double t) {
    tctx *c = (tctx *)u;
    if (c->done) { *c->done = d; *c->total = t; }
    if (c->cb && c->cb->progress) c->cb->progress(c->cb->user, d, t);
}
static void t_segment(void *u, const char *js) {
    tctx *c = (tctx *)u;
    if (c->mu) bb_mutex_lock(c->mu);
    add_segment_json(c->res, js);
    if (c->mu) bb_mutex_unlock(c->mu);
}
static void opts_json(const bb_asr_opts *o, char *out, size_t cap) {
    snprintf(out, cap, "{\"language\":\"%s\",\"beam\":%d,\"threads\":%d}", o && o->language ? o->language : "fa",
             o && o->beam > 0 ? o->beam : 0, o && o->threads > 0 ? o->threads : 1);
    if (o && o->beam <= 0) { /* let the engine choose its default beam: drop the key */
        snprintf(out, cap, "{\"language\":\"%s\",\"threads\":%d}", o->language ? o->language : "fa", o->threads > 0 ? o->threads : 1);
    }
}
static void fill_meta(bb_asr_model *m, bb_asr_result *r, size_t n) {
    r->audio_s = (double)n / 16000.0;
    snprintf(r->engine, sizeof r->engine, "%s", m->p->info.id);
    snprintf(r->package_id, sizeof r->package_id, "%s", m->package_id);
    snprintf(r->package_version, sizeof r->package_version, "%s", m->version);
    r->word_ts = m->p->info.caps.word_ts;
}

static int run_transcribe(bb_asr_model *m, const float *pcm, size_t n, const bb_asr_opts *o, tctx *c, bb_asr_error *err) {
    char oj[256]; opts_json(o, oj, sizeof oj);
    bbp_callbacks cb = {c, t_abort, t_progress, t_segment};
    char e[512] = {0};
    bb_mutex_lock(m->busy);
    double t0 = bb_now();
    int rc = m->p->transcribe(m->h, pcm, n, oj, &cb, e, sizeof e);
    c->res->infer_s = bb_now() - t0;
    bb_mutex_unlock(m->busy);
    fill_meta(m, c->res, n);
    if (rc == 1) { seterr(err, BB_ASR_CANCELLED, "cancelled"); return BB_ASR_CANCELLED; }
    if (rc < 0) { seterr(err, BB_ASR_E_ENGINE, "%s", e[0] ? e : "engine error"); return BB_ASR_E_ENGINE; }
    if (err) { err->code = BB_ASR_OK; err->message[0] = 0; }
    return BB_ASR_OK;
}

int bb_asr_transcribe(bb_asr_model *m, const float *pcm, size_t n, const bb_asr_opts *o,
                      const bb_asr_progress_cb *cb, bb_asr_result *out, bb_asr_error *err) {
    if (!m || !out || (!pcm && n)) { seterr(err, BB_ASR_E_ARG, "null argument"); return BB_ASR_E_ARG; }
    memset(out, 0, sizeof *out);
    tctx c = {out, cb, NULL, NULL, NULL, NULL};
    return run_transcribe(m, pcm, n, o, &c, err);
}

/* ------------------------------------------------------------------ async job */
struct bb_asr_job {
    bb_asr_model *m;
    float *pcm; size_t n;
    bb_asr_opts o; char lang[16];
    bb_asr_result res; bb_asr_error err;
    volatile int cancel, finished, rc;
    volatile double done, total;
    bb_thread *th;
    bb_mutex *mu;
};
static void job_main(void *u) {
    bb_asr_job *j = (bb_asr_job *)u;
    tctx c = {&j->res, NULL, &j->cancel, &j->done, &j->total, j->mu};
    j->rc = run_transcribe(j->m, j->pcm, j->n, &j->o, &c, &j->err);
    j->finished = 1;
}
bb_asr_job *bb_asr_job_start(bb_asr_model *m, const float *pcm, size_t n, const bb_asr_opts *o, bb_asr_error *err) {
    if (!m || (!pcm && n)) { seterr(err, BB_ASR_E_ARG, "null argument"); return NULL; }
    bb_asr_job *j = (bb_asr_job *)calloc(1, sizeof *j);
    j->m = m; j->n = n; j->pcm = (float *)malloc(sizeof(float) * (n ? n : 1));
    if (n) memcpy(j->pcm, pcm, sizeof(float) * n);
    if (o) j->o = *o;
    snprintf(j->lang, sizeof j->lang, "%s", o && o->language ? o->language : "fa");
    j->o.language = j->lang;
    j->total = (double)n / 16000.0;
    j->mu = bb_mutex_new();
    j->th = bb_thread_start(job_main, j);
    if (!j->th) { seterr(err, BB_ASR_E_ENGINE, "cannot start worker thread"); free(j->pcm); bb_mutex_free(j->mu); free(j); return NULL; }
    return j;
}
int bb_asr_job_poll(bb_asr_job *j, double *done_s, double *total_s) {
    if (!j) return 1;
    if (done_s) *done_s = j->done;
    if (total_s) *total_s = j->total;
    return j->finished ? 1 : 0;
}
void bb_asr_job_cancel(bb_asr_job *j) { if (j) j->cancel = 1; }
int bb_asr_job_finish(bb_asr_job *j, bb_asr_result *out, bb_asr_error *err) {
    if (!j) return BB_ASR_E_ARG;
    bb_thread_join(j->th);
    int rc = j->rc;
    if (out) *out = j->res; else bb_asr_result_free(&j->res);
    if (err) *err = j->err;
    free(j->pcm); bb_mutex_free(j->mu); free(j);
    return rc;
}

/* ------------------------------------------------------------------ streaming */
struct bb_asr_stream { bb_asr_model *m; void *h; };
bb_asr_stream *bb_asr_stream_new(bb_asr_model *m, const bb_asr_opts *o, bb_asr_error *err) {
    if (!m) { seterr(err, BB_ASR_E_ARG, "null model"); return NULL; }
    if (!m->p->info.caps.streaming || !m->p->stream_new) { seterr(err, BB_ASR_E_UNSUPPORTED, "engine %s has no streaming", m->p->info.id); return NULL; }
    char oj[256]; opts_json(o, oj, sizeof oj); char e[512] = {0};
    void *h = m->p->stream_new(m->h, oj, e, sizeof e);
    if (!h) { seterr(err, BB_ASR_E_ENGINE, "%s", e); return NULL; }
    bb_asr_stream *s = (bb_asr_stream *)calloc(1, sizeof *s); s->m = m; s->h = h;
    bb_mutex_lock(m->busy);
    return s;
}
int bb_asr_stream_push(bb_asr_stream *s, const float *pcm, size_t n, bb_asr_result *out) {
    tctx c = {out, NULL, NULL, NULL, NULL, NULL};
    bbp_callbacks cb = {&c, t_abort, t_progress, t_segment};
    int rc = s->m->p->stream_push(s->h, pcm, n, &cb);
    fill_meta(s->m, out, 0);
    return rc;
}
int bb_asr_stream_finish(bb_asr_stream *s, bb_asr_result *out) {
    tctx c = {out, NULL, NULL, NULL, NULL, NULL};
    bbp_callbacks cb = {&c, t_abort, t_progress, t_segment};
    int rc = s->m->p->stream_finish(s->h, &cb);
    fill_meta(s->m, out, 0);
    return rc;
}
void bb_asr_stream_free(bb_asr_stream *s) {
    if (!s) return;
    s->m->p->stream_free(s->h);
    bb_mutex_unlock(s->m->busy);
    free(s);
}
