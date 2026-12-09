/* Native host, native contract 1.5.0 (PH03-CR-002 I01). Owner: A-CORE.
 * Design: docs/development/phase03/contracts/cr002-design/ (RUNTIME_TRUST §3-§4, ASSET_RESOLUTION, CONTRACT_DELTA §3-§7,
 * §11; owner Amendments A-C). This file holds what 1.5.0 adds to bbf_host.c:
 *   - per-generation module context + host API copy (module_ctx, services); path(BBF_ROOT_PACKAGES) withheld from
 *     signed engine modules (OD-10);
 *   - the ONLY runtime loader: closure preloaded in signed order from the package manager's held files
 *     (BBF_DL_RUNTIME = System32-only search), a process-wide base-name registry (BBF_E_CONFLICT on ambiguity), and a
 *     mapping audit (every image that appears must be the verified file or a system image) - also used for modules;
 *   - asset and runtime services over the trust gate's leases (the package manager stays the only trust authority);
 *   - lifecycle accounts (Amendment A): instance references are force-released after destroy(); worker-thread releases
 *     only queue; final unmapping happens in host_reap() on the main thread; process-pinned images stay mapped;
 *   - strict engine-call dispatch and request/result validation with quarantine (bbf_host_engine_call).
 * Not a sandbox (Amendment C): verified code runs with the process's rights. */
#include "bbf_host_internal.h"
#include "bbf_assert.h"
#include "bbf_jschema.h"
#include "bbf_host_echo.h"
#include "bbf/bbf_crypto.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ASSET_MAGIC 0x41534c31u
#define AFILE_MAGIC 0x41464c31u
#define RTL_MAGIC 0x52544c31u

struct bbf_asset_file {
    uint32_t magic;
    struct bbf_asset_file *next;
    struct bbf_asset_lease *owner;
    bbf_file *f;
    uint64_t bytes;
    uint8_t *data;
    char sha[65];
};
struct bbf_asset_lease {
    uint32_t magic;
    struct bbf_asset_lease *next;
    host_modctx *ctx;
    void *pml;
    char id[128], version[64], msha[65], kind[48];
    int cls;
    uint32_t nfiles;
    struct bbf_asset_file *files;
    bbf_mutex *mu;
};
struct bbf_runtime_lease {
    uint32_t magic;
    struct bbf_runtime_lease *next;
    host_modctx *ctx;
    host_rtset *set;
};

static int gate_has(const bbf_host *h, size_t member_end) { return h->has_trust && h->trust.size >= member_end; }
#define GATE_V15(h) (gate_has((h), BBF_TRUST_GATE_V1_5_SIZE) && (h)->trust.lease_runtime && (h)->trust.lease_asset && \
                     (h)->trust.lease_file && (h)->trust.lease_release && (h)->trust.lease_inventory && (h)->trust.list_assets && (h)->trust.binding_json)

/* ------------------------------------------------------------------ host API copy per generation */
static const char *api_path_engine(int root_kind) {
    if (!g_host || root_kind < 0 || root_kind >= BBF_ROOT_COUNT) return "";
    if (root_kind == BBF_ROOT_PACKAGES) return NULL;   /* OD-10: package content is never a path for engine modules */
    return g_host->roots[root_kind];
}
static const bbf_host_services_v1 g_services;   /* defined below */

void host_interop_init(bbf_host *h) {
    h->mapmu = bbf_mutex_new();
    h->imgs = NULL;
    h->nimgs = h->cimgs = 0;
    h->reap = h->pinned = NULL;
    h->tainted = 0;
    {   /* parse the embedded schemas now, on the main thread */
        char m[8];
        bbf_jschema_validate_text("common.v1.json#", "null", 4, m, sizeof m);
    }
}

void host_generation_begin(bbf_host *h, int mi) {
    module *m = &h->mods[mi];
    host_modctx *c = &m->ctx;
    bbf_mutex_lock(h->mu);
    c->magic = HOST_CTX_MAGIC;
    c->h = h;
    c->mi = mi;
    c->gen++;
    c->api = h->api;
    c->api.size = (uint32_t)sizeof c->api;
    c->api.module_ctx = c;
    c->api.services = (!m->builtin && GATE_V15(h)) ? &g_services : NULL;
    if (m->engine_pkg) c->api.path = api_path_engine;
    m->calls = 0;
    m->quarantined = 0;
    m->inst_assets = m->inst_runtimes = 0;
    m->assets = NULL;
    m->runtimes = NULL;
    c->live = 1;
    bbf_mutex_unlock(h->mu);
}

/* ------------------------------------------------------------------ mapping audit */
typedef struct snap { char **p; int n, cap; } snap;
static void snap_add(void *user, const char *path) {
    snap *s = (snap *)user;
    if (s->n == s->cap) {
        int nc = s->cap ? s->cap * 2 : 128;
        char **np = (char **)realloc(s->p, sizeof(char *) * (size_t)nc);
        if (!np) return;
        s->p = np; s->cap = nc;
    }
    s->p[s->n] = (char *)malloc(strlen(path) + 1);
    if (s->p[s->n]) { strcpy(s->p[s->n], path); s->n++; }
}
static void snap_free(snap *s) { int i; for (i = 0; i < s->n; i++) free(s->p[i]); free(s->p); memset(s, 0, sizeof *s); }
static int snap_has(const snap *s, const char *p) { int i; for (i = 0; i < s->n; i++) if (!strcmp(s->p[i], p)) return 1; return 0; }

/* maps one library (h->mapmu held) and audits what appeared. allowed_dir: a new non-system image is also accepted when
 * its canonical path is inside this directory (module packages: package-local binaries held by the activation lease) */
static void *audited_open(bbf_host *h, const char *load_path, int mode, uint64_t vol, uint64_t fid, const char *allowed_dir,
                          char *msg, size_t cap, int *status) {
    snap a, b;
    void *lib;
    bbf_error e;
    int i, self = 0, bad = 0;
    char badp[512] = "";
    memset(&a, 0, sizeof a);
    memset(&b, 0, sizeof b);
    bbf_dl_enum(snap_add, &a);
    lib = bbf_dl_open_ex(load_path, mode, &e);
    if (!lib) { snap_free(&a); *status = BBF_E_MODULE; snprintf(msg, cap, "%s", e.message); return NULL; }
    bbf_dl_enum(snap_add, &b);
    for (i = 0; i < b.n; i++) {
        uint64_t v2 = 0, f2 = 0;
        if (snap_has(&a, b.p[i])) continue;
        if (bbf_path_identity(b.p[i], &v2, &f2) == BBF_OK && v2 == vol && f2 == fid) { self = 1; continue; }
        if (bbf_dl_is_system_path(b.p[i])) continue;
        if (allowed_dir && allowed_dir[0] && !strncmp(b.p[i], allowed_dir, strlen(allowed_dir))) continue;
        bad = 1;
        bbf_strlcpy(badp, b.p[i], sizeof badp);
    }
    if (!self && !bad) {
        /* the library was already mapped before (same identity mapped by name) or the platform reports another alias:
         * confirm through the image's own path */
        char lp[1100];
        uint64_t v2 = 0, f2 = 0;
        if (bbf_dl_path(lib, NULL, lp, sizeof lp) == BBF_OK && bbf_path_identity(lp, &v2, &f2) == BBF_OK && v2 == vol && f2 == fid) self = 1;
#if !defined(_WIN32)
        else self = 1;   /* Linux: dladdr needs a symbol; the fd path itself was opened from the held handle */
#endif
    }
    snap_free(&a);
    snap_free(&b);
    if (bad || !self) {
        bbf_dl_close(lib);
        if (bad && bbf_dl_is_loaded(badp)) h->tainted = 1;   /* could not be unmapped: refuse further runtime leases */
        *status = BBF_E_VERIFY;
        if (bad) snprintf(msg, cap, "mapping audit: unexpected image %s appeared (not verified, not a system image)", badp);
        else snprintf(msg, cap, "mapping audit: the mapped image is not the verified file");
        return NULL;
    }
    return lib;
}

void *host_map_module(bbf_host *h, const char *load_path, char *msg, size_t cap, int *status) {
    char dir[1100];
    size_t n;
    void *lib;
    uint64_t vol = 0, fid = 0;
    bbf_strlcpy(dir, load_path, sizeof dir);
    n = strlen(dir);
    while (n && dir[n - 1] != '/' && dir[n - 1] != '\\') n--;
    dir[n] = 0;
#if !defined(_WIN32)
    if (!strncmp(load_path, "/proc/self/fd/", 14)) dir[0] = 0;   /* no package-local search on the fd path */
#endif
    if (bbf_path_identity(load_path, &vol, &fid) != BBF_OK) { *status = BBF_E_VERIFY; snprintf(msg, cap, "module identity unavailable"); return NULL; }
    bbf_mutex_lock(h->mapmu);
    lib = audited_open(h, load_path, BBF_DL_MODULE, vol, fid, dir, msg, cap, status);
    bbf_mutex_unlock(h->mapmu);
    return lib;
}

/* ------------------------------------------------------------------ runtime sets */
static int img_find(bbf_host *h, const char *base) {
    int i;
    for (i = 0; i < h->nimgs; i++) {
        const char *a = h->imgs[i].base, *b = base;
        if (!h->imgs[i].lib) continue;
        for (; *a && *b; a++, b++) {
            char x = *a, y = *b;
            if (x >= 'A' && x <= 'Z') x = (char)(x - 'A' + 'a');
            if (y >= 'A' && y <= 'Z') y = (char)(y - 'A' + 'a');
            if (x != y) break;
        }
        if (!*a && !*b) return i;
    }
    return -1;
}
static int img_add(bbf_host *h) {
    int i;
    for (i = 0; i < h->nimgs; i++) if (!h->imgs[i].lib) return i;
    if (h->nimgs == h->cimgs) {
        int nc = h->cimgs ? h->cimgs * 2 : 32;
        host_img *ni = (host_img *)realloc(h->imgs, sizeof(host_img) * (size_t)nc);
        if (!ni) return -1;
        h->imgs = ni; h->cimgs = nc;
    }
    memset(&h->imgs[h->nimgs], 0, sizeof(host_img));
    return h->nimgs++;
}
/* drops one reference of each image of a set (reverse order); unmaps lease-policy images that reach 0 (mapmu held) */
static void set_unref(bbf_host *h, host_rtset *s, int unmap) {
    int i;
    for (i = s->nimg - 1; i >= 0; i--) {
        host_img *im = &h->imgs[s->img[i]];
        if (--im->refs <= 0) {
            im->refs = 0;
            if (!im->process && unmap) { bbf_dl_close(im->lib); im->lib = NULL; }
        }
    }
    s->nimg = 0;
}

static void queue_reap(bbf_host *h, host_rtset *s);
/* maps the runtimes described by the gate's JSON (dependencies first); want_id: the runtime whose interface the set
 * exposes (on-demand), NULL for load-time sets. Takes ownership of the pm lease in every case. */
static int map_set(bbf_host *h, void *pml, const char *json, const char *want_id, host_rtset **out, char *msg, size_t cap) {
    bbf_error e;
    bj_doc *d = bj_parse(json, strlen(json), 16, &e);
    const bj_val *rts, *r;
    host_rtset *s;
    int st = BBF_OK;
    *out = NULL;
    if (!d) { snprintf(msg, cap, "runtime lease description unreadable"); if (h->trust.lease_release) h->trust.lease_release(h->trust.user, pml); return BBF_E_FORMAT; }
    s = (host_rtset *)calloc(1, sizeof *s);
    if (!s) { bj_free(d); if (h->trust.lease_release) h->trust.lease_release(h->trust.user, pml); return BBF_E_INTERNAL; }
    s->pm_lease = pml;
    rts = bj_get(bj_root(d), "runtimes");
    bbf_mutex_lock(h->mapmu);
    if (h->tainted) { st = BBF_E_STATE; snprintf(msg, cap, "the process is tainted by an image that could not be unmapped: restart required"); }
    for (r = rts ? rts->child : NULL; r && st == BBF_OK; r = r->next) {
        const bj_val *libs = bj_get(r, "libraries"), *L, *ifc = bj_get(r, "interface");
        const char *rid = bj_str(bj_get(r, "runtime_id")), *pol = bj_str(bj_get(r, "unload_policy"));
        int process = pol && !strcmp(pol, "process");
        if (!want_id || (rid && !strcmp(rid, want_id))) {
            bbf_strlcpy(s->runtime_id, rid ? rid : "", sizeof s->runtime_id);
            bbf_strlcpy(s->version, bj_str(bj_get(r, "version")) ? bj_str(bj_get(r, "version")) : "", sizeof s->version);
            bbf_strlcpy(s->msha, bj_str(bj_get(r, "manifest_sha256")) ? bj_str(bj_get(r, "manifest_sha256")) : "", sizeof s->msha);
            if (ifc && ifc->type == BJ_OBJ) {
                bbf_strlcpy(s->iface_lib, bj_str(bj_get(ifc, "library")) ? bj_str(bj_get(ifc, "library")) : "", sizeof s->iface_lib);
                bbf_strlcpy(s->iface_symbol, bj_str(bj_get(ifc, "symbol")) ? bj_str(bj_get(ifc, "symbol")) : "", sizeof s->iface_symbol);
                bbf_strlcpy(s->iface_abi, bj_str(bj_get(ifc, "abi")) ? bj_str(bj_get(ifc, "abi")) : "", sizeof s->iface_abi);
            }
        }
        for (L = libs ? libs->child : NULL; L && st == BBF_OK; L = L->next) {
            const char *base = bj_str(bj_get(L, "base")), *sha = bj_str(bj_get(L, "sha256")), *lp = bj_str(bj_get(L, "load_path"));
            const char *vs = bj_str(bj_get(L, "volume")), *fs = bj_str(bj_get(L, "file_id"));
            int k;
            if (!base || !sha || !lp || !vs || !fs || s->nimg >= (int)(sizeof s->img / sizeof s->img[0])) { st = BBF_E_FORMAT; snprintf(msg, cap, "runtime lease description incomplete"); break; }
            k = img_find(h, base);
            if (k >= 0) {
                if (strcmp(h->imgs[k].sha, sha)) {
                    st = BBF_E_CONFLICT;
                    snprintf(msg, cap, "ambiguous dependency resolution: %s is already mapped from %s@%s with another identity", base, h->imgs[k].runtime_id, h->imgs[k].version);
                    break;
                }
                h->imgs[k].refs++;
                s->img[s->nimg++] = k;
                if (h->imgs[k].process) s->process = 1;
                continue;
            }
            {
                void *lib = audited_open(h, lp, BBF_DL_RUNTIME, strtoull(vs, NULL, 10), strtoull(fs, NULL, 10), NULL, msg, cap, &st);
                if (!lib) break;
                if ((k = img_add(h)) < 0) { bbf_dl_close(lib); st = BBF_E_INTERNAL; break; }
                bbf_strlcpy(h->imgs[k].base, base, sizeof h->imgs[k].base);
                bbf_strlcpy(h->imgs[k].sha, sha, sizeof h->imgs[k].sha);
                bbf_strlcpy(h->imgs[k].runtime_id, rid ? rid : "", sizeof h->imgs[k].runtime_id);
                bbf_strlcpy(h->imgs[k].version, bj_str(bj_get(r, "version")) ? bj_str(bj_get(r, "version")) : "", sizeof h->imgs[k].version);
                h->imgs[k].lib = lib;
                h->imgs[k].refs = 1;
                h->imgs[k].process = process;
                if (process) s->process = 1;
                s->img[s->nimg++] = k;
            }
        }
    }
    if (st != BBF_OK && bbf_thread_is_main()) set_unref(h, s, 1);   /* undo this set's own mappings */
    bbf_mutex_unlock(h->mapmu);
    bj_free(d);
    if (st != BBF_OK) {
        if (bbf_thread_is_main()) { if (h->trust.lease_release) h->trust.lease_release(h->trust.user, pml); free(s); }
        else queue_reap(h, s);   /* Amendment A: a worker thread never unmaps; the reaper undoes it on the main thread */
        return st;
    }
    *out = s;
    return BBF_OK;
}

static void queue_reap(bbf_host *h, host_rtset *s) {
    if (!s) return;
    bbf_mutex_lock(h->mu);
    s->next = h->reap;
    h->reap = s;
    bbf_mutex_unlock(h->mu);
}

void host_reap(bbf_host *h) {
    host_rtset *list, *s;
    if (!h || !bbf_thread_is_main()) return;   /* Amendment A: final unmapping only on the main thread */
    bbf_mutex_lock(h->mu);
    list = h->reap;
    h->reap = NULL;
    bbf_mutex_unlock(h->mu);
    while ((s = list) != NULL) {
        list = s->next;
        bbf_mutex_lock(h->mapmu);
        if (s->process) {   /* pinned images stay mapped; the pm lease stays until bbf_host_free */
            int i;
            for (i = 0; i < s->nimg; i++) if (--h->imgs[s->img[i]].refs < 0) h->imgs[s->img[i]].refs = 0;
            bbf_mutex_unlock(h->mapmu);
            s->nimg = 0;
            s->next = h->pinned;
            h->pinned = s;
            continue;
        }
        set_unref(h, s, 1);
        bbf_mutex_unlock(h->mapmu);
        if (s->pm_lease && h->trust.lease_release) h->trust.lease_release(h->trust.user, s->pm_lease);
        free(s);
    }
}

int host_load_runtimes(bbf_host *h, int mi, char *msg, size_t cap) {
    module *m = &h->mods[mi];
    void *pml = NULL;
    char *json = NULL;
    bbf_error e;
    int r;
    m->rt_load = NULL;
    if (!m->engine_pkg || !GATE_V15(h)) return BBF_OK;
    bbf_err_clear(&e);
    r = h->trust.lease_runtime(h->trust.user, m->package_id, NULL, BBF_TRUST_LEASE_LOADTIME, &pml, &json, &e);
    if (r != BBF_OK) { snprintf(msg, cap, "%s", e.message[0] ? e.message : "load-time runtime lease refused"); return r; }
    r = map_set(h, pml, json ? json : "{\"runtimes\":[]}", NULL, &m->rt_load, msg, cap);
    bbf_free(json);
    return r;
}

static void asset_release_impl(bbf_asset_lease *l, int forced);
static void runtime_release_impl(bbf_runtime_lease *l, int forced);

void host_generation_end(bbf_host *h, int mi) {
    module *m = &h->mods[mi];
    bbf_asset_lease *as;
    bbf_runtime_lease *rs;
    int na = 0, nr = 0;
    bbf_mutex_lock(h->mu);
    m->ctx.live = 0;   /* services refuse from now on */
    as = m->assets; m->assets = NULL;
    rs = m->runtimes; m->runtimes = NULL;
    bbf_mutex_unlock(h->mu);
    while (as) { bbf_asset_lease *n = as->next; asset_release_impl(as, 1); as = n; na++; }
    while (rs) { bbf_runtime_lease *n = rs->next; runtime_release_impl(rs, 1); rs = n; nr++; }
    if (na || nr)
        bbf_log(BBF_LOG_WARN, "host", "contract violation: %s left %d asset and %d runtime references after destroy(); released by the host", m->id, na, nr);
    bbf_mutex_lock(h->mu);
    m->inst_assets = m->inst_runtimes = 0;
    bbf_mutex_unlock(h->mu);
    bbf_free(m->binding);
    m->binding = NULL;
}

void host_release_generation_maps(bbf_host *h, int mi) {
    module *m = &h->mods[mi];
    host_rtset *s = m->rt_load;
    m->rt_load = NULL;
    queue_reap(h, s);
}

void host_interop_free(bbf_host *h) {
    host_rtset *s;
    host_reap(h);
    while ((s = h->pinned) != NULL) {   /* images stay mapped until process exit; the host's ownership ends here */
        h->pinned = s->next;
        if (s->pm_lease && h->trust.lease_release) h->trust.lease_release(h->trust.user, s->pm_lease);
        free(s);
    }
    free(h->imgs);
    h->imgs = NULL;
    h->nimgs = h->cimgs = 0;
    bbf_mutex_free(h->mapmu);
    h->mapmu = NULL;
}

/* ------------------------------------------------------------------ services */
static module *ctx_mod(void *module_ctx, int *st) {
    host_modctx *c = (host_modctx *)module_ctx;
    bbf_host *h = g_host;
    module *m;
    if (!c || !h || c->magic != HOST_CTX_MAGIC || c->h != h || c->mi < 0 || c->mi >= h->nmods || &h->mods[c->mi].ctx != c) { *st = BBF_E_ARG; return NULL; }
    m = &h->mods[c->mi];
    if (!c->live || m->builtin || !m->package_id[0]) { *st = BBF_E_STATE; return NULL; }
    if (!GATE_V15(h)) { *st = BBF_E_UNAVAILABLE; return NULL; }
    *st = BBF_OK;
    return m;
}

static void svc_host_free(void *module_ctx, void *p) { (void)module_ctx; bbf_free(p); }

static int hex64(const char *s) {
    int i;
    if (!s || strlen(s) != 64) return 0;
    for (i = 0; i < 64; i++) if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f'))) return 0;
    return 1;
}

static int svc_asset_acquire(void *module_ctx, const bbf_asset_ref *ref, bbf_asset_lease **out, bbf_asset_info *info, bbf_error *err) {
    int st;
    module *m = ctx_mod(module_ctx, &st);
    bbf_host *h = g_host;
    bbf_asset_lease *l;
    void *pml = NULL;
    char *ij = NULL;
    bbf_error e;
    bj_doc *d;
    if (out) *out = NULL;
    if (!m) return bbf_err(err, st, "host", "asset service unavailable for this caller");
    if (!ref || !out || ref->abi != 1 || ref->size < (uint32_t)sizeof(bbf_asset_ref) || !ref->package_id ||
        (ref->flags != BBF_ASSET_PIN_EXACT && ref->flags != BBF_ASSET_ACTIVE) || (ref->flags == BBF_ASSET_PIN_EXACT) != (ref->version != NULL) ||
        (ref->manifest_sha256 && !hex64(ref->manifest_sha256)) || (!ref->content_path) != (!ref->content_sha256) ||
        (ref->content_sha256 && !hex64(ref->content_sha256)))
        return bbf_err(err, BBF_E_ARG, "host", "invalid bbf_asset_ref");
    bbf_err_clear(&e);
    if ((st = h->trust.lease_asset(h->trust.user, m->package_id, ref->package_id, ref->version, ref->manifest_sha256, &pml, &ij, &e)) != BBF_OK)
        return bbf_err(err, st, "host", "%s", e.message[0] ? e.message : "asset lease refused");
    l = (bbf_asset_lease *)calloc(1, sizeof *l);
    d = ij ? bj_parse(ij, strlen(ij), 8, &e) : NULL;
    if (!l || !d) { bbf_free(ij); if (d) bj_free(d); free(l); h->trust.lease_release(h->trust.user, pml); return bbf_err(err, BBF_E_INTERNAL, "host", "out of memory"); }
    l->magic = ASSET_MAGIC;
    l->ctx = &m->ctx;
    l->pml = pml;
    bbf_strlcpy(l->id, bj_str(bj_get(bj_root(d), "package_id")) ? bj_str(bj_get(bj_root(d), "package_id")) : "", sizeof l->id);
    bbf_strlcpy(l->version, bj_str(bj_get(bj_root(d), "version")) ? bj_str(bj_get(bj_root(d), "version")) : "", sizeof l->version);
    bbf_strlcpy(l->msha, bj_str(bj_get(bj_root(d), "manifest_sha256")) ? bj_str(bj_get(bj_root(d), "manifest_sha256")) : "", sizeof l->msha);
    bbf_strlcpy(l->kind, bj_str(bj_get(bj_root(d), "kind")) ? bj_str(bj_get(bj_root(d), "kind")) : "", sizeof l->kind);
    {
        int64_t v = 0;
        if (bj_int(bj_get(bj_root(d), "class"), &v)) l->cls = (int)v;
        if (bj_int(bj_get(bj_root(d), "files"), &v)) l->nfiles = (uint32_t)v;
    }
    bj_free(d);
    bbf_free(ij);
    l->mu = bbf_mutex_new();
    if (ref->content_path) {   /* content pin: the signed inventory must list exactly this hash for this path */
        char *inv = NULL;
        int found = 0;
        bbf_err_clear(&e);
        st = h->trust.lease_inventory(h->trust.user, pml, &inv, &e);
        if (st == BBF_OK && inv) {
            bj_doc *id = bj_parse(inv, strlen(inv), 8, &e);
            const bj_val *f = id ? bj_get(bj_root(id), "files") : NULL, *x;
            st = BBF_E_NOT_FOUND;
            for (x = f ? f->child : NULL; x; x = x->next)
                if (bj_str(bj_get(x, "path")) && !strcmp(bj_str(bj_get(x, "path")), ref->content_path)) {
                    found = 1;
                    st = bj_str(bj_get(x, "sha256")) && !strcmp(bj_str(bj_get(x, "sha256")), ref->content_sha256) ? BBF_OK : BBF_E_VERIFY;
                }
            if (id) bj_free(id);
        }
        bbf_free(inv);
        if (st != BBF_OK) {
            asset_release_impl(l, 2);
            return bbf_err(err, st, "host", found ? "%s@%s: %s does not have the pinned content hash" : "%s@%s: %s is not in the signed inventory",
                           ref->package_id, ref->version ? ref->version : "active", ref->content_path);
        }
    }
    if (info && info->size >= (uint32_t)sizeof(bbf_asset_info)) {
        info->package_id = l->id; info->version = l->version; info->manifest_sha256 = l->msha; info->kind = l->kind;
        info->pkg_class = l->cls; info->file_count = l->nfiles;
    }
    bbf_mutex_lock(h->mu);
    if (!m->ctx.live) { bbf_mutex_unlock(h->mu); asset_release_impl(l, 2); return bbf_err(err, BBF_E_STATE, "host", "module generation ended"); }
    l->next = m->assets;
    m->assets = l;
    m->inst_assets++;
    bbf_mutex_unlock(h->mu);
    *out = l;
    bbf_err_clear(err);
    return BBF_OK;
}

static int svc_asset_file_open(bbf_asset_lease *l, const char *rel_path, bbf_asset_file **out, bbf_asset_view *view, bbf_error *err) {
    bbf_host *h = g_host;
    bbf_asset_file *f;
    bbf_file *held = NULL;
    char sha[65];
    uint64_t bytes = 0;
    bbf_error e;
    int st;
    if (out) *out = NULL;
    if (!h || !l || l->magic != ASSET_MAGIC || !rel_path || !out) return bbf_err(err, BBF_E_ARG, "host", "invalid asset file request");
    if (!l->ctx->live) return bbf_err(err, BBF_E_STATE, "host", "module generation ended");
    bbf_err_clear(&e);
    if ((st = h->trust.lease_file(h->trust.user, l->pml, rel_path, &held, sha, &bytes, &e)) != BBF_OK)
        return bbf_err(err, st, "host", "%s", e.message[0] ? e.message : "asset file refused");
    f = (bbf_asset_file *)calloc(1, sizeof *f);
    if (!f) { bbf_file_close(held); return bbf_err(err, BBF_E_INTERNAL, "host", "out of memory"); }
    f->magic = AFILE_MAGIC;
    f->owner = l;
    f->f = held;
    f->bytes = bytes;
    bbf_strlcpy(f->sha, sha, sizeof f->sha);
    if (view && bytes <= BBF_ASSET_VIEW_MAX) {   /* verified bytes: read through the held handle and re-hashed */
        size_t got = 0, total = 0;
        char h2[65];
        f->data = (uint8_t *)malloc(bytes ? (size_t)bytes : 1);
        if (!f->data) { bbf_file_close(held); free(f); return bbf_err(err, BBF_E_INTERNAL, "host", "out of memory"); }
        bbf_file_rewind(held);
        while (total < (size_t)bytes && bbf_file_read(held, f->data + total, (size_t)bytes - total, &got, &e) == BBF_OK && got) total += got;
        if (total != (size_t)bytes || bbf_sha256_hex(f->data, total, h2) != BBF_OK || strcmp(h2, sha)) {
            free(f->data); bbf_file_close(held); free(f);
            return bbf_err(err, BBF_E_VERIFY, "host", "%s: bytes changed after verification", rel_path);
        }
    }
    if (view && view->size >= (uint32_t)sizeof(bbf_asset_view)) {
        view->data = f->data;
        view->bytes = bytes;
        bbf_strlcpy(view->sha256, sha, sizeof view->sha256);
    }
    bbf_mutex_lock(l->mu);
    f->next = l->files;
    l->files = f;
    bbf_mutex_unlock(l->mu);
    *out = f;
    bbf_err_clear(err);
    return BBF_OK;
}

static int svc_asset_file_read(bbf_asset_file *f, uint64_t offset, void *dst, size_t cap, size_t *got, bbf_error *err) {
    size_t total = 0, g = 0;
    if (got) *got = 0;
    if (!f || f->magic != AFILE_MAGIC || (!dst && cap)) return bbf_err(err, BBF_E_ARG, "host", "invalid asset read");
    if (offset >= f->bytes) { bbf_err_clear(err); return BBF_OK; }
    if (cap > f->bytes - offset) cap = (size_t)(f->bytes - offset);
    if (f->data) { memcpy(dst, f->data + offset, cap); if (got) *got = cap; bbf_err_clear(err); return BBF_OK; }
    if (bbf_file_seek(f->f, offset) != BBF_OK) return bbf_err(err, BBF_E_IO, "host", "seek failed");
    while (total < cap && bbf_file_read(f->f, (char *)dst + total, cap - total, &g, err) == BBF_OK && g) total += g;
    if (got) *got = total;
    return total == cap ? BBF_OK : bbf_err(err, BBF_E_IO, "host", "short read through the held handle");
}

static void file_free(bbf_asset_file *f) { f->magic = 0; bbf_file_close(f->f); free(f->data); free(f); }
static void svc_asset_file_close(bbf_asset_file *f) {
    bbf_asset_lease *l;
    bbf_asset_file **pp;
    if (!f || f->magic != AFILE_MAGIC) return;
    l = f->owner;
    bbf_mutex_lock(l->mu);
    for (pp = &l->files; *pp; pp = &(*pp)->next) if (*pp == f) { *pp = f->next; break; }
    bbf_mutex_unlock(l->mu);
    file_free(f);
}

static int svc_asset_inventory_json(bbf_asset_lease *l, char **out_json, bbf_error *err) {
    bbf_host *h = g_host;
    bbf_error e;
    int st;
    if (out_json) *out_json = NULL;
    if (!h || !l || l->magic != ASSET_MAGIC || !out_json) return bbf_err(err, BBF_E_ARG, "host", "invalid inventory request");
    bbf_err_clear(&e);
    st = h->trust.lease_inventory(h->trust.user, l->pml, out_json, &e);
    return st == BBF_OK ? BBF_OK : bbf_err(err, st, "host", "%s", e.message);
}

static int svc_asset_list(void *module_ctx, const char *kind_filter, char **out_json, bbf_error *err) {
    int st;
    module *m = ctx_mod(module_ctx, &st);
    bbf_error e;
    if (out_json) *out_json = NULL;
    if (!m) return bbf_err(err, st, "host", "asset service unavailable for this caller");
    if (!out_json) return bbf_err(err, BBF_E_ARG, "host", "NULL output");
    bbf_err_clear(&e);
    st = g_host->trust.list_assets(g_host->trust.user, m->package_id, kind_filter, out_json, &e);
    return st == BBF_OK ? BBF_OK : bbf_err(err, st, "host", "%s", e.message);
}

/* forced: 0 = module call, 1 = host after destroy (lists already detached), 2 = lease never published */
static void asset_release_impl(bbf_asset_lease *l, int forced) {
    bbf_host *h = g_host;
    bbf_asset_file *f;
    if (!l || l->magic != ASSET_MAGIC) return;
    if (!forced && h) {
        module *m = &h->mods[l->ctx->mi];
        bbf_asset_lease **pp;
        int found = 0;
        bbf_mutex_lock(h->mu);
        for (pp = &m->assets; *pp; pp = &(*pp)->next) if (*pp == l) { *pp = l->next; found = 1; break; }
        if (found) m->inst_assets--;
        bbf_mutex_unlock(h->mu);
        if (!found) return;   /* already released (by the host after destroy) */
    }
    l->magic = 0;
    while ((f = l->files) != NULL) { l->files = f->next; file_free(f); }
    if (h && l->pml) h->trust.lease_release(h->trust.user, l->pml);   /* closes held handles; never unmaps code */
    bbf_mutex_free(l->mu);
    free(l);
}
static void svc_asset_release(bbf_asset_lease *l) { asset_release_impl(l, 0); }

static int svc_runtime_acquire(void *module_ctx, const char *runtime_id, bbf_runtime_lease **out, bbf_runtime_info *info, bbf_error *err) {
    int st;
    module *m = ctx_mod(module_ctx, &st);
    bbf_host *h = g_host;
    void *pml = NULL;
    char *json = NULL, msg[480] = "";
    bbf_error e;
    host_rtset *s = NULL;
    bbf_runtime_lease *l;
    if (out) *out = NULL;
    if (!m) return bbf_err(err, st, "host", "runtime service unavailable for this caller");
    if (!runtime_id || !out) return bbf_err(err, BBF_E_ARG, "host", "invalid runtime request");
    bbf_err_clear(&e);
    if ((st = h->trust.lease_runtime(h->trust.user, m->package_id, runtime_id, BBF_TRUST_LEASE_ONDEMAND, &pml, &json, &e)) != BBF_OK)
        return bbf_err(err, st, "host", "%s", e.message[0] ? e.message : "runtime lease refused");
    st = map_set(h, pml, json ? json : "", runtime_id, &s, msg, sizeof msg);
    bbf_free(json);
    if (st != BBF_OK) return bbf_err(err, st, "host", "%s", msg);
    l = (bbf_runtime_lease *)calloc(1, sizeof *l);
    if (!l) { queue_reap(h, s); return bbf_err(err, BBF_E_INTERNAL, "host", "out of memory"); }
    l->magic = RTL_MAGIC;
    l->ctx = &m->ctx;
    l->set = s;
    if (info && info->size >= (uint32_t)sizeof(bbf_runtime_info)) {
        info->runtime_id = s->runtime_id; info->version = s->version; info->manifest_sha256 = s->msha;
        info->interface_abi = s->iface_abi[0] ? s->iface_abi : NULL;
    }
    bbf_mutex_lock(h->mu);
    if (!m->ctx.live) { bbf_mutex_unlock(h->mu); l->magic = 0; queue_reap(h, s); free(l); return bbf_err(err, BBF_E_STATE, "host", "module generation ended"); }
    l->next = m->runtimes;
    m->runtimes = l;
    m->inst_runtimes++;
    bbf_mutex_unlock(h->mu);
    *out = l;
    bbf_err_clear(err);
    return BBF_OK;
}

static void *svc_runtime_symbol(bbf_runtime_lease *l, const char *library_base_name, const char *symbol) {
    bbf_host *h = g_host;
    int i;
    void *p = NULL;
    if (!h || !l || l->magic != RTL_MAGIC || !l->set || !library_base_name || !symbol) return NULL;
    if (l->set->iface_lib[0]) {   /* a runtime with a declared interface exposes only that library */
        const char *a = l->set->iface_lib, *b = library_base_name;
        for (; *a && *b; a++, b++) { char x = *a, y = *b; if (x >= 'A' && x <= 'Z') x = (char)(x + 32); if (y >= 'A' && y <= 'Z') y = (char)(y + 32); if (x != y) break; }
        if (*a || *b) return NULL;
    }
    bbf_mutex_lock(h->mapmu);
    for (i = 0; i < l->set->nimg && !p; i++) {
        host_img *im = &h->imgs[l->set->img[i]];
        const char *a = im->base, *b = library_base_name;
        for (; *a && *b; a++, b++) { char x = *a, y = *b; if (x >= 'A' && x <= 'Z') x = (char)(x + 32); if (y >= 'A' && y <= 'Z') y = (char)(y + 32); if (x != y) break; }
        if (!*a && !*b && im->lib) p = bbf_dl_sym(im->lib, symbol);
    }
    bbf_mutex_unlock(h->mapmu);
    return p;
}

static void runtime_release_impl(bbf_runtime_lease *l, int forced) {
    bbf_host *h = g_host;
    if (!l || l->magic != RTL_MAGIC || !h) return;
    if (!forced) {
        module *m = &h->mods[l->ctx->mi];
        bbf_runtime_lease **pp;
        int found = 0;
        bbf_mutex_lock(h->mu);
        for (pp = &m->runtimes; *pp; pp = &(*pp)->next) if (*pp == l) { *pp = l->next; found = 1; break; }
        if (found) m->inst_runtimes--;
        bbf_mutex_unlock(h->mu);
        if (!found) return;
    }
    l->magic = 0;
    queue_reap(h, l->set);   /* Amendment A: never unmaps here; the main-thread reaper does */
    free(l);
}
static void svc_runtime_release(bbf_runtime_lease *l) { runtime_release_impl(l, 0); }

static const bbf_host_services_v1 g_services = {
    1, (uint32_t)sizeof(bbf_host_services_v1),
    svc_host_free, svc_asset_acquire, svc_asset_file_open, svc_asset_file_read, svc_asset_file_close, svc_asset_inventory_json,
    svc_asset_list, svc_runtime_acquire, svc_runtime_symbol, svc_asset_release, svc_runtime_release,
};

/* ------------------------------------------------------------------ strict engine-call dispatch (CONTRACT_DELTA §3) */
typedef struct watchdog {
    volatile int flag, done, fired;
    const bbf_progress *user;
    double deadline;
} watchdog;
static void wd_main(void *p) {
    watchdog *w = (watchdog *)p;
    while (!w->done) {
        if (w->user && w->user->cancel && *w->user->cancel) w->flag = 1;
        if (w->deadline > 0 && bbf_now() >= w->deadline && !w->flag) { w->fired = 1; w->flag = 1; }
        bbf_sleep_ms(5);
    }
}

/* the signed binding of cap in m: operation listed? feature listed? */
static int binding_has(const char *binding, const char *cap, const char *list, const char *name) {
    bbf_error e;
    bj_doc *d;
    const bj_val *p, *x, *y;
    int r = 0;
    if (!binding) return 0;
    if (!(d = bj_parse(binding, strlen(binding), 16, &e))) return 0;
    p = bj_get(bj_root(d), "provides");
    for (x = p ? p->child : NULL; x && !r; x = x->next) {
        const char *id = bj_str(bj_get(x, "id"));
        const bj_val *l = bj_get(x, list);
        if (!id || strcmp(id, cap) || !l) continue;
        for (y = l->child; y && !r; y = y->next) if (bj_str(y) && !strcmp(bj_str(y), name)) r = 1;
    }
    bj_free(d);
    return r;
}

/* feature-gated optional members (CONTRACT_DELTA §8.3): member present -> one of the features must be signed */
static const struct { const char *cap, *op, *where, *member, *f1, *f2; } GATES[] = {
    { "asr@1", "transcribe", "input", "model_pin", BBF_FEATURE_ASR_PINNED_MODEL, NULL },
    { "subtitle@1", "compose", "input", "semantic", BBF_FEATURE_SUBTITLE_SEMANTIC_RULES, BBF_FEATURE_SUBTITLE_SEMANTIC_MODEL },
    { "subtitle@1", "render_preview", "output", "warnings", BBF_FEATURE_PREVIEW_WARNINGS, NULL },
    { "director@1", "render_preview", "output", "warnings", BBF_FEATURE_PREVIEW_WARNINGS, NULL },
};
static int gated_ok(const char *binding, int has_binding, const char *cap, const char *op, const char *where, const bj_val *obj, char *msg, size_t mcap) {
    size_t i;
    for (i = 0; i < sizeof GATES / sizeof GATES[0]; i++) {
        if (strcmp(GATES[i].cap, cap) || strcmp(GATES[i].op, op) || strcmp(GATES[i].where, where) || !obj || !bj_get(obj, GATES[i].member)) continue;
        if (!has_binding || !(binding_has(binding, cap, "features", GATES[i].f1) || (GATES[i].f2 && binding_has(binding, cap, "features", GATES[i].f2)))) {
            snprintf(msg, mcap, "%s.%s needs a signed feature (%s%s%s) the provider does not declare", where, GATES[i].member, GATES[i].f1, GATES[i].f2 ? " or " : "", GATES[i].f2 ? GATES[i].f2 : "");
            return 0;
        }
    }
    return 1;
}

static int same_str(const bj_val *a, const bj_val *b) { return a && b && a->type == BJ_STR && b->type == BJ_STR && a->n == b->n && !memcmp(a->s, b->s, a->n); }

int bbf_host_engine_call(bbf_host *h, const bbf_engine_call *c, char **result_json, bbf_error *err) {
    bbf_error e;
    bj_doc *rq = NULL, *rs = NULL;
    const bj_val *rroot, *input;
    const char *cap, *op;
    char msg[480] = "", ebuf[256] = "";
    int mi = -1, ci, st, ret, invalid = 0, k;
    module *m;
    const void *table = NULL;
    char *res = NULL;
    void (*free_mem)(void *) = NULL;
    watchdog wd;
    bbf_thread *wt = NULL;
    bbf_progress pg;
    int64_t dl = 0;
    if (result_json) *result_json = NULL;
    if (!h || !c || c->abi != 1 || c->size < (uint32_t)sizeof(bbf_engine_call) || !c->cap_id || !c->request_json || !result_json ||
        (c->local_path_count < 0) || (c->local_path_count && !c->local_paths))
        return bbf_err(err, BBF_E_ARG, "host", "invalid engine call");
    if (!(rq = bj_parse(c->request_json, strlen(c->request_json), 64, &e))) return bbf_err(err, BBF_E_FORMAT, "host", "request is not valid JSON: %s", e.message);
    rroot = bj_root(rq);
    if ((st = bbf_jschema_validate("native/engine.v1.json#/$defs/EngineRequest", rroot, msg, sizeof msg)) != BBF_OK) {
        bj_free(rq);
        return bbf_err(err, st == BBF_E_ARG ? BBF_E_ARG : BBF_E_INTERNAL, "host", "request refused before the engine: %s", msg);
    }
    cap = bj_str(bj_get(rroot, "capability"));
    op = bj_str(bj_get(rroot, "operation"));
    input = bj_get(rroot, "input");
    bj_int(bj_get(rroot, "deadline_ms"), &dl);
    if (!cap || strcmp(cap, c->cap_id)) { bj_free(rq); return bbf_err(err, BBF_E_ARG, "host", "request capability differs from the call's capability"); }
    if ((c->pcm != NULL) != (!strcmp(cap, BBF_CAP_ASR_V1) && !strcmp(op, "transcribe"))) { bj_free(rq); return bbf_err(err, BBF_E_ARG, "host", "a PCM source is required for, and only for, asr@1 transcribe"); }
    /* provider: loaded, not quarantined; account 1 is taken under the host mutex */
    bbf_mutex_lock(h->mu);
    for (ci = 0; ci < h->ncaps; ci++) if (!strcmp(h->caps[ci].cap_id, cap)) { mi = h->caps[ci].module; break; }
    m = mi >= 0 ? &h->mods[mi] : NULL;
    if (!m || m->state == BBF_MOD_UNAVAILABLE) { bbf_mutex_unlock(h->mu); bj_free(rq); return bbf_err(err, BBF_E_UNAVAILABLE, "host", "no installed provider for %s", cap); }
    if ((m->state != BBF_MOD_READY && m->state != BBF_MOD_BUSY) || m->quarantined) {
        bbf_mutex_unlock(h->mu);
        bj_free(rq);
        return bbf_err(err, BBF_E_STATE, "host", "%s is %s", m->id, m->quarantined ? "quarantined (invalid result seen; it unloads when idle)" : "not loaded or is unloading");
    }
    for (k = 0; k < m->nverified; k++) if (!strcmp(m->verified[k].cap_id, cap)) table = m->verified[k].table;
    if (!table && !m->gate_checked && m->desc && m->desc->query) table = m->desc->query(m->inst, cap);
    if (!table) { bbf_mutex_unlock(h->mu); bj_free(rq); return bbf_err(err, BBF_E_UNAVAILABLE, "host", "%s exposes no verified %s table", m->id, cap); }
    m->calls++;
    m->state = BBF_MOD_BUSY;
    bbf_mutex_unlock(h->mu);
    if (m->engine_pkg && !m->binding) {   /* verified binding, fetched once per generation (the package cannot change
                                           * while loaded: activation lease) */
        char bm[480] = "";
        char *j = NULL;
        bbf_error be;
        int br = BBF_E_UNAVAILABLE;
        bbf_err_clear(&be);
        if (GATE_V15(h)) br = h->trust.binding_json(h->trust.user, m->package_id, &j, &be);
        bbf_mutex_lock(h->mu);
        if (br == BBF_OK && j && !m->binding) { m->binding = j; j = NULL; }
        bbf_mutex_unlock(h->mu);
        bbf_free(j);
        if (!m->binding) { snprintf(bm, sizeof bm, "%s", be.message[0] ? be.message : "no verified binding (trust gate v1.5 required)"); st = bbf_err(err, br == BBF_OK ? BBF_E_VERIFY : br, "host", "%s: %s", m->id, bm); goto done; }
    }
    /* dispatch only signed operations; feature-gated members only for signed features */
    if (m->engine_pkg && !binding_has(m->binding, cap, "operations", op)) {
        st = bbf_err(err, BBF_E_UNSUPPORTED, "host", "%s does not declare operation %s for %s in its signed manifest (engine not called)", m->id, op, cap);
        goto done;
    }
    if (!gated_ok(m->binding, m->engine_pkg, cap, op, "input", input, msg, sizeof msg)) { st = bbf_err(err, BBF_E_UNSUPPORTED, "host", "%s (engine not called)", msg); goto done; }
    if ((st = bbf_host_req_identity(cap, op, input, msg, sizeof msg)) != BBF_OK) { st = bbf_err(err, st, "host", "request refused before the engine: %s", msg); goto done; }
    /* cancellation and deadline: the engine sees one host-owned flag (caller cancel + host-armed deadline + 250 ms) */
    memset(&wd, 0, sizeof wd);
    wd.user = c->progress;
    wd.deadline = dl > 0 ? bbf_now() + (double)dl / 1000.0 + 0.25 : 0;
    pg.user = c->progress ? c->progress->user : NULL;
    pg.report = c->progress ? c->progress->report : NULL;
    pg.cancel = &wd.flag;
    if (wd.deadline > 0 || (c->progress && c->progress->cancel)) wt = bbf_thread_start(wd_main, &wd);
    if (!strcmp(cap, BBF_CAP_ASR_V1)) {
        const bbf_asr_v1 *t = (const bbf_asr_v1 *)table;
        free_mem = t->free_mem;
        ret = !strcmp(op, "transcribe") ? t->transcribe(m->inst, c->request_json, c->pcm, &pg, &res, ebuf, sizeof ebuf)
                                        : t->run(m->inst, c->request_json, c->local_paths, c->local_path_count, &pg, &res, ebuf, sizeof ebuf);
    } else {
        const bbf_engine_v1 *t = (const bbf_engine_v1 *)table;
        free_mem = t->free_mem;
        ret = t->run(m->inst, c->request_json, c->local_paths, c->local_path_count, &pg, &res, ebuf, sizeof ebuf);
    }
    wd.done = 1;
    if (wt) bbf_thread_join(wt);
    if (ret == BBF_CANCELLED && wd.fired && !(c->progress && c->progress->cancel && *c->progress->cancel)) ret = BBF_E_TIMEOUT;
    /* result validation */
    if (!res) {
        if (ret == BBF_OK) { invalid = 1; snprintf(msg, sizeof msg, "BBF_OK without a result"); }
    } else if (ret == BBF_CANCELLED || ret == BBF_E_TIMEOUT) {
        invalid = 1; snprintf(msg, sizeof msg, "a cancelled or timed-out call returned a result");
    } else if (!(rs = bj_parse(res, strlen(res), 64, &e))) {
        invalid = 1; snprintf(msg, sizeof msg, "result is not valid JSON");
    } else {
        const bj_val *r = bj_root(rs), *out = bj_get(r, "output");
        const char *sn = bj_str(bj_get(r, "status"));
        if (bbf_jschema_validate("native/engine.v1.json#/$defs/EngineResult", r, msg, sizeof msg) != BBF_OK) invalid = 1;
        else if (!same_str(bj_get(r, "request_id"), bj_get(rroot, "request_id")) || !same_str(bj_get(r, "capability"), bj_get(rroot, "capability")) ||
                 !same_str(bj_get(r, "operation"), bj_get(rroot, "operation"))) { invalid = 1; snprintf(msg, sizeof msg, "request_id/capability/operation echo mismatch"); }
        else if (!sn || strcmp(sn, bbf_status_name(ret))) { invalid = 1; snprintf(msg, sizeof msg, "result status %s differs from the returned %s", sn ? sn : "?", bbf_status_name(ret)); }
        else if ((ret == BBF_OK) != (out && out->type != BJ_NULL)) { invalid = 1; snprintf(msg, sizeof msg, "output must be present exactly for BBF_OK"); }
        else if (out && !gated_ok(m->binding, m->engine_pkg, cap, op, "output", out, msg, sizeof msg)) invalid = 1;
        else if (ret == BBF_OK && !bbf_host_res_echo(cap, op, input, out, msg, sizeof msg)) invalid = 1;
    }
    if (invalid) {
        bbf_mutex_lock(h->mu);
        m->quarantined = 1;   /* Amendment A: new work refused at once; unloaded only through the idle path */
        bbf_mutex_unlock(h->mu);
        bbf_log(BBF_LOG_ERROR, "host", "%s %s/%s returned an invalid result (%s): module quarantined", m->id, cap, op, msg);
        st = bbf_err(err, BBF_E_FORMAT, "host", "%s returned an invalid result: %s (module quarantined)", m->id, msg);
    } else {
        if (res) {
            size_t n = strlen(res);
            *result_json = (char *)bbf_alloc(n + 1);
            if (*result_json) memcpy(*result_json, res, n + 1);
        }
        st = ret;
        if (ret == BBF_OK) bbf_err_clear(err);
        else bbf_err(err, ret, "host", "%s %s/%s: %s%s%s", m->id, cap, op, bbf_status_name(ret), ebuf[0] ? ": " : "", ebuf);
    }
    if (res && free_mem) free_mem(res);   /* the producer releases its buffer, before the call is accounted done */
done:
    if (rs) bj_free(rs);
    bj_free(rq);
    bbf_mutex_lock(h->mu);
    m->calls--;
    bbf_mutex_unlock(h->mu);
    return st;
}

int bbf_host_is_quarantined(bbf_host *h, const char *module_id) {
    int mi, r = 0;
    if (!h || !module_id) return 0;
    bbf_mutex_lock(h->mu);
    mi = host_find_mod(h, module_id);
    if (mi >= 0) r = h->mods[mi].quarantined;
    bbf_mutex_unlock(h->mu);
    return r;
}
