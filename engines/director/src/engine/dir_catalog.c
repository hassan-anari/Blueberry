#include "dir_catalog.h"
#include "../core/bb3d_assets.h"
#include "../core/bb3d_json.h"
#include "../core/bb3d_sys.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#include <windows.h>
#else
#include <dirent.h>
#endif

typedef struct {
    char id[129], version[65], sha256[65], kind[24], dir[520];
    char deps[8][160]; int n_deps;
} cat_pack;
typedef struct { char asset[65]; int pack; } cat_asset;

struct dir_catalog {
    cat_pack *packs; int n_packs, cap_packs;
    cat_asset *assets; int n_assets, cap_assets;
    int *table; int table_size;               /* open-addressing index over assets by id (FNV-1a) */
};

static uint64_t fnv(const char *s) { uint64_t h = 1469598103934665603ULL; for (; *s; s++) { h ^= (unsigned char)*s; h *= 1099511628211ULL; } return h; }

dir_catalog *dir_catalog_create(void) { return (dir_catalog *)calloc(1, sizeof(dir_catalog)); }
void dir_catalog_free(dir_catalog *c) { if (!c) return; free(c->packs); free(c->assets); free(c->table); free(c); }
int dir_catalog_pack_count(const dir_catalog *c) { return c ? c->n_packs : 0; }
int dir_catalog_asset_count(const dir_catalog *c) { return c ? c->n_assets : 0; }

int dir_pack_identity(const char *pack_dir, char hex[65]) {
    char p[600];
    bb3d_join(p, sizeof p, pack_dir, "pack.json");
    return bb3d_sha256_file(p, hex) ? -1 : 0;
}

static int rebuild_index(dir_catalog *c) {
    int sz = 64, i;
    while (sz < c->n_assets * 2 + 1) sz *= 2;
    free(c->table);
    c->table = (int *)malloc(sizeof(int) * (size_t)sz);
    if (!c->table) { c->table_size = 0; return -1; }
    c->table_size = sz;
    for (i = 0; i < sz; i++) c->table[i] = -1;
    for (i = 0; i < c->n_assets; i++) {
        size_t h = (size_t)(fnv(c->assets[i].asset) & (uint64_t)(sz - 1));
        while (c->table[h] >= 0) h = (h + 1) & (size_t)(sz - 1);
        c->table[h] = i;
    }
    return 0;
}

static void add_asset(dir_catalog *c, const char *asset, int pack) {
    if (!asset || !asset[0] || strlen(asset) > 64) return;
    if (c->n_assets == c->cap_assets) {
        int nc = c->cap_assets ? c->cap_assets * 2 : 64; cat_asset *na = (cat_asset *)realloc(c->assets, sizeof(cat_asset) * (size_t)nc);
        if (!na) return;
        c->assets = na; c->cap_assets = nc;
    }
    snprintf(c->assets[c->n_assets].asset, sizeof c->assets[0].asset, "%s", asset);
    c->assets[c->n_assets].pack = pack;
    c->n_assets++;
}

static const char *jstr(const bj_doc *d, const bj_node *o, const char *k) { const bj_node *n = bj_get(d, o, k); return n && n->type == BJ_STR ? n->str : NULL; }

static int index_pack(dir_catalog *c, const char *dir) {
    char p[600], *txt; size_t len; bj_doc d, ad; bj_limits lim; const bj_node *r, *deps, *e; cat_pack *pk; int k, idx;
    bb3d_join(p, sizeof p, dir, "pack.json");
    if (!(txt = bb3d_read_file(p, &len, 1u << 20))) return -1;
    memset(&d, 0, sizeof d); bj_default_limits(&lim);
    if (bj_parse(&d, txt, len, &lim)) { free(txt); bj_free(&d); return -1; }
    free(txt);
    r = bj_root(&d);
    if (!jstr(&d, r, "schema") || strcmp(jstr(&d, r, "schema"), "blueberry.director.asset-pack/1") || !jstr(&d, r, "id") || !jstr(&d, r, "version")
        || !dir_is_package_id(jstr(&d, r, "id"))) { bj_free(&d); return -1; }
    if (c->n_packs == c->cap_packs) {
        int nc = c->cap_packs ? c->cap_packs * 2 : 8; cat_pack *np = (cat_pack *)realloc(c->packs, sizeof(cat_pack) * (size_t)nc);
        if (!np) { bj_free(&d); return -1; }
        c->packs = np; c->cap_packs = nc;
    }
    idx = c->n_packs; pk = &c->packs[idx]; memset(pk, 0, sizeof *pk);
    snprintf(pk->id, sizeof pk->id, "%s", jstr(&d, r, "id"));
    snprintf(pk->version, sizeof pk->version, "%s", jstr(&d, r, "version"));
    snprintf(pk->kind, sizeof pk->kind, "%s", jstr(&d, r, "kind") ? jstr(&d, r, "kind") : "");
    snprintf(pk->dir, sizeof pk->dir, "%s", dir);
    if (dir_pack_identity(dir, pk->sha256)) { bj_free(&d); return -1; }
    deps = bj_get(&d, r, "dependencies");
    for (k = 0; deps && deps->type == BJ_ARR && (e = bj_child(&d, deps, k)) != NULL && pk->n_deps < 8; k++)
        if (e->type == BJ_STR) snprintf(pk->deps[pk->n_deps++], sizeof pk->deps[0], "%s", e->str);
    c->n_packs++;
    /* asset ids: kind "assets" packs list models in their provenance inventory (ASSETS.json) */
    if (!strcmp(pk->kind, "assets") && jstr(&d, r, "provenance") && bb3d_safe_relpath(jstr(&d, r, "provenance"))) {
        bb3d_join(p, sizeof p, dir, jstr(&d, r, "provenance"));
        if ((txt = bb3d_read_file(p, &len, 4u << 20)) != NULL) {
            memset(&ad, 0, sizeof ad); lim.max_bytes = 4u << 20;
            if (!bj_parse(&ad, txt, len, &lim)) {
                const bj_node *list = bj_get(&ad, bj_root(&ad), "assets"), *a;
                for (k = 0; list && (a = bj_child(&ad, list, k)) != NULL; k++) {
                    const char *id = jstr(&ad, a, "id"), *ver = jstr(&ad, a, "version");
                    if (id && ver && !strcmp(ver, pk->version) && dir_is_ident(id, 63)) add_asset(c, id, idx);
                }
            }
            bj_free(&ad); free(txt);
        }
    }
    bj_free(&d);
    return 0;
}

static int list_dir(const char *dir, char (*out)[260], int max) {
    int n = 0;
#if defined(_WIN32)
    /* PH05-M02 F1: wide API; the root is UTF-8, entry names are converted back to UTF-8 (callers then accept only
     * package-id / SemVer shaped names, so a non-ASCII entry is simply never indexed) */
    char pat[600]; WIN32_FIND_DATAW fd; HANDLE h; wchar_t *wpat;
    snprintf(pat, sizeof pat, "%s\\*", dir);
    if (!(wpat = bb3d_utf8_to_wide(pat))) return 0;
    h = FindFirstFileW(wpat, &fd);
    free(wpat);
    if (h == INVALID_HANDLE_VALUE) return 0;
    do {
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && !(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && fd.cFileName[0] != L'.' && n < max) {
            char *u = bb3d_wide_to_utf8(fd.cFileName);
            if (u && strlen(u) < 260) snprintf(out[n++], 260, "%s", u);
            free(u);
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
#else
    DIR *d = opendir(dir); struct dirent *e;
    if (!d) return 0;
    while ((e = readdir(d)) != NULL) if (e->d_name[0] != '.' && n < max) snprintf(out[n++], 260, "%s", e->d_name);
    closedir(d);
#endif
    return n;
}
static int cmp_name(const void *a, const void *b) { return strcmp((const char *)a, (const char *)b); }

int dir_catalog_add_root(dir_catalog *c, const char *root) {
    static char ids[256][260], vers[64][260];
    int ni, nv, i, j, added = 0;
    char p1[600], p2[600], pj[700];
    if (!c || !root) return 0;
    ni = list_dir(root, ids, 256);
    qsort(ids, (size_t)ni, sizeof ids[0], cmp_name);            /* deterministic index order */
    for (i = 0; i < ni; i++) {
        if (!dir_is_package_id(ids[i])) continue;
        bb3d_join(p1, sizeof p1, root, ids[i]);
        nv = list_dir(p1, vers, 64);
        qsort(vers, (size_t)nv, sizeof vers[0], cmp_name);
        for (j = 0; j < nv; j++) {
            if (!bb3d_safe_relpath(vers[j])) continue;
            bb3d_join(p2, sizeof p2, p1, vers[j]);
            bb3d_join(pj, sizeof pj, p2, "pack.json");
            if (bb3d_file_size(pj) < 0) continue;
            if (index_pack(c, p2) == 0) {
                cat_pack *pk = &c->packs[c->n_packs - 1];
                /* directory names must agree with the manifest identity (no aliasing of pinned revisions) */
                if (strcmp(pk->id, ids[i]) || strcmp(pk->version, vers[j])) {
                    int k = c->n_packs - 1;
                    while (c->n_assets && c->assets[c->n_assets - 1].pack == k) c->n_assets--;
                    c->n_packs--;
                    continue;
                }
                added++;
            }
        }
    }
    rebuild_index(c);
    return added;
}

/* PH05-M02 F3: the real package-manager store. bbf_pkg installs <packages_root>/store/<id>/<version>/{manifest.json,
 * manifest.sig, payload/}, and the Core host passes package_dir = <store>/bb.director/<version>/payload. A version is
 * indexed only when (a) the directory names are a package id and a SemVer-shaped version, (b) the signed manifest the
 * package manager committed (manifest.json + manifest.sig) is present and names exactly that id and version, and (c)
 * payload/pack.json agrees with both. This index makes nothing usable by itself: a pack is used only for a scene pin with
 * the exact id, version and SHA-256(pack.json), and every file it loads is re-verified against pack.json (size + SHA-256).
 * Whether a store version is the package manager's ACTIVE / verified version cannot be asked through the accepted host
 * table; that is IR-05 (INTERFACE_REQUIREMENTS.md) and a product-activation gate (REMEDIATION_M02.md). */
static int semver_shaped(const char *v) {
    int dots = 0, digits = 0; const char *p;
    if (!v || !v[0] || strlen(v) > 64) return 0;
    for (p = v; *p && *p != '-' && *p != '+'; p++) {
        if (*p == '.') { if (!digits) return 0; dots++; digits = 0; }
        else if (*p >= '0' && *p <= '9') digits++;
        else return 0;
    }
    return dots == 2 && digits > 0 && bb3d_safe_relpath(v);
}
static int store_manifest_matches(const char *vdir, const char *id, const char *ver) {
    char p[700], *txt; size_t len; bj_doc d; bj_limits lim; const bj_node *r; const char *a, *b; int ok = 0;
    bb3d_join(p, sizeof p, vdir, "manifest.sig");
    if (bb3d_file_size(p) <= 0) return 0;
    bb3d_join(p, sizeof p, vdir, "manifest.json");
    if (!(txt = bb3d_read_file(p, &len, 4u << 20))) return 0;
    memset(&d, 0, sizeof d); bj_default_limits(&lim); lim.max_bytes = 4u << 20; lim.max_string = 1 << 16;
    if (!bj_parse(&d, txt, len, &lim)) {
        r = bj_root(&d); a = jstr(&d, r, "id"); b = jstr(&d, r, "version");
        ok = a && b && !strcmp(a, id) && !strcmp(b, ver);
    }
    bj_free(&d); free(txt);
    return ok;
}
int dir_catalog_add_store(dir_catalog *c, const char *store) {
    static char ids[256][260], vers[64][260];
    int ni, nv, i, j, added = 0;
    char p1[600], p2[600], pl[700], pj[760];
    if (!c || !store || !store[0]) return 0;
    ni = list_dir(store, ids, 256);
    qsort(ids, (size_t)ni, sizeof ids[0], cmp_name);
    for (i = 0; i < ni; i++) {
        if (!dir_is_package_id(ids[i])) continue;
        bb3d_join(p1, sizeof p1, store, ids[i]);
        nv = list_dir(p1, vers, 64);
        qsort(vers, (size_t)nv, sizeof vers[0], cmp_name);
        for (j = 0; j < nv; j++) {
            if (!semver_shaped(vers[j])) continue;
            bb3d_join(p2, sizeof p2, p1, vers[j]);
            bb3d_join(pl, sizeof pl, p2, "payload");
            bb3d_join(pj, sizeof pj, pl, "pack.json");
            if (bb3d_file_size(pj) < 0 || !store_manifest_matches(p2, ids[i], vers[j])) continue;
            if (index_pack(c, pl) == 0) {
                cat_pack *pk = &c->packs[c->n_packs - 1];
                if (strcmp(pk->id, ids[i]) || strcmp(pk->version, vers[j])) {
                    int k = c->n_packs - 1;
                    while (c->n_assets && c->assets[c->n_assets - 1].pack == k) c->n_assets--;
                    c->n_packs--;
                    continue;
                }
                added++;
            }
        }
    }
    rebuild_index(c);
    return added;
}

static int find_pack(const dir_catalog *c, const char *id, const char *ver) {
    int i; for (i = 0; i < c->n_packs; i++) if (!strcmp(c->packs[i].id, id) && !strcmp(c->packs[i].version, ver)) return i;
    return -1;
}
static int find_pack_any(const dir_catalog *c, const char *id) { int i; for (i = 0; i < c->n_packs; i++) if (!strcmp(c->packs[i].id, id)) return i; return -1; }

const char *dir_pin_state_name(dir_pin_state st) {
    static const char *const n[] = { "ok", "not_installed", "version_missing", "hash_mismatch", "dependency_unavailable", "invalid" };
    return (int)st >= 0 && (int)st < 6 ? n[st] : "?";
}
const char *dir_asset_kind_name(dir_asset_kind k) { return k == DIR_ASSET_PACK ? "pack" : k == DIR_ASSET_BUILTIN ? "builtin" : "placeholder"; }

static int add_dir_once(dir_resolution *r, const char *dir) {
    int i;
    for (i = 0; i < r->n_pack_dirs; i++) if (!strcmp(r->pack_dirs[i], dir)) return 0;
    if (r->n_pack_dirs >= DIR_MAX_PACKAGES * 2) return -1;
    snprintf(r->pack_dirs[r->n_pack_dirs++], sizeof r->pack_dirs[0], "%s", dir);
    return 0;
}
/* exact-version dependency closure, dependencies first; depth-bounded against cycles */
static int add_with_deps(const dir_catalog *c, int pk, dir_resolution *r, int depth) {
    int k;
    if (depth > 8) return -1;
    for (k = 0; k < c->packs[pk].n_deps; k++) {
        char id[129], ver[65]; const char *at = strchr(c->packs[pk].deps[k], '@'); int dp;
        if (!at || at == c->packs[pk].deps[k] || (size_t)(at - c->packs[pk].deps[k]) >= sizeof id) return -1;
        memcpy(id, c->packs[pk].deps[k], (size_t)(at - c->packs[pk].deps[k])); id[at - c->packs[pk].deps[k]] = 0;
        snprintf(ver, sizeof ver, "%s", at + 1);
        if ((dp = find_pack(c, id, ver)) < 0) return -1;
        if (add_with_deps(c, dp, r, depth + 1)) return -1;
    }
    return add_dir_once(r, c->packs[pk].dir);
}

int dir_catalog_resolve(const dir_catalog *c, const dir_scene *s, dir_resolution *r) {
    int i, usable[DIR_MAX_PACKAGES];
    memset(r, 0, sizeof *r);
    r->n_pins = s->n_packages; r->complete = 1;
    for (i = 0; i < s->n_packages; i++) {
        const dir_pkgref *p = &s->packages[i]; int pk;
        usable[i] = -1;
        if (!c || (pk = find_pack(c, p->package_id, p->version)) < 0) {
            r->pin_state[i] = (c && find_pack_any(c, p->package_id) >= 0) ? DIR_PIN_VERSION_MISSING : DIR_PIN_NOT_INSTALLED;
        } else if (strcmp(c->packs[pk].sha256, p->sha256)) {
            r->pin_state[i] = DIR_PIN_HASH_MISMATCH;
        } else {
            dir_resolution tmp; int save = r->n_pack_dirs;
            (void)tmp;
            if (add_with_deps(c, pk, r, 0)) { r->n_pack_dirs = save; r->pin_state[i] = DIR_PIN_DEPENDENCY; }
            else { r->pin_state[i] = DIR_PIN_OK; usable[i] = pk; }
        }
        if (r->pin_state[i] != DIR_PIN_OK) r->complete = 0;
    }
    r->n_objects = s->n_objects;
    if (s->n_objects) {
        r->kind = (dir_asset_kind *)calloc((size_t)s->n_objects, sizeof(dir_asset_kind));
        r->ref = (char (*)[80])calloc((size_t)s->n_objects, sizeof *r->ref);
        if (!r->kind || !r->ref) { dir_resolution_free(r); return -1; }
    }
    for (i = 0; i < s->n_objects; i++) {
        const char *a = s->objects[i].asset; int found = -1;
        if (c && c->table_size && a[0]) {
            size_t h = (size_t)(fnv(a) & (uint64_t)(c->table_size - 1));
            while (c->table[h] >= 0) {
                const cat_asset *ca = &c->assets[c->table[h]];
                if (!strcmp(ca->asset, a)) {
                    int q;
                    for (q = 0; q < s->n_packages; q++) if (usable[q] == ca->pack) { found = ca->pack; break; }
                    if (found >= 0) break;
                }
                h = (h + 1) & (size_t)(c->table_size - 1);
            }
        }
        if (found >= 0) {
            r->kind[i] = DIR_ASSET_PACK; snprintf(r->ref[i], sizeof r->ref[0], "pack:%s@%s", a, c->packs[found].version); r->n_pack++;
        } else if (a[0] && bb3d_asset_find(a)) {
            r->kind[i] = DIR_ASSET_BUILTIN; snprintf(r->ref[i], sizeof r->ref[0], "%s", a); r->n_builtin++;
        } else {
            r->kind[i] = DIR_ASSET_PLACEHOLDER; snprintf(r->ref[i], sizeof r->ref[0], "%s", "box_generic"); r->n_placeholder++;
        }
    }
    return 0;
}
void dir_resolution_free(dir_resolution *r) { free(r->kind); free(r->ref); r->kind = NULL; r->ref = NULL; }
