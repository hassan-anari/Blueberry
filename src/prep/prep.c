/* PRV-R09 — model preparation service (see src/prep/api/bb_prep.h). Owner: PRV-R09.
 *
 * Layout under work_root (all app-owned, local, never inside the install folder or a git tree):
 *   dl/<sha256>[.part]        pinned runtime/wheel archives (resumable; deleted once extracted)
 *   env/<key>/py/             extracted pinned CPython runtime (+ <pth> written by the service, + wheel data files)
 *   env/<key>/w/<sha16>/      one extracted pinned wheel per directory (listed in <pth>), w/<sha16>.ok stamps
 *   env/<key>/ENV.ok          stamp of a complete environment (runtime sha + every wheel sha)
 *   j/<sha12(id@version)>/    one recipe's job: src/ (embedded sources, verified), pinned upstream downloads at their
 *                             recipe destinations, out/ (the package the step wrote), prep.log
 * Nothing in j/ survives a successful install; cancellation keeps j/ (resume). */
#include "prep_internal.h"
#include "bbf/bbf_crypto.h"
#include "bbf/bbf_file.h"
#include "bbf/bbf_net.h"
#include "bbf/bbf_platform.h"
#include "cJSON.h"
#include "miniz.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define P_MAX 1024
#define MIB (1024ull * 1024ull)

struct bbf_prep {
    bbf_pkgmgr *pm;
    char root[P_MAX];
    int keep_toolchain;
    cJSON *doc;
    char *test_sources;
    char *test_interp;
    bbf_mutex *mu;
    int running;
};

/* ------------------------------------------------------------------ small helpers */
static int pj(char *out, const char *a, const char *b) { return bbf_path_join(out, P_MAX, a, b); }
static int pj3(char *out, const char *a, const char *b, const char *c) {
    char t[P_MAX];
    if (pj(t, a, b) != BBF_OK) return BBF_E_ARG;
    return pj(out, t, c);
}
static const char *js(const cJSON *o, const char *k) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsString(v) ? v->valuestring : NULL;
}
static uint64_t ju(const cJSON *o, const char *k) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsNumber(v) && v->valuedouble > 0 ? (uint64_t)v->valuedouble : 0;
}
static void hex12(const char *s, char out[13]) {
    char h[65];
    bbf_sha256_hex(s, strlen(s), h);
    memcpy(out, h, 12); out[12] = 0;
}
/* repository-relative "a/b/c" made native under base */
static int rel_join(char *out, const char *base, const char *rel) {
    char tmp[P_MAX];
    size_t i;
    if (!rel || !rel[0] || rel[0] == '/' || strstr(rel, "..") || strchr(rel, ':') || strchr(rel, '\\')) return BBF_E_ARG;
    if (bbf_strlcpy(tmp, rel, sizeof tmp) >= sizeof tmp) return BBF_E_ARG;
#ifdef _WIN32
    for (i = 0; tmp[i]; i++) if (tmp[i] == '/') tmp[i] = '\\';
#else
    (void)i;
#endif
    return pj(out, base, tmp);
}
static void parent_of(const char *p, char *out) {
    char *s, *s2;
    bbf_strlcpy(out, p, P_MAX);
    s = strrchr(out, '/'); s2 = strrchr(out, '\\');
    if (s2 > s) s = s2;
    if (s) *s = 0;
}
static int file_ok(const char *path, const char *sha, uint64_t bytes) {
    char h[65];
    uint64_t n = 0;
    if (!bbf_exists(path)) return 0;
    if (bbf_sha256_file(path, h, &n) != BBF_OK) return 0;
    return n == bytes && !strcmp(h, sha);
}
static uint64_t file_size(const char *path) {
    bbf_file *f = NULL;
    uint64_t n = 0;
    if (bbf_file_open(path, BBF_FILE_READ, 0, &f, NULL) != BBF_OK) return 0;
    bbf_file_size(f, &n);
    bbf_file_close(f);
    return n;
}

/* ------------------------------------------------------------------ progress */
typedef struct prog { const bbf_progress *pr; double lo, hi; const char *stage; } prog;
static void prog_set(prog *g, double f) {
    double v;
    if (!g->pr || !g->pr->report) return;
    if (f < 0) f = 0;
    if (f > 1) f = 1;
    v = g->lo + (g->hi - g->lo) * f;
    g->pr->report(g->pr->user, v, g->stage);
}
static int cancelled(const bbf_progress *pr) { return pr && pr->cancel && *pr->cancel; }

/* ------------------------------------------------------------------ recipes */
static cJSON *find_recipe(bbf_prep *p, const char *id, const char *ver) {
    cJSON *r, *rs = cJSON_GetObjectItemCaseSensitive(p->doc, "recipes");
    cJSON_ArrayForEach(r, rs) {
        const char *i = js(r, "id"), *v = js(r, "version");
        if (i && v && !strcmp(i, id) && bbf_version_identical(v, ver)) return r;
    }
    return NULL;
}
static cJSON *runtime_of(bbf_prep *p, const cJSON *r) {
    const char *k = js(r, "runtime");
    return k ? cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(p->doc, "runtimes"), k) : NULL;
}
static cJSON *toolchain_of(bbf_prep *p, const cJSON *r) {
    const char *k = js(r, "toolchain");
    return k ? cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(p->doc, "toolchains"), k) : NULL;
}
static int platform_supported(bbf_prep *p) {
    if (p->test_interp) return 1;
    return !strcmp(bbf_platform_tag(), "windows-x64");
}
static void env_key(bbf_prep *p, const cJSON *r, char out[13]) {
    const cJSON *rt = runtime_of(p, r);
    char s[256];
    snprintf(s, sizeof s, "%s|%s", rt ? js(rt, "sha256") : "", js(r, "toolchain") ? js(r, "toolchain") : "-");
    hex12(s, out);
}
static void job_dir(bbf_prep *p, const cJSON *r, char *out) {
    char s[300], k[13], j[P_MAX];
    snprintf(s, sizeof s, "%s@%s", js(r, "id"), js(r, "version"));
    hex12(s, k);
    pj(j, p->root, "j");
    pj(out, j, k);
}

/* the exact installed identity: 1 installed (exact), 2 another version active, 0 not installed */
static int installed_state(bbf_prep *p, const cJSON *r, char *detail, size_t cap) {
    char act[64];
    const cJSON *idn = cJSON_GetObjectItemCaseSensitive(r, "identity");
    const char *want = idn ? js(idn, "manifest_sha256") : NULL;
    int a = bbf_pkg_active(p->pm, js(r, "id"), act, sizeof act, NULL, 0);
    if (detail && cap) detail[0] = 0;
    if (a != 1) return 0;
    if (!bbf_version_identical(act, js(r, "version"))) { if (detail) snprintf(detail, cap, "version %s is active", act); return 2; }
    if (want) {   /* issued identity: the registry's manifest digest must be exactly the issued one */
        bbf_error e;
        char *l = bbf_pkg_list_json(p->pm, &e);
        cJSON *d = l ? cJSON_Parse(l) : NULL, *pk;
        int ok = 0;
        bbf_free(l);
        cJSON_ArrayForEach(pk, cJSON_GetObjectItemCaseSensitive(d, "packages")) {
            const char *i = js(pk, "id"), *v = js(pk, "version"), *m = js(pk, "manifest_sha256");
            if (i && v && !strcmp(i, js(r, "id")) && bbf_version_identical(v, act)) ok = m && !strcmp(m, want);
        }
        cJSON_Delete(d);
        if (!ok) { if (detail) snprintf(detail, cap, "installed %s@%s is not the issued identity", js(r, "id"), act); return 2; }
    }
    return 1;
}
static int requires_missing(bbf_prep *p, const cJSON *r, char *out, size_t cap) {
    const cJSON *q;
    int n = 0;
    if (out && cap) out[0] = 0;
    cJSON_ArrayForEach(q, cJSON_GetObjectItemCaseSensitive(r, "requires")) {
        const char *id = js(q, "id"), *c = js(q, "version");
        char act[64];
        int ok = 0;
        if (!id) continue;
        if (bbf_pkg_active(p->pm, id, act, sizeof act, NULL, 0) == 1)
            ok = !c || ((c[0] >= '0' && c[0] <= '9') ? bbf_version_identical(act, c) : bbf_version_satisfies(act, c));
        if (!ok) {
            n++;
            if (out && cap) {
                size_t l = strlen(out);
                snprintf(out + l, cap - l, "%s%s %s", l ? ", " : "", id, c ? c : "");
            }
        }
    }
    return n;
}
/* bytes still to fetch for this recipe (verified files count as done; a .part counts its present bytes) */
static uint64_t pending_bytes(bbf_prep *p, const cJSON *r, uint64_t *resumable, uint64_t *total) {
    char jd[P_MAX], d[P_MAX], part[P_MAX + 8], envd[P_MAX], k[13], ok[P_MAX];
    const cJSON *f;
    uint64_t need = 0, res = 0, tot = 0;
    const cJSON *rt = runtime_of(p, r), *tc = toolchain_of(p, r);
    job_dir(p, r, jd);
    cJSON_ArrayForEach(f, cJSON_GetObjectItemCaseSensitive(r, "downloads")) {
        uint64_t b = ju(f, "bytes");
        tot += b;
        if (rel_join(d, jd, js(f, "dest")) != BBF_OK) continue;
        if (bbf_exists(d) && file_size(d) == b) continue;   /* verified at run time; cheap here */
        snprintf(part, sizeof part, "%s.part", d);
        if (bbf_exists(part)) { uint64_t h = file_size(part); if (h < b) { res += h; need += b - h; continue; } }
        need += b;
    }
    env_key(p, r, k);
    pj(envd, p->root, "env"); pj(envd, envd, k); pj(ok, envd, "ENV.ok");
    if (!bbf_exists(ok) && !p->test_interp) {
        if (rt) { need += ju(rt, "bytes"); tot += ju(rt, "bytes"); }
        if (tc) { need += ju(tc, "download_bytes"); tot += ju(tc, "download_bytes"); }
    }
    if (resumable) *resumable = res;
    if (total) *total = tot;
    return need;
}

/* ------------------------------------------------------------------ open / close */
bbf_prep *bbf_prep_open(const bbf_prep_config *cfg, bbf_error *err) {
    bbf_prep *p;
    const char *src;
    size_t n = 0;
    char *owned = NULL;
    if (!cfg || cfg->abi != 1 || cfg->size < sizeof *cfg || !cfg->pm || !cfg->work_root || !cfg->work_root[0]) {
        bbf_err(err, BBF_E_ARG, "prep", "bad configuration"); return NULL;
    }
#ifndef BBF_PREP_TEST_SEAMS
    if (cfg->test_recipes_json || cfg->test_sources_dir || cfg->test_interpreter) {
        bbf_err(err, BBF_E_FORBIDDEN, "prep", "test seams are not available in this build"); return NULL;
    }
#endif
    if (bbf_path_is_local(cfg->work_root, err) != BBF_OK) return NULL;
    p = (bbf_prep *)bbf_alloc(sizeof *p);
    if (!p) { bbf_err(err, BBF_E_INTERNAL, "prep", "out of memory"); return NULL; }
    memset(p, 0, sizeof *p);
    p->pm = cfg->pm;
    p->keep_toolchain = cfg->keep_toolchain;
    bbf_strlcpy(p->root, cfg->work_root, sizeof p->root);
    if (cfg->test_recipes_json) {
        if (bbf_read_file(cfg->test_recipes_json, &owned, &n) != BBF_OK) { bbf_free(p); bbf_err(err, BBF_E_NOT_FOUND, "prep", "fixture recipes missing"); return NULL; }
        src = owned;
    } else src = prep_embedded_recipes(&n);
    p->doc = cJSON_ParseWithLength(src, n);
    bbf_free(owned);
    if (!p->doc || strcmp(js(p->doc, "schema") ? js(p->doc, "schema") : "", "blueberry.prep_recipes.v1")) {
        cJSON_Delete(p->doc); bbf_free(p); bbf_err(err, BBF_E_FORMAT, "prep", "recipes unreadable"); return NULL;
    }
    p->test_sources = cfg->test_sources_dir ? bbf_strdup(cfg->test_sources_dir) : NULL;
    p->test_interp = cfg->test_interpreter ? bbf_strdup(cfg->test_interpreter) : NULL;
    p->mu = bbf_mutex_new();
    return p;
}

void bbf_prep_close(bbf_prep *p) {
    if (!p) return;
    cJSON_Delete(p->doc);
    bbf_free(p->test_sources);
    bbf_free(p->test_interp);
    if (p->mu) bbf_mutex_free(p->mu);
    bbf_free(p);
}

/* ------------------------------------------------------------------ list / plan */
char *bbf_prep_list_json(bbf_prep *p, bbf_error *err) {
    cJSON *out, *items, *r;
    char *s, *ret;
    if (!p) { bbf_err(err, BBF_E_ARG, "prep", "NULL handle"); return NULL; }
    out = cJSON_CreateObject();
    cJSON_AddBoolToObject(out, "platform_supported", platform_supported(p));
    items = cJSON_AddArrayToObject(out, "items");
    cJSON_ArrayForEach(r, cJSON_GetObjectItemCaseSensitive(p->doc, "recipes")) {
        cJSON *o = cJSON_CreateObject(), *miss = cJSON_CreateArray(), *q;
        static const char *copy[] = { "id", "version", "kind", "consumer", "role", "title", "license_declared", "redistribution", NULL };
        char det[256], ms[256], envd[P_MAX], k[13], ok[P_MAX];
        bbf_error oe;
        const cJSON *idn = cJSON_GetObjectItemCaseSensitive(r, "identity");
        uint64_t res = 0, tot = 0, need = pending_bytes(p, r, &res, &tot);
        int st = installed_state(p, r, det, sizeof det), i, nm = requires_missing(p, r, ms, sizeof ms);
        memset(&oe, 0, sizeof oe);
        for (i = 0; copy[i]; i++) if (js(r, copy[i])) cJSON_AddStringToObject(o, copy[i], js(r, copy[i]));
        cJSON_AddItemToObject(o, "languages", cJSON_Duplicate(cJSON_GetObjectItemCaseSensitive(r, "languages"), 1));
        cJSON_AddNumberToObject(o, "download_bytes", (double)ju(r, "download_bytes"));
        cJSON_AddNumberToObject(o, "download_remaining_bytes", (double)need);
        cJSON_AddNumberToObject(o, "disk_peak_bytes", (double)ju(r, "disk_peak_bytes"));
        cJSON_AddNumberToObject(o, "installed_bytes", (double)(idn ? ju(idn, "installed_bytes") : 0));
        cJSON_AddNumberToObject(o, "resumable_bytes", (double)res);
        cJSON_ArrayForEach(q, cJSON_GetObjectItemCaseSensitive(r, "requires")) {
            char act[64];
            const char *c = js(q, "version");
            int okq = bbf_pkg_active(p->pm, js(q, "id"), act, sizeof act, NULL, 0) == 1 &&
                      (!c || ((c[0] >= '0' && c[0] <= '9') ? bbf_version_identical(act, c) : bbf_version_satisfies(act, c)));
            if (!okq) cJSON_AddItemToArray(miss, cJSON_Duplicate(q, 1));
        }
        cJSON_AddItemToObject(o, "requires_missing", miss);
        {   /* packages the model needs to be USED (not to be prepared): reported, never installed from here */
            cJSON *nf = cJSON_CreateArray();
            cJSON_ArrayForEach(q, cJSON_GetObjectItemCaseSensitive(r, "needs_for_use")) {
                char act[64];
                const char *c = js(q, "version");
                int okq = bbf_pkg_active(p->pm, js(q, "id"), act, sizeof act, NULL, 0) == 1 && (!c || bbf_version_identical(act, c));
                if (!okq) cJSON_AddItemToArray(nf, cJSON_Duplicate(q, 1));
            }
            cJSON_AddItemToObject(o, "needs_for_use_missing", nf);
        }
        env_key(p, r, k);
        pj(envd, p->root, "env"); pj(envd, envd, k); pj(ok, envd, "ENV.ok");
        cJSON_AddBoolToObject(o, "toolchain_present", bbf_exists(ok));
        if (st == 1) { cJSON_AddStringToObject(o, "state", "installed"); cJSON_AddStringToObject(o, "detail", ""); }
        else if (st == 2) { cJSON_AddStringToObject(o, "state", "other_version"); cJSON_AddStringToObject(o, "detail", det); }
        else if (!platform_supported(p)) { cJSON_AddStringToObject(o, "state", "blocked"); cJSON_AddStringToObject(o, "detail", "local preparation runs on Windows x64 only"); }
        else if (nm) { char m[300]; snprintf(m, sizeof m, "install first: %s", ms); cJSON_AddStringToObject(o, "state", "blocked"); cJSON_AddStringToObject(o, "detail", m); }
        else if (prep_os_path_preflight(p->root, r, toolchain_of(p, r), NULL, &oe) != BBF_OK ||
                 prep_os_system_preflight(toolchain_of(p, r), &oe) != BBF_OK) {   /* D02 B/C: refused before any download */
            cJSON_AddStringToObject(o, "state", "blocked"); cJSON_AddStringToObject(o, "detail", oe.message);
        }
        else if (res) { cJSON_AddStringToObject(o, "state", "partial"); cJSON_AddStringToObject(o, "detail", ""); }
        else { cJSON_AddStringToObject(o, "state", "available"); cJSON_AddStringToObject(o, "detail", ""); }
        (void)tot;
        cJSON_AddItemToArray(items, o);
    }
    s = cJSON_PrintUnformatted(out);
    cJSON_Delete(out);
    ret = s ? bbf_strdup(s) : NULL;
    if (s) cJSON_free(s);
    if (!ret) bbf_err(err, BBF_E_INTERNAL, "prep", "serialisation failed");
    return ret;
}

int bbf_prep_plan_get(bbf_prep *p, const char *id, const char *version, bbf_prep_plan *out, bbf_error *err) {
    cJSON *r;
    uint64_t tot = 0;
    const cJSON *idn;
    if (!p || !id || !version || !out || out->abi != 1 || out->size < sizeof *out) return bbf_err(err, BBF_E_ARG, "prep", "bad arguments");
    if (!(r = find_recipe(p, id, version))) return bbf_err(err, BBF_E_NOT_FOUND, "prep", "no preparation recipe for %s@%s", id, version);
    idn = cJSON_GetObjectItemCaseSensitive(r, "identity");
    out->download_bytes = pending_bytes(p, r, NULL, &tot);
    out->download_total_bytes = tot;
    out->disk_peak_bytes = ju(r, "disk_peak_bytes");
    out->installed_bytes = idn ? ju(idn, "installed_bytes") : 0;
    out->disk_free_bytes = 0;
    bbf_mkdirs(p->root);
    bbf_disk_free_bytes(p->root, &out->disk_free_bytes);
    out->requires_missing = requires_missing(p, r, out->missing, sizeof out->missing);
    out->platform_supported = platform_supported(p);
    return BBF_OK;
}

/* ------------------------------------------------------------------ downloads */
typedef struct dlp { prog *g; uint64_t base, span, have; } dlp;
static void dl_progress(void *u, uint64_t done, uint64_t total) {
    dlp *d = (dlp *)u;
    (void)total;
    if (d->span) prog_set(d->g, (double)(d->base + d->have + done) / (double)d->span);
}
/* fetch url to dest (exact size + sha256); resumable through dest.part; transient failures resume twice */
static int fetch_verified(const char *url, const char *dest, const char *sha, uint64_t bytes, const bbf_progress *pr,
                          prog *g, uint64_t base, uint64_t span, bbf_error *err) {
    char part[P_MAX + 8], dir[P_MAX], h[65];
    int rc = BBF_OK, attempt;
    uint64_t n = 0;
    if (file_ok(dest, sha, bytes)) return BBF_OK;
    if (bbf_exists(dest)) bbf_remove(dest);
    parent_of(dest, dir);
    if ((rc = bbf_mkdirs(dir)) != BBF_OK) return bbf_err(err, rc, "prep", "cannot create %s", dir);
    snprintf(part, sizeof part, "%s.part", dest);
    for (attempt = 0; attempt < 3; attempt++) {
        bbf_net_request rq;
        dlp d;
        uint64_t have = bbf_exists(part) ? file_size(part) : 0;
        if (have > bytes) { bbf_remove(part); have = 0; }
        if (have < bytes) {
            BBF_STRUCT_INIT_HEADER(rq, bbf_net_request, 1);
            rq.url = url;
            rq.max_bytes = bytes;
            rq.total_timeout_ms = (uint32_t)(60000u + (bytes - have) / 64u > BBF_NET_ADAPTER_TIMEOUT_MS ? BBF_NET_ADAPTER_TIMEOUT_MS
                                                                                                    : 60000u + (bytes - have) / 64u);
            rq.cancel = pr ? pr->cancel : NULL;
            d.g = g; d.base = base; d.span = span; d.have = have;
            rq.progress = dl_progress; rq.progress_user = &d;
            rc = bbf_net_download(&rq, part, have > 0, NULL, err);
            if (rc == BBF_CANCELLED || cancelled(pr)) return bbf_err(err, BBF_CANCELLED, "prep", "download cancelled (partial kept for resume)");
            if (rc == BBF_E_FORBIDDEN || rc == BBF_E_UNSAFE || rc == BBF_E_ARG || rc == BBF_E_UNAVAILABLE) return rc;
            if (rc != BBF_OK) continue;   /* network/timeout/interrupted: resume from the partial file */
        }
        n = file_size(part);
        if (n < bytes) { rc = bbf_err(err, BBF_E_INTERRUPTED, "prep", "download of %s incomplete (resumable)", url); continue; }
        if (n > bytes) { bbf_remove(part); return bbf_err(err, BBF_E_UNSAFE, "prep", "download larger than its pinned size"); }
        if (bbf_sha256_file(part, h, &n) != BBF_OK || strcmp(h, sha)) {
            bbf_remove(part);
            return bbf_err(err, BBF_E_VERIFY, "prep", "%s does not match its pinned SHA-256 (deleted, nothing substituted)", url);
        }
        if ((rc = bbf_rename(part, dest)) != BBF_OK) return bbf_err(err, rc, "prep", "cannot finalise %s", dest);
        return BBF_OK;
    }
    return rc;
}

/* ------------------------------------------------------------------ environment */
static int extract_fresh(const char *zip, const char *dst, uint64_t total, uint64_t maxfile, uint32_t files, bbf_error *err) {
    char tmp[P_MAX + 8];
    bbf_extract_limits lim;
    int rc;
    snprintf(tmp, sizeof tmp, "%s.tmp", dst);
    if (bbf_exists(tmp)) bbf_rmtree(tmp);
    if (bbf_exists(dst)) bbf_rmtree(dst);
    lim.max_total_bytes = total ? total : 1; lim.max_file_bytes = maxfile ? maxfile : 1; lim.max_files = files * 2u + 64u; lim.max_ratio = 1000;
    if ((rc = bbf_extract_zip_safe(zip, tmp, &lim, 1, err)) != BBF_OK) return rc;   /* executable content is expected */
    if ((rc = bbf_rename(tmp, dst)) != BBF_OK) { bbf_rmtree(tmp); return bbf_err(err, rc, "prep", "cannot finalise %s", dst); }
    return BBF_OK;
}
/* wheel "<name>.data/data/<rel>" entries are installed into the interpreter's prefix (sys.prefix), as pip does */
static int copy_data_files(const char *wheel_zip, const char *prefix, bbf_error *err) {
    mz_zip_archive z;
    mz_uint i, n;
    int rc = BBF_OK;
    memset(&z, 0, sizeof z);
    if (!mz_zip_reader_init_file(&z, wheel_zip, 0)) return bbf_err(err, BBF_E_FORMAT, "prep", "wheel unreadable");
    n = mz_zip_reader_get_num_files(&z);
    for (i = 0; i < n && rc == BBF_OK; i++) {
        mz_zip_archive_file_stat st;
        const char *m, *rel;
        char out[P_MAX], dir[P_MAX];
        void *buf;
        size_t len = 0;
        if (!mz_zip_reader_file_stat(&z, i, &st) || st.m_is_directory) continue;
        m = strstr(st.m_filename, ".data/data/");
        if (!m || strchr(st.m_filename, '/') < m) continue;   /* only "<dist>.data/data/..." at the top level */
        rel = m + strlen(".data/data/");
        if (!bbf_path_component_safe(rel)) { rc = bbf_err(err, BBF_E_UNSAFE, "prep", "unsafe wheel data path %s", st.m_filename); break; }
        if (rel_join(out, prefix, rel) != BBF_OK) { rc = bbf_err(err, BBF_E_UNSAFE, "prep", "wheel data path rejected"); break; }
        parent_of(out, dir);
        bbf_mkdirs(dir);
        buf = mz_zip_reader_extract_to_heap(&z, i, &len, 0);
        if (!buf) { rc = bbf_err(err, BBF_E_FORMAT, "prep", "wheel data unreadable"); break; }
        if (bbf_write_file_atomic(out, buf, len) != BBF_OK) rc = bbf_err(err, BBF_E_IO, "prep", "cannot install %s", rel);
        mz_free(buf);
    }
    mz_zip_reader_end(&z);
    return rc;
}

typedef struct envinfo { char dir[P_MAX], py[P_MAX], interp[P_MAX]; char pypath[16384]; } envinfo;

static int ensure_env(bbf_prep *p, const cJSON *r, envinfo *ev, const bbf_progress *pr, bbf_error *err) {
    const cJSON *rt = runtime_of(p, r), *tc = toolchain_of(p, r), *w;
    char k[13], ok[P_MAX], dl[P_MAX], f[P_MAX], wd[P_MAX], pth[P_MAX], stamp[P_MAX];
    char *pthtxt = NULL;
    size_t pcap = 65536, plen = 0;
    uint64_t span = 0, base = 0;
    prog g;
    int rc = BBF_OK;
    if (!rt) return bbf_err(err, BBF_E_FORMAT, "prep", "recipe names no runtime");
    env_key(p, r, k);
    pj(ev->dir, p->root, "env"); pj(ev->dir, ev->dir, k);
    pj(ev->py, ev->dir, "py");
    pj(ok, ev->dir, "ENV.ok");
    pj(dl, p->root, "dl");
    ev->pypath[0] = 0;
#ifdef _WIN32
    pj(ev->interp, ev->py, "python.exe");
#else
    pj(ev->interp, ev->py, "python3");
#endif
    if (p->test_interp) bbf_strlcpy(ev->interp, p->test_interp, sizeof ev->interp);
    span = ju(rt, "bytes");
    if (tc) span += ju(tc, "download_bytes");
    g.pr = pr; g.lo = 0.0; g.hi = tc ? 0.30 : 0.05; g.stage = tc ? "toolchain" : "runtime";
    /* python path entries are needed on every run (the test interpreter has no _pth) */
    if (tc) cJSON_ArrayForEach(w, cJSON_GetObjectItemCaseSensitive(tc, "wheels")) {
        char key[17];
        size_t l = strlen(ev->pypath);
        memcpy(key, js(w, "sha256"), 16); key[16] = 0;
        pj3(wd, ev->dir, "w", key);
#ifdef _WIN32
        snprintf(ev->pypath + l, sizeof ev->pypath - l, "%s%s", l ? ";" : "", wd);
#else
        snprintf(ev->pypath + l, sizeof ev->pypath - l, "%s%s", l ? ":" : "", wd);
#endif
    }
    if (bbf_exists(ok)) { prog_set(&g, 1.0); return BBF_OK; }
    if ((rc = bbf_mkdirs(ev->dir)) != BBF_OK) return bbf_err(err, rc, "prep", "cannot create %s", ev->dir);
    /* 1. runtime */
    pj(stamp, ev->dir, "py.ok");
    if (!bbf_exists(stamp)) {
        pj(f, dl, js(rt, "sha256"));
        if ((rc = fetch_verified(js(rt, "url"), f, js(rt, "sha256"), ju(rt, "bytes"), pr, &g, 0, span, err)) != BBF_OK) return rc;
        if ((rc = extract_fresh(f, ev->py, ju(rt, "bytes") * 8u + 64u * MIB, ju(rt, "bytes") * 8u + 64u * MIB, 4096, err)) != BBF_OK) return rc;
        bbf_write_file_atomic(stamp, js(rt, "sha256"), strlen(js(rt, "sha256")));
        bbf_remove(f);
    }
    base = ju(rt, "bytes");
    /* 2. wheels, one directory each (resumable per wheel) */
    pthtxt = (char *)bbf_alloc(pcap);
    if (!pthtxt) return bbf_err(err, BBF_E_INTERNAL, "prep", "out of memory");
    plen = (size_t)snprintf(pthtxt, pcap, "python312.zip\n.\n");
    if (tc) cJSON_ArrayForEach(w, cJSON_GetObjectItemCaseSensitive(tc, "wheels")) {
        char key[17], wok[P_MAX + 8];
        memcpy(key, js(w, "sha256"), 16); key[16] = 0;
        pj3(wd, ev->dir, "w", key);
        snprintf(wok, sizeof wok, "%s.ok", wd);
        if (cancelled(pr)) { rc = bbf_err(err, BBF_CANCELLED, "prep", "cancelled"); goto out; }
        if (!bbf_exists(wok)) {
            pj(f, dl, js(w, "sha256"));
            if ((rc = fetch_verified(js(w, "url"), f, js(w, "sha256"), ju(w, "bytes"), pr, &g, base, span, err)) != BBF_OK) goto out;
            if ((rc = extract_fresh(f, wd, ju(w, "unpacked_bytes"), ju(w, "max_file_bytes"), (uint32_t)ju(w, "files"), err)) != BBF_OK) goto out;
            if (cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(w, "data_dirs")) > 0 && (rc = copy_data_files(f, ev->py, err)) != BBF_OK) goto out;
            bbf_write_file_atomic(wok, js(w, "sha256"), strlen(js(w, "sha256")));
            bbf_remove(f);
        }
        base += ju(w, "bytes");
        prog_set(&g, span ? (double)base / (double)span : 1.0);
        plen += (size_t)snprintf(pthtxt + plen, pcap - plen, "..\\w\\%s\n", key);
        if (plen + 64 > pcap) { rc = bbf_err(err, BBF_E_INTERNAL, "prep", "path file too long"); goto out; }
    }
    plen += (size_t)snprintf(pthtxt + plen, pcap - plen, "import site\n");
    /* 3. the runtime's path file: exactly the runtime + the pinned wheels (embeddable CPython ignores PYTHONPATH) */
    if (js(rt, "pth")) {
        pj(pth, ev->py, js(rt, "pth"));
        if ((rc = bbf_write_file_atomic(pth, pthtxt, plen)) != BBF_OK) { rc = bbf_err(err, rc, "prep", "cannot write %s", pth); goto out; }
    }
    rc = bbf_write_file_atomic(ok, js(rt, "sha256"), strlen(js(rt, "sha256")));
    prog_set(&g, 1.0);
out:
    bbf_free(pthtxt);
    return rc;
}

/* ------------------------------------------------------------------ sources */
static int write_sources(bbf_prep *p, const cJSON *r, const char *srcroot, bbf_error *err) {
    const cJSON *s, *meta = cJSON_GetObjectItemCaseSensitive(p->doc, "sources");
    cJSON_ArrayForEach(s, cJSON_GetObjectItemCaseSensitive(r, "sources")) {
        const char *rel = cJSON_IsString(s) ? s->valuestring : NULL, *want;
        const cJSON *m = rel ? cJSON_GetObjectItemCaseSensitive(meta, rel) : NULL;
        char out[P_MAX], dir[P_MAX], h[65];
        const unsigned char *data = NULL;
        size_t len = 0;
        char *owned = NULL;
        int i, rc;
        if (!rel || !m || !(want = js(m, "sha256"))) return bbf_err(err, BBF_E_FORMAT, "prep", "recipe source not described");
        if (p->test_sources) {
            char sp[P_MAX];
            if (rel_join(sp, p->test_sources, rel) != BBF_OK || bbf_read_file(sp, &owned, &len) != BBF_OK)
                return bbf_err(err, BBF_E_NOT_FOUND, "prep", "fixture source %s missing", rel);
            data = (const unsigned char *)owned;
        } else {
            for (i = 0; prep_embedded_sources[i].path; i++)
                if (!strcmp(prep_embedded_sources[i].path, rel)) { data = prep_embedded_sources[i].data; len = prep_embedded_sources[i].len; }
            if (!data) return bbf_err(err, BBF_E_NOT_FOUND, "prep", "embedded source %s missing", rel);
        }
        bbf_sha256_hex(data, len, h);
        if (strcmp(h, want)) { bbf_free(owned); return bbf_err(err, BBF_E_VERIFY, "prep", "source %s does not match its pin", rel); }
        if (rel_join(out, srcroot, rel) != BBF_OK) { bbf_free(owned); return bbf_err(err, BBF_E_ARG, "prep", "bad source path"); }
        parent_of(out, dir);
        bbf_mkdirs(dir);
        rc = bbf_write_file_atomic(out, data, len);
        bbf_free(owned);
        if (rc != BBF_OK) return bbf_err(err, rc, "prep", "cannot write %s", out);
    }
    return BBF_OK;
}

/* ------------------------------------------------------------------ step */
typedef struct stepctx { prog *g; bbf_file *log; char last[512], refused[512]; } stepctx;
static void on_line(void *u, const char *line) {
    stepctx *c = (stepctx *)u;
    if (c->log) { bbf_file_write(c->log, line, strlen(line), NULL); bbf_file_write(c->log, "\n", 1, NULL); }
    if (!strncmp(line, "BBPREP ", 7)) { prog_set(c->g, atof(line + 7)); return; }
    /* the unchanged Semantic procedure prints numbered steps 1..5 */
    if (line[0] >= '1' && line[0] <= '5' && line[1] == '.' && line[2] == ' ') prog_set(c->g, (double)(line[0] - '1') / 5.0);
    if (!strncmp(line, "REFUSED", 7)) bbf_strlcpy(c->refused, line, sizeof c->refused);
    if (line[0]) bbf_strlcpy(c->last, line, sizeof c->last);
}
static void subst(char *out, size_t cap, const char *a, const char *work, const char *outd) {
    size_t o = 0;
    while (*a && o + 1 < cap) {
        if (!strncmp(a, "{work}", 6)) { o += (size_t)snprintf(out + o, cap - o, "%s", work); a += 6; continue; }
        if (!strncmp(a, "{out}", 5)) { o += (size_t)snprintf(out + o, cap - o, "%s", outd); a += 5; continue; }
        out[o++] = *a++;
    }
    out[o < cap ? o : cap - 1] = 0;
#ifdef _WIN32
    { size_t i; for (i = 0; out[i]; i++) if (out[i] == '/') out[i] = '\\'; }
#endif
}
static int run_steps(bbf_prep *p, const cJSON *r, const envinfo *ev, const char *jd, const bbf_progress *pr, prog *g, bbf_error *err) {
    const cJSON *st;
    char srcroot[P_MAX], outd[P_MAX], logp[P_MAX];
    pj(srcroot, jd, "src");
    pj(outd, jd, "out");
    pj(logp, jd, "prep.log");
    cJSON_ArrayForEach(st, cJSON_GetObjectItemCaseSensitive(r, "steps")) {
        const char *argv[40], *env_add[24], *env_del[] = { "PYTHONPATH", "PYTHONHOME", "PYTHONSTARTUP", "PYTHONUSERBASE",
                                                           "PYTHONINSPECT", "PYTHONEXECUTABLE", "VIRTUAL_ENV", NULL };
        char script[P_MAX], args[30][P_MAX], e_path[16384 + 16], e_root[P_MAX + 32], e_syspath[P_MAX * 2 + 16];
        char home[P_MAX], sub[P_MAX], e_up[P_MAX + 16], e_home[P_MAX + 16], e_hf[P_MAX + 24], e_torch[P_MAX + 24], e_xdg[P_MAX + 24];
        const cJSON *a;
        stepctx c;
        int n = 0, i = 0, code = -1, rc;
        if (rel_join(script, srcroot, js(st, "script")) != BBF_OK) return bbf_err(err, BBF_E_FORMAT, "prep", "bad step");
        argv[n++] = ev->interp;
        argv[n++] = "-B";
        argv[n++] = script;
        cJSON_ArrayForEach(a, cJSON_GetObjectItemCaseSensitive(st, "args")) {
            if (i >= 30 || !cJSON_IsString(a)) break;
            subst(args[i], sizeof args[i], a->valuestring, jd, outd);
            argv[n++] = args[i++];
        }
        argv[n] = NULL;
        n = 0;
        env_add[n++] = "PYTHONNOUSERSITE=1";
        env_add[n++] = "PYTHONDONTWRITEBYTECODE=1";
        env_add[n++] = "PYTHONUTF8=1";
        env_add[n++] = "PYTHONIOENCODING=utf-8";
        env_add[n++] = "PYTHONUNBUFFERED=1";
        env_add[n++] = "HF_HUB_OFFLINE=1";           /* the step never fetches: the service downloaded every pinned byte */
        env_add[n++] = "TRANSFORMERS_OFFLINE=1";
        env_add[n++] = "HF_HUB_DISABLE_TELEMETRY=1";
        env_add[n++] = "REF_THREADS=4";
        snprintf(e_root, sizeof e_root, "BBPREP_ENV_ROOT=%s", ev->py);
        env_add[n++] = e_root;
        /* D02 B: the user's profile is not inherited (allow-list); libraries that look for a home or cache folder get one
         * inside this job (deleted with it) instead of resolving "~" against the working folder or the real profile */
        pj(home, jd, "home");
        bbf_mkdirs(home);
        snprintf(e_up, sizeof e_up, "USERPROFILE=%s", home); env_add[n++] = e_up;
        snprintf(e_home, sizeof e_home, "HOME=%s", home); env_add[n++] = e_home;
        pj(sub, home, "hf"); snprintf(e_hf, sizeof e_hf, "HF_HOME=%s", sub); env_add[n++] = e_hf;
        pj(sub, home, "torch"); snprintf(e_torch, sizeof e_torch, "TORCH_HOME=%s", sub); env_add[n++] = e_torch;
        pj(sub, home, "cache"); snprintf(e_xdg, sizeof e_xdg, "XDG_CACHE_HOME=%s", sub); env_add[n++] = e_xdg;
        if (p->test_interp && ev->pypath[0]) { snprintf(e_path, sizeof e_path, "PYTHONPATH=%s", ev->pypath); env_add[n++] = e_path; }
        if (!p->test_interp) {   /* production: PATH is the system directories only (the user's PATH is never inherited) */
#ifdef _WIN32
            const char *sr = getenv("SystemRoot");
            if (!sr || !*sr || strlen(sr) >= P_MAX) sr = "C:\\Windows";
            snprintf(e_syspath, sizeof e_syspath, "PATH=%s\\System32;%s", sr, sr);
#else
            snprintf(e_syspath, sizeof e_syspath, "PATH=/usr/bin:/bin");
#endif
            env_add[n++] = e_syspath;
        }
        env_add[n] = NULL;
        memset(&c, 0, sizeof c);
        c.g = g;
        bbf_file_open(logp, BBF_FILE_APPEND, (uint64_t)256 * MIB, &c.log, NULL);
        rc = prep_proc_run(ev->interp, argv, srcroot, env_add, p->test_interp ? NULL : env_del, pr ? pr->cancel : NULL, on_line, &c, &code, err);
        if (c.log) { bbf_file_flush(c.log, NULL); bbf_file_close(c.log); }
        if (rc == BBF_CANCELLED || cancelled(pr)) return bbf_err(err, BBF_CANCELLED, "prep", "cancelled (downloads kept for resume)");
        if (rc != BBF_OK) return rc;
        if (code != 0) {
            if (c.refused[0]) return bbf_err(err, BBF_E_VERIFY, "prep", "%s", c.refused);
            return bbf_err(err, BBF_E_INTERNAL, "prep", "preparation step failed (exit %d): %s", code, c.last);
        }
    }
    return BBF_OK;
}

/* ------------------------------------------------------------------ output identity */
static int verify_output(const cJSON *r, const char *outd, bbf_error *err) {
    const cJSON *o = cJSON_GetObjectItemCaseSensitive(r, "output"), *idn = cJSON_GetObjectItemCaseSensitive(r, "identity");
    char mp[P_MAX], h[65];
    char *mb = NULL;
    size_t ml = 0;
    const char *how = js(o, "verify");
    int rc = BBF_OK;
    if (!how || pj(mp, outd, js(o, "manifest")) != BBF_OK || bbf_read_file(mp, &mb, &ml) != BBF_OK)
        return bbf_err(err, BBF_E_NOT_FOUND, "prep", "the preparation step produced no package");
    if (!strcmp(how, "manifest_sha256")) {
        bbf_sha256_hex(mb, ml, h);
        if (strcmp(h, js(idn, "manifest_sha256"))) rc = bbf_err(err, BBF_E_VERIFY, "prep", "prepared manifest %s is not the issued identity %s", h, js(idn, "manifest_sha256"));
    } else if (!strcmp(how, "content_pins")) {
        cJSON *m = cJSON_ParseWithLength(mb, ml), *pin, *f;
        if (!m || strcmp(js(m, "id") ? js(m, "id") : "", js(r, "id")) || !js(m, "version") || !bbf_version_identical(js(m, "version"), js(r, "version")))
            rc = bbf_err(err, BBF_E_VERIFY, "prep", "prepared package is not %s@%s", js(r, "id"), js(r, "version"));
        cJSON_ArrayForEach(pin, cJSON_GetObjectItemCaseSensitive(idn, "content_pins")) {
            int hit = 0;
            if (rc != BBF_OK) break;
            cJSON_ArrayForEach(f, cJSON_GetObjectItemCaseSensitive(m, "files")) {
                const char *path = js(f, "path"), *s = js(f, "sha256");
                if (path && s && !strcmp(path, pin->string) && cJSON_IsString(pin) && !strcmp(s, pin->valuestring)) hit = 1;
            }
            if (!hit) rc = bbf_err(err, BBF_E_VERIFY, "prep", "prepared package does not carry the content pin of %s", pin->string);
        }
        cJSON_Delete(m);
    } else rc = bbf_err(err, BBF_E_FORMAT, "prep", "unknown output check");
    bbf_free(mb);
    return rc;
}

/* ------------------------------------------------------------------ run */
static void report(const bbf_progress *pr, double f, const char *stage) { if (pr && pr->report) pr->report(pr->user, f, stage); }
/* the package manager reports its own 0..1 for the import: mapped into this run's "install" band */
typedef struct imp_map { const bbf_progress *outer; } imp_map;
static void imp_report(void *u, double f, const char *stage) {
    imp_map *m = (imp_map *)u;
    (void)stage;
    if (f < 0) f = 0;
    if (f > 1) f = 1;
    report(m->outer, 0.93 + 0.05 * f, "install");
}

/* one run's progress is monotonic for the user (the package manager and transfer retries report their own fractions) */
typedef struct mono { const bbf_progress *outer; double hi; } mono;
static void mono_report(void *u, double f, const char *stage) {
    mono *m = (mono *)u;
    if (f < m->hi) f = m->hi;
    m->hi = f;
    if (m->outer && m->outer->report) m->outer->report(m->outer->user, f, stage);
}

static int prep_run_inner(bbf_prep *p, const char *id, const char *version, const bbf_progress *pr, bbf_error *err);
int bbf_prep_run(bbf_prep *p, const char *id, const char *version, const bbf_progress *pr, bbf_error *err) {
    mono m;
    bbf_progress mp;
    m.outer = pr; m.hi = 0.0;
    memset(&mp, 0, sizeof mp);
    mp.user = &m; mp.report = mono_report; mp.cancel = pr ? pr->cancel : NULL;
    return prep_run_inner(p, id, version, &mp, err);
}

static int prep_run_inner(bbf_prep *p, const char *id, const char *version, const bbf_progress *pr, bbf_error *err) {
    cJSON *r;
    const cJSON *f, *tc;
    char jd[P_MAX], srcroot[P_MAX], outd[P_MAX], d[P_MAX], miss[256];
    envinfo *ev = NULL;
    uint64_t span = 0, base = 0, freeb = 0, need, res = 0;
    prog g;
    int rc = BBF_OK;
    if (!p || !id || !version) return bbf_err(err, BBF_E_ARG, "prep", "bad arguments");
    bbf_mutex_lock(p->mu);
    if (p->running) { bbf_mutex_unlock(p->mu); return bbf_err(err, BBF_E_BUSY, "prep", "a preparation is already running"); }
    p->running = 1;
    bbf_mutex_unlock(p->mu);
    if (!(r = find_recipe(p, id, version))) { rc = bbf_err(err, BBF_E_NOT_FOUND, "prep", "no preparation recipe for %s@%s (nothing is substituted)", id, version); goto done; }
    tc = toolchain_of(p, r);
    if (installed_state(p, r, NULL, 0) == 1) { report(pr, 1.0, "done"); goto done; }
    if (!platform_supported(p)) { rc = bbf_err(err, BBF_E_UNAVAILABLE, "prep", "local model preparation runs on Windows x64 only"); goto done; }
    if (requires_missing(p, r, miss, sizeof miss)) { rc = bbf_err(err, BBF_E_DEPENDENCY, "prep", "install first: %s", miss); goto done; }
    /* D02 B/C: operating-system preflight before any download (path limits, Microsoft runtime); never redirected */
    if ((rc = prep_os_path_preflight(p->root, r, tc, NULL, err)) != BBF_OK) goto done;
    if ((rc = prep_os_system_preflight(tc, err)) != BBF_OK) goto done;
    if (!bbf_net_authorized()) { rc = bbf_err(err, BBF_E_FORBIDDEN, "prep", "network access was not authorised for this preparation"); goto done; }
    /* disk preflight: the recipe's peak minus what is already present (resumable files, an existing toolchain) */
    if ((rc = bbf_mkdirs(p->root)) != BBF_OK) { rc = bbf_err(err, rc, "prep", "cannot create the preparation area"); goto done; }
    need = ju(r, "disk_peak_bytes");
    pending_bytes(p, r, &res, NULL);
    need = need > res ? need - res : 0;
    if (bbf_disk_free_bytes(p->root, &freeb) == BBF_OK && freeb < need) {
        rc = bbf_err(err, BBF_E_DISK_FULL, "prep", "preparing %s needs %llu MB free, %llu MB available", id,
                     (unsigned long long)(need / 1000000u), (unsigned long long)(freeb / 1000000u));
        goto done;
    }
    ev = (envinfo *)bbf_alloc(sizeof *ev);
    if (!ev) { rc = bbf_err(err, BBF_E_INTERNAL, "prep", "out of memory"); goto done; }
    /* 1. runtime / toolchain */
    if ((rc = ensure_env(p, r, ev, pr, err)) != BBF_OK) goto done;
    /* 2. sources + pinned upstream files */
    job_dir(p, r, jd);
    pj(srcroot, jd, "src");
    pj(outd, jd, "out");
    if ((rc = bbf_mkdirs(jd)) != BBF_OK) { rc = bbf_err(err, rc, "prep", "cannot create the work folder"); goto done; }
    if ((rc = write_sources(p, r, srcroot, err)) != BBF_OK) goto done;
    cJSON_ArrayForEach(f, cJSON_GetObjectItemCaseSensitive(r, "downloads")) span += ju(f, "bytes");
    g.pr = pr; g.lo = tc ? 0.30 : 0.05; g.hi = tc ? 0.60 : 0.70; g.stage = "download";
    cJSON_ArrayForEach(f, cJSON_GetObjectItemCaseSensitive(r, "downloads")) {
        if (cancelled(pr)) { rc = bbf_err(err, BBF_CANCELLED, "prep", "cancelled (downloads kept for resume)"); goto done; }
        if (rel_join(d, jd, js(f, "dest")) != BBF_OK) { rc = bbf_err(err, BBF_E_FORMAT, "prep", "bad download destination"); goto done; }
        if ((rc = fetch_verified(js(f, "url"), d, js(f, "sha256"), ju(f, "bytes"), pr, &g, base, span, err)) != BBF_OK) goto done;
        base += ju(f, "bytes");
        prog_set(&g, span ? (double)base / (double)span : 1.0);
    }
    /* 3. the unchanged preparation step(s), offline */
    if (bbf_exists(outd)) bbf_rmtree(outd);
    g.lo = g.hi; g.hi = 0.90; g.stage = "prepare";
    prog_set(&g, 0.0);
    if ((rc = run_steps(p, r, ev, jd, pr, &g, err)) != BBF_OK) goto done;
    /* 4. identity of the produced package (the package manager verifies signature/archive/files again) */
    report(pr, 0.91, "verify");
    if ((rc = verify_output(r, outd, err)) != BBF_OK) goto done;
    if (cancelled(pr)) { rc = bbf_err(err, BBF_CANCELLED, "prep", "cancelled before installation"); goto done; }
    /* 5. install through the existing package manager */
    report(pr, 0.93, "install");
    {
        imp_map im;
        bbf_progress ip;
        im.outer = pr;
        memset(&ip, 0, sizeof ip);
        ip.user = &im; ip.report = imp_report; ip.cancel = pr ? pr->cancel : NULL;
        if ((rc = bbf_pkg_import(p->pm, outd, id, version, &ip, err)) != BBF_OK) goto done;
    }
    if (installed_state(p, r, NULL, 0) != 1) { rc = bbf_err(err, BBF_E_VERIFY, "prep", "installed package is not the expected identity"); goto done; }
    /* 6. cleanup: weights and work files are now inside the package store only */
    report(pr, 0.98, "cleanup");
    bbf_rmtree(jd);
    if (tc && !p->keep_toolchain) bbf_rmtree(ev->dir);
    report(pr, 1.0, "done");
done:
    bbf_free(ev);
    bbf_mutex_lock(p->mu);
    p->running = 0;
    bbf_mutex_unlock(p->mu);
    return rc;
}

int bbf_prep_cleanup(bbf_prep *p, const char *id, const char *version, uint32_t what, bbf_error *err) {
    char d[P_MAX];
    int rc = BBF_OK;
    if (!p) return bbf_err(err, BBF_E_ARG, "prep", "NULL handle");
    bbf_mutex_lock(p->mu);
    if (p->running) { bbf_mutex_unlock(p->mu); return bbf_err(err, BBF_E_BUSY, "prep", "a preparation is running"); }
    p->running = 1;
    bbf_mutex_unlock(p->mu);
    if (what & BBF_PREP_CLEAN_PARTIAL) {
        if (id && version) {
            cJSON *r = find_recipe(p, id, version);
            if (!r) rc = bbf_err(err, BBF_E_NOT_FOUND, "prep", "no recipe %s@%s", id, version);
            else { job_dir(p, r, d); if (bbf_exists(d)) bbf_rmtree(d); }
        } else { pj(d, p->root, "j"); if (bbf_exists(d)) bbf_rmtree(d); }
    }
    if (rc == BBF_OK && (what & BBF_PREP_CLEAN_TOOLCHAIN)) {
        pj(d, p->root, "env"); if (bbf_exists(d)) bbf_rmtree(d);
        pj(d, p->root, "dl"); if (bbf_exists(d)) bbf_rmtree(d);
    }
    bbf_mutex_lock(p->mu);
    p->running = 0;
    bbf_mutex_unlock(p->mu);
    return rc;
}
