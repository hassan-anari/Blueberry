/* Subtitle Engine module entry: descriptor, lifecycle, subtitle@1 capability table (bbf_engine_v1), request/result
 * envelopes, error mapping, cancellation and deadlines, producer-owned result memory. Owner: I-SUBTITLE (PH06-I01).
 * Contracts: include/bbf/bbf_module.h (module ABI 1), contracts/v1/native/bbf_interop_v1.h (bbf_engine_v1,
 * BBF_SUBTITLE_OPS), contracts/v1/schemas/native/engine.v1.json (EngineManifest, EngineRequest, EngineResult). */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 199309L   /* clock_gettime(CLOCK_MONOTONIC) */
#endif
#include "bbs_internal.h"
#include "bbf/bbf_platform.h"
#include "compositor/bbsc.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

bbs_counters g_bbs;
static bbf_module_inst *g_inst;

double bbs_now(void) {
#ifdef _WIN32
    static LARGE_INTEGER f; LARGE_INTEGER c;
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (double)c.QuadPart / (double)f.QuadPart;
#else
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + ts.tv_nsec * 1e-9;
#endif
}

void bbs_log(int level, const char *fmt, ...) {
    bbf_module_inst *m = BBS_ALOAD(&g_inst);
    if (!m || !m->host || !m->host->log) return;
    char msg[768]; va_list ap; va_start(ap, fmt); vsnprintf(msg, sizeof msg, fmt, ap); va_end(ap);
    m->host->log(level, BBS_MODULE_ID, msg);
}
void bbs_err(char *err, size_t cap, const char *fmt, ...) {
    if (!err || !cap) return;
    va_list ap; va_start(ap, fmt); vsnprintf(err, cap, fmt, ap); va_end(ap);
}

/* ---------------------------------------------------------------- owned result memory (tracked: free_mem releases only
 * strings this module returned; NULL, foreign or double frees are ignored and logged) */
static int g_lock;
static void lock(void) { while (__atomic_exchange_n(&g_lock, 1, __ATOMIC_ACQUIRE)) { } }
static void unlock(void) { __atomic_store_n(&g_lock, 0, __ATOMIC_RELEASE); }
static void **g_owned; static size_t g_nowned, g_capowned;
char *bbs_owned_strdup(const char *s) {
    size_t n = strlen(s);
    char *p = (char *)malloc(n + 1);
    if (!p) return NULL;
    memcpy(p, s, n + 1);
    lock();
    if (g_nowned == g_capowned) {
        size_t nc = g_capowned ? g_capowned * 2 : 64;
        void **q = (void **)realloc(g_owned, nc * sizeof(void *));
        if (!q) { unlock(); free(p); return NULL; }
        g_owned = q; g_capowned = nc;
    }
    g_owned[g_nowned++] = p;
    unlock();
    BBS_AINC(&g_bbs.results);
    __atomic_add_fetch(&g_bbs.result_bytes, (int64_t)n + 1, __ATOMIC_ACQ_REL);
    return p;
}
void bbs_free_mem(void *p) {
    if (!p) return;
    int found = 0;
    lock();
    for (size_t i = g_nowned; i-- > 0;) if (g_owned[i] == p) { g_owned[i] = g_owned[--g_nowned]; found = 1; break; }
    if (!g_nowned && g_owned) { free(g_owned); g_owned = NULL; g_capowned = 0; }
    unlock();
    if (!found) { bbs_log(2, "free_mem: pointer not owned by this module (ignored)"); return; }
    __atomic_sub_fetch(&g_bbs.result_bytes, (int64_t)strlen((const char *)p) + 1, __ATOMIC_ACQ_REL);
    free(p);
    BBS_ADEC(&g_bbs.results);
}

/* ---------------------------------------------------------------- context: cancel + deadline */
int bbs_ctx_stop(bbs_ctx *c) {
    if (!c) return 0;
    if ((c->progress && c->progress->cancel && *c->progress->cancel) || (c->m && BBS_ALOAD(&c->m->cancel_epoch) != c->epoch)) {
        c->cancel_flag = 1; return BBF_CANCELLED; }
    if (c->deadline > 0 && bbs_now() > c->deadline) { c->cancel_flag = 1; return BBF_E_TIMEOUT; }
    return 0;
}
void bbs_ctx_progress(bbs_ctx *c, double f, const char *stage) {
    if (c && c->progress && c->progress->report) c->progress->report(c->progress->user, f, stage);
}

/* ---------------------------------------------------------------- status names (bbf_core.h) */
static const char *status_name(int s) {
    switch (s) {
    case BBF_OK: return "BBF_OK"; case BBF_CANCELLED: return "BBF_CANCELLED"; case BBF_E_ARG: return "BBF_E_ARG"; case BBF_E_IO: return "BBF_E_IO";
    case BBF_E_NOT_FOUND: return "BBF_E_NOT_FOUND"; case BBF_E_FORMAT: return "BBF_E_FORMAT"; case BBF_E_VERIFY: return "BBF_E_VERIFY";
    case BBF_E_INCOMPATIBLE: return "BBF_E_INCOMPATIBLE"; case BBF_E_BUSY: return "BBF_E_BUSY"; case BBF_E_STATE: return "BBF_E_STATE";
    case BBF_E_FORBIDDEN: return "BBF_E_FORBIDDEN"; case BBF_E_UNSUPPORTED: return "BBF_E_UNSUPPORTED"; case BBF_E_TIMEOUT: return "BBF_E_TIMEOUT";
    case BBF_E_DISK_FULL: return "BBF_E_DISK_FULL"; case BBF_E_UNAVAILABLE: return "BBF_E_UNAVAILABLE"; default: return "BBF_E_INTERNAL";
    }
}
static void utf8_trim(char *s, size_t max) {   /* <= max bytes, never ending inside a UTF-8 sequence */
    size_t n = strlen(s);
    if (n > max) n = max;
    while (n > 0 && ((unsigned char)s[n] & 0xC0) == 0x80) n--;
    s[n] = 0;
    if (!bbs_utf8_valid(s)) { for (char *p = s; *p; p++) if ((unsigned char)*p >= 0x80) *p = '?'; }
}

/* ---------------------------------------------------------------- describe */
static const char *const k_ops[] = BBF_SUBTITLE_OPS;
static int e_describe(bbf_module_inst *m, char **out_json) {
    if (!out_json) return BBF_E_ARG;
    *out_json = NULL;
    if (!m) return BBF_E_ARG;
    BBS_AINC(&g_bbs.calls);
    cJSON *r = cJSON_CreateObject();
    cJSON_AddStringToObject(r, "schema", "blueberry.engine_manifest.v1");
    cJSON_AddStringToObject(r, "module_id", BBS_MODULE_ID);
    cJSON_AddStringToObject(r, "version", BBS_VERSION);
    cJSON_AddNumberToObject(r, "module_abi", BBF_MODULE_ABI);
    cJSON *ca = cJSON_AddObjectToObject(r, "core_api"); cJSON_AddNumberToObject(ca, "min", 1); cJSON_AddNumberToObject(ca, "max", 1);
    cJSON *pv = cJSON_AddArrayToObject(r, "provides"), *p = cJSON_CreateObject();
    cJSON_AddStringToObject(p, "id", BBF_CAP_SUBTITLE_V1);
    cJSON_AddNumberToObject(p, "table_abi", BBF_INTEROP_ABI);
    cJSON_AddNumberToObject(p, "table_min_size", (double)BBF_ENGINE_V1_MIN_SIZE);
    cJSON *fe = cJSON_AddArrayToObject(p, "features");
#ifdef BBS_SEMANTIC_MODEL   /* PH06-SEM-ACT03 engineering variant: existing subtitle@1 feature semantic_model (Option A) */
    static const char *const F[] = {"bidi", "word_highlight", "ass_export", "preview", "cancel", "progress", "semantic_rules", "semantic_model", 0};
#else
    static const char *const F[] = {"bidi", "word_highlight", "ass_export", "preview", "cancel", "progress", "semantic_rules", 0};
#endif
    for (int i = 0; F[i]; i++) cJSON_AddItemToArray(fe, cJSON_CreateString(F[i]));
    cJSON *ops = cJSON_AddArrayToObject(p, "operations");
    for (size_t i = 0; i < sizeof k_ops / sizeof k_ops[0]; i++) cJSON_AddItemToArray(ops, cJSON_CreateString(k_ops[i]));
    cJSON_AddItemToArray(pv, p);
    cJSON_AddArrayToObject(r, "requires");
    cJSON *op = cJSON_AddArrayToObject(r, "optional_packages"), *x;
    x = cJSON_CreateObject(); cJSON_AddStringToObject(x, "package_id", BBS_FONT_PACKAGE); cJSON_AddStringToObject(x, "purpose", "assets"); cJSON_AddItemToArray(op, x);
    x = cJSON_CreateObject(); cJSON_AddStringToObject(x, "package_id", BBS_TEMPLATE_PACK); cJSON_AddStringToObject(x, "purpose", "templates"); cJSON_AddItemToArray(op, x);
#ifdef BBS_SEMANTIC_MODEL
    x = cJSON_CreateObject(); cJSON_AddStringToObject(x, "package_id", BBS_SEM_RT_ID); cJSON_AddStringToObject(x, "purpose", "runtime"); cJSON_AddItemToArray(op, x);
#endif
    cJSON *th = cJSON_AddObjectToObject(r, "threading"); cJSON_AddNumberToObject(th, "max_concurrent_jobs", 4); cJSON_AddBoolToObject(th, "uses_gpu", 0);
    cJSON_AddStringToObject(r, "license", "LicenseRef-Blueberry-pending");
    /* 1.5.0 (CR-002): package kinds this module leases through the host asset services (engine_manifest.json) */
    cJSON *cs = cJSON_AddArrayToObject(r, "consumes");
    cJSON_AddItemToArray(cs, cJSON_CreateString("font")); cJSON_AddItemToArray(cs, cJSON_CreateString("template-pack"));
    cJSON_AddItemToArray(cs, cJSON_CreateString("subtitle-template"));
#ifdef BBS_SEMANTIC_MODEL
    cJSON_AddItemToArray(cs, cJSON_CreateString("semantic-model"));
#endif
    bbs_buf b = {0};
    int rc = bbs_json_write(&b, r, 0);
    cJSON_Delete(r);
    if (!rc && b.p) *out_json = bbs_owned_strdup(b.p);
    bbs_buf_free(&b);
    BBS_ADEC(&g_bbs.calls);
    return *out_json ? BBF_OK : BBF_E_INTERNAL;
}

/* ---------------------------------------------------------------- run */
static int e_run(bbf_module_inst *m, const char *request_json, const char *const *local_paths, int32_t npaths, const bbf_progress *progress,
                 char **out_result_json, char *err, size_t errcap) {
    if (out_result_json) *out_result_json = NULL;
    if (err && errcap) err[0] = 0;
    if (!m || !request_json || !out_result_json || npaths < 0 || (npaths > 0 && !local_paths)) { bbs_err(err, errcap, "invalid arguments"); return BBF_E_ARG; }
    if (m != BBS_ALOAD(&g_inst)) { bbs_err(err, errcap, "unknown module instance"); return BBF_E_STATE; }
    BBS_AINC(&g_bbs.calls);
    int status = BBF_OK;
    bbs_ctx ctx; memset(&ctx, 0, sizeof ctx);
    ctx.m = m; ctx.progress = progress; ctx.epoch = BBS_ALOAD(&m->cancel_epoch);
    size_t rlen = strlen(request_json);
    cJSON *req = NULL;
    if (rlen > BBS_MAX_REQUEST_BYTES) { bbs_err(err, errcap, "request larger than %u bytes", BBS_MAX_REQUEST_BYTES); status = BBF_E_UNSUPPORTED; goto out; }
    if (!bbs_utf8_valid(request_json)) { bbs_err(err, errcap, "request is not valid UTF-8"); status = BBF_E_FORMAT; goto out; }
    req = cJSON_ParseWithOpts(request_json, NULL, 1);   /* whole string, nothing after the value */
    if (!req) { bbs_err(err, errcap, "request is not well-formed JSON"); status = BBF_E_FORMAT; goto out; }
    /* envelope */
    char verr[400] = "";
    bbs_v V = {verr, sizeof verr, 0}, *v = &V;
    static const char *const K[] = {"schema", "request_id", "capability", "operation", "input", "deadline_ms", 0};
    const char *rid = NULL, *cap = NULL, *op = NULL;
    if (cJSON_IsObject(req)) {
        const cJSON *x = cJSON_GetObjectItemCaseSensitive(req, "request_id");
        if (cJSON_IsString(x) && bbs_pat_uuid(x->valuestring)) rid = x->valuestring;
        x = cJSON_GetObjectItemCaseSensitive(req, "capability");
        if (cJSON_IsString(x) && strlen(x->valuestring) <= 36 && strchr(x->valuestring, '@')) cap = x->valuestring;
        x = cJSON_GetObjectItemCaseSensitive(req, "operation");
        if (cJSON_IsString(x) && x->valuestring[0] >= 'a' && x->valuestring[0] <= 'z' && strlen(x->valuestring) <= 48) {
            op = x->valuestring; for (const char *q = op; *q; q++) if (!((*q >= 'a' && *q <= 'z') || (*q >= '0' && *q <= '9') || *q == '_')) op = NULL; }
    }
    if (!rid || !cap || !op) { bbs_err(err, errcap, "request envelope lacks a valid request_id/capability/operation"); status = BBF_E_ARG; goto out; }
    bbs_out o; memset(&o, 0, sizeof o);
    if (bbs_v_keys(v, req, "request", K, NULL)) { status = BBF_E_ARG; snprintf(o.msg, sizeof o.msg, "%s", verr); goto result; }
    {
        const cJSON *sc = cJSON_GetObjectItemCaseSensitive(req, "schema");
        if (!cJSON_IsString(sc) || strcmp(sc->valuestring, "blueberry.engine_request.v1")) { status = BBF_E_ARG; snprintf(o.msg, sizeof o.msg, "schema must be blueberry.engine_request.v1"); goto result; }
        const cJSON *dl = cJSON_GetObjectItemCaseSensitive(req, "deadline_ms");
        if (!cJSON_IsNull(dl)) {
            int64_t ms;
            if (bbs_v_int(v, req, "request", "deadline_ms", 1, 86400000, &ms)) { status = BBF_E_ARG; snprintf(o.msg, sizeof o.msg, "%s", verr); goto result; }
            ctx.deadline = bbs_now() + (double)ms / 1000.0;
        }
        if (!cJSON_IsObject(cJSON_GetObjectItemCaseSensitive(req, "input"))) { status = BBF_E_ARG; snprintf(o.msg, sizeof o.msg, "input must be an object"); goto result; }
    }
    if (strcmp(cap, BBF_CAP_SUBTITLE_V1)) { status = BBF_E_UNSUPPORTED; snprintf(o.msg, sizeof o.msg, "capability %s is not provided by %s (provides subtitle@1)", cap, BBS_MODULE_ID); goto result; }
    {
        int known = 0;
        for (size_t i = 0; i < sizeof k_ops / sizeof k_ops[0]; i++) if (!strcmp(op, k_ops[i])) known = 1;
        if (!known) { status = BBF_E_UNSUPPORTED; snprintf(o.msg, sizeof o.msg, "operation %s is not a subtitle@1 operation", op); goto result; }
        int need = strcmp(op, "compose") ? 1 : 0;
        if (npaths != need) { status = BBF_E_ARG; snprintf(o.msg, sizeof o.msg, "operation %s takes %d local path(s), got %d", op, need, (int)npaths); goto result; }
        for (int i = 0; i < npaths; i++) if (!local_paths[i]) { status = BBF_E_ARG; snprintf(o.msg, sizeof o.msg, "local_paths[%d] is NULL", i); goto result; }
    }
    if ((status = bbs_ctx_stop(&ctx))) goto result;
    bbs_ctx_progress(&ctx, 0.0, op);
    {
        const cJSON *in = cJSON_GetObjectItemCaseSensitive(req, "input");
        if (!strcmp(op, "compose")) status = bbs_op_compose(&ctx, in, &o);
        else if (!strcmp(op, "render_preview")) status = bbs_op_render_preview(&ctx, in, local_paths[0], &o);
        else if (!strcmp(op, "import_srt")) status = bbs_op_import_srt(&ctx, in, local_paths[0], &o);
        else status = bbs_op_export(&ctx, op, in, local_paths[0], &o);
    }
    /* cancellation/deadline observed after the operation finished its last poll: an output written under its final name
     * is a completed result (the contract's "no output under the final name" applies to unfinished work) */
result:
    {
        if (status != BBF_OK && o.output) { cJSON_Delete(o.output); o.output = NULL; }
        if (status == BBF_CANCELLED && !o.msg[0]) snprintf(o.msg, sizeof o.msg, "cancelled");
        if (status == BBF_E_TIMEOUT && !o.msg[0]) snprintf(o.msg, sizeof o.msg, "deadline_ms expired");
        utf8_trim(o.msg, 500);
        cJSON *r = cJSON_CreateObject();
        cJSON_AddStringToObject(r, "schema", "blueberry.engine_result.v1");
        cJSON_AddStringToObject(r, "request_id", rid);
        cJSON_AddStringToObject(r, "status", status_name(status));
        if (o.output) cJSON_AddItemToObject(r, "output", o.output); else cJSON_AddNullToObject(r, "output");
        cJSON_AddStringToObject(r, "message", o.msg);
        cJSON_AddStringToObject(r, "capability", cap);
        cJSON_AddStringToObject(r, "operation", op);
        bbs_buf b = {0};
        int wrc = bbs_json_write(&b, r, 0);
        cJSON_Delete(r);
        if (wrc || !b.p) { bbs_buf_free(&b); bbs_err(err, errcap, "result serialisation failed"); status = BBF_E_INTERNAL; goto out; }
        *out_result_json = bbs_owned_strdup(b.p);
        bbs_buf_free(&b);
        if (!*out_result_json) { bbs_err(err, errcap, "out of memory"); status = BBF_E_INTERNAL; goto out; }
        if (status != BBF_OK) bbs_err(err, errcap, "%s", o.msg);
    }
out:
    cJSON_Delete(req);
    BBS_ADEC(&g_bbs.calls);
    return status;
}

static void e_free(void *p) { bbs_free_mem(p); }

static const bbf_engine_v1 k_subtitle = { BBF_INTEROP_ABI, (uint32_t)sizeof(bbf_engine_v1), e_describe, e_run, e_free };

/* ---------------------------------------------------------------- module lifecycle */
static int m_create(const bbf_host_api *host, const char *package_dir, bbf_module_inst **out, char *err, size_t el) {
    if (!out) return BBF_E_ARG;
    *out = NULL;
    if (!host || host->abi != BBF_MODULE_ABI || host->size < offsetof(bbf_host_api, log) + sizeof(void (*)(void))) {
        bbs_err(err, el, "host ABI mismatch"); return BBF_E_INCOMPATIBLE; }
    if (host->core_api != 1) { bbs_err(err, el, "core API %u unsupported (need 1)", host->core_api); return BBF_E_INCOMPATIBLE; }
    if (BBS_ALOAD(&g_inst)) { bbs_err(err, el, "subtitle module already instantiated in this process"); return BBF_E_STATE; }
    bbf_module_inst *m = (bbf_module_inst *)calloc(1, sizeof *m);
    if (!m) { bbs_err(err, el, "out of memory"); return BBF_E_INTERNAL; }
    m->host = host;
    snprintf(m->package_dir, sizeof m->package_dir, "%s", package_dir ? package_dir : "");
    if (host->size >= offsetof(bbf_host_api, path) + sizeof(void (*)(void)) && host->path) {
        const char *pr = host->path(BBF_ROOT_PACKAGES);
        if (pr) snprintf(m->packages_root, sizeof m->packages_root, "%s", pr);
    }
    /* PH06-IJ-ADOPT01: native contract 1.5.0 host services (size-gated; every asset member used must be present) */
    if (host->size >= BBF_HOST_API_V1_1_SIZE && host->services && host->services->abi == 1 &&
        BBF_TABLE_HAS(host->services, bbf_host_services_v1, asset_release) && host->services->asset_acquire && host->services->asset_file_open &&
        host->services->asset_file_read && host->services->asset_file_close && host->services->asset_inventory_json && host->services->asset_release) {
        m->svc = host->services; m->module_ctx = host->module_ctx;
    }
    BBS_ASTORE(&g_inst, m);
    bbs_log(1, "subtitle@1 asset resolution: %s", m->svc ? "host verified asset services (native 1.5.0)" : m->packages_root[0] ? "engineering packages layout (host without asset services)" : "none (no asset service)");
    bbs_log(1, "subtitle@1 ready: %s %s (source %s), compositor %s", BBS_MODULE_ID, BBS_VERSION, BBS_SOURCE_SHA, bbsc_renderer_version());
    *out = m;
    return BBF_OK;
}
static int m_active_work(bbf_module_inst *m) { (void)m; return BBS_ALOAD(&g_bbs.calls) + BBS_ALOAD(&g_bbs.results); }
static void m_destroy(bbf_module_inst *m) {
    if (!m) return;
    if (m_active_work(m)) { bbs_log(3, "destroy() with active work %d: refused, instance kept", m_active_work(m)); return; }
#ifdef BBS_SEMANTIC_MODEL
    bbs_semantic_model_shutdown();   /* PH06-SEM-ACT03 FP32 variant only: the retained FP32 session ends with the instance */
#endif
    if (BBS_ALOAD(&g_inst) == m) BBS_ASTORE(&g_inst, (bbf_module_inst *)NULL);
    free(m);
}
static const void *m_query(bbf_module_inst *m, const char *cap) {
    (void)m;
    if (cap && !strcmp(cap, BBF_CAP_SUBTITLE_V1)) return &k_subtitle;
    return NULL;
}
static void m_cancel_all(bbf_module_inst *m) { if (m) BBS_AINC(&m->cancel_epoch); }
static void m_resources(bbf_module_inst *m, bbf_mod_resources *r) {
    (void)m;
    if (!r || r->size < sizeof(bbf_mod_resources)) return;
    r->worker_threads = 0;   /* no threads of its own: work runs on the calling host job */
    r->open_handles = BBS_ALOAD(&g_bbs.results);
    r->bytes_reserved = (uint64_t)__atomic_load_n(&g_bbs.result_bytes, __ATOMIC_ACQUIRE);
    r->rendering = BBS_ALOAD(&g_bbs.calls) > 0;
}

static const bbf_module_desc k_desc = {
    BBF_MODULE_ABI, (uint32_t)sizeof(bbf_module_desc), BBS_MODULE_ID, BBS_VERSION, 1, 1,
    BBF_CAP_SUBTITLE_V1, "", m_create, m_destroy, m_query, m_active_work, m_cancel_all, m_resources
};

BBF_MODULE_EXPORT const bbf_module_desc *bbf_module_entry(uint32_t host_abi);
BBF_MODULE_EXPORT const bbf_module_desc *bbf_module_entry(uint32_t host_abi) {
    return host_abi == BBF_MODULE_ABI ? &k_desc : NULL;
}
