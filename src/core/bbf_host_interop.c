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
    void *handle;                         /* the registry handle the module holds */
    struct bbf_asset_file *next;
    struct bbf_asset_lease *owner;        /* list membership only; never dereferenced through a module call */
    void *owner_h;                        /* the owning lease's handle (pinned when the file is closed) */
    bbf_file *f;
    uint64_t bytes;
    uint8_t *data;
    char sha[65];
};
struct bbf_asset_lease {
    uint32_t magic;
    void *handle;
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
    void *handle;
    struct bbf_runtime_lease *next;
    host_modctx *ctx;
    host_rtset *set;
};

static int gate_has(const bbf_host *h, size_t member_end) { return h->has_trust && h->trust.size >= member_end; }
#define GATE_V15(h) (gate_has((h), BBF_TRUST_GATE_V1_5_SIZE) && (h)->trust.lease_runtime && (h)->trust.lease_asset && \
                     (h)->trust.lease_file && (h)->trust.lease_release && (h)->trust.lease_inventory && (h)->trust.list_assets && (h)->trust.binding_json)

/* ------------------------------------------------------------------ handle registry (final I01)
 * Every object a module refers to through the services (its module_ctx, asset leases, asset files, runtime leases) is
 * given to it as an opaque HANDLE, never as the host object's address. A handle is (sequence << 16 | slot): sequences
 * are never reused, so a handle of an ended generation or a released lease no longer matches its slot. Lookup never
 * dereferences the value the module passed: invalid or forged values are BBF_E_ARG, values the host still remembers as
 * ended/released are BBF_E_STATE. A lookup pins the object (busy); release marks it dead and the last user frees it, so
 * a racing late call (a contract violation, e.g. a module thread that outlived destroy()) never touches freed memory.
 * Amendment C still holds: code that obtains a genuine live handle of another module is not distinguishable (ID-10). */
enum { HK_CTX = 1, HK_ASSET = 2, HK_FILE = 3, HK_RTL = 4 };
#define HENT_MAX 65535
static void hobj_free(bbf_host *h, int kind, void *p);
static void *hnew(bbf_host *h, int kind, void *p) {
    int slot = -1, i;
    uint64_t best = 0;
    void *hd;
    bbf_mutex_lock(h->tokmu);
    if (h->nhent < h->chent) slot = h->nhent++;
    else if (h->chent < HENT_MAX) {
        int nc = h->chent ? h->chent * 2 : 64;
        host_hent *ne;
        if (nc > HENT_MAX) nc = HENT_MAX;
        ne = (host_hent *)realloc(h->hent, (size_t)nc * sizeof *ne);
        if (ne) { memset(ne + h->chent, 0, (size_t)(nc - h->chent) * sizeof *ne); h->hent = ne; h->chent = nc; slot = h->nhent++; }
    }
    if (slot < 0)   /* full: reuse the oldest forgotten slot (dead and unpinned) */
        for (i = 0; i < h->nhent; i++)
            if (h->hent[i].dead && !h->hent[i].busy && !h->hent[i].p && (slot < 0 || h->hent[i].tok < best)) { slot = i; best = h->hent[i].tok; }
    if (slot < 0) { bbf_mutex_unlock(h->tokmu); return NULL; }
    h->hent[slot].tok = (++h->hseq << 16) | (uint64_t)(slot + 1);
    h->hent[slot].kind = kind;
    h->hent[slot].busy = 0;
    h->hent[slot].dead = 0;
    h->hent[slot].p = p;
    hd = (void *)(uintptr_t)h->hent[slot].tok;
    bbf_mutex_unlock(h->tokmu);
    return hd;
}
/* pins and returns the object; st: BBF_E_ARG unknown/forged/wrong kind, BBF_E_STATE ended or released */
static void *hget(bbf_host *h, const void *handle, int kind, int *slot_out, int *st) {
    uint64_t t = (uint64_t)(uintptr_t)handle;
    int slot = (int)(t & 0xffffu) - 1;
    void *p = NULL;
    *st = BBF_E_ARG;
    if (slot_out) *slot_out = -1;
    if (!h || !h->tokmu || !handle || slot < 0) return NULL;
    bbf_mutex_lock(h->tokmu);
    if (slot < h->nhent && h->hent[slot].tok == t && h->hent[slot].kind == kind) {
        if (h->hent[slot].dead) *st = BBF_E_STATE;
        else { h->hent[slot].busy++; p = h->hent[slot].p; *st = BBF_OK; if (slot_out) *slot_out = slot; }
    }
    bbf_mutex_unlock(h->tokmu);
    return p;
}
static void hput(bbf_host *h, int slot) {
    void *p = NULL;
    int kind = 0;
    if (slot < 0) return;
    bbf_mutex_lock(h->tokmu);
    if (--h->hent[slot].busy == 0 && h->hent[slot].dead && h->hent[slot].p) { p = h->hent[slot].p; kind = h->hent[slot].kind; h->hent[slot].p = NULL; }
    bbf_mutex_unlock(h->tokmu);
    if (p) hobj_free(h, kind, p);
}
/* marks the handle dead (later lookups: BBF_E_STATE); frees the object now, or when its last user unpins it */
static void hkill(bbf_host *h, const void *handle) {
    uint64_t t = (uint64_t)(uintptr_t)handle;
    int slot = (int)(t & 0xffffu) - 1, kind = 0;
    void *p = NULL;
    if (!h || !h->tokmu || !handle || slot < 0) return;
    bbf_mutex_lock(h->tokmu);
    if (slot < h->nhent && h->hent[slot].tok == t && !h->hent[slot].dead) {
        h->hent[slot].dead = 1;
        if (!h->hent[slot].busy && h->hent[slot].p) { p = h->hent[slot].p; kind = h->hent[slot].kind; h->hent[slot].p = NULL; }
    }
    bbf_mutex_unlock(h->tokmu);
    if (p) hobj_free(h, kind, p);
}
int bbf_host__diag_live_handles(bbf_host *h) {
    int i, n = 0;
    if (!h || !h->tokmu) return 0;
    bbf_mutex_lock(h->tokmu);
    for (i = 0; i < h->nhent; i++) if (h->hent[i].p) n++;
    bbf_mutex_unlock(h->tokmu);
    return n;
}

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
    h->tokmu = bbf_mutex_new();
    h->hent = NULL;
    h->nhent = h->chent = 0;
    h->hseq = 0;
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
    bbf_mutex_unlock(h->mu);
    c->handle = hnew(h, HK_CTX, c);   /* a new handle per generation (NULL only when 65535 handles are pinned) */
    bbf_mutex_lock(h->mu);
    c->api.module_ctx = c->handle;
    c->api.services = (!m->builtin && GATE_V15(h) && c->handle) ? &g_services : NULL;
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
static void calls_free(bbf_host *h, module *m);
static void runtime_release_impl(bbf_runtime_lease *l, int forced);

void host_generation_end(bbf_host *h, int mi) {
    module *m = &h->mods[mi];
    bbf_asset_lease *as;
    bbf_runtime_lease *rs;
    int na = 0, nr = 0;
    bbf_mutex_lock(h->mu);
    m->ctx.live = 0;   /* services refuse from now on */
    {   /* the generation's handle is retired: later use is BBF_E_STATE (remembered) or BBF_E_ARG (forgotten) */
        void *hd = m->ctx.handle;
        m->ctx.handle = NULL;
        bbf_mutex_unlock(h->mu);
        hkill(h, hd);
        bbf_mutex_lock(h->mu);
    }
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
    calls_free(h, m);   /* the module's code is gone: its call records can no longer be reached */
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
    free(h->hent);
    h->hent = NULL;
    h->nhent = h->chent = 0;
    bbf_mutex_free(h->tokmu);
    h->tokmu = NULL;
    h->nimgs = h->cimgs = 0;
    bbf_mutex_free(h->mapmu);
    h->mapmu = NULL;
}

/* ------------------------------------------------------------------ services
 * Authority (final I01, CONTRACT_DELTA §12.13): module_ctx is the INSTANCE / LOAD-GENERATION authority. It is admitted
 * when the generation begins (before create()) and ends when destroy() has returned; within that window the services
 * are legitimate from any thread the module runs (its own worker threads, calls, jobs) and outside any call (e.g. assets
 * the instance keeps for its lifetime). Leases taken with it are instance references (account 3). CALL-SCOPED authority
 * is what the host lends for one engine call only (the call's progress/cancel record and the asr@1 PCM source): it is
 * refused after the call returned or from another thread (see host_call below). */
static volatile int g_violations;
static void (*g_premap_hook)(void *user, const char *runtime_id);
static void *g_premap_user;
void bbf_host__set_premap_hook(void (*fn)(void *user, const char *runtime_id), void *user) { g_premap_user = user; g_premap_hook = fn; }
static void logv(const char *what, int st) {
    g_violations++;
    bbf_log(BBF_LOG_WARN, "host", "contract violation: %s refused (%s)", what, bbf_status_name(st));
}
/* Quarantine (D-CR002-QA01-05): once an invalid result quarantined the module, NEW authority is refused - asset and
 * runtime acquisitions, asset list, inventory and opening further files of a held lease (BBF_E_STATE). Work already
 * admitted completes: reads of open files, runtime_symbol on a held runtime lease, and every release/close stay
 * available so the module can drain; nothing is unmapped early (code stays mapped until the idle unload; released
 * runtime sets go to the main-thread reaper as always). The flag is written and read under h->mu; an acquisition
 * re-checks it under h->mu when it publishes its lease, so one that races with the quarantine is either published
 * before it (then it is an already-held resource) or refused and undone. Quarantine ends with the generation. */
static int is_quarantined(bbf_host *h, const module *m) {
    int q;
    bbf_mutex_lock(h->mu);
    q = m->quarantined;
    bbf_mutex_unlock(h->mu);
    return q;
}
static volatile int g_quarantine_refusals;
static int quarantine_refuse(bbf_error *err, const module *m, const char *what) {
    g_quarantine_refusals++;
    return bbf_err(err, BBF_E_STATE, "host", "%s is quarantined (invalid result seen): %s refused; held resources can still be used and released", m->id, what);
}
int bbf_host__diag_quarantine_refusals(void) { return g_quarantine_refusals; }
static module *ctx_mod(void *module_ctx, int *st) {
    bbf_host *h = g_host;
    host_modctx *c;
    module *m;
    int slot;
    c = (host_modctx *)hget(h, module_ctx, HK_CTX, &slot, st);
    if (!c) { logv(*st == BBF_E_STATE ? "service call with the module_ctx of an ended load generation" : "service call with an invalid module_ctx", *st); return NULL; }
    hput(h, slot);   /* contexts live in their module slot for the host's lifetime: no pin needed */
    m = &h->mods[c->mi];
    if (!c->live || m->builtin || !m->package_id[0]) { *st = BBF_E_STATE; logv("service call outside the module's admitted load generation", *st); return NULL; }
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

static void file_free(bbf_asset_file *f) { f->magic = 0; bbf_file_close(f->f); free(f->data); free(f); }
static void lease_obj_free(bbf_host *h, bbf_asset_lease *l) {
    l->magic = 0;
    if (h && l->pml) h->trust.lease_release(h->trust.user, l->pml);   /* closes held handles; never unmaps code */
    bbf_mutex_free(l->mu);
    free(l);
}
static void hobj_free(bbf_host *h, int kind, void *p) {
    if (kind == HK_FILE) file_free((bbf_asset_file *)p);
    else if (kind == HK_ASSET) lease_obj_free(h, (bbf_asset_lease *)p);
    else if (kind == HK_RTL) { bbf_runtime_lease *l = (bbf_runtime_lease *)p; l->magic = 0; queue_reap(h, l->set); free(l); }
}
/* detaches the lease's open files and retires their handles (a read in flight finishes on its own pin) */
static void lease_close_files(bbf_host *h, bbf_asset_lease *l) {
    bbf_asset_file *f, *n;
    bbf_mutex_lock(l->mu);
    f = l->files;
    l->files = NULL;
    bbf_mutex_unlock(l->mu);
    for (; f; f = n) { n = f->next; if (f->handle) hkill(h, f->handle); else file_free(f); }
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
    if (is_quarantined(h, m)) return quarantine_refuse(err, m, "asset_acquire");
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
            lease_obj_free(h, l);
            return bbf_err(err, st, "host", found ? "%s@%s: %s does not have the pinned content hash" : "%s@%s: %s is not in the signed inventory",
                           ref->package_id, ref->version ? ref->version : "active", ref->content_path);
        }
    }
    if (!(l->handle = hnew(h, HK_ASSET, l))) { lease_obj_free(h, l); return bbf_err(err, BBF_E_BUSY, "host", "too many open host handles"); }
    bbf_mutex_lock(h->mu);
    /* O-2 (QA02): publish only into the generation that admitted this call - the admitting module_ctx handle must still
     * be the live one (handles are generation-unique, never reused); a call outliving destroy()+reload is refused. */
    if (!m->ctx.live || m->ctx.handle != module_ctx) { bbf_mutex_unlock(h->mu); hkill(h, l->handle); logv("asset_acquire publication after its load generation ended", BBF_E_STATE); return bbf_err(err, BBF_E_STATE, "host", "module generation ended"); }
    if (m->quarantined) { bbf_mutex_unlock(h->mu); hkill(h, l->handle); return quarantine_refuse(err, m, "asset_acquire"); }
    l->next = m->assets;
    m->assets = l;
    m->inst_assets++;
    /* O-3 (QA02): info is filled only once the lease is published; on any refusal it is left untouched (no pointers into
     * a lease object that the refusal frees) */
    if (info && info->size >= (uint32_t)sizeof(bbf_asset_info)) {
        info->package_id = l->id; info->version = l->version; info->manifest_sha256 = l->msha; info->kind = l->kind;
        info->pkg_class = l->cls; info->file_count = l->nfiles;
    }
    bbf_mutex_unlock(h->mu);
    *out = (bbf_asset_lease *)l->handle;
    bbf_err_clear(err);
    return BBF_OK;
}

static int svc_asset_file_open(bbf_asset_lease *lh, const char *rel_path, bbf_asset_file **out, bbf_asset_view *view, bbf_error *err) {
    bbf_host *h = g_host;
    bbf_asset_lease *l;
    bbf_asset_file *f;
    bbf_file *held = NULL;
    char sha[65];
    uint64_t bytes = 0;
    bbf_error e;
    int st, slot;
    if (out) *out = NULL;
    if (!rel_path || !out) return bbf_err(err, BBF_E_ARG, "host", "invalid asset file request");
    if (!(l = (bbf_asset_lease *)hget(h, lh, HK_ASSET, &slot, &st))) { logv("asset_file_open on an invalid or released asset lease", st); return bbf_err(err, st, "host", "invalid or released asset lease"); }
    if (!l->ctx->live) { hput(h, slot); return bbf_err(err, BBF_E_STATE, "host", "module generation ended"); }
    if (is_quarantined(h, &h->mods[l->ctx->mi])) { hput(h, slot); return quarantine_refuse(err, &h->mods[l->ctx->mi], "asset_file_open"); }
    bbf_err_clear(&e);
    if ((st = h->trust.lease_file(h->trust.user, l->pml, rel_path, &held, sha, &bytes, &e)) != BBF_OK) {
        hput(h, slot);
        return bbf_err(err, st, "host", "%s", e.message[0] ? e.message : "asset file refused");
    }
    f = (bbf_asset_file *)calloc(1, sizeof *f);
    if (!f) { bbf_file_close(held); hput(h, slot); return bbf_err(err, BBF_E_INTERNAL, "host", "out of memory"); }
    f->magic = AFILE_MAGIC;
    f->owner = l;
    f->owner_h = l->handle;
    f->f = held;
    f->bytes = bytes;
    bbf_strlcpy(f->sha, sha, sizeof f->sha);
    if (view && bytes <= BBF_ASSET_VIEW_MAX) {   /* verified bytes: read through the held handle and re-hashed */
        size_t got = 0, total = 0;
        char h2[65];
        f->data = (uint8_t *)malloc(bytes ? (size_t)bytes : 1);
        if (!f->data) { file_free(f); hput(h, slot); return bbf_err(err, BBF_E_INTERNAL, "host", "out of memory"); }
        bbf_file_rewind(held);
        while (total < (size_t)bytes && bbf_file_read(held, f->data + total, (size_t)bytes - total, &got, &e) == BBF_OK && got) total += got;
        if (total != (size_t)bytes || bbf_sha256_hex(f->data, total, h2) != BBF_OK || strcmp(h2, sha)) {
            file_free(f);
            hput(h, slot);
            return bbf_err(err, BBF_E_VERIFY, "host", "%s: bytes changed after verification", rel_path);
        }
    }
    if (!(f->handle = hnew(h, HK_FILE, f))) { file_free(f); hput(h, slot); return bbf_err(err, BBF_E_BUSY, "host", "too many open host handles"); }
    if (view && view->size >= (uint32_t)sizeof(bbf_asset_view)) {
        view->data = f->data;
        view->bytes = bytes;
        bbf_strlcpy(view->sha256, sha, sizeof view->sha256);
    }
    if (is_quarantined(h, &h->mods[l->ctx->mi])) {   /* quarantined while the file was being verified: undo */
        hkill(h, f->handle);
        hput(h, slot);
        return quarantine_refuse(err, &h->mods[l->ctx->mi], "asset_file_open");
    }
    bbf_mutex_lock(l->mu);
    f->next = l->files;
    l->files = f;
    bbf_mutex_unlock(l->mu);
    *out = (bbf_asset_file *)f->handle;
    hput(h, slot);
    bbf_err_clear(err);
    return BBF_OK;
}

static int svc_asset_file_read(bbf_asset_file *fh, uint64_t offset, void *dst, size_t cap, size_t *got, bbf_error *err) {
    bbf_host *h = g_host;
    bbf_asset_file *f;
    size_t total = 0, g = 0;
    int st, slot;
    if (got) *got = 0;
    if (!dst && cap) return bbf_err(err, BBF_E_ARG, "host", "invalid asset read");
    if (!(f = (bbf_asset_file *)hget(h, fh, HK_FILE, &slot, &st))) { logv("asset_file_read on an invalid or closed asset file", st); return bbf_err(err, st, "host", "invalid or closed asset file"); }
    if (offset >= f->bytes) { hput(h, slot); bbf_err_clear(err); return BBF_OK; }
    if (cap > f->bytes - offset) cap = (size_t)(f->bytes - offset);
    if (f->data) { memcpy(dst, f->data + offset, cap); if (got) *got = cap; hput(h, slot); bbf_err_clear(err); return BBF_OK; }
    if (bbf_file_seek(f->f, offset) != BBF_OK) { hput(h, slot); return bbf_err(err, BBF_E_IO, "host", "seek failed"); }
    while (total < cap && bbf_file_read(f->f, (char *)dst + total, cap - total, &g, err) == BBF_OK && g) total += g;
    hput(h, slot);
    if (got) *got = total;
    return total == cap ? BBF_OK : bbf_err(err, BBF_E_IO, "host", "short read through the held handle");
}

static void svc_asset_file_close(bbf_asset_file *fh) {
    bbf_host *h = g_host;
    bbf_asset_file *f, **pp;
    bbf_asset_lease *l;
    int st, slot, lslot, found = 0;
    if (!(f = (bbf_asset_file *)hget(h, fh, HK_FILE, &slot, &st))) { if (fh) logv("asset_file_close on an invalid or closed asset file", st); return; }
    if ((l = (bbf_asset_lease *)hget(h, f->owner_h, HK_ASSET, &lslot, &st)) != NULL) {   /* else: the lease was released and
                                                                                           * already retired this handle */
        bbf_mutex_lock(l->mu);
        for (pp = &l->files; *pp; pp = &(*pp)->next) if (*pp == f) { *pp = f->next; found = 1; break; }
        bbf_mutex_unlock(l->mu);
        if (found) hkill(h, fh);
        hput(h, lslot);
    }
    hput(h, slot);
}

static int svc_asset_inventory_json(bbf_asset_lease *lh, char **out_json, bbf_error *err) {
    bbf_host *h = g_host;
    bbf_asset_lease *l;
    bbf_error e;
    int st, slot;
    if (out_json) *out_json = NULL;
    if (!out_json) return bbf_err(err, BBF_E_ARG, "host", "invalid inventory request");
    if (!(l = (bbf_asset_lease *)hget(h, lh, HK_ASSET, &slot, &st))) { logv("asset_inventory_json on an invalid or released asset lease", st); return bbf_err(err, st, "host", "invalid or released asset lease"); }
    if (is_quarantined(h, &h->mods[l->ctx->mi])) { hput(h, slot); return quarantine_refuse(err, &h->mods[l->ctx->mi], "asset_inventory_json"); }
    bbf_err_clear(&e);
    st = h->trust.lease_inventory(h->trust.user, l->pml, out_json, &e);
    hput(h, slot);
    return st == BBF_OK ? BBF_OK : bbf_err(err, st, "host", "%s", e.message);
}

static int svc_asset_list(void *module_ctx, const char *kind_filter, char **out_json, bbf_error *err) {
    int st;
    module *m = ctx_mod(module_ctx, &st);
    bbf_error e;
    if (out_json) *out_json = NULL;
    if (!m) return bbf_err(err, st, "host", "asset service unavailable for this caller");
    if (!out_json) return bbf_err(err, BBF_E_ARG, "host", "NULL output");
    if (is_quarantined(g_host, m)) return quarantine_refuse(err, m, "asset_list");
    bbf_err_clear(&e);
    st = g_host->trust.list_assets(g_host->trust.user, m->package_id, kind_filter, out_json, &e);
    return st == BBF_OK ? BBF_OK : bbf_err(err, st, "host", "%s", e.message);
}

/* forced: 1 = host after destroy (the generation's list is already detached) */
static void asset_release_impl(bbf_asset_lease *l, int forced) {
    bbf_host *h = g_host;
    (void)forced;
    lease_close_files(h, l);
    hkill(h, l->handle);   /* frees now, or when a call still using the lease returns */
}
static void svc_asset_release(bbf_asset_lease *lh) {
    bbf_host *h = g_host;
    bbf_asset_lease *l, **pp;
    module *m;
    int st, slot, found = 0;
    if (!(l = (bbf_asset_lease *)hget(h, lh, HK_ASSET, &slot, &st))) { if (lh) logv("asset_release of an invalid or already released asset lease", st); return; }
    m = &h->mods[l->ctx->mi];
    bbf_mutex_lock(h->mu);
    for (pp = &m->assets; *pp; pp = &(*pp)->next) if (*pp == l) { *pp = l->next; found = 1; break; }
    if (found) m->inst_assets--;
    bbf_mutex_unlock(h->mu);
    if (found) asset_release_impl(l, 0);
    hput(h, slot);
}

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
    if (is_quarantined(h, m)) return quarantine_refuse(err, m, "runtime_acquire");
    bbf_err_clear(&e);
    if ((st = h->trust.lease_runtime(h->trust.user, m->package_id, runtime_id, BBF_TRUST_LEASE_ONDEMAND, &pml, &json, &e)) != BBF_OK)
        return bbf_err(err, st, "host", "%s", e.message[0] ? e.message : "runtime lease refused");
    if (g_premap_hook) g_premap_hook(g_premap_user, runtime_id);   /* diagnostics: TMP-03 race window (verified -> mapped) */
    st = map_set(h, pml, json ? json : "", runtime_id, &s, msg, sizeof msg);
    bbf_free(json);
    if (st != BBF_OK) return bbf_err(err, st, "host", "%s", msg);
    l = (bbf_runtime_lease *)calloc(1, sizeof *l);
    if (!l) { queue_reap(h, s); return bbf_err(err, BBF_E_INTERNAL, "host", "out of memory"); }
    l->magic = RTL_MAGIC;
    l->ctx = &m->ctx;
    l->set = s;
    if (!(l->handle = hnew(h, HK_RTL, l))) { queue_reap(h, s); free(l); return bbf_err(err, BBF_E_BUSY, "host", "too many open host handles"); }
    bbf_mutex_lock(h->mu);
    /* O-2 (QA02): same generation check as svc_asset_acquire */
    if (!m->ctx.live || m->ctx.handle != module_ctx) { bbf_mutex_unlock(h->mu); hkill(h, l->handle); logv("runtime_acquire publication after its load generation ended", BBF_E_STATE); return bbf_err(err, BBF_E_STATE, "host", "module generation ended"); }
    if (m->quarantined) { bbf_mutex_unlock(h->mu); hkill(h, l->handle); return quarantine_refuse(err, m, "runtime_acquire"); }
    l->next = m->runtimes;
    m->runtimes = l;
    m->inst_runtimes++;
    /* O-3 (QA02): info only after publication; untouched on refusal */
    if (info && info->size >= (uint32_t)sizeof(bbf_runtime_info)) {
        info->runtime_id = s->runtime_id; info->version = s->version; info->manifest_sha256 = s->msha;
        info->interface_abi = s->iface_abi[0] ? s->iface_abi : NULL;
    }
    bbf_mutex_unlock(h->mu);
    *out = (bbf_runtime_lease *)l->handle;
    bbf_err_clear(err);
    return BBF_OK;
}

static void *svc_runtime_symbol(bbf_runtime_lease *lh, const char *library_base_name, const char *symbol) {
    bbf_host *h = g_host;
    bbf_runtime_lease *l;
    int i, st, slot;
    void *p = NULL;
    if (!library_base_name || !symbol) return NULL;
    if (!(l = (bbf_runtime_lease *)hget(h, lh, HK_RTL, &slot, &st))) { logv("runtime_symbol on an invalid or released runtime lease", st); return NULL; }
    if (l->set && l->set->iface_lib[0]) {   /* a runtime with a declared interface exposes only that library */
        const char *a = l->set->iface_lib, *b = library_base_name;
        for (; *a && *b; a++, b++) { char x = *a, y = *b; if (x >= 'A' && x <= 'Z') x = (char)(x + 32); if (y >= 'A' && y <= 'Z') y = (char)(y + 32); if (x != y) break; }
        if (*a || *b) { hput(h, slot); return NULL; }
    }
    bbf_mutex_lock(h->mapmu);
    for (i = 0; l->set && i < l->set->nimg && !p; i++) {
        host_img *im = &h->imgs[l->set->img[i]];
        const char *a = im->base, *b = library_base_name;
        for (; *a && *b; a++, b++) { char x = *a, y = *b; if (x >= 'A' && x <= 'Z') x = (char)(x + 32); if (y >= 'A' && y <= 'Z') y = (char)(y + 32); if (x != y) break; }
        if (!*a && !*b && im->lib) p = bbf_dl_sym(im->lib, symbol);
    }
    bbf_mutex_unlock(h->mapmu);
    hput(h, slot);
    return p;
}

static void runtime_release_impl(bbf_runtime_lease *l, int forced) {
    (void)forced;
    hkill(g_host, l->handle);   /* Amendment A: never unmaps here; the set is queued for the main-thread reaper */
}
static void svc_runtime_release(bbf_runtime_lease *lh) {
    bbf_host *h = g_host;
    bbf_runtime_lease *l, **pp;
    module *m;
    int st, slot, found = 0;
    if (!(l = (bbf_runtime_lease *)hget(h, lh, HK_RTL, &slot, &st))) { if (lh) logv("runtime_release of an invalid or already released runtime lease", st); return; }
    m = &h->mods[l->ctx->mi];
    bbf_mutex_lock(h->mu);
    for (pp = &m->runtimes; *pp; pp = &(*pp)->next) if (*pp == l) { *pp = l->next; found = 1; break; }
    if (found) m->inst_runtimes--;
    bbf_mutex_unlock(h->mu);
    if (found) runtime_release_impl(l, 0);
    hput(h, slot);
}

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

/* Call-scoped authority (final I01, CAN-06): the progress record (report + cancel flag) and the asr@1 PCM source the
 * host lends to ONE engine call live in a host call record. After the call returned, or from a thread other than the one
 * running the call, report() is ignored and read() returns BBF_E_STATE; both are logged as contract violations. Records
 * are pooled per load generation and freed only after the module's FreeLibrary, so a late access is never a
 * use-after-free (memory of a reused record belongs to the module's own current call). */
#if defined(_MSC_VER)
#define HOST_TLS __declspec(thread)
#else
#define HOST_TLS __thread
#endif
static HOST_TLS char t_thr;   /* its address identifies the calling thread */
typedef struct host_call {
    struct host_call *next_free, *next_all;
    volatile int live;
    const char *thr;
    const bbf_progress *user;
    const bbf_pcm_source_v1 *upcm;
    bbf_pcm_source_v1 pcm;
    bbf_progress pg;
    watchdog wd;
} host_call;
static int call_scope_ok(host_call *c, const char *what) {
    if (c && c->live && c->thr == &t_thr) return 1;
    g_violations++;
    bbf_log(BBF_LOG_WARN, "host", "contract violation: %s %s refused (BBF_E_STATE)", what,
            !c || !c->live ? "after its engine call returned" : "from a thread other than the one running the call");
    return 0;
}
static void call_report(void *u, double fraction, const char *stage) {
    host_call *c = (host_call *)u;
    if (!call_scope_ok(c, "progress report")) return;
    if (c->user && c->user->report) c->user->report(c->user->user, fraction, stage);
}
static int call_pcm_read(void *ctx, float *dst, uint32_t max_frames, uint32_t *got) {
    host_call *c = (host_call *)ctx;
    if (got) *got = 0;
    if (!call_scope_ok(c, "PCM read")) return BBF_E_STATE;
    if (c->wd.flag) return BBF_CANCELLED;
    return c->upcm->read(c->upcm->ctx, dst, max_frames, got);
}
static host_call *call_get(bbf_host *h, module *m) {
    host_call *c;
    bbf_mutex_lock(h->mu);
    if ((c = m->call_free) != NULL) m->call_free = c->next_free;
    bbf_mutex_unlock(h->mu);
    if (!c) {
        if (!(c = (host_call *)calloc(1, sizeof *c))) return NULL;
        bbf_mutex_lock(h->mu);
        c->next_all = m->call_all;
        m->call_all = c;
        bbf_mutex_unlock(h->mu);
    }
    {
        host_call *keep = c->next_all;
        memset(c, 0, sizeof *c);
        c->next_all = keep;
    }
    c->thr = &t_thr;
    return c;
}
static void call_put(bbf_host *h, module *m, host_call *c) {
    c->live = 0;
    bbf_mutex_lock(h->mu);
    c->next_free = m->call_free;
    m->call_free = c;
    bbf_mutex_unlock(h->mu);
}
static void calls_free(bbf_host *h, module *m) {
    host_call *c;
    bbf_mutex_lock(h->mu);
    c = m->call_all;
    m->call_all = m->call_free = NULL;
    bbf_mutex_unlock(h->mu);
    while (c) { host_call *n = c->next_all; free(c); c = n; }
}
int bbf_host__diag_violations(void) { return g_violations; }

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
        /* final I01 (VAL-06, SemanticOptions description): provider "model"/"auto" or a semantic model_pin use the model
         * route and need semantic_model; semantic_rules alone admits only provider "rules"/"off" without a model pin */
        if (!strcmp(GATES[i].member, "semantic")) {
            const bj_val *sem = bj_get(obj, "semantic"), *pin = sem ? bj_get(sem, "model_pin") : NULL;
            const char *prov = sem ? bj_str(bj_get(sem, "provider")) : NULL;
            int model = (prov && (!strcmp(prov, "model") || !strcmp(prov, "auto"))) || (pin && pin->type != BJ_NULL);
            if (model && !binding_has(binding, cap, "features", BBF_FEATURE_SUBTITLE_SEMANTIC_MODEL)) {
                snprintf(msg, mcap, "%s.semantic (provider %s%s) needs the signed feature %s the provider does not declare", where, prov ? prov : "?",
                         pin && pin->type != BJ_NULL ? ", model_pin" : "", BBF_FEATURE_SUBTITLE_SEMANTIC_MODEL);
                return 0;
            }
        }
    }
    return 1;
}
/* VAL-06 exhaustive check of the exact gate used by bbf_host_engine_call: 1 admitted, 0 refused, -1 bad JSON */
int bbf_host__diag_gate(const char *binding, const char *cap, const char *op, const char *where, const char *obj_json) {
    bbf_error e;
    char msg[480];
    int r;
    bj_doc *d = bj_parse(obj_json, strlen(obj_json), 64, &e);
    if (!d) return -1;
    r = gated_ok(binding, binding != NULL, cap, op, where, bj_root(d), msg, sizeof msg);
    bj_free(d);
    return r;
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
    host_call *hc = NULL;
    bbf_thread *wt = NULL;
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
    /* cancellation and deadline: the engine sees one host-owned flag (caller cancel + host-armed deadline + 250 ms), in
     * this call's host record (call-scoped authority, see host_call) */
    if (!(hc = call_get(h, m))) { st = bbf_err(err, BBF_E_INTERNAL, "host", "out of memory"); goto done; }
    hc->user = c->progress;
    hc->wd.user = c->progress;
    hc->wd.deadline = dl > 0 ? bbf_now() + (double)dl / 1000.0 + 0.25 : 0;
    hc->pg.user = hc;
    hc->pg.report = c->progress && c->progress->report ? call_report : NULL;
    hc->pg.cancel = &hc->wd.flag;
    if (c->pcm) {
        hc->upcm = c->pcm;
        hc->pcm = *c->pcm;
        hc->pcm.read = call_pcm_read;
        hc->pcm.ctx = hc;
    }
    hc->live = 1;
    if (hc->wd.deadline > 0 || (c->progress && c->progress->cancel)) wt = bbf_thread_start(wd_main, &hc->wd);
    if (!strcmp(cap, BBF_CAP_ASR_V1)) {
        const bbf_asr_v1 *t = (const bbf_asr_v1 *)table;
        free_mem = t->free_mem;
        ret = !strcmp(op, "transcribe") ? t->transcribe(m->inst, c->request_json, &hc->pcm, &hc->pg, &res, ebuf, sizeof ebuf)
                                        : t->run(m->inst, c->request_json, c->local_paths, c->local_path_count, &hc->pg, &res, ebuf, sizeof ebuf);
    } else {
        const bbf_engine_v1 *t = (const bbf_engine_v1 *)table;
        free_mem = t->free_mem;
        ret = t->run(m->inst, c->request_json, c->local_paths, c->local_path_count, &hc->pg, &res, ebuf, sizeof ebuf);
    }
    hc->live = 0;   /* call-scoped authority ends here */
    hc->wd.done = 1;
    if (wt) bbf_thread_join(wt);
    if (ret == BBF_CANCELLED && hc->wd.fired && !(c->progress && c->progress->cancel && *c->progress->cancel)) ret = BBF_E_TIMEOUT;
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
    if (hc) call_put(h, m, hc);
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

/* ------------------------------------------------------------------ media@1 reader cancellation (final I01)
 * CONTRACT_DELTA §4 / ACCEPTANCE_MATRIX CAN-02, ABI-06 (host side): a job host cancels ONE reader through
 * media@1.cancel only when (a) the table is the provider's verified media@1 table of the current generation, (b) its
 * size reaches the minor member (BBF_MEDIA_V1_1_SIZE), and (c) the signed binding declares table_min_size
 * BBF_MEDIA_V1_1_SIZE together with feature reader_cancel. Otherwise BBF_E_UNSUPPORTED: the caller cancels by its job
 * flag only and accepts that a pull already inside the decoder finishes (bounded by the pull size). Never cancel_all().
 * Any thread; the reader must still be open (the caller owns it and closes it on its own thread). */
static int binding_min_size(const char *binding, const char *cap) {
    bbf_error e;
    bj_doc *d;
    const bj_val *p, *x;
    int64_t v = -1;
    if (!binding || !(d = bj_parse(binding, strlen(binding), 16, &e))) return -1;
    p = bj_get(bj_root(d), "provides");
    for (x = p ? p->child : NULL; x; x = x->next)
        if (bj_str(bj_get(x, "id")) && !strcmp(bj_str(bj_get(x, "id")), cap)) bj_int(bj_get(x, "table_min_size"), &v);
    bj_free(d);
    return (int)v;
}
/* BB-CORE-RA01 (RA-2): the signed engine manifest's threading block as carried by the verified binding */
int host_binding_threading(const char *binding, int *max_concurrent_jobs, int *uses_gpu) {
    bbf_error e;
    bj_doc *d;
    const bj_val *t;
    int64_t v = -1;
    int r = -1;
    if (max_concurrent_jobs) *max_concurrent_jobs = 0;
    if (uses_gpu) *uses_gpu = 0;
    if (!binding || !(d = bj_parse(binding, strlen(binding), 16, &e))) return -1;
    t = bj_get(bj_root(d), "threading");
    if (t && bj_int(bj_get(t, "max_concurrent_jobs"), &v) == 1 && v >= 1 && v <= 64) {
        const bj_val *g = bj_get(t, "uses_gpu");
        if (max_concurrent_jobs) *max_concurrent_jobs = (int)v;
        if (uses_gpu && g && g->type == BJ_TRUE) *uses_gpu = 1;
        r = 0;
    }
    bj_free(d);
    return r;
}

int host_media_cancel_allowed(bbf_host *h, int mi, const void *media_table) {
    module *m = &h->mods[mi];
    const bbf_media_v1 *t = (const bbf_media_v1 *)media_table;
    int k, verified = 0;
    for (k = 0; k < m->nverified; k++) if (!strcmp(m->verified[k].cap_id, BBF_CAP_MEDIA_V1) && m->verified[k].table == media_table) verified = 1;
    if (!verified || !t || t->size < (uint32_t)BBF_MEDIA_V1_1_SIZE || !t->cancel) return BBF_E_UNSUPPORTED;
    if (!m->engine_pkg || !m->binding) return BBF_E_UNSUPPORTED;
    if (binding_min_size(m->binding, BBF_CAP_MEDIA_V1) != (int)BBF_MEDIA_V1_1_SIZE || !binding_has(m->binding, BBF_CAP_MEDIA_V1, "features", "reader_cancel"))
        return BBF_E_UNSUPPORTED;
    return BBF_OK;
}
int bbf_host__media_reader_cancel(bbf_host *h, const void *media_table, void *reader, bbf_error *err) {
    int ci, mi = -1, st;
    module *m;
    if (!h || !media_table || !reader) return bbf_err(err, BBF_E_ARG, "host", "NULL argument");
    bbf_mutex_lock(h->mu);
    for (ci = 0; ci < h->ncaps; ci++) if (!strcmp(h->caps[ci].cap_id, BBF_CAP_MEDIA_V1)) { mi = h->caps[ci].module; break; }
    m = mi >= 0 ? &h->mods[mi] : NULL;
    if (!m || (m->state != BBF_MOD_READY && m->state != BBF_MOD_BUSY && m->state != BBF_MOD_CANCELLING)) { bbf_mutex_unlock(h->mu); return bbf_err(err, BBF_E_STATE, "host", "no loaded media@1 provider"); }
    bbf_mutex_unlock(h->mu);
    if (m->engine_pkg && !m->binding && GATE_V15(h)) {   /* the verified binding, once per generation */
        char *j = NULL;
        bbf_error be;
        bbf_err_clear(&be);
        if (h->trust.binding_json(h->trust.user, m->package_id, &j, &be) == BBF_OK && j) {
            bbf_mutex_lock(h->mu);
            if (!m->binding) { m->binding = j; j = NULL; }
            bbf_mutex_unlock(h->mu);
        }
        bbf_free(j);
    }
    if ((st = host_media_cancel_allowed(h, mi, media_table)) != BBF_OK)
        return bbf_err(err, st, "host", "%s offers no signed per-reader cancel (media@1 minor 1 + reader_cancel): cancel by the job flag", m->id);
    st = ((const bbf_media_v1 *)media_table)->cancel((bbf_media_reader *)reader);
    return st == BBF_OK ? (bbf_err_clear(err), BBF_OK) : bbf_err(err, st, "host", "media@1 cancel returned %s", bbf_status_name(st));
}
