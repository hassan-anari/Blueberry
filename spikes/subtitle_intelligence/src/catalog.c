/* Local template catalog prototype + package manifests (Template Factory output).
 *  catalog source  : <src>/catalog.json + <src>/packages/<id>/<version>/... (a local folder or a mirror of a static HTTP endpoint)
 *  user library    : <lib>/<id>/<version>/... (immutable once installed) + <lib>/library.json (active versions, favourites)
 * Integrity: every package has manifest.json (sha256 + size of every file); the catalog pins the manifest's sha256.
 * Only data files are accepted in a package (no executables / scripts). */
#include "bbsi.h"
#include "bb_platform.h"
#include "bb_sha256.h"
#include "cJSON.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAXE 256
#define PKG_MAX_BYTES (24u * 1024u * 1024u)
#define PKG_MAX_FILES 32
struct bbsi_cat { char src[1024], lib[1024]; bbsi_cat_entry e[MAXE]; int n; char pkgdir[MAXE][256]; };

static int ext_ok(const char *name) {
    static const char *const ok[] = {".json", ".ttf", ".otf", ".png", ".jpg", ".jpeg", ".webp", ".mp4", ".txt", ".md", 0};
    const char *d = strrchr(name, '.'); if (!d) return 0;
    for (int i = 0; ok[i]; i++) { const char *a = d, *b = ok[i]; int eq = 1; while (*a || *b) { char x = *a >= 'A' && *a <= 'Z' ? *a + 32 : *a; if (x != *b) { eq = 0; break; } a++; b++; } if (eq) return 1; }
    return 0;
}
static int name_ok(const char *n) { return n[0] && n[0] != '.' && !strchr(n, '/') && !strchr(n, '\\') && !strchr(n, ':') && !strstr(n, "..") && strlen(n) < 120; }
static int vercmp(const char *a, const char *b) {
    int x[3] = {0}, y[3] = {0}; sscanf(a, "%d.%d.%d", &x[0], &x[1], &x[2]); sscanf(b, "%d.%d.%d", &y[0], &y[1], &y[2]);
    for (int i = 0; i < 3; i++) if (x[i] != y[i]) return x[i] < y[i] ? -1 : 1; return 0;
}
static void file_sha(const char *p, char hex[65]) { if (bb_sha256_file(p, hex, NULL, NULL, NULL)) hex[0] = 0; }

/* ---------------------------------------------------------------- manifests */
typedef struct { char names[PKG_MAX_FILES][128]; int n; int bad; char badname[128]; } lst;
static void collect(const char *name, int is_dir, void *u) {
    lst *l = (lst *)u;
    if (!strcmp(name, "manifest.json")) return;
    if (is_dir || !name_ok(name) || !ext_ok(name)) { l->bad = 1; snprintf(l->badname, sizeof l->badname, "%s", name); return; }
    if (l->n < PKG_MAX_FILES) snprintf(l->names[l->n++], 128, "%s", name); else l->bad = 2;
}
static int cmpstr(const void *a, const void *b) { return strcmp((const char *)a, (const char *)b); }
int bbsi_pkg_write_manifest(const char *dir, bbsi_err *e) {
    lst l; memset(&l, 0, sizeof l);
    bb_dir_list(dir, collect, &l);
    if (l.bad) { bbsi_seterr(e, BBSI_EINTEGRITY, "package file not allowed: '%s' (data files only, flat folder, <=32 files)", l.badname); return BBSI_EINTEGRITY; }
    qsort(l.names, (size_t)l.n, 128, cmpstr);
    char p[1300]; bb_path_join(p, sizeof p, dir, "template.json");
    bbsi_err te; bbsi_tpl *t = bbsi_tpl_load(p, &te);
    if (!t) { if (e) *e = te; return te.code; }
    cJSON *o = cJSON_CreateObject(); cJSON_AddStringToObject(o, "schema", "blueberry.template-package/1");
    cJSON_AddStringToObject(o, "id", bbsi_tpl_id(t)); cJSON_AddStringToObject(o, "version", bbsi_tpl_version(t));
    cJSON *fs = cJSON_AddArrayToObject(o, "files"); uint64_t tot = 0;
    for (int i = 0; i < l.n; i++) {
        bb_path_join(p, sizeof p, dir, l.names[i]); char h[65]; file_sha(p, h); int64_t sz = bb_file_size(p);
        cJSON *f = cJSON_CreateObject(); cJSON_AddStringToObject(f, "path", l.names[i]); cJSON_AddStringToObject(f, "sha256", h); cJSON_AddNumberToObject(f, "bytes", (double)sz);
        cJSON_AddItemToArray(fs, f); tot += (uint64_t)sz;
    }
    cJSON_AddNumberToObject(o, "total_bytes", (double)tot);
    bbsi_tpl_free(t);
    if (tot > PKG_MAX_BYTES) { cJSON_Delete(o); bbsi_seterr(e, BBSI_ELIMIT, "package larger than 24 MiB"); return BBSI_ELIMIT; }
    char *s = cJSON_Print(o); cJSON_Delete(o);
    bb_path_join(p, sizeof p, dir, "manifest.json");
    int rc = bb_write_file_atomic(p, s, strlen(s)); free(s);
    if (rc) { bbsi_seterr(e, BBSI_EIO, "cannot write manifest"); return BBSI_EIO; }
    return 0;
}
int bbsi_pkg_verify(const char *dir, bbsi_err *e) {
    char p[1300]; bb_path_join(p, sizeof p, dir, "manifest.json");
    char *s = bb_read_file(p, NULL); if (!s) { bbsi_seterr(e, BBSI_EINTEGRITY, "manifest.json missing in %s", dir); return BBSI_EINTEGRITY; }
    cJSON *o = cJSON_Parse(s); free(s);
    if (!o) { bbsi_seterr(e, BBSI_EINTEGRITY, "manifest.json does not parse"); return BBSI_EINTEGRITY; }
    lst l; memset(&l, 0, sizeof l); bb_dir_list(dir, collect, &l);
    if (l.bad) { cJSON_Delete(o); bbsi_seterr(e, BBSI_EINTEGRITY, "package file not allowed: '%s'", l.badname); return BBSI_EINTEGRITY; }
    const cJSON *fs = cJSON_GetObjectItem(o, "files"), *f; int listed = 0, rc = 0;
    cJSON_ArrayForEach(f, fs) {
        const cJSON *pp = cJSON_GetObjectItem(f, "path"), *hh = cJSON_GetObjectItem(f, "sha256");
        if (!cJSON_IsString(pp) || !cJSON_IsString(hh) || !name_ok(pp->valuestring) || !ext_ok(pp->valuestring)) { rc = BBSI_EINTEGRITY; bbsi_seterr(e, rc, "bad manifest entry"); break; }
        bb_path_join(p, sizeof p, dir, pp->valuestring); char h[65]; file_sha(p, h);
        if (strcmp(h, hh->valuestring)) { rc = BBSI_EINTEGRITY; bbsi_seterr(e, rc, "sha256 mismatch: %s", pp->valuestring); break; }
        listed++;
    }
    if (!rc && listed != l.n) { rc = BBSI_EINTEGRITY; bbsi_seterr(e, rc, "package contains files not in manifest (%d listed, %d present)", listed, l.n); }
    cJSON_Delete(o);
    if (!rc) { bb_path_join(p, sizeof p, dir, "template.json"); bbsi_tpl *t = bbsi_tpl_load(p, e); if (!t) rc = e ? e->code : BBSI_ESCHEMA; else bbsi_tpl_free(t); }
    return rc;
}

/* ---------------------------------------------------------------- library state */
static cJSON *lib_state(const bbsi_cat *c) {
    char p[1300]; bb_path_join(p, sizeof p, c->lib, "library.json");
    char *s = bb_read_file(p, NULL); cJSON *o = s ? cJSON_Parse(s) : NULL; free(s);
    if (!o) { o = cJSON_CreateObject(); cJSON_AddStringToObject(o, "schema", "blueberry.template-library/1"); }
    if (!cJSON_GetObjectItem(o, "active")) cJSON_AddObjectToObject(o, "active");
    if (!cJSON_GetObjectItem(o, "favorites")) cJSON_AddArrayToObject(o, "favorites");
    if (!cJSON_GetObjectItem(o, "history")) cJSON_AddArrayToObject(o, "history");
    return o;
}
static int lib_save(const bbsi_cat *c, cJSON *o) {
    char p[1300]; bb_path_join(p, sizeof p, c->lib, "library.json");
    char *s = cJSON_Print(o); int rc = bb_write_file_atomic(p, s, strlen(s)); free(s); return rc;
}
static void ver_dir(const bbsi_cat *c, const char *id, const char *ver, char *out, size_t cap) {
    char a[1300]; bb_path_join(a, sizeof a, c->lib, id); bb_path_join(out, cap, a, ver);
}
static const char *active_ver(cJSON *st, const char *id) { const cJSON *a = cJSON_GetObjectItem(cJSON_GetObjectItem(st, "active"), id); return cJSON_IsString(a) ? a->valuestring : NULL; }

static void mark(bbsi_cat *c) {
    cJSON *st = lib_state(c);
    for (int i = 0; i < c->n; i++) {
        bbsi_cat_entry *x = &c->e[i]; char d[1300]; ver_dir(c, x->id, x->version, d, sizeof d);
        char m[1400]; bb_path_join(m, sizeof m, d, "manifest.json"); x->installed = bb_file_exists(m);
        const char *a = active_ver(st, x->id); x->active = a && !strcmp(a, x->version);
        x->favorite = 0; const cJSON *f; cJSON_ArrayForEach(f, cJSON_GetObjectItem(st, "favorites")) if (cJSON_IsString(f) && !strcmp(f->valuestring, x->id)) x->favorite = 1;
    }
    cJSON_Delete(st);
}

bbsi_cat *bbsi_cat_open(const char *src, const char *lib, bbsi_err *e) {
    bbsi_cat *c = (bbsi_cat *)calloc(1, sizeof *c);
    snprintf(c->src, sizeof c->src, "%s", src ? src : ""); snprintf(c->lib, sizeof c->lib, "%s", lib);
    bb_mkdirs(lib);
    if (bbsi_cat_refresh(c, e) && src && src[0]) { /* offline: library still usable */ }
    return c;
}
void bbsi_cat_free(bbsi_cat *c) { free(c); }
int bbsi_cat_refresh(bbsi_cat *c, bbsi_err *e) {
    c->n = 0;
    char p[1300]; bb_path_join(p, sizeof p, c->src, "catalog.json");
    char *s = c->src[0] ? bb_read_file(p, NULL) : NULL;
    cJSON *o = s ? cJSON_Parse(s) : NULL; free(s);
    if (!o) { bbsi_seterr(e, BBSI_EIO, "catalog unavailable (%s): offline mode, installed templates only", p); mark(c); return BBSI_EIO; }
    const cJSON *ts = cJSON_GetObjectItem(o, "templates"), *x;
    cJSON_ArrayForEach(x, ts) {
        if (c->n >= MAXE) break;
        bbsi_cat_entry *q = &c->e[c->n]; memset(q, 0, sizeof *q);
#define G(o_, k, dst) do { const cJSON *v = cJSON_GetObjectItem(o_, k); snprintf(dst, sizeof dst, "%s", cJSON_IsString(v) ? v->valuestring : ""); } while (0)
        G(x, "id", q->id); G(x, "version", q->version); G(x, "category", q->category); G(x, "sha256", q->sha256); G(x, "renderer_min", q->renderer_min); G(x, "preview", q->preview);
        const cJSON *nm = cJSON_GetObjectItem(x, "name"); G(nm, "en", q->name_en); G(nm, "fa", q->name_fa);
        char rmax[16]; G(x, "renderer_max", rmax);
        G(x, "package", c->pkgdir[c->n]);
#undef G
        const cJSON *b = cJSON_GetObjectItem(x, "bytes"); q->bytes = cJSON_IsNumber(b) ? (uint64_t)b->valuedouble : 0;
        q->compatible = vercmp(BBSI_RENDERER_VERSION, q->renderer_min[0] ? q->renderer_min : "0.0.0") >= 0 && (!rmax[0] || vercmp(BBSI_RENDERER_VERSION, rmax) <= 0);
        if (!q->id[0] || !q->version[0] || !name_ok(q->id) || !name_ok(q->version)) continue;
        c->n++;
    }
    cJSON_Delete(o);
    mark(c);
    return 0;
}
int bbsi_cat_count(const bbsi_cat *c) { return c->n; }
const bbsi_cat_entry *bbsi_cat_get(const bbsi_cat *c, int i) { return i >= 0 && i < c->n ? &c->e[i] : NULL; }
static int icontains(const char *h, const char *n) {
    if (!n || !n[0]) return 1;
    size_t L = strlen(n);
    for (const char *p = h; *p; p++) { size_t k = 0; while (k < L && p[k]) { char a = p[k], b = n[k]; if (a >= 'A' && a <= 'Z') a += 32; if (b >= 'A' && b <= 'Z') b += 32; if (a != b) break; k++; } if (k == L) return 1; }
    return 0;
}
int bbsi_cat_search(const bbsi_cat *c, const char *q, const char *cat, int compat, int *idx, int cap) {
    int n = 0;
    for (int i = 0; i < c->n && n < cap; i++) {
        const bbsi_cat_entry *x = &c->e[i];
        if (cat && cat[0] && strcmp(cat, x->category)) continue;
        if (compat && !x->compatible) continue;
        if (!(icontains(x->id, q) || icontains(x->name_en, q) || icontains(x->name_fa, q) || icontains(x->category, q))) continue;
        idx[n++] = i;
    }
    return n;
}
static int find(const bbsi_cat *c, const char *id, const char *ver) {
    int best = -1;
    for (int i = 0; i < c->n; i++) if (!strcmp(c->e[i].id, id) && (!ver || !ver[0] ? (best < 0 || vercmp(c->e[i].version, c->e[best].version) > 0) : !strcmp(c->e[i].version, ver))) best = i;
    return best;
}
typedef struct { const char *from, *to; int rc; } cp_u;
static void cp_one(const char *name, int is_dir, void *u) {
    cp_u *c = (cp_u *)u; if (c->rc) return;
    if (is_dir || !name_ok(name) || (!ext_ok(name) && strcmp(name, "manifest.json"))) { c->rc = BBSI_EINTEGRITY; return; }
    char a[1300], b[1300]; bb_path_join(a, sizeof a, c->from, name); bb_path_join(b, sizeof b, c->to, name);
    if (bb_copy_file(a, b)) c->rc = BBSI_EIO;
}
static int install_from(bbsi_cat *c, const char *pkg, const char *id, const char *ver, const char *pin_sha, bbsi_err *e) {
    char m[1300]; bb_path_join(m, sizeof m, pkg, "manifest.json");
    char h[65]; file_sha(m, h);
    if (!h[0]) { bbsi_seterr(e, BBSI_EINTEGRITY, "package %s@%s: manifest missing", id, ver); return BBSI_EINTEGRITY; }
    if (pin_sha && pin_sha[0] && strcmp(h, pin_sha)) { bbsi_seterr(e, BBSI_EINTEGRITY, "package %s@%s: manifest sha256 %s does not match catalog %s", id, ver, h, pin_sha); return BBSI_EINTEGRITY; }
    char dst[1300]; ver_dir(c, id, ver, dst, sizeof dst);
    char dm[1400]; bb_path_join(dm, sizeof dm, dst, "manifest.json");
    if (bb_file_exists(dm)) {
        char h2[65]; file_sha(dm, h2);
        if (!strcmp(h, h2)) return 0;   /* already installed, identical */
        bbsi_seterr(e, BBSI_EINTEGRITY, "%s@%s is already installed with different content: versions are immutable, publish a new version", id, ver);
        return BBSI_EINTEGRITY;
    }
    char tmp[1400]; snprintf(tmp, sizeof tmp, "%s.partial", dst); bb_rmtree(tmp); bb_mkdirs(tmp);
    cp_u u = {pkg, tmp, 0}; bb_dir_list(pkg, cp_one, &u);
    if (u.rc) { bb_rmtree(tmp); bbsi_seterr(e, u.rc, "copy failed or disallowed file in %s", pkg); return u.rc; }
    int rc = bbsi_pkg_verify(tmp, e);
    if (rc) { bb_rmtree(tmp); return rc; }
    char tj[1400]; bb_path_join(tj, sizeof tj, tmp, "template.json");
    bbsi_tpl *t = bbsi_tpl_load(tj, e);
    if (!t) { bb_rmtree(tmp); return e ? e->code : BBSI_ESCHEMA; }
    int idok = !strcmp(bbsi_tpl_id(t), id) && !strcmp(bbsi_tpl_version(t), ver); bbsi_tpl_free(t);
    if (!idok) { bb_rmtree(tmp); bbsi_seterr(e, BBSI_EINTEGRITY, "template.json id/version differ from catalog entry %s@%s", id, ver); return BBSI_EINTEGRITY; }
    char parent[1300]; bb_path_join(parent, sizeof parent, c->lib, id); bb_mkdirs(parent);
    if (bb_rename(tmp, dst)) { bb_rmtree(tmp); bbsi_seterr(e, BBSI_EIO, "cannot finalise %s", dst); return BBSI_EIO; }
    cJSON *st = lib_state(c);
    if (!active_ver(st, id)) cJSON_AddStringToObject(cJSON_GetObjectItem(st, "active"), id, ver);
    cJSON *hx = cJSON_CreateObject(); cJSON_AddStringToObject(hx, "op", "install"); cJSON_AddStringToObject(hx, "id", id); cJSON_AddStringToObject(hx, "version", ver);
    cJSON_AddItemToArray(cJSON_GetObjectItem(st, "history"), hx);
    lib_save(c, st); cJSON_Delete(st);
    mark(c);
    return 0;
}
int bbsi_cat_install(bbsi_cat *c, const char *id, const char *ver, bbsi_err *e) {
    int i = find(c, id, ver);
    if (i < 0) { bbsi_seterr(e, BBSI_EMISSING, "%s@%s not in catalog", id, ver && ver[0] ? ver : "latest"); return BBSI_EMISSING; }
    if (!c->e[i].compatible) { bbsi_seterr(e, BBSI_ECAP, "%s@%s needs renderer >= %s", id, c->e[i].version, c->e[i].renderer_min); return BBSI_ECAP; }
    char pkg[1300]; bb_path_join(pkg, sizeof pkg, c->src, c->pkgdir[i]);
    return install_from(c, pkg, c->e[i].id, c->e[i].version, c->e[i].sha256, e);
}
int bbsi_cat_import_dir(bbsi_cat *c, const char *dir, bbsi_err *e) {
    int rc = bbsi_pkg_verify(dir, e); if (rc) return rc;
    char tj[1300]; bb_path_join(tj, sizeof tj, dir, "template.json");
    bbsi_tpl *t = bbsi_tpl_load(tj, e); if (!t) return e ? e->code : BBSI_ESCHEMA;
    char id[96], ver[24]; snprintf(id, sizeof id, "%s", bbsi_tpl_id(t)); snprintf(ver, sizeof ver, "%s", bbsi_tpl_version(t)); bbsi_tpl_free(t);
    return install_from(c, dir, id, ver, NULL, e);
}
int bbsi_cat_activate(bbsi_cat *c, const char *id, const char *ver, bbsi_err *e) {
    char d[1300]; ver_dir(c, id, ver, d, sizeof d); char m[1400]; bb_path_join(m, sizeof m, d, "manifest.json");
    if (!bb_file_exists(m)) { bbsi_seterr(e, BBSI_EMISSING, "%s@%s is not installed", id, ver); return BBSI_EMISSING; }
    int rc = bbsi_pkg_verify(d, e); if (rc) return rc;
    cJSON *st = lib_state(c); cJSON *a = cJSON_GetObjectItem(st, "active");
    const char *prev = active_ver(st, id); char pv[24]; snprintf(pv, sizeof pv, "%s", prev ? prev : "");
    if (cJSON_GetObjectItem(a, id)) cJSON_ReplaceItemInObject(a, id, cJSON_CreateString(ver)); else cJSON_AddStringToObject(a, id, ver);
    cJSON *hx = cJSON_CreateObject(); cJSON_AddStringToObject(hx, "op", pv[0] && vercmp(ver, pv) < 0 ? "rollback" : "activate");
    cJSON_AddStringToObject(hx, "id", id); cJSON_AddStringToObject(hx, "from", pv); cJSON_AddStringToObject(hx, "to", ver);
    cJSON_AddItemToArray(cJSON_GetObjectItem(st, "history"), hx);
    rc = lib_save(c, st); cJSON_Delete(st); mark(c);
    return rc ? BBSI_EIO : 0;
}
int bbsi_cat_favorite(bbsi_cat *c, const char *id, int on, bbsi_err *e) {
    (void)e; cJSON *st = lib_state(c); cJSON *f = cJSON_GetObjectItem(st, "favorites");
    for (int i = cJSON_GetArraySize(f) - 1; i >= 0; i--) { cJSON *x = cJSON_GetArrayItem(f, i); if (cJSON_IsString(x) && !strcmp(x->valuestring, id)) cJSON_DeleteItemFromArray(f, i); }
    if (on) cJSON_AddItemToArray(f, cJSON_CreateString(id));
    int rc = lib_save(c, st); cJSON_Delete(st); mark(c); return rc;
}
int bbsi_cat_installed_path(const bbsi_cat *c, const char *id, const char *ver, char *out, size_t cap) {
    char v[24];
    if (!ver || !ver[0]) { cJSON *st = lib_state(c); const char *a = active_ver(st, id); snprintf(v, sizeof v, "%s", a ? a : ""); cJSON_Delete(st); if (!v[0]) return BBSI_EMISSING; ver = v; }
    char d[1300]; ver_dir(c, id, ver, d, sizeof d); bb_path_join(out, cap, d, "template.json");
    return bb_file_exists(out) ? 0 : BBSI_EMISSING;
}
typedef struct { const bbsi_cat *c; char (*ids)[96]; char (*vers)[24]; int n, cap; const char *cur; } li_u;
static void li_ver(const char *name, int is_dir, void *u) {
    li_u *l = (li_u *)u; if (!is_dir || l->n >= l->cap || strstr(name, ".partial")) return;
    snprintf(l->ids[l->n], 96, "%s", l->cur); snprintf(l->vers[l->n], 24, "%s", name); l->n++;
}
static void li_id(const char *name, int is_dir, void *u) {
    li_u *l = (li_u *)u; if (!is_dir) return;
    char d[1300]; bb_path_join(d, sizeof d, l->c->lib, name); l->cur = name; bb_dir_list(d, li_ver, l);
}
int bbsi_cat_list_installed(const bbsi_cat *c, char (*ids)[96], char (*vers)[24], int cap) {
    li_u l = {c, ids, vers, 0, cap, NULL}; bb_dir_list(c->lib, li_id, &l); return l.n;
}
