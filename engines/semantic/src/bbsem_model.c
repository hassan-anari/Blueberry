/* J3: optional ShenavaSanj provider: model discovery and compatibility checks, tokenizer loading, provider plugin
 * (Tract INT8 provisional; the ORT plugin is a bounded TB-016 comparison build only), windowed inference with
 * token-to-word alignment, score projection onto original word indices, cancellation and safe unload.
 *
 * Provider plugin ABI ("bbss", component-private; PR #8 ABI 1 plus optional ABI 2 interrupt):
 *   int   bbss_abi_version(void)                              -> 1 or 2
 *   const char *bbss_info(void)
 *   void *bbss_open(const char *onnx, int threads, char *err, int errlen)
 *   int   bbss_run(void *h, const int64_t *ids, int n, float *scores, char *err, int errlen)  0 ok, 3 interrupted
 *   void  bbss_close(void *h)
 *   void  bbss_interrupt(void *h)         ABI 2: any thread; makes an in-flight bbss_run return 3 promptly
 *   void  bbss_clear_interrupt(void *h)   ABI 2
 * Inference on one loaded model is serialised (one bbss_run in flight) to bound memory; the plugin's own intra-op
 * threads give parallelism. Tokenisation happens here (bbsem_wordpiece), never in the plugin. */
#include "bbsem_internal.h"
#include "bbsem_pins.h"
#include "bbsem_sha256.h"
#include "cJSON.h"
#include <stdlib.h>
#include <string.h>

typedef int (*abi_fn)(void);
typedef const char *(*info_fn)(void);
typedef void *(*open_fn)(const char *, int, char *, int);
typedef int (*run_fn)(void *, const int64_t *, int, float *, char *, int);
typedef void (*close_fn)(void *);
typedef void (*intr_fn)(void *);

struct bbsem_model {
    void *lib, *h;
    int abi;
    run_fn run; close_fn close; intr_fn interrupt, clear_interrupt;
    bbsem_wordpiece *wp;
    bbsem_mutex *run_mu;     /* serialises inference */
    bbsem_mutex *state_mu;   /* guards running_cancel */
    bbsem_cancel *running_cancel;
    double load_ms, verify_ms, runtime_ms;
    char info[256], variant[16], onnx_sha[65], vocab_sha[65], plugin_path_info[16];
    bbsem_provenance prov;
};

static int safe_name(const char *s) {
    size_t i, n;
    if (!s || !(n = strlen(s)) || n > 128) return 0;
    if (!strcmp(s, ".") || !strcmp(s, "..")) return 0;
    for (i = 0; i < n; i++) {
        char c = s[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-')) return 0;
    }
    return s[0] != '.';
}
static void join(char *out, size_t cap, const char *dir, const char *name) {
    size_t n = strlen(dir);
    int sep = n && (dir[n - 1] == '/' || dir[n - 1] == '\\');
    snprintf(out, cap, "%s%s%s", dir, sep ? "" : "/", name);
}

typedef struct { char name[160]; char sha[65]; int64_t bytes; } file_ent;

static const char *jstr(const cJSON *o, const char *k) { const cJSON *x = cJSON_GetObjectItemCaseSensitive(o, k); return cJSON_IsString(x) ? x->valuestring : ""; }

/* descriptor -> onnx/vocab entries; all identity checks against the frozen pins */
static int read_descriptor(const char *dir, file_ent *onnx, file_ent *vocab, char *variant, bbsem_err *e) {
    char path[4096]; size_t len; char *js; cJSON *root; const cJSON *x, *files, *f; int rc = BBSEM_E_INCOMPATIBLE;
    const char *expect_onnx;
    join(path, sizeof path, dir, BBSEM_DESCRIPTOR_NAME);
    js = bbsem_read_file(path, &len, 1u << 20);
    if (!js) { bbsem_seterr(e, BBSEM_E_MISSING, "model descriptor %s not found", BBSEM_DESCRIPTOR_NAME); return BBSEM_E_MISSING; }
    root = cJSON_ParseWithLength(js, len);
    free(js);
    if (!root) { bbsem_seterr(e, BBSEM_E_CORRUPT, "model descriptor is not valid JSON"); return BBSEM_E_CORRUPT; }
#define STR(k) jstr(root, k)
    if (strcmp(STR("schema"), BBSEM_DESCRIPTOR_SCHEMA)) { bbsem_seterr(e, rc, "descriptor schema is not %s", BBSEM_DESCRIPTOR_SCHEMA); goto out; }
    if (strcmp(STR("model_id"), BBSEM_PIN_MODEL_ID) || strcmp(STR("repo"), BBSEM_PIN_REPO) || strcmp(STR("revision"), BBSEM_PIN_REVISION)) {
        bbsem_seterr(e, rc, "model identity %s %s@%s is not the frozen %s@%s", STR("model_id"), STR("repo"), STR("revision"), BBSEM_PIN_REPO, BBSEM_PIN_REVISION); goto out; }
    snprintf(variant, 16, "%s", STR("variant"));
    if (!strcmp(variant, "int8")) expect_onnx = BBSEM_PIN_INT8_SHA256;
    else if (!strcmp(variant, "fp32")) expect_onnx = BBSEM_PIN_FP32_SHA256;
    else { bbsem_seterr(e, rc, "model variant '%s' not supported (int8, fp32)", variant); goto out; }
    x = cJSON_GetObjectItemCaseSensitive(root, "tokenizer");
    if (!cJSON_IsObject(x) || !cJSON_IsNumber(cJSON_GetObjectItemCaseSensitive(x, "max_len")) ||
        cJSON_GetObjectItemCaseSensitive(x, "max_len")->valueint != BBSEM_MAX_LEN) { bbsem_seterr(e, rc, "tokenizer max_len must be %d", BBSEM_MAX_LEN); goto out; }
    files = cJSON_GetObjectItemCaseSensitive(root, "files");
    if (!cJSON_IsArray(files)) { bbsem_seterr(e, BBSEM_E_CORRUPT, "descriptor files missing"); rc = BBSEM_E_CORRUPT; goto out; }
    memset(onnx, 0, sizeof *onnx); memset(vocab, 0, sizeof *vocab);
    cJSON_ArrayForEach(f, files) {
        const cJSON *role = cJSON_GetObjectItemCaseSensitive(f, "role"), *nm = cJSON_GetObjectItemCaseSensitive(f, "name"),
                    *sh = cJSON_GetObjectItemCaseSensitive(f, "sha256"), *by = cJSON_GetObjectItemCaseSensitive(f, "bytes");
        file_ent *t;
        if (!cJSON_IsString(role) || !cJSON_IsString(nm) || !cJSON_IsString(sh) || !cJSON_IsNumber(by)) { bbsem_seterr(e, BBSEM_E_CORRUPT, "descriptor file entry malformed"); rc = BBSEM_E_CORRUPT; goto out; }
        if (!strcmp(role->valuestring, "onnx")) t = onnx; else if (!strcmp(role->valuestring, "vocab")) t = vocab; else continue;
        if (!safe_name(nm->valuestring)) { bbsem_seterr(e, BBSEM_E_CORRUPT, "unsafe file name in descriptor"); rc = BBSEM_E_CORRUPT; goto out; }
        if (t->name[0]) { bbsem_seterr(e, BBSEM_E_CORRUPT, "duplicate %s entry", role->valuestring); rc = BBSEM_E_CORRUPT; goto out; }
        snprintf(t->name, sizeof t->name, "%s", nm->valuestring);
        snprintf(t->sha, sizeof t->sha, "%s", sh->valuestring);
        t->bytes = (int64_t)by->valuedouble;
    }
    if (!onnx->name[0] || !vocab->name[0]) { bbsem_seterr(e, BBSEM_E_CORRUPT, "descriptor lacks onnx or vocab file"); rc = BBSEM_E_CORRUPT; goto out; }
    if (strcmp(onnx->sha, expect_onnx)) { bbsem_seterr(e, rc, "%s ONNX sha256 %s is not the pinned %s", variant, onnx->sha, expect_onnx); goto out; }
    if (strcmp(vocab->sha, BBSEM_PIN_VOCAB_SHA256) || vocab->bytes != BBSEM_PIN_VOCAB_BYTES) { bbsem_seterr(e, rc, "vocab identity is not the pinned tokenizer"); goto out; }
    rc = BBSEM_OK;
#undef STR
out:
    cJSON_Delete(root);
    return rc;
}

static int verify_file(const char *dir, const file_ent *f, bbsem_cancel *cancel, bbsem_err *e) {
    char path[4096], hex[65]; int64_t sz; int r;
    join(path, sizeof path, dir, f->name);
    sz = bbsem_file_size(path);
    if (sz < 0) { bbsem_seterr(e, BBSEM_E_MISSING, "model file %s missing (incomplete package)", f->name); return BBSEM_E_MISSING; }
    if (sz != f->bytes) { bbsem_seterr(e, BBSEM_E_CORRUPT, "model file %s has %lld bytes, descriptor says %lld (incomplete or corrupt)", f->name, (long long)sz, (long long)f->bytes); return BBSEM_E_CORRUPT; }
    r = bbsem_sha256_file(path, hex, cancel ? &cancel->flag : NULL);
    if (r == -2) { bbsem_seterr(e, BBSEM_E_CANCELLED, "cancelled while verifying %s", f->name); return BBSEM_E_CANCELLED; }
    if (r) { bbsem_seterr(e, BBSEM_E_IO, "cannot read %s", f->name); return BBSEM_E_IO; }
    if (strcmp(hex, f->sha)) { bbsem_seterr(e, BBSEM_E_CORRUPT, "model file %s sha256 mismatch (corrupt)", f->name); return BBSEM_E_CORRUPT; }
    return BBSEM_OK;
}

int bbsem_model_open(const bbsem_model_spec *spec, bbsem_cancel *cancel, bbsem_model **out, bbsem_err *e) {
    file_ent onnx, vocab; char variant[16] = {0}, path[4096], err[512] = {0};
    bbsem_model *m; double t0 = bbsem_now(), t1; int rc, threads;
    abi_fn abi; info_fn inf; open_fn op;
    *out = NULL;
    if (!spec || !spec->model_dir || !spec->model_dir[0]) { bbsem_seterr(e, BBSEM_E_MISSING, "no semantic model installed"); return BBSEM_E_MISSING; }
    if (!spec->plugin_path || !spec->plugin_path[0]) { bbsem_seterr(e, BBSEM_E_MISSING, "no semantic runtime plugin installed"); return BBSEM_E_MISSING; }
    threads = spec->threads > 0 ? spec->threads : 4;
    if (threads > 64) threads = 64;
    if ((rc = read_descriptor(spec->model_dir, &onnx, &vocab, variant, e))) return rc;
    if (!bbsem_is_file(spec->plugin_path)) { bbsem_seterr(e, BBSEM_E_MISSING, "semantic runtime plugin not found"); return BBSEM_E_MISSING; }
    if ((rc = verify_file(spec->model_dir, &vocab, cancel, e))) return rc;
    if ((rc = verify_file(spec->model_dir, &onnx, cancel, e))) return rc;
    if (cancel && bbsem_cancel_requested(cancel)) { bbsem_seterr(e, BBSEM_E_CANCELLED, "cancelled before runtime load"); return BBSEM_E_CANCELLED; }
    t1 = bbsem_now();
    m = (bbsem_model *)calloc(1, sizeof *m);
    if (!m) { bbsem_seterr(e, BBSEM_E_NOMEM, "out of memory"); return BBSEM_E_NOMEM; }
    m->verify_ms = (t1 - t0) * 1000;
    join(path, sizeof path, spec->model_dir, vocab.name);
    if (!(m->wp = bbsem_wp_load(path, e))) { free(m); return e ? e->code : BBSEM_E_CORRUPT; }
    m->lib = bbsem_dl_open(spec->plugin_path, err, sizeof err);
    if (!m->lib) { bbsem_seterr(e, BBSEM_E_INCOMPATIBLE, "runtime plugin cannot be loaded: %s", err); bbsem_wp_free(m->wp); free(m); return BBSEM_E_INCOMPATIBLE; }
    abi = (abi_fn)bbsem_dl_sym(m->lib, "bbss_abi_version"); inf = (info_fn)bbsem_dl_sym(m->lib, "bbss_info");
    op = (open_fn)bbsem_dl_sym(m->lib, "bbss_open"); m->run = (run_fn)bbsem_dl_sym(m->lib, "bbss_run"); m->close = (close_fn)bbsem_dl_sym(m->lib, "bbss_close");
    m->abi = abi ? abi() : 0;
    if (!op || !m->run || !m->close || (m->abi != 1 && m->abi != 2)) {
        bbsem_seterr(e, BBSEM_E_INCOMPATIBLE, "runtime plugin ABI %d not supported (1, 2)", m->abi);
        bbsem_dl_close(m->lib); bbsem_wp_free(m->wp); free(m); return BBSEM_E_INCOMPATIBLE;
    }
    if (m->abi >= 2) { m->interrupt = (intr_fn)bbsem_dl_sym(m->lib, "bbss_interrupt"); m->clear_interrupt = (intr_fn)bbsem_dl_sym(m->lib, "bbss_clear_interrupt"); }
    snprintf(m->info, sizeof m->info, "%s", inf ? inf() : "unknown plugin");
    join(path, sizeof path, spec->model_dir, onnx.name);
    m->h = op(path, threads, err, (int)sizeof err);
    if (!m->h) {
        bbsem_seterr(e, BBSEM_E_INFERENCE, "runtime could not open the model: %s", err);
        bbsem_dl_close(m->lib); bbsem_wp_free(m->wp); free(m); return BBSEM_E_INFERENCE;
    }
    m->runtime_ms = (bbsem_now() - t1) * 1000;
    m->load_ms = (bbsem_now() - t0) * 1000;
    m->run_mu = bbsem_mutex_new(); m->state_mu = bbsem_mutex_new();
    snprintf(m->variant, sizeof m->variant, "%s", variant);
    snprintf(m->onnx_sha, sizeof m->onnx_sha, "%s", onnx.sha);
    snprintf(m->vocab_sha, sizeof m->vocab_sha, "%s", vocab.sha);
    m->prov.provider_id = "shenavasanj";
    m->prov.provider_version = BBSEM_PIN_MODEL_ID;
    m->prov.rules_version = BBSEM_RULES_VERSION;
    m->prov.model_repo = BBSEM_PIN_REPO;
    m->prov.model_revision = BBSEM_PIN_REVISION;
    m->prov.model_file_sha256 = m->onnx_sha;
    m->prov.vocab_sha256 = m->vocab_sha;
    m->prov.model_variant = m->variant;
    m->prov.runtime = m->info;
    m->prov.tokenizer = "bbsem-wordpiece-1 (BERT uncased, max_len 64, 62-subword windows, 16-subword context)";
    m->prov.threads = threads;
    m->prov.fallback_reason = "";
    *out = m;
    return BBSEM_OK;
}

void bbsem_model_close(bbsem_model *m) {
    if (!m) return;
    m->close(m->h);
    bbsem_dl_close(m->lib);
    bbsem_wp_free(m->wp);
    bbsem_mutex_free(m->run_mu); bbsem_mutex_free(m->state_mu);
    free(m);
}
const bbsem_provenance *bbsem_model_provenance(const bbsem_model *m) { return m ? &m->prov : NULL; }
double bbsem_model_load_ms(const bbsem_model *m) { return m ? m->load_ms : 0; }
double bbsem_model_verify_ms(const bbsem_model *m);
double bbsem_model_verify_ms(const bbsem_model *m) { return m ? m->verify_ms : 0; }
double bbsem_model_runtime_ms(const bbsem_model *m);
double bbsem_model_runtime_ms(const bbsem_model *m) { return m ? m->runtime_ms : 0; }

/* PR #8 window plan: whole words, <= max_sub sub-words per window, next window re-reads >= ctx sub-words of left
 * context; a word takes its score from the first window in which it is not inside the left-context overlap. */
int bbsem_plan_windows(const int *cnt, int n, int max_sub, int ctx, bbsem_window *w, int cap) {
    int start = 0, firstnew = 0, k = 0;
    while (firstnew < n) {
        int end = start, tok = 0, c = 0, ns;
        while (end < n && tok + cnt[end] <= max_sub) { tok += cnt[end]; end++; }
        if (end <= firstnew) {
            /* PH06 fix: the left context alone filled the window (a very long previous word); PR #8 would not advance.
             * Restart the window at the first unscored word without context. */
            start = firstnew; end = start; tok = 0;
            while (end < n && tok + cnt[end] <= max_sub) { tok += cnt[end]; end++; }
        }
        if (end == start) end = start + 1; /* one very long word: truncated, first sub-word still scored */
        if (k < cap) { w[k].start = start; w[k].end = end; w[k].first_new = firstnew; }
        k++;
        firstnew = end;
        if (end >= n) break;
        ns = end;
        while (ns > start + 1 && c < ctx) { ns--; c += cnt[ns]; }
        start = ns;
    }
    return k;
}

typedef struct { bbsem_model *m; bbsem_cancel *c; } hook_ctx;
static void run_interrupt(void *user) {
    hook_ctx *h = (hook_ctx *)user;
    bbsem_mutex_lock(h->m->state_mu);
    if (h->m->running_cancel == h->c && h->m->interrupt) h->m->interrupt(h->m->h);
    bbsem_mutex_unlock(h->m->state_mu);
}

int bbsem_model_score(bbsem_model *m, const char *const *words, int n, double *out, int *truncated,
                      bbsem_cancel *cancel, bbsem_err *e) {
    int cap = 4096, i, rc = 0, nw, wi;
    int32_t *ids = NULL; int *wof = NULL, *cnt = NULL; int64_t ids64[BBSEM_MAX_LEN]; float sc[BBSEM_MAX_LEN];
    bbsem_window *win = NULL; char err[512]; hook_ctx hc;
    for (i = 0; i < n; i++) { out[i] = -1; if (truncated) truncated[i] = 0; }
    if (n <= 0) return 0;
    ids = (int32_t *)malloc(sizeof(int32_t) * (size_t)cap); wof = (int *)malloc(sizeof(int) * (size_t)cap);
    cnt = (int *)calloc((size_t)n, sizeof(int)); win = (bbsem_window *)malloc(sizeof(bbsem_window) * (size_t)(n + 1));
    if (!ids || !wof || !cnt || !win) { bbsem_seterr(e, BBSEM_E_NOMEM, "out of memory"); rc = BBSEM_E_NOMEM; goto done; }
    for (i = 0; i < n; i++) {
        int k = bbsem_wp_encode(m->wp, words + i, 1, 0, ids, wof, cap);
        cnt[i] = k - 2;
        if (truncated && cnt[i] > BBSEM_WINDOW_SUBWORDS) truncated[i] = 1;
        if (cnt[i] < 1) cnt[i] = 1; /* zero-token words: planned as 1, left unscored (-1) below */
    }
    nw = bbsem_plan_windows(cnt, n, BBSEM_WINDOW_SUBWORDS, BBSEM_CONTEXT_SUBWORDS, win, n + 1);
    hc.m = m; hc.c = cancel;
    for (wi = 0; wi < nw; wi++) {
        int k, t, seen = -1, r, was;
        if (cancel && bbsem_cancel_requested(cancel)) { bbsem_seterr(e, BBSEM_E_CANCELLED, "analysis cancelled"); rc = BBSEM_E_CANCELLED; break; }
        k = bbsem_wp_encode(m->wp, words + win[wi].start, win[wi].end - win[wi].start, BBSEM_MAX_LEN, ids, wof, cap);
        if (k > BBSEM_MAX_LEN) k = BBSEM_MAX_LEN;
        for (t = 0; t < k; t++) ids64[t] = ids[t];
        bbsem_mutex_lock(m->run_mu);
        bbsem_mutex_lock(m->state_mu);
        if (m->clear_interrupt) m->clear_interrupt(m->h);
        m->running_cancel = cancel;
        bbsem_mutex_unlock(m->state_mu);
        was = cancel ? bbsem_cancel_set_hook(cancel, run_interrupt, &hc) : 0;
        if (was) r = 3;
        else r = m->run(m->h, ids64, k, sc, err, (int)sizeof err);
        if (cancel) bbsem_cancel_clear_hook(cancel);
        bbsem_mutex_lock(m->state_mu); m->running_cancel = NULL; bbsem_mutex_unlock(m->state_mu);
        bbsem_mutex_unlock(m->run_mu);
        if (r == 3 || (cancel && bbsem_cancel_requested(cancel))) { bbsem_seterr(e, BBSEM_E_CANCELLED, "analysis cancelled"); rc = BBSEM_E_CANCELLED; break; }
        if (r) { bbsem_seterr(e, BBSEM_E_INFERENCE, "inference failed: %s", err); rc = BBSEM_E_INFERENCE; break; }
        /* alignment: the score of a word is the score of its FIRST sub-word token in this window (upstream card);
         * tokens map to words only through word_of, never by position, so a word with no tokens stays unscored
         * instead of borrowing a neighbour's score. */
        for (t = 0; t < k; t++) {
            int w = wof[t], gw;
            if (w < 0 || w == seen) continue;
            seen = w; gw = win[wi].start + w;
            if (gw >= win[wi].first_new && gw < win[wi].end && out[gw] < 0) {
                double s = sc[t];
                out[gw] = s < 0 ? 0 : s > 1 ? 1 : s;
            }
        }
    }
done:
    free(ids); free(wof); free(cnt); free(win);
    if (rc) for (i = 0; i < n; i++) out[i] = -1; /* never return partial model scores */
    return rc;
}
