/* PRV-R02 (PRV-004): local package import planner. See bb_pkg_import.h. Pure pre-flight: reads files, writes nothing,
 * trusts nothing; the verified import service decides. */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L   /* lstat */
#endif
#include "bb_pkg_import.h"
#include "bbf/bbf_crypto.h"
#include "bbf/bbf_platform.h"
#include <cJSON.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <dirent.h>
#include <sys/stat.h>
#endif

#define MANIFEST_SUFFIX ".manifest.json"
#define MAX_MANIFEST_BYTES (1024u * 1024u)

/* engineering TEST verification keys (public keys of fixed, published seeds; accepted only by a test-trust package
 * manager). Exactly the pins of tools/release/acquire_installer_packages.py TEST_KEYS, integrations/media_asr pins and
 * the Director / Subtitle kits; the allow lists are the ones the existing kit and media paths already grant. */
static const char *const ENG_KEYS[][3] = {
    { "test-director-ci", "93f18842e485e68041a5f1bde914f98daf8396b5f305f7a9d8ce17109a037e00", "native,asset" },
    { "test-g-media-native", "e906b0e016e678e3f67e47215bf0f1abf47f3dcd8b4f64c74c7642127f25c9c2", "native" },
    { "test-h-asr-native", "d87c98f88a745c3ac3a7a312bec420dac377fbce09be365a05263daec8e80563", "native" },
    { "test-h-asr-model", "1ad3f8db4c185b3f49fe9b695de4b09bfec4cbabcfc3935819b10f2490d1d711", "model" },
    { "test-bb-subtitle-ci", "e22288d87e20a53cbba0c98db69193a2cd17aa6835a5fb95c374dbc131705751", "native,data" },
};

int bb_pkgi_engineering_key(const char *key_id, const char **pub_hex, const char **allow) {
    size_t i;
    if (pub_hex) *pub_hex = NULL;
    if (allow) *allow = NULL;
    if (!key_id) return 0;
    for (i = 0; i < sizeof ENG_KEYS / sizeof ENG_KEYS[0]; i++)
        if (!strcmp(ENG_KEYS[i][0], key_id)) {
            if (pub_hex) *pub_hex = ENG_KEYS[i][1];
            if (allow) *allow = ENG_KEYS[i][2];
            return 1;
        }
    return 0;
}

const char *bb_pkgi_status_name(int s) {
    static const char *const N[] = { "READY", "PRESENT", "MISSING_DEP", "INVALID", "UNSIGNED", "NO_ARCHIVE", "DUPLICATE",
                                     "CONFLICT", "CYCLE", "UNSELECTED" };
    return s >= 0 && s <= BB_PKGI_UNSELECTED ? N[s] : "UNKNOWN";
}

static void cpy(char *d, size_t cap, const char *s) {   /* bounded copy that always terminates (truncation intended) */
    size_t n;
    if (!cap) return;
    if (!s) s = "";
    n = strlen(s);
    if (n >= cap) n = cap - 1;
    memcpy(d, s, n);
    d[n] = 0;
}
/* item detail through a local buffer (arguments may be other fields of the same plan) */
#if defined(__GNUC__)
__attribute__((format(printf, 3, 4)))
#endif
static void setd(char *dst, size_t cap, const char *fmt, ...) {
    char t[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(t, sizeof t, fmt, ap);
    va_end(ap);
    cpy(dst, cap, t);
}
static const char *js(const cJSON *o, const char *k) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsString(v) ? v->valuestring : NULL;
}
static int ends_with(const char *s, const char *suf) {
    size_t a = strlen(s), b = strlen(suf);
    return a >= b && !strcmp(s + a - b, suf);
}
static int id_ok(const char *id) {   /* the registry's id rule (pkgreg fences): [a-z0-9._-] 1..95 here */
    size_t n = id ? strlen(id) : 0, i;
    if (!n || n > 95) return 0;
    for (i = 0; i < n; i++) {
        char c = id[i];
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-')) return 0;
    }
    return 1;
}
/* one plain file name (the import service applies bbf_path_component_safe itself) */
static int name_safe(const char *n) {
    size_t l = n ? strlen(n) : 0, i;
    if (!l || l > 200 || !strcmp(n, ".") || !strcmp(n, "..")) return 0;
    for (i = 0; i < l; i++) if (n[i] == '/' || n[i] == '\\' || n[i] == ':' || (unsigned char)n[i] < 0x20) return 0;
    return 1;
}
static int is_dir(const char *p) {
#if defined(_WIN32)
    wchar_t w[1100];
    DWORD a;
    if (!MultiByteToWideChar(CP_UTF8, 0, p, -1, w, 1100)) return 0;
    a = GetFileAttributesW(w);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) && !(a & FILE_ATTRIBUTE_REPARSE_POINT);
#else
    struct stat st;
    return lstat(p, &st) == 0 && S_ISDIR(st.st_mode);
#endif
}

/* ---- directory walk (bounded): collects "<dir>\t<file>" of every *.manifest.json */
typedef struct found { char dir[1024], file[256]; } found;
typedef struct walk { found f[BB_PKGI_MAX]; int n, overflow; } walk;

static void add_found(walk *w, const char *dir, const char *name) {
    if (w->n >= BB_PKGI_MAX) { w->overflow = 1; return; }
    cpy(w->f[w->n].dir, sizeof w->f[w->n].dir, dir);
    cpy(w->f[w->n].file, sizeof w->f[w->n].file, name);
    w->n++;
}

static void walk_dir(walk *w, const char *dir, int depth) {
    char sub[64][256];
    int nsub = 0, i;
#if defined(_WIN32)
    wchar_t pat[1100];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    char pp[1100];
    snprintf(pp, sizeof pp, "%s\\*", dir);
    if (!MultiByteToWideChar(CP_UTF8, 0, pp, -1, pat, 1100)) return;
    h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        char name[256];
        if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
        if (!WideCharToMultiByte(CP_UTF8, 0, fd.cFileName, -1, name, sizeof name, NULL, NULL)) continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) continue;   /* never follow links/junctions */
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) { if (nsub < 64) cpy(sub[nsub++], sizeof sub[0], name); }
        else if (ends_with(name, MANIFEST_SUFFIX)) add_found(w, dir, name);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
#else
    DIR *d = opendir(dir);
    struct dirent *e;
    if (!d) return;
    while ((e = readdir(d)) != NULL) {
        char p[1300];
        struct stat st;
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        {   /* PRV-INT01: a truncated path is never examined (and -Wformat-truncation on Linux GCC stays clean) */
            int n = snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
            if (n < 0 || (size_t)n >= sizeof p) continue;
        }
        if (lstat(p, &st) != 0 || S_ISLNK(st.st_mode)) continue;   /* never follow links */
        if (S_ISDIR(st.st_mode)) { if (nsub < 64) cpy(sub[nsub++], sizeof sub[0], e->d_name); }
        else if (S_ISREG(st.st_mode) && ends_with(e->d_name, MANIFEST_SUFFIX)) add_found(w, dir, e->d_name);
    }
    closedir(d);
#endif
    if (depth <= 0) return;
    /* deterministic order: sub-folders sorted by name */
    for (i = 1; i < nsub; i++) {
        char t[256];
        int k = i;
        cpy(t, sizeof t, sub[i]);
        while (k > 0 && strcmp(sub[k - 1], t) > 0) { cpy(sub[k], sizeof sub[k], sub[k - 1]); k--; }
        cpy(sub[k], sizeof sub[k], t);
    }
    for (i = 0; i < nsub && !w->overflow; i++) {
        char p[1100];
        if (bbf_path_join(p, sizeof p, dir, sub[i]) == BBF_OK) walk_dir(w, p, depth - 1);
    }
}

/* ---- one manifest */
static void read_item(bb_pkgi_item *it, const char *dir, const char *file) {
    char mp[1300], sp[1310], ap[1400], *mb = NULL, *sb = NULL, expect[160];
    size_t mn = 0, sn = 0;
    cJSON *m = NULL, *s = NULL, *deps, *d, *arc;
    const char *id, *ver, *kind, *url;
    memset(it, 0, sizeof *it);
    it->archive_bytes = it->disk_bytes = -1;
    it->result = 1;
    cpy(it->dir, sizeof it->dir, dir);
    if (bbf_path_join(mp, sizeof mp, dir, file) != BBF_OK) { it->status = BB_PKGI_INVALID; cpy(it->detail, sizeof it->detail, "path too long"); return; }
    if (bbf_read_file(mp, &mb, &mn) != BBF_OK || mn > MAX_MANIFEST_BYTES) {
        it->status = BB_PKGI_INVALID;
        snprintf(it->detail, sizeof it->detail, "%.200s: manifest cannot be read", file);
        goto out;
    }
    bbf_sha256_hex(mb, mn, it->manifest_sha256);
    m = cJSON_Parse(mb);
    id = js(m, "id"); ver = js(m, "version"); kind = js(m, "kind");
    if (!cJSON_IsObject(m) || !id || !ver || !kind) {
        it->status = BB_PKGI_INVALID;
        snprintf(it->detail, sizeof it->detail, "%.200s: not a package manifest (id, version, kind required)", file);
        goto out;
    }
    cpy(it->id, sizeof it->id, id); cpy(it->version, sizeof it->version, ver); cpy(it->kind, sizeof it->kind, kind);
    if (!id_ok(id) || !bbf_version_package_valid(ver)) {
        it->status = BB_PKGI_INVALID;
        snprintf(it->detail, sizeof it->detail, "invalid package identity %.95s %.47s", id, ver);
        goto out;
    }
    /* the import service looks for <id>-<version>.manifest.json (else manifest.json): the file must carry the identity */
    snprintf(expect, sizeof expect, "%s-%s" MANIFEST_SUFFIX, id, ver);
    if (strcmp(file, expect) && strcmp(file, "manifest.json")) {
        it->status = BB_PKGI_INVALID;
        setd(it->detail, sizeof it->detail, "file %.100s declares %.60s %.40s (expected %.120s)", file, id, ver, expect);
        goto out;
    }
    deps = cJSON_GetObjectItemCaseSensitive(m, "dependencies");
    if (deps && !cJSON_IsArray(deps)) { it->status = BB_PKGI_INVALID; cpy(it->detail, sizeof it->detail, "malformed dependencies"); goto out; }
    cJSON_ArrayForEach(d, deps) {
        const char *di = js(d, "id"), *dv = js(d, "version");
        if (!di || !dv || !bbf_version_range_valid(dv) || it->ndeps >= BB_PKGI_MAX_DEPS) {
            it->status = BB_PKGI_INVALID;
            cpy(it->detail, sizeof it->detail, "malformed dependency");
            goto out;
        }
        cpy(it->dep_id[it->ndeps], sizeof it->dep_id[0], di);
        cpy(it->dep_range[it->ndeps], sizeof it->dep_range[0], dv);
        it->ndeps++;
    }
    snprintf(sp, sizeof sp, "%s.sig", mp);
    if (bbf_read_file(sp, &sb, &sn) != BBF_OK || !sb || memchr(sb, 0, sn) || !(s = cJSON_Parse(sb)) || !js(s, "key_id")) {
        it->status = BB_PKGI_UNSIGNED;
        cpy(it->detail, sizeof it->detail, "no readable signature (.sig) next to the manifest");
        goto out;
    }
    cpy(it->key_id, sizeof it->key_id, js(s, "key_id"));
    arc = cJSON_GetObjectItemCaseSensitive(m, "archive");
    if (cJSON_IsObject(arc)) {
        const cJSON *b = cJSON_GetObjectItemCaseSensitive(arc, "bytes"), *u = cJSON_GetObjectItemCaseSensitive(arc, "unpacked_bytes");
        const char *base;
        if (cJSON_IsNumber(b)) it->archive_bytes = b->valuedouble;
        if (cJSON_IsNumber(u)) it->disk_bytes = u->valuedouble;
        url = js(arc, "url");
        base = url ? strrchr(url, '/') : NULL;
        base = base ? base + 1 : url;
        if (!base || !name_safe(base) || bbf_path_join(ap, sizeof ap, dir, base) != BBF_OK || !bbf_exists(ap)) {
            it->status = BB_PKGI_NO_ARCHIVE;
            snprintf(it->detail, sizeof it->detail, "archive %.180s is not in the folder", base ? base : "?");
            goto out;
        }
    } else if (strcmp(kind, "placeholder")) {
        it->status = BB_PKGI_INVALID;
        cpy(it->detail, sizeof it->detail, "manifest has no archive");
        goto out;
    }
    it->status = BB_PKGI_READY;
out:
    cJSON_Delete(m);
    cJSON_Delete(s);
    bbf_free(mb);
    bbf_free(sb);
}

/* ---- installed state from the registry list */
typedef struct inst { char id[96], ver[48]; int active; } inst;
static int read_installed(const char *list_json, inst *out, int cap, char *test_trust) {
    cJSON *r = list_json ? cJSON_Parse(list_json) : NULL, *p;
    int n = 0;
    *test_trust = 0;
    if (!cJSON_IsObject(r)) { cJSON_Delete(r); return 0; }
    if (js(r, "trust_mode") && !strcmp(js(r, "trust_mode"), "test-fixture")) *test_trust = 1;
    cJSON_ArrayForEach(p, cJSON_GetObjectItemCaseSensitive(r, "packages")) {
        const char *st = js(p, "state");
        if (n >= cap || !js(p, "id") || !js(p, "version") || !st || strcmp(st, "installed")) continue;
        cpy(out[n].id, sizeof out[n].id, js(p, "id"));
        cpy(out[n].ver, sizeof out[n].ver, js(p, "version"));
        out[n].active = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(p, "active"));
        n++;
    }
    cJSON_Delete(r);
    return n;
}

static int usable(int st) { return st == BB_PKGI_READY || st == BB_PKGI_PRESENT; }

int bb_pkgi_plan_build(const char *path, const char *installed_list_json, bb_pkgi_plan *plan) {
    static walk w;   /* large; planner runs on one job at a time */
    inst in[128];
    int nin, i, k, j, changed, focus = -1, done[BB_PKGI_MAX];
    char dir[1024], file[256];
    memset(plan, 0, sizeof *plan);
    memset(&w, 0, sizeof w);
    nin = read_installed(installed_list_json, in, 128, &plan->test_trust);
    if (!path || !path[0]) { plan->scan_rc = BBF_E_ARG; cpy(plan->scan_detail, sizeof plan->scan_detail, "no folder selected"); return plan->scan_rc; }
    cpy(dir, sizeof dir, path);
    { size_t l = strlen(dir); while (l > 1 && (dir[l - 1] == '/' || dir[l - 1] == '\\')) dir[--l] = 0; }
    if (!bbf_exists(dir)) { plan->scan_rc = BBF_E_NOT_FOUND; snprintf(plan->scan_detail, sizeof plan->scan_detail, "%.200s does not exist", dir); return plan->scan_rc; }
    if (is_dir(dir)) {
        walk_dir(&w, dir, BB_PKGI_DEPTH);
    } else {
        /* a file: a manifest (plan it and the siblings it needs) or an archive with its manifest beside it */
        char *slash = strrchr(dir, '/'), *bs = strrchr(dir, '\\');
        if (bs > slash) slash = bs;
        cpy(file, sizeof file, slash ? slash + 1 : dir);
        if (slash) *slash = 0; else cpy(dir, sizeof dir, ".");
        if (ends_with(file, ".zip")) { file[strlen(file) - 4] = 0; strncat(file, MANIFEST_SUFFIX, sizeof file - strlen(file) - 1); }
        if (!ends_with(file, MANIFEST_SUFFIX) && strcmp(file, "manifest.json")) {
            plan->scan_rc = BBF_E_ARG;
            cpy(plan->scan_detail, sizeof plan->scan_detail, "select a package folder or its .manifest.json file");
            return plan->scan_rc;
        }
        walk_dir(&w, dir, 0);
        for (i = 0; i < w.n; i++) if (!strcmp(w.f[i].file, file)) focus = i;
        if (focus < 0 && !strcmp(file, "manifest.json")) { add_found(&w, dir, file); focus = w.n - 1; }
        if (focus < 0) { plan->scan_rc = BBF_E_NOT_FOUND; snprintf(plan->scan_detail, sizeof plan->scan_detail, "%.200s not found", file); return plan->scan_rc; }
    }
    if (!w.n) {
        plan->scan_rc = BBF_E_NOT_FOUND;
        cpy(plan->scan_detail, sizeof plan->scan_detail, "no package manifest (<id>-<version>.manifest.json) in this folder");
        return plan->scan_rc;
    }
    plan->n = w.n;
    for (i = 0; i < w.n; i++) read_item(&plan->items[i], w.f[i].dir, w.f[i].file);
    if (w.overflow) cpy(plan->scan_detail, sizeof plan->scan_detail, "more packages than one import handles; select a smaller folder");

    /* duplicates and conflicts among valid items */
    for (i = 0; i < plan->n; i++) {
        bb_pkgi_item *a = &plan->items[i];
        if (!usable(a->status)) continue;
        for (k = i + 1; k < plan->n; k++) {
            bb_pkgi_item *b = &plan->items[k];
            if (!usable(b->status) || strcmp(a->id, b->id)) continue;
            if (bbf_version_identical(a->version, b->version) && !strcmp(a->manifest_sha256, b->manifest_sha256)) {
                b->status = BB_PKGI_DUPLICATE;
                setd(b->detail, sizeof b->detail, "same package as in %.200s", a->dir);
            } else {
                a->status = b->status = BB_PKGI_CONFLICT;
                setd(a->detail, sizeof a->detail, "%.60s is in the selection more than once (%.40s, %.40s): select one", a->id, a->version, b->version);
                cpy(b->detail, sizeof b->detail, a->detail);
            }
        }
    }
    /* already installed (exact identity) */
    for (i = 0; i < plan->n; i++) {
        bb_pkgi_item *a = &plan->items[i];
        if (a->status != BB_PKGI_READY) continue;
        for (k = 0; k < nin; k++)
            if (!strcmp(in[k].id, a->id) && bbf_version_identical(in[k].ver, a->version)) {
                a->status = BB_PKGI_PRESENT;
                cpy(a->detail, sizeof a->detail, in[k].active ? "already installed and active" : "already installed");
            }
    }
    /* dependencies: an installed ACTIVE version or a usable item of the selection must satisfy each range (fixpoint) */
    do {
        changed = 0;
        for (i = 0; i < plan->n; i++) {
            bb_pkgi_item *a = &plan->items[i];
            if (a->status != BB_PKGI_READY) continue;
            for (j = 0; j < a->ndeps && a->status == BB_PKGI_READY; j++) {
                int ok = 0, refused = -1;
                for (k = 0; k < nin && !ok; k++)
                    if (in[k].active && !strcmp(in[k].id, a->dep_id[j]) && bbf_version_satisfies(in[k].ver, a->dep_range[j])) ok = 1;
                for (k = 0; k < plan->n && !ok; k++) {
                    const bb_pkgi_item *b = &plan->items[k];
                    if (strcmp(b->id, a->dep_id[j]) || !bbf_version_satisfies(b->version, a->dep_range[j])) continue;
                    if (usable(b->status)) ok = 1; else refused = k;
                }
                if (!ok) {
                    a->status = BB_PKGI_MISSING_DEP;
                    if (refused >= 0)
                        setd(a->detail, sizeof a->detail, "needs %.80s %.40s, which cannot be imported (%.60s)", a->dep_id[j], a->dep_range[j],
                                 bb_pkgi_status_name(plan->items[refused].status));
                    else
                        setd(a->detail, sizeof a->detail, "needs %.80s %.40s: install it first or include its folder", a->dep_id[j], a->dep_range[j]);
                    changed = 1;
                }
            }
        }
    } while (changed);
    /* a selected manifest: only it and what it needs */
    if (focus >= 0) {
        int keep[BB_PKGI_MAX];
        memset(keep, 0, sizeof keep);
        keep[focus] = 1;
        do {
            changed = 0;
            for (i = 0; i < plan->n; i++) {
                if (!keep[i]) continue;
                for (j = 0; j < plan->items[i].ndeps; j++)
                    for (k = 0; k < plan->n; k++)
                        if (!keep[k] && usable(plan->items[k].status) && !strcmp(plan->items[k].id, plan->items[i].dep_id[j]) &&
                            bbf_version_satisfies(plan->items[k].version, plan->items[i].dep_range[j])) { keep[k] = 1; changed = 1; }
            }
        } while (changed);
        for (i = 0; i < plan->n; i++)
            if (!keep[i] && plan->items[i].status != BB_PKGI_PRESENT) { plan->items[i].status = BB_PKGI_UNSELECTED; cpy(plan->items[i].detail, sizeof plan->items[i].detail, "not needed by the selected package"); }
    }
    /* order: dependencies first (Kahn over in-selection READY dependencies); what remains is a cycle */
    memset(done, 0, sizeof done);
    for (i = 0; i < plan->n; i++) if (plan->items[i].status != BB_PKGI_READY) done[i] = 1;
    do {
        changed = 0;
        for (i = 0; i < plan->n; i++) {
            const bb_pkgi_item *a = &plan->items[i];
            int ready = 1;
            if (done[i]) continue;
            for (j = 0; j < a->ndeps && ready; j++)
                for (k = 0; k < plan->n; k++)
                    if (k != i && !done[k] && plan->items[k].status == BB_PKGI_READY && !strcmp(plan->items[k].id, a->dep_id[j]) &&
                        bbf_version_satisfies(plan->items[k].version, a->dep_range[j])) { ready = 0; break; }
            if (ready) { plan->order[plan->norder++] = i; done[i] = 1; changed = 1; }
        }
    } while (changed);
    for (i = 0; i < plan->n; i++)
        if (!done[i]) { plan->items[i].status = BB_PKGI_CYCLE; cpy(plan->items[i].detail, sizeof plan->items[i].detail, "dependency cycle in the selection"); }
    for (i = 0; i < plan->n; i++) {
        const bb_pkgi_item *a = &plan->items[i];
        if (a->status == BB_PKGI_READY) {
            plan->nready++;
            if (a->archive_bytes > 0) plan->total_archive += a->archive_bytes;
            if (a->disk_bytes > 0) plan->total_disk += a->disk_bytes;
        } else if (a->status == BB_PKGI_PRESENT) plan->npresent++;
        else if (a->status != BB_PKGI_DUPLICATE && a->status != BB_PKGI_UNSELECTED) plan->nrefused++;
    }
    plan->scan_rc = BBF_OK;
    return BBF_OK;
}
