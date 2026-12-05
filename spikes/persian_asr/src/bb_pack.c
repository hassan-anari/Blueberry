#include "bb_pack.h"
#include "bb_platform.h"
#include "bb_sha256.h"
#include "cJSON.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

struct bb_pack_catalog { cJSON *root, *pkgs; };

static char *dupstr(const char *s) { size_t n = strlen(s); char *d = (char *)malloc(n + 1); memcpy(d, s, n + 1); return d; }
static const char *js(cJSON *o, const char *k) { cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k); return cJSON_IsString(v) ? v->valuestring : ""; }
static uint64_t ju(cJSON *o, const char *k) { cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k); return cJSON_IsNumber(v) ? (uint64_t)v->valuedouble : 0; }

static int safe_name(const char *n) { /* no path traversal from a manifest */
    if (!n[0] || strstr(n, "..") || strchr(n, ':') || n[0] == '/' || n[0] == '\\') return 0;
    return 1;
}

int bb_pack_get_installed(const char *packs_dir, const char *id, bb_pack_installed *out, char *err, size_t el) {
    memset(out, 0, sizeof *out);
    if (!safe_name(id)) { snprintf(err, el, "bad package id"); return -1; }
    char dir[1024], mf[1200];
    bb_path_join(dir, sizeof dir, packs_dir, id);
    bb_path_join(mf, sizeof mf, dir, "bbpack.json");
    char *txt = bb_read_file(mf, NULL);
    if (!txt) { snprintf(err, el, "%s not found", mf); return -1; }
    cJSON *j = cJSON_Parse(txt);
    if (!j) { free(txt); snprintf(err, el, "%s: invalid JSON", mf); return -1; }
    if (strcmp(js(j, "state"), "installed")) { cJSON_Delete(j); free(txt); snprintf(err, el, "%s: state is not installed", id); return -1; }
    snprintf(out->id, sizeof out->id, "%s", js(j, "package_id"));
    snprintf(out->version, sizeof out->version, "%s", js(j, "version"));
    snprintf(out->engine, sizeof out->engine, "%s", js(j, "engine"));
    snprintf(out->license, sizeof out->license, "%s", js(j, "license"));
    snprintf(out->source, sizeof out->source, "%s", js(j, "install_source"));
    cJSON *lang = cJSON_GetObjectItemCaseSensitive(j, "language");
    if (cJSON_IsArray(lang) && cJSON_GetArraySize(lang) > 0) snprintf(out->language, sizeof out->language, "%s", cJSON_GetArrayItem(lang, 0)->valuestring);
    snprintf(out->dir, sizeof out->dir, "%s", dir);
    out->engine_abi = (int)ju(j, "engine_abi");
    out->installed_bytes = ju(j, "installed_bytes");
    out->download_bytes = ju(j, "download_bytes");
    cJSON *cfg = cJSON_GetObjectItemCaseSensitive(j, "engine_config");
    out->engine_config_json = cfg ? cJSON_PrintUnformatted(cfg) : dupstr("{}");
    out->manifest_json = txt;
    cJSON_Delete(j);
    return 0;
}
void bb_pack_installed_free(bb_pack_installed *p) { if (!p) return; free(p->engine_config_json); free(p->manifest_json); p->engine_config_json = p->manifest_json = NULL; }

struct lsctx { const char *dir; void (*fn)(const char *, void *); void *user; };
static void ls_cb(const char *name, int is_dir, void *u) {
    struct lsctx *c = (struct lsctx *)u;
    if (!is_dir || name[0] == '.') return;
    char d[1024], mf[1200]; bb_path_join(d, sizeof d, c->dir, name); bb_path_join(mf, sizeof mf, d, "bbpack.json");
    if (bb_file_exists(mf)) c->fn(name, c->user);
}
int bb_pack_list_installed(const char *packs_dir, void (*fn)(const char *, void *), void *user) {
    struct lsctx c = {packs_dir, fn, user};
    return bb_dir_list(packs_dir, ls_cb, &c);
}

bb_pack_catalog *bb_pack_catalog_load(const char *path, char *err, size_t el) {
    char *t = bb_read_file(path, NULL);
    if (!t) { snprintf(err, el, "cannot read %s", path); return NULL; }
    cJSON *r = cJSON_Parse(t); free(t);
    cJSON *p = r ? cJSON_GetObjectItemCaseSensitive(r, "packages") : NULL;
    if (!cJSON_IsArray(p)) { cJSON_Delete(r); snprintf(err, el, "%s: no packages array", path); return NULL; }
    bb_pack_catalog *c = (bb_pack_catalog *)calloc(1, sizeof *c); c->root = r; c->pkgs = p;
    return c;
}
void bb_pack_catalog_free(bb_pack_catalog *c) { if (c) { cJSON_Delete(c->root); free(c); } }
int bb_pack_catalog_count(const bb_pack_catalog *c) { return c ? cJSON_GetArraySize(c->pkgs) : 0; }
const char *bb_pack_catalog_id(const bb_pack_catalog *c, int i) { return js(cJSON_GetArrayItem(c->pkgs, i), "package_id"); }
static cJSON *cat_find(const bb_pack_catalog *c, const char *id) {
    cJSON *p; cJSON_ArrayForEach(p, c->pkgs) if (!strcmp(js(p, "package_id"), id)) return p;
    return NULL;
}
int bb_pack_catalog_describe(const bb_pack_catalog *c, const char *id, char *engine, size_t el, char *version, size_t vl,
                             uint64_t *dl, uint64_t *inst, char *license, size_t ll) {
    cJSON *p = cat_find(c, id); if (!p) return -1;
    if (engine) snprintf(engine, el, "%s", js(p, "engine"));
    if (version) snprintf(version, vl, "%s", js(p, "version"));
    if (license) snprintf(license, ll, "%s", js(p, "license"));
    if (dl) *dl = ju(p, "download_bytes");
    if (inst) *inst = ju(p, "installed_bytes");
    return 0;
}

static void prog(const bb_pack_progress *pr, const char *st, uint64_t d, uint64_t t) { if (pr && pr->on_progress) pr->on_progress(pr->user, st, d, t); }
static int cancelled(const bb_pack_progress *pr) { return pr && pr->cancel && *pr->cancel; }

/* download with the OS-provided curl (Windows 10 1803+ ships curl.exe); resumable (-C -). Spike-only transport. */
static int download(const char *url, const char *dst, uint64_t bytes, const bb_pack_progress *pr, char *err, size_t el) {
    const char *argv[] = {"curl", "-fsSL", "--retry", "3", "-C", "-", "-o", dst, url, NULL};
    bb_proc *p = bb_proc_spawn(argv, NULL);
    if (!p) { snprintf(err, el, "cannot start curl"); return -1; }
    int code = -1;
    while (!bb_proc_wait(p, 200, &code)) {
        int64_t s = bb_file_size(dst);
        prog(pr, "download", s > 0 ? (uint64_t)s : 0, bytes);
        if (cancelled(pr)) { bb_proc_kill(p); bb_proc_wait(p, -1, &code); bb_proc_free(p); snprintf(err, el, "cancelled"); return 1; }
    }
    bb_proc_free(p);
    if (code != 0 && code != 33) { snprintf(err, el, "curl exit %d for %s", code, url); return -1; }
    return 0;
}

typedef struct hp { const bb_pack_progress *pr; uint64_t total; } hp;
static void hash_prog(void *u, uint64_t d) { hp *h = (hp *)u; prog(h->pr, "verify", d, h->total); }

static int extract_zip(const char *zip, const char *dir, char *err, size_t el) {
#ifdef _WIN32
    const char *argv[] = {"tar", "-xf", zip, "-C", dir, NULL}; /* bsdtar, part of Windows 10 1803+ */
#else
    const char *argv[] = {"python3", "-m", "zipfile", "-e", zip, dir, NULL}; /* dev hosts only */
#endif
    int rc = bb_run(argv, NULL);
    if (rc != 0) { snprintf(err, el, "extracting %s failed (%d)", zip, rc); return -1; }
    return 0;
}

/* files list of the staged folder, recursively, relative names + sha256 */
struct flctx { cJSON *arr; char base[1024]; char rel[512]; };
static void fl_cb(const char *name, int is_dir, void *u) {
    struct flctx *c = (struct flctx *)u;
    if (!strcmp(name, "bbpack.json")) return;
    char rel[1024], full[2048];
    if (c->rel[0]) snprintf(rel, sizeof rel, "%s/%s", c->rel, name); else snprintf(rel, sizeof rel, "%s", name);
    bb_path_join(full, sizeof full, c->base, rel);
    if (is_dir) {
        struct flctx s = *c; snprintf(s.rel, sizeof s.rel, "%s", rel);
        bb_dir_list(full, fl_cb, &s);
        return;
    }
    char hex[65]; if (bb_sha256_file(full, hex, NULL, NULL, NULL)) return;
    cJSON *f = cJSON_CreateObject();
    cJSON_AddStringToObject(f, "name", rel); cJSON_AddStringToObject(f, "sha256", hex);
    cJSON_AddNumberToObject(f, "bytes", (double)bb_file_size(full));
    cJSON_AddItemToArray(c->arr, f);
}

static int finish_install(cJSON *manifest, const char *stage, const char *packs_dir, const char *id, const char *source, char *err, size_t el) {
    cJSON *m = cJSON_Duplicate(manifest, 1);
    struct flctx c; memset(&c, 0, sizeof c); c.arr = cJSON_CreateArray(); snprintf(c.base, sizeof c.base, "%s", stage);
    bb_dir_list(stage, fl_cb, &c);
    cJSON_AddItemToObject(m, "installed_files", c.arr);
    cJSON_DeleteItemFromObject(m, "state");
    cJSON_AddStringToObject(m, "state", "installed");
    cJSON_AddStringToObject(m, "install_source", source);
    char ts[32]; time_t now = time(NULL); strftime(ts, sizeof ts, "%Y-%m-%dT%H:%M:%SZ", gmtime(&now));
    cJSON_AddStringToObject(m, "installed_at", ts);
    cJSON_DeleteItemFromObject(m, "installed_bytes");
    cJSON_AddNumberToObject(m, "installed_bytes", (double)bb_tree_bytes(stage));
    char *txt = cJSON_Print(m); cJSON_Delete(m);
    char mf[1200]; bb_path_join(mf, sizeof mf, stage, "bbpack.json");
    int rc = bb_write_file_atomic(mf, txt, strlen(txt)); free(txt);
    if (rc) { snprintf(err, el, "cannot write %s", mf); return -1; }
    char dst[1024]; bb_path_join(dst, sizeof dst, packs_dir, id);
    if (bb_is_dir(dst)) bb_rmtree(dst); /* reinstall / upgrade replaces the old copy only after the new one verified */
    if (bb_rename(stage, dst)) { snprintf(err, el, "cannot move %s into place", stage); return -1; }
    return 0;
}

static int install_common(const bb_pack_catalog *c, const char *id, const char *src, const char *packs_dir,
                          const bb_pack_progress *pr, char *err, size_t el) {
    cJSON *p = cat_find(c, id);
    if (!p) { snprintf(err, el, "package %s is not in the catalog", id); return -1; }
    if (!safe_name(id)) { snprintf(err, el, "bad id"); return -1; }
    char sdir[1024], stage[1200];
    bb_path_join(sdir, sizeof sdir, packs_dir, ".staging");
    bb_mkdirs(sdir);
    bb_path_join(stage, sizeof stage, sdir, id);
    bb_rmtree(stage);
    if (bb_mkdirs(stage)) { snprintf(err, el, "cannot create %s", stage); return -1; }
    char dlcache[1200]; bb_path_join(dlcache, sizeof dlcache, packs_dir, ".downloads");
    bb_mkdirs(dlcache);
    cJSON *files = cJSON_GetObjectItemCaseSensitive(p, "files"), *f;
    int rc = 0;
    cJSON_ArrayForEach(f, files) {
        const char *name = js(f, "name"), *sha = js(f, "sha256"), *url = js(f, "url"), *ex = js(f, "extract");
        uint64_t bytes = ju(f, "bytes");
        if (!safe_name(name)) { snprintf(err, el, "bad file name in manifest"); rc = -1; break; }
        char got[1200];
        if (src) { /* import: a folder with the files, or the single file itself */
            char cand[2048];
            if (bb_is_dir(src)) bb_path_join(cand, sizeof cand, src, name); else snprintf(cand, sizeof cand, "%s", src);
            if (!bb_file_exists(cand)) { snprintf(err, el, "import: %s not found", cand); rc = -1; break; }
            snprintf(got, sizeof got, "%s", cand);
        } else {
            char fn[600]; snprintf(fn, sizeof fn, "%s__%s", id, name);
            for (char *q = fn; *q; q++) if (*q == '/' || *q == '\\') *q = '_';
            bb_path_join(got, sizeof got, dlcache, fn);
            char hex0[65];
            int have = bb_file_exists(got) && bb_sha256_file(got, hex0, NULL, NULL, NULL) == 0 && !strcmp(hex0, sha);
            if (!have) {
                char part[1300]; snprintf(part, sizeof part, "%s.part", got);
                int d = download(url, part, bytes, pr, err, el);
                if (d) { rc = d; break; }
                if (bb_rename(part, got)) { snprintf(err, el, "rename %s failed", part); rc = -1; break; }
            }
        }
        hp h = {pr, bytes};
        char hex[65];
        int hr = bb_sha256_file(got, hex, hash_prog, &h, pr ? pr->cancel : NULL);
        if (hr == -2) { snprintf(err, el, "cancelled"); rc = 1; break; }
        if (hr || strcmp(hex, sha)) {
            snprintf(err, el, "SHA-256 mismatch for %s: got %s expected %s", name, hr ? "(unreadable)" : hex, sha);
            if (!src) remove(got); /* never keep a bad download */
            rc = -1; break;
        }
        if (!strcmp(ex, "zip")) {
            prog(pr, "extract", 0, bytes);
            if (extract_zip(got, stage, err, el)) { rc = -1; break; }
            cJSON *strip = cJSON_GetObjectItemCaseSensitive(f, "strip_dir"); /* move stage/dir/... up one level */
            if (cJSON_IsString(strip)) {
                char inner[1500]; bb_path_join(inner, sizeof inner, stage, strip->valuestring);
                char tmp[1500]; snprintf(tmp, sizeof tmp, "%s.x", stage);
                bb_rmtree(tmp);
                if (bb_rename(inner, tmp) || bb_rmtree(stage) || bb_rename(tmp, stage)) { snprintf(err, el, "flatten failed"); rc = -1; break; }
            }
        } else {
            char dst[1500]; bb_path_join(dst, sizeof dst, stage, name);
            if (bb_copy_file(got, dst)) { snprintf(err, el, "copy %s failed", name); rc = -1; break; }
        }
    }
    if (rc == 0) rc = finish_install(p, stage, packs_dir, id, src ? "import" : "download", err, el);
    if (rc != 0) bb_rmtree(stage);
    return rc;
}
int bb_pack_install(const bb_pack_catalog *c, const char *id, const char *packs_dir, const bb_pack_progress *pr, char *err, size_t el) {
    return install_common(c, id, NULL, packs_dir, pr, err, el);
}
int bb_pack_import(const bb_pack_catalog *c, const char *id, const char *src, const char *packs_dir, const bb_pack_progress *pr, char *err, size_t el) {
    return install_common(c, id, src, packs_dir, pr, err, el);
}

int bb_pack_verify(const char *packs_dir, const char *id, char *err, size_t el) {
    bb_pack_installed in;
    if (bb_pack_get_installed(packs_dir, id, &in, err, el)) return -1;
    cJSON *j = cJSON_Parse(in.manifest_json);
    cJSON *fs = cJSON_GetObjectItemCaseSensitive(j, "installed_files"), *f;
    int bad = 0, n = 0;
    err[0] = 0;
    cJSON_ArrayForEach(f, fs) {
        char p[2048], hex[65]; bb_path_join(p, sizeof p, in.dir, js(f, "name")); n++;
        if (bb_sha256_file(p, hex, NULL, NULL, NULL) || strcmp(hex, js(f, "sha256"))) {
            bad++;
            size_t l = strlen(err); snprintf(err + l, el - l, "%s%s", l ? ", " : "modified/missing: ", js(f, "name"));
        }
    }
    if (!bad) snprintf(err, el, "%d files intact", n);
    cJSON_Delete(j); bb_pack_installed_free(&in);
    return bad ? 1 : 0;
}

int bb_pack_remove(const char *packs_dir, const char *id, char *err, size_t el) {
    if (!safe_name(id)) { snprintf(err, el, "bad id"); return -1; }
    char d[1024]; bb_path_join(d, sizeof d, packs_dir, id);
    if (!bb_is_dir(d)) { snprintf(err, el, "%s not installed", id); return -1; }
    char mf[1200]; bb_path_join(mf, sizeof mf, d, "bbpack.json");
    remove(mf); /* first: the package stops being "installed" even if a file is locked */
    if (bb_rmtree(d)) { snprintf(err, el, "some files of %s could not be removed", id); return -1; }
    return 0;
}
