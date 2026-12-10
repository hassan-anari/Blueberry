/* J3: optional ShenavaSanj provider: model discovery and compatibility checks, tokenizer loading, provider plugin
 * (Tract INT8 provisional; the ORT plugin is a bounded TB-016 comparison build only), windowed inference with
 * token-to-word alignment, score projection onto original word indices, cancellation and safe unload.
 *
 * PH06-J02: ORT 1.32.0 CPU INT8 (Windows x64) is the selected ENGINEERING runtime candidate; Tract is an engineering
 * reference only. Runtime plugins are loaded only by builds compiled with BBSEM_ENGINEERING_RUNTIME (executable runtime
 * trust, D4 / N-12, is not adopted: production builds refuse every runtime plugin and keep Rules). An optional runtime
 * bundle manifest (bbsem-runtime.json beside the plugin) declares the plugin, the runtime library and its dependency
 * closure with sizes and SHA-256; the host verifies every file, loads the closure by absolute path in the declared
 * order, verifies that each module resolved to the verified file, and records the identity in provenance. ABI 3 hands
 * the verified model bytes and the verified runtime module to the plugin (no verify-then-reopen, no plugin discovery).
 *
 * Provider plugin ABI ("bbss", component-private, include/bbss_abi.h; PR #8 ABI 1, ABI 2 interrupt, ABI 3 open3):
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
#include "bbss_abi.h"
#include <stdlib.h>
#include <string.h>

typedef int (*abi_fn)(void);
typedef const char *(*info_fn)(void);
typedef void *(*open_fn)(const char *, int, char *, int);
typedef int (*run_fn)(void *, const int64_t *, int, float *, char *, int);
typedef void (*close_fn)(void *);
typedef void (*intr_fn)(void *);

#define BBSEM_RUNTIME_MANIFEST "bbsem-runtime.json"
#define BBSEM_RUNTIME_SCHEMA "blueberry.internal.semantic_runtime.v1"
#define BBSEM_RUNTIME_ACTIVATION "engineering-candidate-not-activated"
#define MAX_CLOSURE 8

struct bbsem_model {
    void *lib, *h;
    int abi;
    run_fn run; close_fn close; intr_fn interrupt, clear_interrupt;
    bbsem_wordpiece *wp;
    bbsem_mutex *run_mu;     /* serialises inference */
    bbsem_mutex *state_mu;   /* guards running_cancel */
    bbsem_cancel *running_cancel;
    void *closure[MAX_CLOSURE]; int nclosure;  /* verified runtime closure, loaded in manifest order, freed in reverse */
    double load_ms, verify_ms, runtime_ms;
    char info[256], variant[16], onnx_sha[65], vocab_sha[65];
    char tok_desc[160], runtime_id[64], manifest_sha[65], plugin_sha[65], library_sha[65], closure_desc[512], handoff[48], trust[160];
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
#if defined(BBSEM_PIN_INT8W_SHA256) && defined(BBSEM_PIN_INT8PC_SHA256)
    /* PH06-J-MODEL01 F2 candidates: engineering builds only (pins absent from product and test-pin builds) */
    else if (!strcmp(variant, "int8w")) expect_onnx = BBSEM_PIN_INT8W_SHA256;
    else if (!strcmp(variant, "int8pc")) expect_onnx = BBSEM_PIN_INT8PC_SHA256;
#endif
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

static void base_name(const char *p, char *out, size_t cap) {
    const char *b = p, *q;
    for (q = p; *q; q++) if (*q == '/' || *q == '\\') b = q + 1;
    snprintf(out, cap, "%s", b);
}
static void dir_name(const char *p, char *out, size_t cap) {
    size_t i, cut = 0;
    snprintf(out, cap, "%s", p);
    for (i = 0; out[i]; i++) if (out[i] == '/' || out[i] == '\\') cut = i + 1;
    if (cut) out[cut] = 0; else snprintf(out, cap, ".");
}
static int hash_path(const char *path, char hex[65], int64_t *bytes) {
    char *b = NULL; size_t n = 0; int r = bbsem_read_hash(path, (size_t)1 << 31, &b, &n, hex, NULL);
    free(b); if (bytes) *bytes = (int64_t)n;
    return r;
}

typedef struct { char name[160]; char sha[65]; int64_t bytes; int runtime; } rt_ent;
typedef struct { char runtime_id[64]; rt_ent plugin; rt_ent order[MAX_CLOSURE]; int n; char sha[65]; } rt_manifest;

/* bbsem-runtime.json: returns BBSEM_OK (found and parsed), BBSEM_E_MISSING (absent) or an error */
static int read_runtime_manifest(const char *dir, rt_manifest *rm, bbsem_err *e) {
    char path[4096]; size_t len; char *js; cJSON *root; const cJSON *x, *it; int rc = BBSEM_E_INCOMPATIBLE;
    memset(rm, 0, sizeof *rm);
    join(path, sizeof path, dir, BBSEM_RUNTIME_MANIFEST);
    if (!bbsem_is_file(path)) return BBSEM_E_MISSING;
    js = bbsem_read_file(path, &len, 1u << 20);
    if (!js) { bbsem_seterr(e, BBSEM_E_IO, "cannot read %s", BBSEM_RUNTIME_MANIFEST); return BBSEM_E_IO; }
    bbsem_sha256_hex(js, len, rm->sha);
    root = cJSON_ParseWithLength(js, len); free(js);
    if (!root) { bbsem_seterr(e, BBSEM_E_CORRUPT, "runtime manifest is not valid JSON"); return BBSEM_E_CORRUPT; }
    if (strcmp(jstr(root, "schema"), BBSEM_RUNTIME_SCHEMA)) { bbsem_seterr(e, rc, "runtime manifest schema is not %s", BBSEM_RUNTIME_SCHEMA); goto out; }
    if (strcmp(jstr(root, "activation"), BBSEM_RUNTIME_ACTIVATION)) { bbsem_seterr(e, rc, "runtime manifest activation must be '%s'", BBSEM_RUNTIME_ACTIVATION); goto out; }
    snprintf(rm->runtime_id, sizeof rm->runtime_id, "%s", jstr(root, "runtime_id"));
    if (!rm->runtime_id[0]) { bbsem_seterr(e, rc, "runtime manifest lacks runtime_id"); goto out; }
#define ENT(obj, t) do { const cJSON *nm_ = cJSON_GetObjectItemCaseSensitive(obj, "name"), *sh_ = cJSON_GetObjectItemCaseSensitive(obj, "sha256"), *by_ = cJSON_GetObjectItemCaseSensitive(obj, "bytes"); \
        if (!cJSON_IsString(nm_) || !safe_name(nm_->valuestring) || !cJSON_IsString(sh_) || strlen(sh_->valuestring) != 64 || !cJSON_IsNumber(by_)) { bbsem_seterr(e, BBSEM_E_CORRUPT, "runtime manifest entry malformed"); rc = BBSEM_E_CORRUPT; goto out; } \
        snprintf((t)->name, sizeof (t)->name, "%s", nm_->valuestring); snprintf((t)->sha, sizeof (t)->sha, "%s", sh_->valuestring); (t)->bytes = (int64_t)by_->valuedouble; } while (0)
    x = cJSON_GetObjectItemCaseSensitive(root, "plugin");
    if (!cJSON_IsObject(x)) { bbsem_seterr(e, BBSEM_E_CORRUPT, "runtime manifest lacks plugin"); rc = BBSEM_E_CORRUPT; goto out; }
    ENT(x, &rm->plugin);
    x = cJSON_GetObjectItemCaseSensitive(root, "load_order");
    if (!cJSON_IsArray(x) || cJSON_GetArraySize(x) > MAX_CLOSURE) { bbsem_seterr(e, BBSEM_E_CORRUPT, "runtime manifest load_order invalid"); rc = BBSEM_E_CORRUPT; goto out; }
    cJSON_ArrayForEach(it, x) {
        rt_ent *t = &rm->order[rm->n];
        ENT(it, t);
        t->runtime = !strcmp(jstr(it, "role"), "runtime");
        rm->n++;
    }
#undef ENT
    rc = BBSEM_OK;
out:
    cJSON_Delete(root);
    return rc;
}

static int verify_ent(const char *dir, const rt_ent *t, char hex_out[65], bbsem_err *e) {
    char path[4096], hex[65]; int64_t n = 0; int r;
    join(path, sizeof path, dir, t->name);
    if (!bbsem_is_file(path)) { bbsem_seterr(e, BBSEM_E_MISSING, "runtime file %s missing (incomplete runtime bundle)", t->name); return BBSEM_E_MISSING; }
    r = hash_path(path, hex, &n);
    if (r) { bbsem_seterr(e, BBSEM_E_IO, "cannot read runtime file %s", t->name); return BBSEM_E_IO; }
    if (n != t->bytes || strcmp(hex, t->sha)) { bbsem_seterr(e, BBSEM_E_CORRUPT, "runtime file %s does not match the runtime manifest (size/SHA-256)", t->name); return BBSEM_E_CORRUPT; }
    if (hex_out) memcpy(hex_out, hex, 65);
    return BBSEM_OK;
}

static void model_free(bbsem_model *m) {
    int i;
    if (!m) return;
    if (m->h && m->close) m->close(m->h);
    if (m->lib) bbsem_dl_close(m->lib);
    for (i = m->nclosure - 1; i >= 0; i--) bbsem_dl_close(m->closure[i]);
    bbsem_wp_free(m->wp);
    if (m->run_mu) bbsem_mutex_free(m->run_mu);
    if (m->state_mu) bbsem_mutex_free(m->state_mu);
    free(m);
}

int bbsem_model_open(const bbsem_model_spec *spec, bbsem_cancel *cancel, bbsem_model **out, bbsem_err *e) {
    file_ent onnx, vocab; char variant[16] = {0}, path[4096], err[512] = {0}, pdir[4096], pbase[256], hex[65];
    bbsem_model *m = NULL; double t0 = bbsem_now(), t1; int rc, threads, i, have_manifest;
    abi_fn abi; info_fn inf; open_fn op = NULL; bbss_open3_fn op3 = NULL; void *runtime_module = NULL;
    rt_manifest rm; char *vbuf = NULL, *obuf = NULL; size_t vlen = 0, olen = 0;
    volatile int *cflag = cancel ? &cancel->flag : NULL;
    *out = NULL;
    if (!spec || !spec->model_dir || !spec->model_dir[0]) { bbsem_seterr(e, BBSEM_E_MISSING, "no semantic model installed"); return BBSEM_E_MISSING; }
    if (!spec->plugin_path || !spec->plugin_path[0]) { bbsem_seterr(e, BBSEM_E_MISSING, "no semantic runtime plugin installed"); return BBSEM_E_MISSING; }
    threads = spec->threads > 0 ? spec->threads : 4;
    if (threads > 64) threads = 64;
    if ((rc = read_descriptor(spec->model_dir, &onnx, &vocab, variant, e))) return rc;
#ifndef BBSEM_ENGINEERING_RUNTIME
    /* PH06-J02 R5 (QA F4): executable runtime plugins are an engineering path only. Until the shared native runtime
     * trust boundary (D4 / N-12) is adopted and independently verified, a product build never loads one. */
    bbsem_seterr(e, BBSEM_E_UNAVAILABLE, "semantic runtime plugins are disabled in this build: executable runtime trust (D4) is not adopted; Rules remains available");
    return BBSEM_E_UNAVAILABLE;
#endif
    if (!bbsem_is_file(spec->plugin_path)) { bbsem_seterr(e, BBSEM_E_MISSING, "semantic runtime plugin not found"); return BBSEM_E_MISSING; }
    m = (bbsem_model *)calloc(1, sizeof *m);
    if (!m || !(m->run_mu = bbsem_mutex_new()) || !(m->state_mu = bbsem_mutex_new())) { model_free(m); bbsem_seterr(e, BBSEM_E_NOMEM, "out of memory"); return BBSEM_E_NOMEM; }

    /* ---- runtime bundle: manifest, plugin identity, dependency closure */
    dir_name(spec->plugin_path, pdir, sizeof pdir); base_name(spec->plugin_path, pbase, sizeof pbase);
    rc = read_runtime_manifest(pdir, &rm, e);
    if (rc && rc != BBSEM_E_MISSING) { model_free(m); return rc; }
    have_manifest = rc == BBSEM_OK; rc = BBSEM_OK;
    if (have_manifest) {
        if (strcmp(rm.plugin.name, pbase)) { model_free(m); bbsem_seterr(e, BBSEM_E_INCOMPATIBLE, "plugin %s is not the plugin %s declared by the runtime manifest", pbase, rm.plugin.name); return BBSEM_E_INCOMPATIBLE; }
        if ((rc = verify_ent(pdir, &rm.plugin, m->plugin_sha, e))) { model_free(m); return rc; }
        for (i = 0; i < rm.n; i++) {
            char got[1024]; int vr;
            if ((rc = verify_ent(pdir, &rm.order[i], hex, e))) { model_free(m); return rc; }
            if (rm.order[i].runtime) {
                memcpy(m->library_sha, hex, 65);
                if (!strcmp(rm.runtime_id, BBSEM_PIN_ORT_RUNTIME_ID) && strcmp(hex, BBSEM_PIN_ORT_DLL_SHA256)) {
                    model_free(m); bbsem_seterr(e, BBSEM_E_INCOMPATIBLE, "runtime library %s is not the pinned %s build", rm.order[i].name, BBSEM_PIN_ORT_RUNTIME_ID); return BBSEM_E_INCOMPATIBLE; }
            }
            join(path, sizeof path, pdir, rm.order[i].name);
            if (!(m->closure[m->nclosure] = bbsem_dl_open(path, err, sizeof err))) {
                model_free(m); bbsem_seterr(e, BBSEM_E_INCOMPATIBLE, "runtime file %s cannot be loaded: %s", rm.order[i].name, err); return BBSEM_E_INCOMPATIBLE; }
            m->nclosure++;
            vr = bbsem_dl_verify(m->closure[m->nclosure - 1], path, got, sizeof got);
            if (vr == 0) { model_free(m); bbsem_seterr(e, BBSEM_E_INCOMPATIBLE, "runtime dependency %s resolved to %s, not the verified bundle file", rm.order[i].name, got); return BBSEM_E_INCOMPATIBLE; }
            if (rm.order[i].runtime) runtime_module = m->closure[m->nclosure - 1];
            snprintf(m->closure_desc + strlen(m->closure_desc), sizeof m->closure_desc - strlen(m->closure_desc), "%s%s", i ? "," : "", rm.order[i].name);
        }
        snprintf(m->runtime_id, sizeof m->runtime_id, "%s", rm.runtime_id);
        memcpy(m->manifest_sha, rm.sha, 65);
        if (!rm.n) snprintf(m->closure_desc, sizeof m->closure_desc, "none declared");
    } else {
        if (hash_path(spec->plugin_path, m->plugin_sha, NULL)) { model_free(m); bbsem_seterr(e, BBSEM_E_IO, "cannot read runtime plugin"); return BBSEM_E_IO; }
        snprintf(m->runtime_id, sizeof m->runtime_id, "undeclared");
        snprintf(m->closure_desc, sizeof m->closure_desc, "undeclared (no runtime manifest)");
    }
    m->lib = bbsem_dl_open(spec->plugin_path, err, sizeof err);
    if (!m->lib) { model_free(m); bbsem_seterr(e, BBSEM_E_INCOMPATIBLE, "runtime plugin cannot be loaded: %s", err); return BBSEM_E_INCOMPATIBLE; }
    if (have_manifest) {
        char got[1024];
        if (bbsem_dl_verify(m->lib, spec->plugin_path, got, sizeof got) == 0) { model_free(m); bbsem_seterr(e, BBSEM_E_INCOMPATIBLE, "plugin resolved to %s, not the verified bundle file", got); return BBSEM_E_INCOMPATIBLE; }
    }
    abi = (abi_fn)bbsem_dl_sym(m->lib, "bbss_abi_version"); inf = (info_fn)bbsem_dl_sym(m->lib, "bbss_info");
    m->run = (run_fn)bbsem_dl_sym(m->lib, "bbss_run"); m->close = (close_fn)bbsem_dl_sym(m->lib, "bbss_close");
    m->abi = abi ? abi() : 0;
    if (m->abi >= 3) op3 = (bbss_open3_fn)bbsem_dl_sym(m->lib, "bbss_open3"); else op = (open_fn)bbsem_dl_sym(m->lib, "bbss_open");
    if ((!op && !op3) || !m->run || !m->close || m->abi < 1 || m->abi > 3) {
        bbsem_seterr(e, BBSEM_E_INCOMPATIBLE, "runtime plugin ABI %d not supported (1, 2, 3)", m->abi);
        m->close = NULL; model_free(m); return BBSEM_E_INCOMPATIBLE;
    }
    if (m->abi >= 2) { m->interrupt = (intr_fn)bbsem_dl_sym(m->lib, "bbss_interrupt"); m->clear_interrupt = (intr_fn)bbsem_dl_sym(m->lib, "bbss_clear_interrupt"); }

    /* ---- model data: vocab always parsed from the verified bytes; ONNX handed over in memory for ABI 3 */
    join(path, sizeof path, spec->model_dir, vocab.name);
    rc = bbsem_read_hash(path, 64u << 20, &vbuf, &vlen, hex, cflag);
    if (rc == -2) { m->close = NULL; model_free(m); bbsem_seterr(e, BBSEM_E_CANCELLED, "cancelled while verifying %s", vocab.name); return BBSEM_E_CANCELLED; }
    if (rc) { m->close = NULL; model_free(m); rc = bbsem_is_file(path) ? BBSEM_E_CORRUPT : BBSEM_E_MISSING; bbsem_seterr(e, rc, "model file %s %s", vocab.name, rc == BBSEM_E_MISSING ? "missing (incomplete package)" : "unreadable"); return rc; }
    if ((int64_t)vlen != vocab.bytes || strcmp(hex, vocab.sha)) { free(vbuf); m->close = NULL; model_free(m); bbsem_seterr(e, BBSEM_E_CORRUPT, "model file %s size/sha256 mismatch (corrupt)", vocab.name); return BBSEM_E_CORRUPT; }
    if (m->abi >= 3) {
        join(path, sizeof path, spec->model_dir, onnx.name);
        if (bbsem_file_size(path) < 0) { free(vbuf); m->close = NULL; model_free(m); bbsem_seterr(e, BBSEM_E_MISSING, "model file %s missing (incomplete package)", onnx.name); return BBSEM_E_MISSING; }
        if (bbsem_file_size(path) != onnx.bytes) { free(vbuf); m->close = NULL; model_free(m); bbsem_seterr(e, BBSEM_E_CORRUPT, "model file %s has %lld bytes, descriptor says %lld (incomplete or corrupt)", onnx.name, (long long)bbsem_file_size(path), (long long)onnx.bytes); return BBSEM_E_CORRUPT; }
        rc = bbsem_read_hash(path, (size_t)onnx.bytes, &obuf, &olen, hex, cflag);
        if (rc == -2) { free(vbuf); m->close = NULL; model_free(m); bbsem_seterr(e, BBSEM_E_CANCELLED, "cancelled while verifying %s", onnx.name); return BBSEM_E_CANCELLED; }
        if (rc || strcmp(hex, onnx.sha)) { free(vbuf); free(obuf); m->close = NULL; model_free(m); bbsem_seterr(e, BBSEM_E_CORRUPT, "model file %s sha256 mismatch (corrupt)", onnx.name); return BBSEM_E_CORRUPT; }
        snprintf(m->handoff, sizeof m->handoff, "verified-bytes-in-memory");
    } else {
        if ((rc = verify_file(spec->model_dir, &onnx, cancel, e))) { free(vbuf); m->close = NULL; model_free(m); return rc; }
        snprintf(m->handoff, sizeof m->handoff, "path-reopen-after-verify (ABI %d)", m->abi);
    }
    if (cancel && bbsem_cancel_requested(cancel)) { free(vbuf); free(obuf); m->close = NULL; model_free(m); bbsem_seterr(e, BBSEM_E_CANCELLED, "cancelled before runtime load"); return BBSEM_E_CANCELLED; }
    t1 = bbsem_now();
    m->verify_ms = (t1 - t0) * 1000;
    if (!(m->wp = bbsem_wp_load_buf(vbuf, vlen, e))) { free(obuf); m->close = NULL; model_free(m); return e ? e->code : BBSEM_E_CORRUPT; }
    snprintf(m->info, sizeof m->info, "%s", inf ? inf() : "unknown plugin");
    if (op3) {
        bbss_open_args a; memset(&a, 0, sizeof a);
        a.struct_size = (int)sizeof a; a.model_bytes = obuf; a.model_len = olen; a.model_name = onnx.name; a.threads = threads; a.runtime_module = runtime_module;
        m->h = op3(&a, err, (int)sizeof err);
        free(obuf); obuf = NULL;
    } else {
        join(path, sizeof path, spec->model_dir, onnx.name);
        m->h = op(path, threads, err, (int)sizeof err);
    }
    if (!m->h) { m->close = NULL; model_free(m); bbsem_seterr(e, BBSEM_E_INFERENCE, "runtime could not open the model: %s", err); return BBSEM_E_INFERENCE; }
    snprintf(m->info, sizeof m->info, "%s", inf ? inf() : "unknown plugin"); /* info may name the runtime version after open */
    m->runtime_ms = (bbsem_now() - t1) * 1000;
    m->load_ms = (bbsem_now() - t0) * 1000;
    snprintf(m->variant, sizeof m->variant, "%s", variant);
    snprintf(m->onnx_sha, sizeof m->onnx_sha, "%s", onnx.sha);
    snprintf(m->vocab_sha, sizeof m->vocab_sha, "%s", vocab.sha);
    snprintf(m->trust, sizeof m->trust, "unverified-engineering: executable runtime trust (D4/N-12) not adopted; not a product activation");
    m->prov.provider_id = "shenavasanj";
    m->prov.provider_version = BBSEM_PIN_MODEL_ID;
    m->prov.rules_version = BBSEM_RULES_VERSION;
    m->prov.model_repo = BBSEM_PIN_REPO;
    m->prov.model_revision = BBSEM_PIN_REVISION;
    m->prov.model_file_sha256 = m->onnx_sha;
    m->prov.vocab_sha256 = m->vocab_sha;
    m->prov.model_variant = m->variant;
    m->prov.runtime = m->info;
    snprintf(m->tok_desc, sizeof m->tok_desc, "bbsem-wordpiece-2 (upstream normaliser table %s, max_len 64, 62-subword windows, 16-subword context)", bbsem_wp_normalizer_source());
    m->prov.tokenizer = m->tok_desc;
    m->prov.threads = threads;
    m->prov.fallback_reason = "";
    m->prov.runtime_id = m->runtime_id;
    m->prov.runtime_manifest_sha256 = m->manifest_sha;
    m->prov.runtime_plugin_sha256 = m->plugin_sha;
    m->prov.runtime_library_sha256 = m->library_sha;
    m->prov.runtime_closure = m->closure_desc;
    m->prov.model_handoff = m->handoff;
    m->prov.runtime_trust = m->trust;
    *out = m;
    return BBSEM_OK;
}

void bbsem_model_close(bbsem_model *m) { model_free(m); }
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
