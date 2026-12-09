/* CR-002 I01 test engine module (A-CORE). Never staged, never shipped; signed only with test-trust fixture keys.
 * Exposes director@1 (validate_scene, behaviour selected by bb.test.interop@1) and the TEST-ONLY bb.test.interop@1
 * control table whose ctl() drives every 1.5.0 host service from inside the module, exactly as an engine would:
 *   "mode <ok|badjson|noecho|wrongstatus|nooutput|slow|warnings|resultoncancel|badhandle>" (badhandle: render_preview
 *   returns another output handle than the request's OutputRef, VAL-03 end to end)
 *   "services"                         -> "size=<n>" or "none"
 *   "path_packages"                    -> "null" or the path
 *   "asset <exact|active> <id> [ver] [msha|-] [content_path content_sha]" -> "<STATUS> <version> <msha>"
 *   "file <path>"                      -> "<STATUS> <bytes> <sha256> <first bytes>" (newest asset lease)
 *   "read <path> <offset> <n>"         -> "<STATUS> <data>" (streaming read through the held handle)
 *   "list [kind]"                      -> "<STATUS> <json>"
 *   "inventory"                        -> "<STATUS> <json>"
 *   "release_assets"                   -> "OK <n>"
 *   "runtime <id>"                     -> "<STATUS> <version> <abi>"
 *   "call"                             -> "OK <bbtestrt_get()>" through runtime_symbol of the newest runtime lease
 *   "release_runtimes"                 -> "OK <n>"
 *   "leak"                             -> keep every lease at destroy() (contract-violation fixture)
 *   "counts"                           -> "assets=<n> runtimes=<n> calls=<n>" */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "bbf/bbf_interop.h"
#include "bbf/bbf_platform.h"   /* BBF_ROOT_* (header only) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#include <windows.h>
#define BBF_TEST_DLL_SUFFIX ".dll"
static void nap(void) { Sleep(5); }
#else
#include <time.h>
#define BBF_TEST_DLL_SUFFIX ".so"
static void nap(void) { struct timespec ts; ts.tv_sec = 0; ts.tv_nsec = 5000000L; nanosleep(&ts, NULL); }
#endif
#ifndef BB_INTEROP_ID
#define BB_INTEROP_ID "bb.test.interop"
#endif

BBF_MODULE_EXPORT const bbf_module_desc *bbf_module_entry(uint32_t host_abi);

typedef struct bb_interop_ctl_v1 {
    uint32_t abi, size;
    int (*ctl)(bbf_module_inst *m, const char *cmd, char *out, size_t cap);
} bb_interop_ctl_v1;

#define MAXL 16
struct bbf_module_inst {
    const bbf_host_api *host;
    const bbf_host_services_v1 *svc;
    void *ctx;
    char mode[32];
    bbf_asset_lease *assets[MAXL];
    int nassets;
    bbf_runtime_lease *rts[MAXL];
    int nrts;
    bbf_asset_file *files[64];
    int nfiles;
    int leak;
    volatile int calls;
};

static const char *after(const char *s, const char *key) {
    const char *p = strstr(s, key);
    if (!p) return NULL;
    p += strlen(key);
    while (*p == ' ' || *p == ':' ) p++;
    return p;
}
/* request_id of the request (schema-valid: a quoted UUID) */
static void request_id(const char *req, char out[40]) {
    const char *p = after(req, "\"request_id\"");
    size_t i = 0;
    out[0] = 0;
    if (!p || *p != '"') return;
    p++;
    while (*p && *p != '"' && i < 39) out[i++] = *p++;
    out[i] = 0;
}
static char *dup(const char *s) { size_t n = strlen(s); char *o = (char *)malloc(n + 1); if (o) memcpy(o, s, n + 1); return o; }

static int dir_run(bbf_module_inst *m, const char *request_json, const char *const *local_paths, int32_t local_path_count,
                   const bbf_progress *progress, char **out_result_json, char *err, size_t errcap) {
    char rid[40], buf[1024];
    const char *op = strstr(request_json, "\"validate_scene\"") ? "validate_scene" : "render_preview";
    (void)local_paths; (void)local_path_count; (void)err; (void)errcap;
    *out_result_json = NULL;
    m->calls++;
    request_id(request_json, rid);
    if (!strcmp(m->mode, "slow") || !strcmp(m->mode, "resultoncancel")) {
        int i;
        for (i = 0; i < 4000; i++) {   /* <= 20 s; cooperative: checks the host flag every 5 ms */
            if (progress && progress->cancel && *progress->cancel) {
                if (!strcmp(m->mode, "resultoncancel")) {
                    snprintf(buf, sizeof buf, "{\"schema\":\"blueberry.engine_result.v1\",\"request_id\":\"%s\",\"capability\":\"director@1\",\"operation\":\"%s\",\"status\":\"BBF_CANCELLED\",\"output\":null,\"message\":\"\"}", rid, op);
                    *out_result_json = dup(buf);
                }
                m->calls--;
                return BBF_CANCELLED;
            }
            nap();
        }
    }
    if (!strcmp(m->mode, "badjson")) snprintf(buf, sizeof buf, "{\"schema\":");
    else if (!strcmp(m->mode, "noecho")) snprintf(buf, sizeof buf, "{\"schema\":\"blueberry.engine_result.v1\",\"request_id\":\"00000000-0000-4000-8000-000000000000\",\"capability\":\"director@1\",\"operation\":\"%s\",\"status\":\"BBF_OK\",\"output\":{\"schema\":\"blueberry.director_validation.v1\",\"valid\":true,\"issues\":[]},\"message\":\"\"}", op);
    else if (!strcmp(m->mode, "wrongstatus")) snprintf(buf, sizeof buf, "{\"schema\":\"blueberry.engine_result.v1\",\"request_id\":\"%s\",\"capability\":\"director@1\",\"operation\":\"%s\",\"status\":\"BBF_E_IO\",\"output\":null,\"message\":\"\"}", rid, op);
    else if (!strcmp(m->mode, "nooutput")) snprintf(buf, sizeof buf, "{\"schema\":\"blueberry.engine_result.v1\",\"request_id\":\"%s\",\"capability\":\"director@1\",\"operation\":\"%s\",\"status\":\"BBF_OK\",\"output\":null,\"message\":\"\"}", rid, op);
    else if (!strcmp(op, "render_preview")) {   /* PreviewOutput echoing the request's OutputRef handle (badhandle: another) */
        char hd[40] = "";
        const char *o = after(request_json, "\"output\"");
        const char *hp = o ? after(o, "\"handle\"") : NULL;
        size_t i = 0;
        if (hp && *hp == '"') { hp++; while (*hp && *hp != '"' && i < 39) hd[i++] = *hp++; hd[i] = 0; }
        if (!strcmp(m->mode, "badhandle")) snprintf(hd, sizeof hd, "00000000-0000-4000-8000-0000000000fe");
        snprintf(buf, sizeof buf, "{\"schema\":\"blueberry.engine_result.v1\",\"request_id\":\"%s\",\"capability\":\"director@1\",\"operation\":\"render_preview\",\"status\":\"BBF_OK\",\"output\":{\"schema\":\"blueberry.preview_result.v1\",\"output\":{\"handle\":\"%s\",\"sha256\":\"e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855\",\"size\":0,\"media_type\":\"image/png\"},\"width\":1280,\"height\":720},\"message\":\"\"}", rid, hd);
    }
    else snprintf(buf, sizeof buf, "{\"schema\":\"blueberry.engine_result.v1\",\"request_id\":\"%s\",\"capability\":\"director@1\",\"operation\":\"%s\",\"status\":\"BBF_OK\",\"output\":{\"schema\":\"blueberry.director_validation.v1\",\"valid\":true,\"issues\":[]},\"message\":\"\"}", rid, op);
    *out_result_json = dup(buf);
    m->calls--;
    return BBF_OK;
}
static int dir_describe(bbf_module_inst *m, char **out) { (void)m; *out = dup("{}"); return BBF_OK; }
static void dir_free(void *p) { free(p); }
static const bbf_engine_v1 g_dir = { BBF_INTEROP_ABI, (uint32_t)sizeof(bbf_engine_v1), dir_describe, dir_run, dir_free };

static const char *sn(int st) {
    switch (st) {
    case BBF_OK: return "OK"; case BBF_E_NOT_FOUND: return "NOT_FOUND"; case BBF_E_UNAVAILABLE: return "UNAVAILABLE";
    case BBF_E_VERIFY: return "VERIFY"; case BBF_E_BUSY: return "BUSY"; case BBF_E_FORBIDDEN: return "FORBIDDEN";
    case BBF_E_STATE: return "STATE"; case BBF_E_ARG: return "ARG"; case BBF_E_CONFLICT: return "CONFLICT";
    case BBF_E_DEPENDENCY: return "DEPENDENCY"; case BBF_E_UNSAFE: return "UNSAFE"; case BBF_E_UNTRUSTED: return "UNTRUSTED";
    default: return "OTHER";
    }
}

static int ctl(bbf_module_inst *m, const char *cmd, char *out, size_t cap) {
    char a[8][256];
    int n = 0, st;
    bbf_error e;
    const char *p = cmd;
    memset(a, 0, sizeof a);
    while (*p && n < 8) {
        size_t k = 0;
        while (*p == ' ') p++;
        while (*p && *p != ' ' && k < 255) a[n][k++] = *p++;
        if (k) n++;
    }
    memset(&e, 0, sizeof e);
    out[0] = 0;
    if (!strcmp(a[0], "mode")) { size_t l = strlen(a[1]); if (l >= sizeof m->mode) l = sizeof m->mode - 1; memcpy(m->mode, a[1], l); m->mode[l] = 0; snprintf(out, cap, "OK"); return BBF_OK; }
    if (!strcmp(a[0], "leak")) { m->leak = 1; snprintf(out, cap, "OK"); return BBF_OK; }
    if (!strcmp(a[0], "services")) { if (m->svc) snprintf(out, cap, "size=%u", (unsigned)m->svc->size); else snprintf(out, cap, "none"); return BBF_OK; }
    if (!strcmp(a[0], "path_packages")) { const char *x = m->host->path(BBF_ROOT_PACKAGES); snprintf(out, cap, "%s", x ? x : "null"); return BBF_OK; }
    if (!strcmp(a[0], "counts")) { snprintf(out, cap, "assets=%d runtimes=%d calls=%d", m->nassets, m->nrts, m->calls); return BBF_OK; }
    if (!m->svc) { snprintf(out, cap, "UNAVAILABLE"); return BBF_E_UNAVAILABLE; }
    if (!strcmp(a[0], "asset")) {
        bbf_asset_ref r;
        bbf_asset_info info;
        bbf_asset_lease *l = NULL;
        memset(&r, 0, sizeof r);
        r.abi = 1; r.size = (uint32_t)sizeof r;
        r.package_id = a[2];
        if (!strcmp(a[1], "exact")) { r.flags = BBF_ASSET_PIN_EXACT; r.version = a[3]; if (n > 4 && strcmp(a[4], "-")) r.manifest_sha256 = a[4]; if (n > 6) { r.content_path = a[5]; r.content_sha256 = a[6]; } }
        else r.flags = BBF_ASSET_ACTIVE;
        memset(&info, 0, sizeof info);
        info.abi = 1; info.size = (uint32_t)sizeof info;
        st = m->svc->asset_acquire(m->ctx, &r, &l, &info, &e);
        if (st == BBF_OK && m->nassets < MAXL) m->assets[m->nassets++] = l;
        snprintf(out, cap, "%s %s %s %s", sn(st), st == BBF_OK ? info.version : "-", st == BBF_OK ? info.manifest_sha256 : "-", st == BBF_OK ? "" : e.message);
        return st;
    }
    if (!strcmp(a[0], "file") || !strcmp(a[0], "read")) {
        bbf_asset_file *f = NULL;
        bbf_asset_view v;
        if (!m->nassets) { snprintf(out, cap, "STATE"); return BBF_E_STATE; }
        memset(&v, 0, sizeof v);
        v.abi = 1; v.size = (uint32_t)sizeof v;
        st = m->svc->asset_file_open(m->assets[m->nassets - 1], a[1], &f, !strcmp(a[0], "file") ? &v : NULL, &e);
        if (st != BBF_OK) { snprintf(out, cap, "%s %s", sn(st), e.message); return st; }
        if (m->nfiles < 64) m->files[m->nfiles++] = f;
        if (!strcmp(a[0], "file")) snprintf(out, cap, "OK %llu %s %.16s", (unsigned long long)v.bytes, v.sha256, v.data ? (const char *)v.data : "");
        else {
            char data[128];
            size_t got = 0;
            unsigned long long off = strtoull(a[2], NULL, 10);
            size_t want = (size_t)strtoul(a[3], NULL, 10);
            if (want >= sizeof data) want = sizeof data - 1;
            st = m->svc->asset_file_read(f, off, data, want, &got, &e);
            data[got] = 0;
            snprintf(out, cap, "%s %s", sn(st), data);
        }
        return st;
    }
    if (!strcmp(a[0], "list") || !strcmp(a[0], "inventory")) {
        char *j = NULL;
        st = !strcmp(a[0], "list") ? m->svc->asset_list(m->ctx, n > 1 ? a[1] : NULL, &j, &e)
                                   : (m->nassets ? m->svc->asset_inventory_json(m->assets[m->nassets - 1], &j, &e) : BBF_E_STATE);
        snprintf(out, cap, "%s %s", sn(st), j ? j : e.message);
        if (j) m->svc->host_free(m->ctx, j);
        return st;
    }
    if (!strcmp(a[0], "release_assets")) {
        int k, c = m->nassets;
        for (k = 0; k < m->nfiles; k++) m->svc->asset_file_close(m->files[k]);
        m->nfiles = 0;
        for (k = 0; k < m->nassets; k++) m->svc->asset_release(m->assets[k]);
        m->nassets = 0;
        snprintf(out, cap, "OK %d", c);
        return BBF_OK;
    }
    if (!strcmp(a[0], "runtime")) {
        bbf_runtime_lease *l = NULL;
        bbf_runtime_info info;
        memset(&info, 0, sizeof info);
        info.abi = 1; info.size = (uint32_t)sizeof info;
        st = m->svc->runtime_acquire(m->ctx, a[1], &l, &info, &e);
        if (st == BBF_OK && m->nrts < MAXL) m->rts[m->nrts++] = l;
        snprintf(out, cap, "%s %s %s %s", sn(st), st == BBF_OK ? info.version : "-", st == BBF_OK && info.interface_abi ? info.interface_abi : "-", st == BBF_OK ? "" : e.message);
        return st;
    }
    if (!strcmp(a[0], "call")) {
        void *sym;
        int (*fn)(void);
        if (!m->nrts) { snprintf(out, cap, "STATE"); return BBF_E_STATE; }
        sym = m->svc->runtime_symbol(m->rts[m->nrts - 1], n > 1 ? a[1] : "bbtestrt_b" BBF_TEST_DLL_SUFFIX, n > 2 ? a[2] : "bbtestrt_get");
        if (!sym) { snprintf(out, cap, "NOT_FOUND"); return BBF_E_NOT_FOUND; }
        memcpy(&fn, &sym, sizeof fn);
        snprintf(out, cap, "OK %d", fn());
        return BBF_OK;
    }
    if (!strcmp(a[0], "release_runtimes")) {
        int k, c = m->nrts;
        for (k = 0; k < m->nrts; k++) m->svc->runtime_release(m->rts[k]);
        m->nrts = 0;
        snprintf(out, cap, "OK %d", c);
        return BBF_OK;
    }
    snprintf(out, cap, "ARG unknown command");
    return BBF_E_ARG;
}
static const bb_interop_ctl_v1 g_ctl = { 1, (uint32_t)sizeof(bb_interop_ctl_v1), ctl };

static int create(const bbf_host_api *host, const char *package_dir, bbf_module_inst **out, char *err, size_t errcap) {
    bbf_module_inst *m = (bbf_module_inst *)calloc(1, sizeof *m);
    (void)package_dir; (void)err; (void)errcap;
    if (!m) return BBF_E_INTERNAL;
    m->host = host;
    if (BBF_TABLE_HAS(host, bbf_host_api, services) && host->services && host->services->size >= (uint32_t)BBF_HOST_SERVICES_V1_SIZE) {
        m->svc = host->services;
        m->ctx = host->module_ctx;
    }
    snprintf(m->mode, sizeof m->mode, "ok");
    *out = m;
    return BBF_OK;
}
static void destroy(bbf_module_inst *m) {
    int k;
    if (!m) return;
    if (m->svc && !m->leak) {   /* instance-owned references are released here (Amendment A) */
        for (k = 0; k < m->nfiles; k++) m->svc->asset_file_close(m->files[k]);
        for (k = 0; k < m->nassets; k++) m->svc->asset_release(m->assets[k]);
        for (k = 0; k < m->nrts; k++) m->svc->runtime_release(m->rts[k]);
    }
    free(m);
}
static const void *query(bbf_module_inst *m, const char *cap) {
    (void)m;
    if (!strcmp(cap, BBF_CAP_DIRECTOR_V1)) return &g_dir;
    if (!strcmp(cap, "bb.test.interop@1")) return &g_ctl;
    return NULL;
}
static int active_work(bbf_module_inst *m) { return m ? m->calls : 0; }   /* accounts 1/2 only - never leases */
static void cancel_all(bbf_module_inst *m) { (void)m; }
static void resources(bbf_module_inst *m, bbf_mod_resources *r) { (void)m; (void)r; }

static const bbf_module_desc g_desc = {
    BBF_MODULE_ABI, (uint32_t)sizeof(bbf_module_desc), BB_INTEROP_ID, "1.0.0", 1, 1,
    "director@1,bb.test.interop@1", "", create, destroy, query, active_work, cancel_all, resources
};
const bbf_module_desc *bbf_module_entry(uint32_t host_abi) { return host_abi == BBF_MODULE_ABI ? &g_desc : NULL; }
