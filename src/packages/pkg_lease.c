/* Runtime and asset leases (native contract 1.5.0, PH03-CR-002 I01). Owner: D-PACKAGES.
 * Design: cr002-design/RUNTIME_TRUST.md §3-§4, ASSET_RESOLUTION.md §3-§6, CONTRACT_DELTA.md §7, §11.
 * One trust authority: every decision below is re-derived under the N-12 owner from the signed package, nothing is
 * cached between leases:
 *   1. the version is selected (exact pin, active version, exact-bound dependency) from the registry state;
 *   2. INDETERMINATE -> BBF_E_STATE (never marked broken); broken -> BBF_E_VERIFY; fenced / absent -> NOT_FOUND (assets)
 *      or UNAVAILABLE (runtimes) - Amendment B;
 *   3. manifest.json is read THROUGH A HELD HANDLE, its signature re-verified under the CURRENT trust store (class
 *      permission included) and its SHA-256 is the package identity (manifest_sha256);
 *   4. runtime leases hash every library through handles that stay held (Windows: no write/delete/rename sharing) for
 *      the lease's life and re-check the runtime manifest and the dependency closure (pkg_runtime.c);
 *   5. the lease is registered: remove / rollback / install / import of any leased id return BBF_E_BUSY.
 * Leases live in memory only; a process that dies holds nothing. A lease outlives bbf_pkg_close as a detached object
 * (its handles stay until bbf_pkg_lease_release); release never waits for the owner. Not a sandbox (Amendment C). */
#include "pkg_internal.h"
#include "bbf/bbf_file.h"
#include <stdio.h>
#include <string.h>

#define LEASE_MAX_PKGS 8
#define LEASE_MAX_HELD 160
typedef struct lent {
    char id[PKG_ID_MAX], ver[PKG_VER_MAX], msha[65], kind[48], dir[PKG_PATH_MAX];
    int cls;
    pkg_file *files;
    int nfiles;
    char unload_policy[16], iface_lib[128], iface_symbol[128], iface_abi[64];
    int first_lib, nlibs;                 /* runtime: indexes into the lease's lib table */
} lent;
typedef struct llib { char path[256], base[128], sha[65]; uint64_t bytes; int held; } llib;
struct bbf_pkg_lease {
    struct bbf_pkg_lease *next;
    const bbf_pkgmgr *pm;                 /* tag only; NULL once the manager closed (detached) */
    int type;                             /* 1 runtime, 2 asset */
    char consumer[PKG_ID_MAX];
    lent ent[LEASE_MAX_PKGS];
    int nent;
    llib libs[LEASE_MAX_HELD];
    int nlibs;
    bbf_file *held[LEASE_MAX_HELD];
    int nheld;
};

static bbf_mutex *g_lmu;
static struct bbf_pkg_lease *g_leases;
void pkg_leases_init(void) { if (!g_lmu) g_lmu = bbf_mutex_new(); }

static void ent_free(lent *e) {
    int i;
    for (i = 0; i < e->nfiles; i++) bbf_free(e->files[i].path);
    bbf_free(e->files);
    e->files = NULL;
    e->nfiles = 0;
}
static void lease_destroy(bbf_pkg_lease *l) {
    int i;
    if (!l) return;
    for (i = 0; i < l->nheld; i++) bbf_file_close(l->held[i]);
    for (i = 0; i < l->nent; i++) ent_free(&l->ent[i]);
    bbf_free(l);
}

int pkg_leases_busy(bbf_pkgmgr *pm, const char *id) {
    bbf_pkg_lease *l;
    int i, r = 0;
    if (!g_lmu || !id) return 0;
    bbf_mutex_lock(g_lmu);
    for (l = g_leases; l && !r; l = l->next)
        if (l->pm == pm) for (i = 0; i < l->nent; i++) if (!strcmp(l->ent[i].id, id)) r = 1;
    bbf_mutex_unlock(g_lmu);
    return r;
}
void pkg_leases_drop_all(bbf_pkgmgr *pm) {
    bbf_pkg_lease *l;
    if (!g_lmu) return;
    bbf_mutex_lock(g_lmu);
    for (l = g_leases; l; l = l->next) if (l->pm == pm) l->pm = NULL;
    bbf_mutex_unlock(g_lmu);
}
int bbf_pkg_lease_count(bbf_pkgmgr *pm, const char *id) {
    bbf_pkg_lease *l;
    int i, n = 0;
    if (!g_lmu) return 0;
    bbf_mutex_lock(g_lmu);
    for (l = g_leases; l; l = l->next)
        if (l->pm == pm) for (i = 0; i < l->nent; i++) if (!id || !strcmp(l->ent[i].id, id)) { n++; break; }
    bbf_mutex_unlock(g_lmu);
    return n;
}
void bbf_pkg_lease_release(bbf_pkgmgr *pm, bbf_pkg_lease *lease) {
    bbf_pkg_lease **pp;
    int found = 0;
    (void)pm;
    if (!lease || !g_lmu) return;
    bbf_mutex_lock(g_lmu);
    for (pp = &g_leases; *pp; pp = &(*pp)->next)
        if (*pp == lease) { *pp = lease->next; found = 1; break; }
    bbf_mutex_unlock(g_lmu);
    if (found) lease_destroy(lease);   /* an unknown pointer is never touched (double release is harmless) */
}
static void lease_register(bbf_pkgmgr *pm, bbf_pkg_lease *l) {
    l->pm = pm;
    bbf_mutex_lock(g_lmu);
    l->next = g_leases;
    g_leases = l;
    bbf_mutex_unlock(g_lmu);
}
static int lease_live(bbf_pkgmgr *pm, const bbf_pkg_lease *lease) {
    const bbf_pkg_lease *l;
    int r = 0;
    if (!g_lmu) return 0;
    bbf_mutex_lock(g_lmu);
    for (l = g_leases; l; l = l->next) if (l == lease && l->pm == pm) r = 1;
    bbf_mutex_unlock(g_lmu);
    return r;
}

/* opens path deny-write (bbf_file_open READ), hashes THROUGH that handle */
static int held_hash(const char *path, uint64_t max, bbf_file **out, char hex[65], uint64_t *n, bbf_error *err) {
    bbf_file *f = NULL;
    bbf_sha256_ctx c;
    uint8_t dg[32];
    char buf[65536];
    size_t got = 0;
    uint64_t total = 0;
    int rc, i;
    *out = NULL;
    if ((rc = bbf_file_open(path, BBF_FILE_READ, max, &f, err)) != BBF_OK) return rc;
    bbf_sha256_init(&c);
    while ((rc = bbf_file_read(f, buf, sizeof buf, &got, err)) == BBF_OK && got) { bbf_sha256_update(&c, buf, got); total += got; }
    if (rc != BBF_OK) { bbf_file_close(f); return rc; }
    bbf_sha256_final(&c, dg);
    for (i = 0; i < 32; i++) { static const char *H = "0123456789abcdef"; hex[i * 2] = H[dg[i] >> 4]; hex[i * 2 + 1] = H[dg[i] & 15]; }
    hex[64] = 0;
    *n = total;
    if (bbf_file_rewind(f) != BBF_OK) { bbf_file_close(f); return bbf_err(err, BBF_E_IO, "pkg", "rewind failed"); }
    *out = f;
    return BBF_OK;
}

static int hold(bbf_pkg_lease *l, bbf_file *f) {
    if (l->nheld >= LEASE_MAX_HELD) { bbf_file_close(f); return 0; }
    l->held[l->nheld++] = f;
    return 1;
}

/* registry selection + manifest through a held handle + signature + identity; fills e, holds manifest.json */
static int load_version(bbf_pkgmgr *pm, bbf_pkg_lease *l, const char *id, const char *ver, int asset, lent *e, pkg_manifest *m, bbf_error *err) {
    cJSON *v = pkg_reg_ver(pm, id, ver), *st = v ? cJSON_GetObjectItemCaseSensitive(v, "state") : NULL;
    char p[PKG_PATH_MAX], *mb = NULL, *sb = NULL;
    size_t mn = 0, sn = 0, got = 0;
    uint64_t bytes = 0;
    bbf_file *mf = NULL;
    int rc, fen;
    char h[65];
    memset(e, 0, sizeof *e);
    if (!v) return bbf_err(err, asset ? BBF_E_NOT_FOUND : BBF_E_UNAVAILABLE, "pkg", "%s@%s is not installed", id, ver);
    if ((fen = pkg_reg_fenced(pm, id, ver)) != 0) return bbf_err(err, asset ? BBF_E_NOT_FOUND : BBF_E_UNAVAILABLE, "pkg", "%s@%s is fenced (removal pending)%s", id, ver, fen < 0 ? " (fence state unreadable)" : "");
    if ((rc = pkg_indet_gate(pm, id, ver, err)) != BBF_OK) return rc;   /* STATE (pending) or VERIFY (proven invalid) */
    if (!cJSON_IsString(st) || strcmp(st->valuestring, "installed"))
        return bbf_err(err, BBF_E_VERIFY, "pkg", "%s@%s is %s (not usable)", id, ver, cJSON_IsString(st) ? st->valuestring : "unknown");
    pkg_store_dir(pm, id, ver, e->dir, sizeof e->dir);
    bbf_path_join(p, sizeof p, e->dir, "manifest.json");
    if ((rc = pkg_path_local(p, "package manifest", err)) != BBF_OK) return rc;
    if ((rc = held_hash(p, 4u << 20, &mf, e->msha, &bytes, err)) != BBF_OK) return bbf_err(err, BBF_E_VERIFY, "pkg", "%s@%s: manifest unreadable", id, ver);
    mn = (size_t)bytes;
    mb = (char *)bbf_alloc(mn + 1);
    if (!mb) { bbf_file_close(mf); return bbf_err(err, BBF_E_INTERNAL, "pkg", "out of memory"); }
    if (bbf_file_read(mf, mb, mn, &got, err) != BBF_OK || got != mn || bbf_sha256_hex(mb, mn, h) != BBF_OK || strcmp(h, e->msha)) {
        bbf_free(mb); bbf_file_close(mf);
        return bbf_err(err, BBF_E_VERIFY, "pkg", "%s@%s: manifest changed while being read", id, ver);
    }
    mb[mn] = 0;
    if (!hold(l, mf)) { bbf_free(mb); return bbf_err(err, BBF_E_BUSY, "pkg", "lease holds too many files"); }
    bbf_path_join(p, sizeof p, e->dir, "manifest.sig");
    if (bbf_read_file(p, &sb, &sn) != BBF_OK) { bbf_free(mb); return bbf_err(err, BBF_E_VERIFY, "pkg", "%s@%s: signature missing", id, ver); }
    rc = pkg_manifest_parse(mb, mn, m, err);
    if (rc == BBF_OK && (strcmp(m->id, id) || !bbf_version_identical(m->version, ver))) {
        pkg_manifest_free(m);
        rc = bbf_err(err, BBF_E_VERIFY, "pkg", "%s@%s: installed manifest identity mismatch", id, ver);
    } else if (rc == BBF_OK && (rc = pkg_trust_verify(&pm->trust, PKG_DOMAIN_MANIFEST, mb, mn, sb, pkg_allow_bit_for_class(m->cls), NULL, 0, err)) != BBF_OK)
        pkg_manifest_free(m);
    bbf_free(mb);
    bbf_free(sb);
    if (rc != BBF_OK) return rc;
    bbf_strlcpy(e->id, id, sizeof e->id);
    bbf_strlcpy(e->ver, ver, sizeof e->ver);
    bbf_strlcpy(e->kind, m->kind, sizeof e->kind);
    e->cls = m->cls;
    if (m->nfiles > 0) {
        int i;
        e->files = (pkg_file *)bbf_alloc(sizeof(pkg_file) * (size_t)m->nfiles);
        if (!e->files) { pkg_manifest_free(m); return bbf_err(err, BBF_E_INTERNAL, "pkg", "out of memory"); }
        memset(e->files, 0, sizeof(pkg_file) * (size_t)m->nfiles);
        for (i = 0; i < m->nfiles; i++) {
            size_t k = strlen(m->files[i].path);
            e->files[i].path = (char *)bbf_alloc(k + 1);
            if (!e->files[i].path) { e->nfiles = i; ent_free(e); pkg_manifest_free(m); return bbf_err(err, BBF_E_INTERNAL, "pkg", "out of memory"); }
            memcpy(e->files[i].path, m->files[i].path, k + 1);
            bbf_strlcpy(e->files[i].sha256, m->files[i].sha256, sizeof e->files[i].sha256);
            e->files[i].bytes = m->files[i].bytes;
        }
        e->nfiles = m->nfiles;
    }
    return BBF_OK;
}

/* the consumer's active, verified engine package (signed engine manifest; dependency bindings re-resolved) */
static int consumer_binding(bbf_pkgmgr *pm, const char *consumer, pkg_manifest *m, pkg_engine *eng, bbf_error *err) {
    char dir[PKG_PATH_MAX], payload[PKG_PATH_MAX];
    const char *a = consumer ? pkg_reg_active(pm, consumer) : NULL;
    int rc;
    if (!a) return bbf_err(err, BBF_E_STATE, "pkg", "consumer %s is not an installed engine package", consumer ? consumer : "");
    if ((rc = pkg_indet_gate(pm, consumer, a, err)) != BBF_OK) return rc;
    if ((rc = pkg_load_installed(pm, consumer, a, m, dir, sizeof dir, err)) != BBF_OK) return rc;
    if (m->cls != BBF_PKG_NATIVE || pkg_is_runtime_kind(m->kind)) { pkg_manifest_free(m); return bbf_err(err, BBF_E_FORBIDDEN, "pkg", "consumer %s is not an engine package", consumer); }
    bbf_path_join(payload, sizeof payload, dir, "payload");
    if ((rc = pkg_engine_load(m, payload, eng, err)) != BBF_OK) { pkg_manifest_free(m); return rc; }
    return BBF_OK;
}

/* ------------------------------------------------------------------ runtime leases */
static int lease_one_runtime(bbf_pkgmgr *pm, bbf_pkg_lease *l, const char *id, const char *exact, int depth, bbf_error *err);

/* non-runtime dependencies of a runtime (e.g. the exact consumer version of a companion) must be satisfied; runtime
 * dependencies are leased first (exact bound) */
static int runtime_deps(bbf_pkgmgr *pm, bbf_pkg_lease *l, const pkg_manifest *m, int depth, bbf_error *err) {
    cJSON *self = pkg_reg_ver(pm, m->id, m->version), *deps = cJSON_GetObjectItemCaseSensitive(self, "dependencies");
    int i;
    for (i = 0; i < m->ndeps; i++) {
        const char *a = pkg_reg_active(pm, m->deps[i].id), *bound = NULL;
        cJSON *d, *dv;
        cJSON_ArrayForEach(d, deps) {
            const cJSON *di = cJSON_GetObjectItemCaseSensitive(d, "id"), *b = cJSON_GetObjectItemCaseSensitive(d, "bound");
            if (cJSON_IsString(di) && !strcmp(di->valuestring, m->deps[i].id) && cJSON_IsString(b)) bound = b->valuestring;
        }
        if (!a || !bbf_version_satisfies(a, m->deps[i].constraint) || (bound && !bbf_version_identical(bound, a)))
            return bbf_err(err, BBF_E_DEPENDENCY, "pkg", "%s@%s needs %s %s (bound %s), active is %s", m->id, m->version, m->deps[i].id,
                           m->deps[i].constraint, bound ? bound : "-", a ? a : "none");
        dv = pkg_reg_ver(pm, m->deps[i].id, a);
        {
            const cJSON *k = cJSON_GetObjectItemCaseSensitive(dv, "kind");
            int is_rt = cJSON_IsString(k) && pkg_is_runtime_kind(k->valuestring);
            if (!cJSON_IsString(k)) {   /* registry without kinds: read the manifest kind */
                pkg_manifest dm;
                char dd[PKG_PATH_MAX];
                if (pkg_load_installed(pm, m->deps[i].id, a, &dm, dd, sizeof dd, NULL) == BBF_OK) { is_rt = pkg_is_runtime_kind(dm.kind); pkg_manifest_free(&dm); }
            }
            if (is_rt) { int rc = lease_one_runtime(pm, l, m->deps[i].id, a, depth + 1, err); if (rc != BBF_OK) return rc; }
        }
    }
    return BBF_OK;
}

static int lease_one_runtime(bbf_pkgmgr *pm, bbf_pkg_lease *l, const char *id, const char *exact, int depth, bbf_error *err) {
    pkg_manifest m;
    pkg_runtime *rt = NULL;
    lent *e;
    char payload[PKG_PATH_MAX], p[PKG_PATH_MAX];
    const char *ver = exact ? exact : pkg_reg_active(pm, id);
    int rc, i;
    for (i = 0; i < l->nent; i++)
        if (!strcmp(l->ent[i].id, id)) {
            if (!bbf_version_identical(l->ent[i].ver, ver ? ver : "")) return bbf_err(err, BBF_E_CONFLICT, "pkg", "%s is needed at two versions in one closure", id);
            return BBF_OK;   /* diamond: already leased */
        }
    if (depth > 4) return bbf_err(err, BBF_E_DEPENDENCY, "pkg", "runtime dependency chain deeper than 4 (or cyclic) at %s", id);
    if (!ver) return bbf_err(err, BBF_E_UNAVAILABLE, "pkg", "runtime %s is not installed", id);
    if (l->nent >= LEASE_MAX_PKGS) return bbf_err(err, BBF_E_DEPENDENCY, "pkg", "runtime closure has too many packages");
    e = &l->ent[l->nent];
    if ((rc = load_version(pm, l, id, ver, 0, e, &m, err)) != BBF_OK) return rc;
    l->nent++;   /* registered before recursion so the id is "in use" and cycles are found */
    if (m.cls != BBF_PKG_NATIVE || !pkg_is_runtime_kind(m.kind)) { pkg_manifest_free(&m); return bbf_err(err, BBF_E_FORBIDDEN, "pkg", "%s is not a runtime package", id); }
    if ((rc = runtime_deps(pm, l, &m, depth, err)) != BBF_OK) { pkg_manifest_free(&m); return rc; }
    e = &l->ent[l->nent - 1 - 0];
    for (i = 0; i < l->nent; i++) if (!strcmp(l->ent[i].id, id)) e = &l->ent[i];
    bbf_path_join(payload, sizeof payload, e->dir, "payload");
    rt = (pkg_runtime *)bbf_alloc(sizeof *rt);
    if (!rt) { pkg_manifest_free(&m); return bbf_err(err, BBF_E_INTERNAL, "pkg", "out of memory"); }
    /* hold + hash every library first (deny write), then re-check the runtime manifest + closure over those bytes */
    for (i = 0; i < m.nfiles; i++) {
        const char *fp = m.files[i].path;
        size_t k = strlen(fp);
        int bin = (k > 4 && (!strcmp(fp + k - 4, ".dll") || !strcmp(fp + k - 4, ".DLL"))) || (k > 3 && !strcmp(fp + k - 3, ".so")) || strstr(fp, ".so.") ||
                  !strcmp(fp, PKG_RUNTIME_MANIFEST);
        bbf_file *f = NULL;
        char hh[65];
        uint64_t nn = 0;
        if (!bin) continue;
        if (l->nlibs >= LEASE_MAX_HELD) { rc = bbf_err(err, BBF_E_BUSY, "pkg", "lease holds too many files"); break; }
        if (bbf_path_join(p, sizeof p, payload, fp) != BBF_OK || (rc = pkg_path_local(p, "runtime library", err)) != BBF_OK) { rc = rc ? rc : BBF_E_ARG; break; }
        if ((rc = held_hash(p, m.files[i].bytes, &f, hh, &nn, err)) != BBF_OK) { rc = bbf_err(err, BBF_E_VERIFY, "pkg", "%s: %s missing or unreadable", id, fp); pkg_set_state(pm, id, ver, "broken"); break; }
        if (nn != m.files[i].bytes || strcmp(hh, m.files[i].sha256)) {
            bbf_file_close(f);
            pkg_set_state(pm, id, ver, "broken");
            rc = bbf_err(err, BBF_E_VERIFY, "pkg", "%s@%s: %s does not match the signed inventory (version marked broken)", id, ver, fp);
            break;
        }
        if (!hold(l, f)) { rc = bbf_err(err, BBF_E_BUSY, "pkg", "lease holds too many files"); break; }
        if (strcmp(fp, PKG_RUNTIME_MANIFEST)) {
            llib *L = &l->libs[l->nlibs++];
            const char *b = fp, *q;
            for (q = fp; *q; q++) if (*q == '/') b = q + 1;
            bbf_strlcpy(L->path, fp, sizeof L->path);
            bbf_strlcpy(L->base, b, sizeof L->base);
            bbf_strlcpy(L->sha, hh, sizeof L->sha);
            L->bytes = nn;
            L->held = l->nheld - 1;
        }
    }
    if (rc == BBF_OK) rc = pkg_runtime_load(pm, &m, payload, rt, err);
    if (rc == BBF_OK) {
        /* order the lease's library table of this package by the runtime manifest's load order */
        int first = -1, cnt = 0, k, q;
        llib tmp[64];
        for (k = 0; k < l->nlibs; k++) {
            int mine = 0;
            for (q = 0; q < rt->nlibs; q++) if (!strcmp(rt->libs[q].path, l->libs[k].path)) mine = 1;
            if (mine && first < 0) first = k;
            if (mine) cnt++;
        }
        if (first < 0 || cnt != rt->nlibs) rc = bbf_err(err, BBF_E_VERIFY, "pkg", "%s: runtime libraries and held files disagree", id);
        else {
            for (q = 0; q < rt->nlibs; q++)
                for (k = first; k < first + cnt; k++) if (!strcmp(l->libs[k].path, rt->libs[q].path)) tmp[q] = l->libs[k];
            for (q = 0; q < rt->nlibs; q++) l->libs[first + q] = tmp[q];
            e->first_lib = first;
            e->nlibs = cnt;
            bbf_strlcpy(e->unload_policy, rt->unload_policy, sizeof e->unload_policy);
            bbf_strlcpy(e->iface_lib, rt->iface_lib, sizeof e->iface_lib);
            bbf_strlcpy(e->iface_symbol, rt->iface_symbol, sizeof e->iface_symbol);
            bbf_strlcpy(e->iface_abi, rt->iface_abi, sizeof e->iface_abi);
        }
    }
    bbf_free(rt);
    pkg_manifest_free(&m);
    return rc;
}

static char *runtime_json(const bbf_pkg_lease *l) {
    cJSON *j = cJSON_CreateObject(), *arr = cJSON_AddArrayToObject(j, "runtimes");
    char *s, *o = NULL;
    int i, k;
    /* dependencies first: entries were registered parent-first, libraries were added child-first; emit by first_lib */
    int order[LEASE_MAX_PKGS], n = 0;
    for (i = 0; i < l->nent; i++) order[n++] = i;
    for (i = 0; i < n; i++) for (k = i + 1; k < n; k++) if (l->ent[order[k]].first_lib < l->ent[order[i]].first_lib) { int t = order[i]; order[i] = order[k]; order[k] = t; }
    for (i = 0; i < n; i++) {
        const lent *e = &l->ent[order[i]];
        cJSON *r = cJSON_CreateObject(), *libs;
        cJSON_AddStringToObject(r, "runtime_id", e->id);
        cJSON_AddStringToObject(r, "version", e->ver);
        cJSON_AddStringToObject(r, "manifest_sha256", e->msha);
        cJSON_AddStringToObject(r, "unload_policy", e->unload_policy);
        if (e->iface_lib[0]) {
            cJSON *f = cJSON_AddObjectToObject(r, "interface");
            cJSON_AddStringToObject(f, "library", e->iface_lib);
            cJSON_AddStringToObject(f, "symbol", e->iface_symbol);
            cJSON_AddStringToObject(f, "abi", e->iface_abi);
        } else cJSON_AddNullToObject(r, "interface");
        libs = cJSON_AddArrayToObject(r, "libraries");
        for (k = e->first_lib; k < e->first_lib + e->nlibs; k++) {
            const llib *L = &l->libs[k];
            cJSON *x = cJSON_CreateObject();
            char lp[PKG_PATH_MAX];
            uint64_t vol = 0, fid = 0;
            char num[32];
            cJSON_AddStringToObject(x, "path", L->path);
            cJSON_AddStringToObject(x, "base", L->base);
            cJSON_AddStringToObject(x, "sha256", L->sha);
            cJSON_AddNumberToObject(x, "bytes", (double)L->bytes);
            lp[0] = 0;
            bbf_file_load_path(l->held[L->held], lp, sizeof lp);
            cJSON_AddStringToObject(x, "load_path", lp);
            bbf_file_identity(l->held[L->held], &vol, &fid);
            snprintf(num, sizeof num, "%llu", (unsigned long long)vol);
            cJSON_AddStringToObject(x, "volume", num);
            snprintf(num, sizeof num, "%llu", (unsigned long long)fid);
            cJSON_AddStringToObject(x, "file_id", num);
            cJSON_AddItemToArray(libs, x);
        }
        cJSON_AddItemToArray(arr, r);
    }
    s = cJSON_PrintUnformatted(j);
    cJSON_Delete(j);
    if (s) { size_t n2 = strlen(s); o = (char *)bbf_alloc(n2 + 1); if (o) memcpy(o, s, n2 + 1); cJSON_free(s); }
    return o;
}

int bbf_pkg_lease_runtime(bbf_pkgmgr *pm, const char *consumer_id, const char *runtime_id, uint32_t flags,
                          bbf_pkg_lease **out, char **manifest_json, bbf_error *err) {
    pkg_manifest cm;
    pkg_engine *eng = NULL;
    bbf_pkg_lease *l = NULL;
    int rc, i;
    if (out) *out = NULL;
    if (manifest_json) *manifest_json = NULL;
    if (!pkg_handle_live(pm) || !consumer_id || !out || (flags != BBF_PKG_LEASE_LOADTIME && flags != BBF_PKG_LEASE_ONDEMAND) ||
        (flags == BBF_PKG_LEASE_ONDEMAND && !runtime_id))
        return bbf_err(err, BBF_E_ARG, "pkg", "invalid runtime lease request");
    if ((rc = pkg_owner_enter_bounded(pm, PKG_SERVICE_WAIT_MS, err)) != BBF_OK) return rc;
    eng = (pkg_engine *)bbf_alloc(sizeof *eng);
    l = (bbf_pkg_lease *)bbf_alloc(sizeof *l);
    if (!eng || !l) { bbf_free(eng); bbf_free(l); pkg_owner_leave(pm); return bbf_err(err, BBF_E_INTERNAL, "pkg", "out of memory"); }
    memset(l, 0, sizeof *l);
    l->type = 1;
    bbf_strlcpy(l->consumer, consumer_id, sizeof l->consumer);
    if ((rc = consumer_binding(pm, consumer_id, &cm, eng, err)) != BBF_OK) goto fail;
    if (flags == BBF_PKG_LEASE_LOADTIME) {
        /* every exact-bound dependency of kind runtime, re-resolved (pkg_engine_resolve: bound == active) */
        if ((rc = pkg_engine_resolve(pm, &cm, eng, err)) == BBF_OK)
            for (i = 0; i < cm.ndeps && rc == BBF_OK; i++) {
                const char *a = pkg_reg_active(pm, cm.deps[i].id);
                pkg_manifest dm;
                char dd[PKG_PATH_MAX];
                int is_rt = 0;
                if (runtime_id && strcmp(runtime_id, cm.deps[i].id)) continue;
                if (a && pkg_load_installed(pm, cm.deps[i].id, a, &dm, dd, sizeof dd, NULL) == BBF_OK) { is_rt = pkg_is_runtime_kind(dm.kind); pkg_manifest_free(&dm); }
                if (!is_rt) continue;
                if (cm.deps[i].constraint[0] != '=') { rc = bbf_err(err, BBF_E_DEPENDENCY, "pkg", "%s: load-time runtime %s must be bound exactly (\"=version\")", consumer_id, cm.deps[i].id); break; }
                rc = lease_one_runtime(pm, l, cm.deps[i].id, a, 1, err);
            }
    } else {
        const pkg_engine_opt *o = NULL;
        const char *a;
        for (i = 0; i < eng->nopt; i++) if (!strcmp(eng->opt[i].package_id, runtime_id) && !strcmp(eng->opt[i].purpose, "runtime")) o = &eng->opt[i];
        if (!o) rc = bbf_err(err, BBF_E_FORBIDDEN, "pkg", "%s does not declare %s as an optional runtime in its signed engine manifest", consumer_id, runtime_id);
        else if (!(a = pkg_reg_active(pm, runtime_id))) rc = bbf_err(err, BBF_E_UNAVAILABLE, "pkg", "optional runtime %s is not installed", runtime_id);
        else if (o->version[0] && !bbf_version_identical(o->version, a))
            rc = bbf_err(err, BBF_E_DEPENDENCY, "pkg", "%s is bound to %s@%s; installed is %s", consumer_id, runtime_id, o->version, a);
        else rc = lease_one_runtime(pm, l, runtime_id, a, 1, err);
    }
    pkg_manifest_free(&cm);
    if (rc != BBF_OK) goto fail;
    bbf_free(eng);
    if (manifest_json && !(*manifest_json = runtime_json(l))) { lease_destroy(l); pkg_owner_leave(pm); return bbf_err(err, BBF_E_INTERNAL, "pkg", "out of memory"); }
    lease_register(pm, l);
    pkg_owner_leave(pm);
    *out = l;
    bbf_err_clear(err);
    return BBF_OK;
fail:
    bbf_free(eng);
    lease_destroy(l);
    pkg_owner_leave(pm);
    return rc;
}

/* ------------------------------------------------------------------ asset leases */
int bbf_pkg_lease_asset(bbf_pkgmgr *pm, const char *consumer_id, const char *package_id, const char *version,
                        const char *manifest_sha256, bbf_pkg_lease **out, char **info_json, bbf_error *err) {
    pkg_manifest cm, m;
    pkg_engine *eng = NULL;
    bbf_pkg_lease *l = NULL;
    const char *ver;
    int rc, i, allowed = 0;
    if (out) *out = NULL;
    if (info_json) *info_json = NULL;
    if (!pkg_handle_live(pm) || !consumer_id || !package_id || !out || !pkg_id_valid(package_id) ||
        (manifest_sha256 && !pkg_sha256_hex_valid(manifest_sha256)))
        return bbf_err(err, BBF_E_ARG, "pkg", "invalid asset lease request");
    if ((rc = pkg_owner_enter_bounded(pm, PKG_SERVICE_WAIT_MS, err)) != BBF_OK) return rc;
    eng = (pkg_engine *)bbf_alloc(sizeof *eng);
    l = (bbf_pkg_lease *)bbf_alloc(sizeof *l);
    if (!eng || !l) { bbf_free(eng); bbf_free(l); pkg_owner_leave(pm); return bbf_err(err, BBF_E_INTERNAL, "pkg", "out of memory"); }
    memset(l, 0, sizeof *l);
    l->type = 2;
    bbf_strlcpy(l->consumer, consumer_id, sizeof l->consumer);
    if ((rc = consumer_binding(pm, consumer_id, &cm, eng, err)) != BBF_OK) goto fail;
    pkg_manifest_free(&cm);
    ver = version ? version : pkg_reg_active(pm, package_id);
    if (!ver) { rc = bbf_err(err, BBF_E_NOT_FOUND, "pkg", "%s is not installed", package_id); goto fail; }
    if (version && !pkg_reg_ver(pm, package_id, version)) { rc = bbf_err(err, BBF_E_NOT_FOUND, "pkg", "%s@%s is not installed (never substituted)", package_id, version); goto fail; }
    if ((rc = load_version(pm, l, package_id, ver, 1, &l->ent[0], &m, err)) != BBF_OK) goto fail;
    l->nent = 1;
    pkg_manifest_free(&m);
    if (l->ent[0].cls != BBF_PKG_DATA && l->ent[0].cls != BBF_PKG_MODEL && l->ent[0].cls != BBF_PKG_ASSET) {
        rc = bbf_err(err, BBF_E_FORBIDDEN, "pkg", "%s is not a data, model or asset package: it cannot be leased as an asset", package_id);
        goto fail;
    }
    for (i = 0; i < eng->nconsumes; i++) if (!strcmp(eng->consumes[i], l->ent[0].kind)) allowed = 1;
    for (i = 0; i < eng->nopt; i++) if (!strcmp(eng->opt[i].package_id, package_id) && strcmp(eng->opt[i].purpose, "runtime")) allowed = 1;
    if (!allowed) { rc = bbf_err(err, BBF_E_FORBIDDEN, "pkg", "%s may not consume %s (kind %s is not in its signed \"consumes\")", consumer_id, package_id, l->ent[0].kind); goto fail; }
    if (manifest_sha256 && strcmp(manifest_sha256, l->ent[0].msha)) {
        rc = bbf_err(err, BBF_E_VERIFY, "pkg", "%s@%s: package identity %s differs from the pinned %s", package_id, ver, l->ent[0].msha, manifest_sha256);
        goto fail;
    }
    bbf_free(eng);
    eng = NULL;
    if (info_json) {
        cJSON *j = cJSON_CreateObject();
        char *s;
        cJSON_AddStringToObject(j, "package_id", l->ent[0].id);
        cJSON_AddStringToObject(j, "version", l->ent[0].ver);
        cJSON_AddStringToObject(j, "manifest_sha256", l->ent[0].msha);
        cJSON_AddStringToObject(j, "kind", l->ent[0].kind);
        cJSON_AddNumberToObject(j, "class", l->ent[0].cls);
        cJSON_AddNumberToObject(j, "files", l->ent[0].nfiles);
        s = cJSON_PrintUnformatted(j);
        cJSON_Delete(j);
        if (s) { size_t n = strlen(s); *info_json = (char *)bbf_alloc(n + 1); if (*info_json) memcpy(*info_json, s, n + 1); cJSON_free(s); }
        if (!*info_json) { rc = bbf_err(err, BBF_E_INTERNAL, "pkg", "out of memory"); goto fail; }
    }
    lease_register(pm, l);
    pkg_owner_leave(pm);
    *out = l;
    bbf_err_clear(err);
    return BBF_OK;
fail:
    bbf_free(eng);
    lease_destroy(l);
    pkg_owner_leave(pm);
    return rc;
}

int bbf_pkg_lease_file(bbf_pkgmgr *pm, bbf_pkg_lease *lease, const char *rel_path, struct bbf_file **held, char sha256[65],
                       uint64_t *bytes, bbf_error *err) {
    char payload[PKG_PATH_MAX], p[PKG_PATH_MAX], hh[65];
    const lent *e;
    bbf_file *f = NULL;
    uint64_t nn = 0;
    int rc, i, idx = -1;
    if (held) *held = NULL;
    if (!pkg_handle_live(pm) || !lease || !rel_path || !held) return bbf_err(err, BBF_E_ARG, "pkg", "invalid lease file request");
    if (!lease_live(pm, lease)) return bbf_err(err, BBF_E_STATE, "pkg", "lease is not live");
    if (lease->type != 2) return bbf_err(err, BBF_E_ARG, "pkg", "not an asset lease");
    {   /* inventory-relative, no traversal, no absolute path, no backslash */
        const char *s = rel_path;
        if (*s == '/' || strchr(s, '\\') || strchr(s, ':') || strlen(s) >= 256) return bbf_err(err, BBF_E_ARG, "pkg", "unsafe path");
        while (*s) {
            size_t l = strcspn(s, "/");
            if (!l || (l == 1 && s[0] == '.') || (l == 2 && s[0] == '.' && s[1] == '.')) return bbf_err(err, BBF_E_ARG, "pkg", "unsafe path");
            s += l;
            if (*s == '/') s++;
        }
    }
    e = &lease->ent[0];
    for (i = 0; i < e->nfiles; i++) if (!strcmp(e->files[i].path, rel_path)) idx = i;
    if (idx < 0) return bbf_err(err, BBF_E_NOT_FOUND, "pkg", "%s@%s: %s is not in the signed inventory", e->id, e->ver, rel_path);
    if ((rc = pkg_owner_enter_bounded(pm, PKG_SERVICE_WAIT_MS, err)) != BBF_OK) return rc;
    bbf_path_join(payload, sizeof payload, e->dir, "payload");
    if (bbf_path_join(p, sizeof p, payload, rel_path) != BBF_OK) { pkg_owner_leave(pm); return bbf_err(err, BBF_E_ARG, "pkg", "path too long"); }
    if ((rc = pkg_path_local(p, "asset file", err)) != BBF_OK) { pkg_owner_leave(pm); return rc; }
    rc = held_hash(p, e->files[idx].bytes, &f, hh, &nn, err);
    if (rc != BBF_OK || nn != e->files[idx].bytes || strcmp(hh, e->files[idx].sha256)) {
        if (f) bbf_file_close(f);
        pkg_set_state(pm, e->id, e->ver, "broken");
        pkg_owner_leave(pm);
        return bbf_err(err, BBF_E_VERIFY, "pkg", "%s@%s: %s does not match the signed inventory (version marked broken)", e->id, e->ver, rel_path);
    }
    pkg_owner_leave(pm);
    *held = f;
    if (sha256) bbf_strlcpy(sha256, hh, 65);
    if (bytes) *bytes = nn;
    bbf_err_clear(err);
    return BBF_OK;
}

char *bbf_pkg_lease_inventory_json(bbf_pkgmgr *pm, bbf_pkg_lease *lease, bbf_error *err) {
    cJSON *j, *a;
    char *s, *o = NULL;
    int i;
    if (!pkg_handle_live(pm) || !lease || !lease_live(pm, lease) || lease->type != 2) { bbf_err(err, BBF_E_STATE, "pkg", "no live asset lease"); return NULL; }
    j = cJSON_CreateObject();
    a = cJSON_AddArrayToObject(j, "files");
    for (i = 0; i < lease->ent[0].nfiles; i++) {
        cJSON *x = cJSON_CreateObject();
        cJSON_AddStringToObject(x, "path", lease->ent[0].files[i].path);
        cJSON_AddNumberToObject(x, "bytes", (double)lease->ent[0].files[i].bytes);
        cJSON_AddStringToObject(x, "sha256", lease->ent[0].files[i].sha256);
        cJSON_AddItemToArray(a, x);
    }
    s = cJSON_PrintUnformatted(j);
    cJSON_Delete(j);
    if (s) { size_t n = strlen(s); o = (char *)bbf_alloc(n + 1); if (o) memcpy(o, s, n + 1); cJSON_free(s); }
    return o;
}

char *bbf_pkg_lease_list_json(bbf_pkgmgr *pm, const char *consumer_id, const char *kind_filter, bbf_error *err) {
    pkg_manifest cm;
    pkg_engine *eng;
    cJSON *out, *arr, *pk, *p;
    char *s, *o = NULL;
    int rc;
    if (!pkg_handle_live(pm) || !consumer_id) { bbf_err(err, BBF_E_ARG, "pkg", "invalid list request"); return NULL; }
    if (pkg_owner_enter_bounded(pm, PKG_SERVICE_WAIT_MS, err) != BBF_OK) return NULL;
    eng = (pkg_engine *)bbf_alloc(sizeof *eng);
    if (!eng) { pkg_owner_leave(pm); bbf_err(err, BBF_E_INTERNAL, "pkg", "out of memory"); return NULL; }
    if ((rc = consumer_binding(pm, consumer_id, &cm, eng, err)) != BBF_OK) { bbf_free(eng); pkg_owner_leave(pm); return NULL; }
    pkg_manifest_free(&cm);
    out = cJSON_CreateObject();
    arr = cJSON_AddArrayToObject(out, "packages");
    pk = cJSON_GetObjectItemCaseSensitive(pm->reg, "packages");
    cJSON_ArrayForEach(p, pk) {
        const char *act = pkg_reg_active(pm, p->string);
        pkg_manifest m;
        char dir[PKG_PATH_MAX];
        int k, ok = 0;
        cJSON *st = act ? cJSON_GetObjectItemCaseSensitive(pkg_reg_ver(pm, p->string, act), "state") : NULL;
        if (!act || !cJSON_IsString(st) || strcmp(st->valuestring, "installed") || pkg_is_indet(pm, p->string, act) || pkg_reg_fenced(pm, p->string, act) != 0) continue;
        if (pkg_load_installed(pm, p->string, act, &m, dir, sizeof dir, NULL) != BBF_OK) continue;   /* untrusted: never listed */
        for (k = 0; k < eng->nconsumes; k++) if (!strcmp(eng->consumes[k], m.kind)) ok = 1;
        if (kind_filter && strcmp(kind_filter, m.kind)) ok = 0;
        if (ok && (m.cls == BBF_PKG_DATA || m.cls == BBF_PKG_MODEL || m.cls == BBF_PKG_ASSET)) {
            cJSON *x = cJSON_CreateObject();
            char mp[PKG_PATH_MAX], h[65];
            uint64_t nb = 0;
            cJSON_AddStringToObject(x, "package_id", m.id);
            cJSON_AddStringToObject(x, "version", m.version);
            bbf_path_join(mp, sizeof mp, dir, "manifest.json");
            if (bbf_sha256_file(mp, h, &nb) == BBF_OK) cJSON_AddStringToObject(x, "manifest_sha256", h);
            cJSON_AddStringToObject(x, "kind", m.kind);
            cJSON_AddNumberToObject(x, "bytes", (double)m.unpacked_bytes);
            cJSON_AddItemToArray(arr, x);
        }
        pkg_manifest_free(&m);
    }
    bbf_free(eng);
    pkg_owner_leave(pm);
    s = cJSON_PrintUnformatted(out);
    cJSON_Delete(out);
    if (s) { size_t n = strlen(s); o = (char *)bbf_alloc(n + 1); if (o) memcpy(o, s, n + 1); cJSON_free(s); }
    return o;
}
