/* Package manager: signed manifests, catalogue, dependency resolution, resumable download, staging, transactional
 * install/update/rollback/remove and crash recovery. State lives in <packages>/packages.db (SQLite, WAL); files in
 * <packages>/store/<id>/<version>/. A package is *active* only after the SQLite commit that flips the `active`
 * row; everything before that is invisible to the rest of the application and is undone by recovery. */
#include "bbf/bbf_pkg.h"
#include "cJSON.h"
#include "sqlite3.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef BBF_TRUST_ROOT_ID
#define BBF_TRUST_ROOT_ID ""
#endif
#ifndef BBF_TRUST_ROOT_PUB
#define BBF_TRUST_ROOT_PUB ""      /* development builds pass the public half of the CI-generated dev key */
#endif
#ifndef BBF_TRUST_CONTENT_ID
#define BBF_TRUST_CONTENT_ID ""
#endif
#ifndef BBF_TRUST_CONTENT_PUB
#define BBF_TRUST_CONTENT_PUB ""
#endif

#define MAX_KEYS 8
typedef struct trust_key { char id[64], pub[65], allow[128]; } trust_key;
struct bbf_pkgmgr {
    char root[1024], store[1100], downloads[1100], staging[1100], trash[1100], cache[1100];
    sqlite3 *db;
    trust_key keys[MAX_KEYS]; int nkeys;
    cJSON *catalog; char catalog_base[1024];
    int (*is_loaded)(void *, const char *); void *loaded_user;
    char report[4096];
};

const char *bbf_pkg_platform(void) {
#if defined(_WIN32) && (defined(_M_X64) || defined(__x86_64__))
    return "windows-x64";
#elif defined(_WIN32)
    return "windows-arm64";
#elif defined(__aarch64__)
    return "linux-arm64";
#else
    return "linux-x64";
#endif
}

/* ------------------------------------------------------------------ small helpers */
static const char *js(const cJSON *o, const char *k) { const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k); return cJSON_IsString(v) ? v->valuestring : ""; }
static double jn(const cJSON *o, const char *k) { const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k); return cJSON_IsNumber(v) ? v->valuedouble : 0; }
static int exec_sql(bbf_pkgmgr *pm, const char *sql) { char *e = NULL; int rc = sqlite3_exec(pm->db, sql, NULL, NULL, &e); if (rc) { bbf_log(BBF_LOG_ERROR, "pkg", "sql: %s (%s)", e ? e : "?", sql); sqlite3_free(e); } return rc; }
static void rep(bbf_pkgmgr *pm, const char *fmt, const char *a, const char *b) {
    size_t u = strlen(pm->report);
    if (u + 200 < sizeof pm->report) { snprintf(pm->report + u, sizeof pm->report - u, fmt, a, b); strcat(pm->report, "\n"); }
}
static void store_dir(bbf_pkgmgr *pm, const char *id, const char *ver, char *out, size_t cap) {
    char d[1200]; bbf_path_join(d, sizeof d, pm->store, id); bbf_path_join(out, cap, d, ver);
}
bbf_pkg_class bbf_pkg_class_of(const char *kind) {
    if (!strcmp(kind, "native_module") || !strcmp(kind, "asr-runtime") || !strcmp(kind, "media-component") ||
        !strcmp(kind, "director-engine") || !strcmp(kind, "hw-accel") || !strcmp(kind, "runtime")) return BBF_PKG_NATIVE;
    if (!strcmp(kind, "asr-model") || !strcmp(kind, "language-pack") || !strcmp(kind, "semantic-model") ||
        !strcmp(kind, "segmentation-model") || !strcmp(kind, "visual-model")) return BBF_PKG_MODEL;
    if (!strcmp(kind, "3d-asset") || !strcmp(kind, "asset-pack") || !strcmp(kind, "emoji")) return BBF_PKG_ASSET;
    if (!strcmp(kind, "placeholder")) return BBF_PKG_PLACEHOLDER;
    return BBF_PKG_DATA;   /* subtitle-template, font, template-pack, catalogue data */
}
static const char *class_name(bbf_pkg_class c) {
    static const char *n[] = { "data", "model", "asset", "native", "placeholder" };
    return n[c];
}

/* ------------------------------------------------------------------ open / schema / recovery */
static int schema(bbf_pkgmgr *pm) {
    return exec_sql(pm,
        "PRAGMA journal_mode=WAL; PRAGMA synchronous=FULL; PRAGMA foreign_keys=ON;"
        "CREATE TABLE IF NOT EXISTS meta(k TEXT PRIMARY KEY, v TEXT);"
        "CREATE TABLE IF NOT EXISTS installed(id TEXT, version TEXT, class TEXT, kind TEXT, state TEXT, dir TEXT,"
        "  manifest TEXT, source TEXT, installed_at INTEGER, bytes INTEGER, PRIMARY KEY(id, version));"
        "CREATE TABLE IF NOT EXISTS active(id TEXT PRIMARY KEY, version TEXT NOT NULL, previous TEXT, pending TEXT);"
        "CREATE TABLE IF NOT EXISTS pins(project_id TEXT, id TEXT, version TEXT, PRIMARY KEY(project_id, id));"
        "CREATE TABLE IF NOT EXISTS txlog(txid TEXT PRIMARY KEY, op TEXT, id TEXT, version TEXT, state TEXT, staging TEXT, ts INTEGER, detail TEXT);"
        "INSERT OR IGNORE INTO meta VALUES('schema','1');");
}
static int has_installed(bbf_pkgmgr *pm, const char *id, const char *ver) {
    sqlite3_stmt *st; int found = 0;
    sqlite3_prepare_v2(pm->db, "SELECT 1 FROM installed WHERE id=? AND version=? AND state='installed'", -1, &st, NULL);
    sqlite3_bind_text(st, 1, id, -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 2, ver, -1, SQLITE_TRANSIENT);
    found = sqlite3_step(st) == SQLITE_ROW;
    sqlite3_finalize(st);
    return found;
}
static void tx_state(bbf_pkgmgr *pm, const char *txid, const char *state, const char *detail) {
    sqlite3_stmt *st;
    sqlite3_prepare_v2(pm->db, "UPDATE txlog SET state=?, detail=COALESCE(?,detail), ts=? WHERE txid=?", -1, &st, NULL);
    sqlite3_bind_text(st, 1, state, -1, SQLITE_TRANSIENT);
    if (detail) sqlite3_bind_text(st, 2, detail, -1, SQLITE_TRANSIENT); else sqlite3_bind_null(st, 2);
    sqlite3_bind_int64(st, 3, bbf_unix_ms()); sqlite3_bind_text(st, 4, txid, -1, SQLITE_TRANSIENT);
    sqlite3_step(st); sqlite3_finalize(st);
}
typedef struct sweep { bbf_pkgmgr *pm; const char *id; int moved; } sweep;
static void sweep_ver(const char *name, int is_dir, void *u) {
    sweep *s = (sweep *)u;
    if (!is_dir) return;
    if (!has_installed(s->pm, s->id, name)) {
        char d[1300], t[1300], tid[37];
        store_dir(s->pm, s->id, name, d, sizeof d);
        bbf_uuid_v4(tid); bbf_path_join(t, sizeof t, s->pm->trash, tid);
        if (bbf_rename(d, t)) bbf_rmtree(d);
        rep(s->pm, "orphan store dir removed: %s/%s", s->id, name);
        s->moved++;
    }
}
static void sweep_id(const char *name, int is_dir, void *u) {
    sweep *s = (sweep *)u; char d[1200]; sweep inner;
    if (!is_dir) return;
    bbf_path_join(d, sizeof d, s->pm->store, name);
    inner.pm = s->pm; inner.id = name; inner.moved = 0;
    bbf_dir_list(d, sweep_ver, &inner);
}
static void rm_child(const char *name, int is_dir, void *u) {
    const char *dir = (const char *)u; char p[1300]; bbf_path_join(p, sizeof p, dir, name);
    if (is_dir) bbf_rmtree(p); else bbf_remove(p);
}
static void recover(bbf_pkgmgr *pm) {
    sqlite3_stmt *st; sweep s;
    pm->report[0] = 0;
    /* 1. unfinished transactions */
    sqlite3_prepare_v2(pm->db, "SELECT txid, op, id, version, state, staging FROM txlog WHERE state NOT IN ('committed','rolled_back','done')", -1, &st, NULL);
    while (sqlite3_step(st) == SQLITE_ROW) {
        const char *txid = (const char *)sqlite3_column_text(st, 0), *op = (const char *)sqlite3_column_text(st, 1);
        const char *id = (const char *)sqlite3_column_text(st, 2), *ver = (const char *)sqlite3_column_text(st, 3);
        const char *state = (const char *)sqlite3_column_text(st, 4), *stg = (const char *)sqlite3_column_text(st, 5);
        char t[64]; bbf_strlcpy(t, txid, sizeof t);
        if (stg && *stg) bbf_rmtree(stg);
        if (!strcmp(op, "install")) {
            if (!has_installed(pm, id, ver)) {
                char d[1300]; store_dir(pm, id, ver, d, sizeof d);
                if (bbf_exists(d)) bbf_rmtree(d);
                rep(pm, "rolled back interrupted install of %s@%s", id, ver);
            }
            { sqlite3_stmt *u; sqlite3_prepare_v2(pm->db, "UPDATE txlog SET state='rolled_back', detail='recovered at open' WHERE txid=?", -1, &u, NULL);
              sqlite3_bind_text(u, 1, t, -1, SQLITE_TRANSIENT); sqlite3_step(u); sqlite3_finalize(u); }
        } else {
            rep(pm, "completed interrupted %s of %s", op, id);
            (void)state;
            { sqlite3_stmt *u; sqlite3_prepare_v2(pm->db, "UPDATE txlog SET state='done', detail='completed at open' WHERE txid=?", -1, &u, NULL);
              sqlite3_bind_text(u, 1, t, -1, SQLITE_TRANSIENT); sqlite3_step(u); sqlite3_finalize(u); }
        }
    }
    sqlite3_finalize(st);
    /* 2. store dirs without a committed row (crash between rename and commit, or remove after commit) */
    s.pm = pm; s.id = NULL; s.moved = 0;
    bbf_dir_list(pm->store, sweep_id, &s);
    /* 3. staging + trash are always disposable at open */
    bbf_dir_list(pm->staging, rm_child, pm->staging);
    bbf_dir_list(pm->trash, rm_child, pm->trash);
    /* 4. installed rows whose directory vanished are marked broken (shown as missing package, never active) */
    sqlite3_prepare_v2(pm->db, "SELECT id, version, dir FROM installed WHERE state='installed'", -1, &st, NULL);
    while (sqlite3_step(st) == SQLITE_ROW) {
        const char *dir = (const char *)sqlite3_column_text(st, 2);
        if (!bbf_is_dir(dir)) {
            sqlite3_stmt *u; char id[128], ver[64];
            bbf_strlcpy(id, (const char *)sqlite3_column_text(st, 0), sizeof id); bbf_strlcpy(ver, (const char *)sqlite3_column_text(st, 1), sizeof ver);
            sqlite3_prepare_v2(pm->db, "UPDATE installed SET state='broken' WHERE id=? AND version=?", -1, &u, NULL);
            sqlite3_bind_text(u, 1, id, -1, SQLITE_TRANSIENT); sqlite3_bind_text(u, 2, ver, -1, SQLITE_TRANSIENT); sqlite3_step(u); sqlite3_finalize(u);
            rep(pm, "installed files missing, marked broken: %s@%s", id, ver);
        }
    }
    sqlite3_finalize(st);
    if (pm->report[0]) bbf_log(BBF_LOG_WARN, "pkg", "recovery: %s", pm->report);
}

bbf_pkgmgr *bbf_pkg_open(const char *packages_root, bbf_error *err) {
    bbf_pkgmgr *pm = (bbf_pkgmgr *)calloc(1, sizeof *pm); char dbp[1200];
    if (!pm) return NULL;
    bbf_strlcpy(pm->root, packages_root, sizeof pm->root);
    bbf_path_join(pm->store, sizeof pm->store, packages_root, "store");
    bbf_path_join(pm->downloads, sizeof pm->downloads, packages_root, "downloads");
    bbf_path_join(pm->staging, sizeof pm->staging, packages_root, "staging");
    bbf_path_join(pm->trash, sizeof pm->trash, packages_root, "trash");
    bbf_path_join(pm->cache, sizeof pm->cache, packages_root, "catalog-cache");
    bbf_mkdirs(pm->store); bbf_mkdirs(pm->downloads); bbf_mkdirs(pm->staging); bbf_mkdirs(pm->trash); bbf_mkdirs(pm->cache);
    bbf_path_join(dbp, sizeof dbp, packages_root, "packages.db");
    if (sqlite3_open(dbp, &pm->db) != SQLITE_OK || schema(pm)) {
        bbf_err(err, BBF_E_DB, "pkg", "cannot open %s", dbp);
        sqlite3_close(pm->db); free(pm); return NULL;
    }
    sqlite3_busy_timeout(pm->db, 5000);
    if (BBF_TRUST_ROOT_PUB[0]) bbf_pkg_trust_add(pm, BBF_TRUST_ROOT_ID, BBF_TRUST_ROOT_PUB, "native,model,data,asset,placeholder,catalog");
    if (BBF_TRUST_CONTENT_PUB[0]) bbf_pkg_trust_add(pm, BBF_TRUST_CONTENT_ID, BBF_TRUST_CONTENT_PUB, "model,data,asset");
#ifdef BBF_DEV_TRUST
    {   /* development builds only: extra trusted keys from <exe>/trust/dev-trust.json (generated by CI, public keys only) */
        char tp[1200], td[1100]; char *t; cJSON *j; const cJSON *k;
        bbf_path_join(td, sizeof td, bbf_exe_dir(), "trust"); bbf_path_join(tp, sizeof tp, td, "dev-trust.json");
        t = bbf_read_file(tp, NULL); j = t ? cJSON_Parse(t) : NULL;
        cJSON_ArrayForEach(k, (j ? cJSON_GetObjectItemCaseSensitive(j, "keys") : (cJSON *)NULL)) bbf_pkg_trust_add(pm, js(k, "key_id"), js(k, "pub"), js(k, "allow"));
        if (j) bbf_log(BBF_LOG_INFO, "pkg", "development trust store: %d key(s) from %s", pm->nkeys, tp);
        cJSON_Delete(j); free(t);
    }
#endif
    recover(pm);
    return pm;
}
void bbf_pkg_close(bbf_pkgmgr *pm) { if (!pm) return; cJSON_Delete(pm->catalog); sqlite3_close(pm->db); free(pm); }
const char *bbf_pkg_recovery_report(bbf_pkgmgr *pm) { return pm->report; }
void bbf_pkg_set_loaded_query(bbf_pkgmgr *pm, int (*f)(void *, const char *), void *u) { pm->is_loaded = f; pm->loaded_user = u; }
static int loaded(bbf_pkgmgr *pm, const char *id) { return pm->is_loaded && pm->is_loaded(pm->loaded_user, id); }

/* ------------------------------------------------------------------ trust */
int bbf_pkg_trust_add(bbf_pkgmgr *pm, const char *key_id, const char *pub_hex, const char *allow) {
    uint8_t tmp[32];
    if (pm->nkeys >= MAX_KEYS || bbf_hex_decode(pub_hex, tmp, 32)) return BBF_E_ARG;
    bbf_strlcpy(pm->keys[pm->nkeys].id, key_id, 64); bbf_strlcpy(pm->keys[pm->nkeys].pub, pub_hex, 65); bbf_strlcpy(pm->keys[pm->nkeys].allow, allow, 128);
    pm->nkeys++;
    return BBF_OK;
}
int bbf_pkg_trust_count(bbf_pkgmgr *pm) { return pm->nkeys; }
static int allow_has(const char *allow, const char *cls) {
    char b[128]; char *t; bbf_strlcpy(b, allow, sizeof b);
    for (t = strtok(b, ","); t; t = strtok(NULL, ",")) if (!strcmp(t, cls)) return 1;
    return 0;
}
/* sig_json: {"key_id":..,"alg":"ed25519","sig":hex} over the exact bytes */
static int verify_sig(bbf_pkgmgr *pm, const char *data, size_t n, const char *sig_json, const char *cls, char *signer, bbf_error *err) {
    cJSON *s = sig_json ? cJSON_Parse(sig_json) : NULL; int i, rc;
    if (!s) return bbf_err(err, BBF_E_VERIFY, "pkg", "missing or malformed signature");
    if (strcmp(js(s, "alg"), "ed25519")) { cJSON_Delete(s); return bbf_err(err, BBF_E_VERIFY, "pkg", "unsupported signature algorithm"); }
    for (i = 0; i < pm->nkeys; i++) if (!strcmp(pm->keys[i].id, js(s, "key_id"))) break;
    if (i == pm->nkeys) { rc = bbf_err(err, BBF_E_UNTRUSTED, "pkg", "signer \"%s\" is not in the trust store", js(s, "key_id")); cJSON_Delete(s); return rc; }
    if (bbf_ed25519_verify(pm->keys[i].pub, data, n, js(s, "sig"))) { cJSON_Delete(s); return bbf_err(err, BBF_E_VERIFY, "pkg", "signature does not verify (content modified?)"); }
    if (!allow_has(pm->keys[i].allow, cls)) { rc = bbf_err(err, BBF_E_UNTRUSTED, "pkg", "key \"%s\" may not sign %s packages", pm->keys[i].id, cls); cJSON_Delete(s); return rc; }
    if (signer) bbf_strlcpy(signer, pm->keys[i].id, 64);
    cJSON_Delete(s);
    return BBF_OK;
}

/* ------------------------------------------------------------------ manifest validation */
static int list_has(const cJSON *arr, const char *v) {
    const cJSON *e;
    if (!cJSON_IsArray(arr)) return 0;
    cJSON_ArrayForEach(e, arr) if (cJSON_IsString(e) && (!strcmp(e->valuestring, v) || !strcmp(e->valuestring, "any"))) return 1;
    return 0;
}
static int validate_manifest(const cJSON *m, bbf_error *err) {
    const cJSON *files, *f, *api, *payload; const char *kind = js(m, "kind"); bbf_pkg_class cls; int nfiles = 0;
    if (strcmp(js(m, "schema"), "blueberry.package/1")) return bbf_err(err, BBF_E_FORMAT, "pkg", "unknown manifest schema \"%s\"", js(m, "schema"));
    if (!*js(m, "id") || strspn(js(m, "id"), "abcdefghijklmnopqrstuvwxyz0123456789.-_") != strlen(js(m, "id")) || strlen(js(m, "id")) > 100)
        return bbf_err(err, BBF_E_FORMAT, "pkg", "invalid package id \"%s\"", js(m, "id"));
    if (!bbf_version_valid(js(m, "version"))) return bbf_err(err, BBF_E_FORMAT, "pkg", "%s: invalid version \"%s\"", js(m, "id"), js(m, "version"));
    if (!*kind) return bbf_err(err, BBF_E_FORMAT, "pkg", "%s: missing kind", js(m, "id"));
    cls = bbf_pkg_class_of(kind);
    if (!list_has(cJSON_GetObjectItemCaseSensitive(m, "platforms"), bbf_pkg_platform()))
        return bbf_err(err, BBF_E_INCOMPATIBLE, "pkg", "%s@%s does not support %s", js(m, "id"), js(m, "version"), bbf_pkg_platform());
    api = cJSON_GetObjectItemCaseSensitive(m, "core_api");
    if (!cJSON_IsObject(api) || jn(api, "min") > BBF_CORE_API_VERSION || (jn(api, "max") > 0 && jn(api, "max") < BBF_CORE_API_VERSION))
        return bbf_err(err, BBF_E_INCOMPATIBLE, "pkg", "%s needs core API %g..%g, this core is %d", js(m, "id"), jn(api, "min"), jn(api, "max"), BBF_CORE_API_VERSION);
    files = cJSON_GetObjectItemCaseSensitive(m, "files");
    if (cls != BBF_PKG_PLACEHOLDER && !cJSON_IsArray(files)) return bbf_err(err, BBF_E_FORMAT, "pkg", "%s: missing file inventory", js(m, "id"));
    cJSON_ArrayForEach(f, files) {
        if (!bbf_path_component_safe(js(f, "path"))) return bbf_err(err, BBF_E_UNSAFE, "pkg", "%s: unsafe inventory path \"%s\"", js(m, "id"), js(f, "path"));
        if (strlen(js(f, "sha256")) != 64) return bbf_err(err, BBF_E_FORMAT, "pkg", "%s: inventory entry without sha256", js(m, "id"));
        if (cls != BBF_PKG_NATIVE && bbf_is_executable_content(js(f, "path"), NULL, 0))
            return bbf_err(err, BBF_E_UNSAFE, "pkg", "%s: %s package lists executable file %s", js(m, "id"), class_name(cls), js(f, "path"));
        nfiles++;
    }
    if (cJSON_GetObjectItemCaseSensitive(m, "entry") && cls != BBF_PKG_NATIVE)
        return bbf_err(err, BBF_E_UNSAFE, "pkg", "%s: only approved native packages may declare an entry point", js(m, "id"));
    if (cls == BBF_PKG_NATIVE) {
        const cJSON *e = cJSON_GetObjectItemCaseSensitive(m, "entry"); int found = 0;
        if (e && *js(e, "native")) { cJSON_ArrayForEach(f, files) if (!strcmp(js(f, "path"), js(e, "native"))) found = 1;
            if (!found) return bbf_err(err, BBF_E_FORMAT, "pkg", "%s: entry %s not in inventory", js(m, "id"), js(e, "native")); }
    }
    payload = cJSON_GetObjectItemCaseSensitive(m, "payload");
    if (cls != BBF_PKG_PLACEHOLDER && (!cJSON_IsObject(payload) || (strcmp(js(payload, "type"), "zip") && strcmp(js(payload, "type"), "files"))))
        return bbf_err(err, BBF_E_FORMAT, "pkg", "%s: payload must be zip or files", js(m, "id"));
    (void)nfiles;
    return BBF_OK;
}

/* ------------------------------------------------------------------ catalogue */
static void url_dir(const char *url, char *out, size_t cap) {
    const char *s = strrchr(url, '/'); const char *b = strrchr(url, '\\');
    if (b > s) s = b;
    if (s) snprintf(out, cap, "%.*s", (int)(s - url), url); else bbf_strlcpy(out, ".", cap);
}
static void url_join(const char *base, const char *rel, char *out, size_t cap) {
    if (!strncmp(rel, "http://", 7) || rel[0] == '/' || (rel[0] && rel[1] == ':')) { bbf_strlcpy(out, rel, cap); return; }
    if (!strncmp(base, "http://", 7)) snprintf(out, cap, "%s/%s", base, rel);
    else bbf_path_join(out, cap, base, rel);
}
static int load_catalog_bytes(bbf_pkgmgr *pm, const char *data, size_t n, const char *sig, int check_serial, bbf_error *err) {
    cJSON *c; int rc; char cur[64] = "0";
    if ((rc = verify_sig(pm, data, n, sig, "catalog", NULL, err))) return rc;
    c = cJSON_ParseWithLength(data, n);
    if (!c || strcmp(js(c, "schema"), "blueberry.catalog/1")) { cJSON_Delete(c); return bbf_err(err, BBF_E_FORMAT, "pkg", "not a blueberry catalogue"); }
    if (check_serial) {
        sqlite3_stmt *st;
        sqlite3_prepare_v2(pm->db, "SELECT v FROM meta WHERE k='catalog_serial'", -1, &st, NULL);
        if (sqlite3_step(st) == SQLITE_ROW) bbf_strlcpy(cur, (const char *)sqlite3_column_text(st, 0), sizeof cur);
        sqlite3_finalize(st);
        if (jn(c, "serial") < atof(cur)) { double sv = jn(c, "serial"); cJSON_Delete(c); return bbf_err(err, BBF_E_VERIFY, "pkg", "catalogue serial %g is older than %s (replay/rollback refused)", sv, cur); }
    }
    cJSON_Delete(pm->catalog); pm->catalog = c;
    return BBF_OK;
}
int bbf_pkg_catalog_fetch(bbf_pkgmgr *pm, const char *url, bbf_error *err) {
    char sigurl[1100], p[1200], q[1200], ser[64]; size_t n = 0, sn = 0; char *data, *sig; int rc; sqlite3_stmt *st;
    data = bbf_http_get_small(url, 8u << 20, &n, err);
    if (!data) return err ? err->code : BBF_E_NETWORK;
    snprintf(sigurl, sizeof sigurl, "%s.sig", url);
    sig = bbf_http_get_small(sigurl, 4096, &sn, err);
    rc = load_catalog_bytes(pm, data, n, sig, 1, err);
    if (!rc) {
        url_dir(url, pm->catalog_base, sizeof pm->catalog_base);
        bbf_path_join(p, sizeof p, pm->cache, "catalog.json"); bbf_path_join(q, sizeof q, pm->cache, "catalog.json.sig");
        bbf_write_file_atomic(p, data, n); if (sig) bbf_write_file_atomic(q, sig, sn);
        bbf_path_join(p, sizeof p, pm->cache, "base.txt"); bbf_write_file_atomic(p, pm->catalog_base, strlen(pm->catalog_base));
        snprintf(ser, sizeof ser, "%.0f", jn(pm->catalog, "serial"));
        sqlite3_prepare_v2(pm->db, "INSERT OR REPLACE INTO meta VALUES('catalog_serial', ?)", -1, &st, NULL);
        sqlite3_bind_text(st, 1, ser, -1, SQLITE_TRANSIENT); sqlite3_step(st); sqlite3_finalize(st);
    }
    free(data); free(sig);
    return rc;
}
int bbf_pkg_catalog_load_cached(bbf_pkgmgr *pm, bbf_error *err) {
    char p[1200], q[1200], b[1200]; size_t n = 0; char *data, *sig, *base; int rc;
    bbf_path_join(p, sizeof p, pm->cache, "catalog.json"); bbf_path_join(q, sizeof q, pm->cache, "catalog.json.sig"); bbf_path_join(b, sizeof b, pm->cache, "base.txt");
    data = bbf_read_file(p, &n);
    if (!data) return bbf_err(err, BBF_E_NOT_FOUND, "pkg", "no cached catalogue");
    sig = bbf_read_file(q, NULL); base = bbf_read_file(b, NULL);
    rc = load_catalog_bytes(pm, data, n, sig, 0, err);
    if (!rc && base) bbf_strlcpy(pm->catalog_base, base, sizeof pm->catalog_base);
    free(data); free(sig); free(base);
    return rc;
}
static const cJSON *cat_pkgs(bbf_pkgmgr *pm) { return pm->catalog ? cJSON_GetObjectItemCaseSensitive(pm->catalog, "packages") : NULL; }
int bbf_pkg_catalog_count(bbf_pkgmgr *pm) { return cJSON_GetArraySize(cat_pkgs(pm)); }
int bbf_pkg_catalog_entry(bbf_pkgmgr *pm, int i, char *id, char *version, char *kind, char *title, size_t tcap, uint64_t *bytes) {
    const cJSON *e = cJSON_GetArrayItem(cat_pkgs(pm), i), *t;
    if (!e) return BBF_E_NOT_FOUND;
    if (id) bbf_strlcpy(id, js(e, "id"), 128);
    if (version) bbf_strlcpy(version, js(e, "version"), 64);
    if (kind) bbf_strlcpy(kind, js(e, "kind"), 64);
    t = cJSON_GetObjectItemCaseSensitive(e, "title");
    if (title) bbf_strlcpy(title, t ? js(t, bbf_l10n_get() == BBF_LOCALE_FA ? "fa" : "en") : js(e, "id"), tcap);
    if (bytes) *bytes = (uint64_t)jn(e, "download_bytes");
    return BBF_OK;
}
/* highest catalogue version of id satisfying constraint (and platform, from the entry's platforms list) */
static const cJSON *cat_best(bbf_pkgmgr *pm, const char *id, const char *constraint) {
    const cJSON *e, *best = NULL;
    cJSON_ArrayForEach(e, cat_pkgs(pm)) {
        if (strcmp(js(e, "id"), id)) continue;
        if (!bbf_version_satisfies(js(e, "version"), constraint)) continue;
        if (cJSON_GetObjectItemCaseSensitive(e, "platforms") && !list_has(cJSON_GetObjectItemCaseSensitive(e, "platforms"), bbf_pkg_platform())) continue;
        if (!best || bbf_version_cmp(js(e, "version"), js(best, "version")) > 0) best = e;
    }
    return best;
}

/* ------------------------------------------------------------------ installed queries */
int bbf_pkg_active(bbf_pkgmgr *pm, const char *id, char *version, size_t vcap, char *dir, size_t dcap) {
    sqlite3_stmt *st; int ok = 0;
    sqlite3_prepare_v2(pm->db, "SELECT a.version, i.dir FROM active a JOIN installed i ON i.id=a.id AND i.version=a.version WHERE a.id=? AND i.state='installed'", -1, &st, NULL);
    sqlite3_bind_text(st, 1, id, -1, SQLITE_TRANSIENT);
    if (sqlite3_step(st) == SQLITE_ROW) {
        if (version) bbf_strlcpy(version, (const char *)sqlite3_column_text(st, 0), vcap);
        if (dir) bbf_strlcpy(dir, (const char *)sqlite3_column_text(st, 1), dcap);
        ok = 1;
    }
    sqlite3_finalize(st);
    return ok;
}
int bbf_pkg_installed_version(bbf_pkgmgr *pm, const char *id, const char *version, char *dir, size_t dcap) {
    sqlite3_stmt *st; int ok = 0;
    sqlite3_prepare_v2(pm->db, "SELECT dir FROM installed WHERE id=? AND version=? AND state='installed'", -1, &st, NULL);
    sqlite3_bind_text(st, 1, id, -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 2, version, -1, SQLITE_TRANSIENT);
    if (sqlite3_step(st) == SQLITE_ROW) { if (dir) bbf_strlcpy(dir, (const char *)sqlite3_column_text(st, 0), dcap); ok = 1; }
    sqlite3_finalize(st);
    return ok;
}
static char *manifest_of(bbf_pkgmgr *pm, const char *id, const char *ver) {
    sqlite3_stmt *st; char *r = NULL;
    sqlite3_prepare_v2(pm->db, ver ? "SELECT manifest FROM installed WHERE id=? AND version=?" :
                       "SELECT i.manifest FROM active a JOIN installed i ON i.id=a.id AND i.version=a.version WHERE a.id=?", -1, &st, NULL);
    sqlite3_bind_text(st, 1, id, -1, SQLITE_TRANSIENT);
    if (ver) sqlite3_bind_text(st, 2, ver, -1, SQLITE_TRANSIENT);
    if (sqlite3_step(st) == SQLITE_ROW) r = bbf_strdup((const char *)sqlite3_column_text(st, 0));
    sqlite3_finalize(st);
    return r;
}
char *bbf_pkg_manifest(bbf_pkgmgr *pm, const char *id) { return manifest_of(pm, id, NULL); }
int bbf_pkg_provider(bbf_pkgmgr *pm, const char *cap, char *id, size_t icap) {
    sqlite3_stmt *st; int ok = 0;
    sqlite3_prepare_v2(pm->db, "SELECT a.id, i.manifest FROM active a JOIN installed i ON i.id=a.id AND i.version=a.version WHERE i.state='installed'", -1, &st, NULL);
    while (!ok && sqlite3_step(st) == SQLITE_ROW) {
        cJSON *m = cJSON_Parse((const char *)sqlite3_column_text(st, 1));
        if (m && list_has(cJSON_GetObjectItemCaseSensitive(m, "provides"), cap)) { bbf_strlcpy(id, (const char *)sqlite3_column_text(st, 0), icap); ok = 1; }
        cJSON_Delete(m);
    }
    sqlite3_finalize(st);
    return ok;
}
char *bbf_pkg_list_json(bbf_pkgmgr *pm) {
    sqlite3_stmt *st; cJSON *arr = cJSON_CreateArray(); char *out;
    sqlite3_prepare_v2(pm->db, "SELECT i.id, i.version, i.class, i.kind, i.state, i.bytes, i.source, (a.version=i.version) AS act, a.pending,"
                       " (SELECT COUNT(*) FROM pins p WHERE p.id=i.id AND p.version=i.version) FROM installed i LEFT JOIN active a ON a.id=i.id ORDER BY i.id, i.version", -1, &st, NULL);
    while (sqlite3_step(st) == SQLITE_ROW) {
        cJSON *o = cJSON_CreateObject();
        cJSON_AddStringToObject(o, "id", (const char *)sqlite3_column_text(st, 0));
        cJSON_AddStringToObject(o, "version", (const char *)sqlite3_column_text(st, 1));
        cJSON_AddStringToObject(o, "class", (const char *)sqlite3_column_text(st, 2));
        cJSON_AddStringToObject(o, "kind", (const char *)sqlite3_column_text(st, 3));
        cJSON_AddStringToObject(o, "state", (const char *)sqlite3_column_text(st, 4));
        cJSON_AddNumberToObject(o, "bytes", (double)sqlite3_column_int64(st, 5));
        cJSON_AddStringToObject(o, "source", sqlite3_column_text(st, 6) ? (const char *)sqlite3_column_text(st, 6) : "");
        cJSON_AddBoolToObject(o, "active", sqlite3_column_int(st, 7));
        if (sqlite3_column_text(st, 8)) cJSON_AddStringToObject(o, "pending_activation", (const char *)sqlite3_column_text(st, 8));
        cJSON_AddNumberToObject(o, "pins", sqlite3_column_int(st, 9));
        cJSON_AddBoolToObject(o, "loaded", loaded(pm, (const char *)sqlite3_column_text(st, 0)));
        cJSON_AddItemToArray(arr, o);
    }
    sqlite3_finalize(st);
    out = cJSON_PrintUnformatted(arr); cJSON_Delete(arr);
    return out;
}

/* ------------------------------------------------------------------ resolution */
typedef struct plan { char items[64][192]; int n; char stack[32][128]; int depth; } plan;
static int plan_has(const plan *p, const char *id) { int i; size_t l = strlen(id); for (i = 0; i < p->n; i++) if (!strncmp(p->items[i], id, l) && p->items[i][l] == '@') return 1; return 0; }
static int resolve(bbf_pkgmgr *pm, const char *id, const char *constraint, plan *p, bbf_error *err) {
    const cJSON *e, *deps, *d; char iv[64]; int i, rc; char path[1024] = "";
    for (i = 0; i < p->depth; i++) if (!strcmp(p->stack[i], id)) {
        int k; for (k = i; k < p->depth; k++) { strcat(path, p->stack[k]); strcat(path, " -> "); }
        strcat(path, id);
        return bbf_err(err, BBF_E_DEPENDENCY, "pkg", "dependency cycle: %s", path);
    }
    if (plan_has(p, id)) return BBF_OK;
    if (bbf_pkg_active(pm, id, iv, sizeof iv, NULL, 0) && bbf_version_satisfies(iv, constraint)) {
        /* installed version satisfies: keep it unless a newer satisfying catalogue version exists and the caller asked for this id */
        if (p->depth > 0) return BBF_OK;
        e = cat_best(pm, id, constraint);
        if (!e || bbf_version_cmp(js(e, "version"), iv) <= 0) return BBF_OK;
    }
    e = cat_best(pm, id, constraint);
    if (!e) {
        int any = 0; const cJSON *x;
        cJSON_ArrayForEach(x, cat_pkgs(pm)) if (!strcmp(js(x, "id"), id)) any = 1;
        return bbf_err(err, any ? BBF_E_INCOMPATIBLE : BBF_E_DEPENDENCY, "pkg", any ? "no version of %s satisfies \"%s\" on %s" : "missing dependency %s (%s): not in catalogue",
                       id, constraint && *constraint ? constraint : "*", bbf_pkg_platform());
    }
    if (p->depth >= 32 || p->n >= 64) return bbf_err(err, BBF_E_DEPENDENCY, "pkg", "dependency graph too deep");
    bbf_strlcpy(p->stack[p->depth++], id, 128);
    deps = cJSON_GetObjectItemCaseSensitive(e, "dependencies");
    cJSON_ArrayForEach(d, deps) {
        if ((rc = resolve(pm, js(d, "id"), js(d, "version"), p, err))) { p->depth--; return rc; }
    }
    p->depth--;
    snprintf(p->items[p->n++], 192, "%s@%s", id, js(e, "version"));
    return BBF_OK;
}
int bbf_pkg_plan(bbf_pkgmgr *pm, const char *id, const char *constraint, char **plan_json, bbf_error *err) {
    plan *p = (plan *)calloc(1, sizeof *p); int rc, i; cJSON *a;
    if (!pm->catalog) { free(p); return bbf_err(err, BBF_E_STATE, "pkg", "no catalogue loaded"); }
    rc = resolve(pm, id, constraint, p, err);
    if (!rc && plan_json) {
        a = cJSON_CreateArray();
        for (i = 0; i < p->n; i++) cJSON_AddItemToArray(a, cJSON_CreateString(p->items[i]));
        *plan_json = cJSON_PrintUnformatted(a); cJSON_Delete(a);
    }
    free(p);
    return rc;
}

/* ------------------------------------------------------------------ install core */
static int verify_inventory(const cJSON *m, const char *dir, int exact, bbf_error *err) {
    const cJSON *f; int n = 0;
    cJSON_ArrayForEach(f, cJSON_GetObjectItemCaseSensitive(m, "files")) {
        char p[1400], hex[65]; uint64_t b = 0;
        bbf_path_join(p, sizeof p, dir, js(f, "path"));
        if (bbf_sha256_file(p, hex, &b)) return bbf_err(err, BBF_E_VERIFY, "pkg", "inventory file missing: %s", js(f, "path"));
        if (strcmp(hex, js(f, "sha256"))) return bbf_err(err, BBF_E_VERIFY, "pkg", "checksum mismatch: %s", js(f, "path"));
        n++;
    }
    if (exact) {
        uint64_t total = bbf_tree_bytes(dir), listed = 0;
        cJSON_ArrayForEach(f, cJSON_GetObjectItemCaseSensitive(m, "files")) listed += (uint64_t)jn(f, "bytes");
        if (total != listed) return bbf_err(err, BBF_E_UNSAFE, "pkg", "payload contains files that are not in the signed inventory (%llu vs %llu bytes)", (unsigned long long)total, (unsigned long long)listed);
    }
    (void)n;
    return BBF_OK;
}
/* fetch one payload object (url relative to base) into downloads/<sha>; resumable; verifies hash */
static int fetch_blob(bbf_pkgmgr *pm, const char *base, const char *url, const char *sha, uint64_t bytes, const bbf_progress *pr, char *out, size_t cap, bbf_error *err) {
    char full[1200], part[1300], hex[65]; int rc, attempt;
    bbf_path_join(out, cap, pm->downloads, sha);
    if (bbf_exists(out)) {
        if (!bbf_sha256_file(out, hex, NULL) && !strcmp(hex, sha)) return BBF_OK;
        bbf_remove(out);
    }
    url_join(base, url, full, sizeof full);
    snprintf(part, sizeof part, "%s.part", out);
    if (strncmp(full, "http://", 7)) {           /* local file source (offline import / file catalogue) */
        if (bbf_copy_file(full, part)) return bbf_err(err, BBF_E_NOT_FOUND, "pkg", "payload not found: %s", full);
    } else {
        for (attempt = 0; attempt < 3; attempt++) {
            bbf_error e2; bbf_err_clear(&e2);
            rc = bbf_http_download(full, part, 1, pr, NULL, &e2);
            if (rc == BBF_OK) break;
            if (rc == BBF_CANCELLED) { if (err) *err = e2; return rc; }
            bbf_log(BBF_LOG_WARN, "pkg", "download attempt %d: %s", attempt + 1, e2.message);
            if (rc != BBF_E_INTERRUPTED) { if (err) *err = e2; return rc; }
            if (err) *err = e2;
            if (getenv("BBF_NO_AUTO_RESUME")) return rc;   /* test hook: leave the .part for a later resume */
        }
        if (rc) return rc;
    }
    if (bbf_sha256_file(part, hex, NULL) || strcmp(hex, sha)) {
        bbf_remove(part);
        return bbf_err(err, BBF_E_VERIFY, "pkg", "SHA-256 mismatch for %s (got %.12s..., want %.12s...)", url, hex, sha);
    }
    if (bytes && (uint64_t)bbf_file_size(part) != bytes) { bbf_remove(part); return bbf_err(err, BBF_E_VERIFY, "pkg", "size mismatch for %s", url); }
    return bbf_rename(part, out) ? bbf_err(err, BBF_E_IO, "pkg", "rename failed") : BBF_OK;
}
/* derived compatibility views generated at install time from typed manifest extensions */
static void write_views(const cJSON *m, const char *dir) {
    const cJSON *asr = cJSON_GetObjectItemCaseSensitive(m, "asr_pack");
    if (cJSON_IsObject(asr)) {      /* PR #7 bb_pack.c reads <dir>/bbpack.json with state=installed */
        cJSON *v = cJSON_Duplicate(asr, 1); char p[1300]; char *s;
        cJSON_AddStringToObject(v, "state", "installed");
        cJSON_AddStringToObject(v, "install_source", "bbf");
        bbf_path_join(p, sizeof p, dir, "bbpack.json");
        s = cJSON_Print(v); bbf_write_file(p, s, strlen(s)); free(s); cJSON_Delete(v);
    }
}
static int install_from_manifest(bbf_pkgmgr *pm, const char *mbytes, size_t mlen, const char *sig, const char *base, const char *source, const bbf_progress *pr, bbf_error *err) {
    cJSON *m = cJSON_ParseWithLength(mbytes, mlen); const cJSON *payload; char signer[64] = "", txid[37], stage[1200], final[1300], parent[1200];
    char id[128], ver[64], prev[64] = ""; bbf_pkg_class cls; int rc; sqlite3_stmt *st; uint64_t bytes;
    bbf_extract_limits lim = { 4ull << 30, 2ull << 30, 20000, 200 };
    if (!m) return bbf_err(err, BBF_E_FORMAT, "pkg", "manifest is not JSON");
    if ((rc = validate_manifest(m, err))) { cJSON_Delete(m); return rc; }
    bbf_strlcpy(id, js(m, "id"), sizeof id); bbf_strlcpy(ver, js(m, "version"), sizeof ver);
    cls = bbf_pkg_class_of(js(m, "kind"));
    if ((rc = verify_sig(pm, mbytes, mlen, sig, class_name(cls), signer, err))) { cJSON_Delete(m); return rc; }
    if (has_installed(pm, id, ver)) {   /* already there: just (re)activate if not active */
        char av[64] = "";
        if (!bbf_pkg_active(pm, id, av, sizeof av, NULL, 0) || bbf_version_cmp(av, ver) < 0) {
            sqlite3_prepare_v2(pm->db, "INSERT INTO active(id,version,previous) VALUES(?,?,NULL) ON CONFLICT(id) DO UPDATE SET previous=active.version, version=excluded.version", -1, &st, NULL);
            sqlite3_bind_text(st, 1, id, -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 2, ver, -1, SQLITE_TRANSIENT); sqlite3_step(st); sqlite3_finalize(st);
        }
        cJSON_Delete(m); return BBF_OK;
    }
    bbf_uuid_v4(txid);
    bbf_path_join(stage, sizeof stage, pm->staging, txid);
    sqlite3_prepare_v2(pm->db, "INSERT INTO txlog VALUES(?, 'install', ?, ?, 'begin', ?, ?, ?)", -1, &st, NULL);
    sqlite3_bind_text(st, 1, txid, -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 2, id, -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 3, ver, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 4, stage, -1, SQLITE_TRANSIENT); sqlite3_bind_int64(st, 5, bbf_unix_ms()); sqlite3_bind_text(st, 6, source, -1, SQLITE_TRANSIENT);
    sqlite3_step(st); sqlite3_finalize(st);
    bbf_mkdirs(stage);
    payload = cJSON_GetObjectItemCaseSensitive(m, "payload");
    if (cls != BBF_PKG_PLACEHOLDER) {
        if (!strcmp(js(payload, "type"), "zip")) {
            char blob[1300];
            if (pr && pr->report) pr->report(pr->user, 0, "download");
            if ((rc = fetch_blob(pm, base, js(payload, "url"), js(payload, "sha256"), (uint64_t)jn(payload, "bytes"), pr, blob, sizeof blob, err))) goto fail;
            if (pr && pr->report) pr->report(pr->user, 0.7, "extract");
            if ((rc = bbf_extract_zip_safe(blob, stage, &lim, cls == BBF_PKG_NATIVE, err))) goto fail;
            bbf_crash_point("pkg.install.extracted");
        } else {
            const cJSON *f;
            cJSON_ArrayForEach(f, cJSON_GetObjectItemCaseSensitive(payload, "files")) {
                char blob[1300], dst[1400], d2[1400]; char *s;
                if (!bbf_path_component_safe(js(f, "path"))) { rc = bbf_err(err, BBF_E_UNSAFE, "pkg", "unsafe payload path"); goto fail; }
                if (pr && pr->report) pr->report(pr->user, 0, js(f, "path"));
                if ((rc = fetch_blob(pm, base, js(f, "url"), js(f, "sha256"), (uint64_t)jn(f, "bytes"), pr, blob, sizeof blob, err))) goto fail;
                bbf_path_join(dst, sizeof dst, stage, js(f, "path"));
                bbf_strlcpy(d2, dst, sizeof d2); s = strrchr(d2, '/'); { char *s2 = strrchr(d2, '\\'); if (s2 > s) s = s2; } if (s) { *s = 0; bbf_mkdirs(d2); }
                if (bbf_copy_file(blob, dst)) { rc = bbf_err(err, BBF_E_IO, "pkg", "copy failed"); goto fail; }
            }
        }
        if (pr && pr->report) pr->report(pr->user, 0.85, "verify");
        if ((rc = verify_inventory(m, stage, 1, err))) goto fail;
    }
    { char p[1300]; bbf_path_join(p, sizeof p, stage, "manifest.json"); bbf_write_file(p, mbytes, mlen);
      bbf_path_join(p, sizeof p, stage, "manifest.json.sig"); bbf_write_file(p, sig, strlen(sig)); }
    write_views(m, stage);
    bytes = bbf_tree_bytes(stage);
    tx_state(pm, txid, "staged", NULL);
    bbf_crash_point("pkg.install.staged");
    bbf_path_join(parent, sizeof parent, pm->store, id); bbf_mkdirs(parent);
    store_dir(pm, id, ver, final, sizeof final);
    if (bbf_exists(final)) bbf_rmtree(final);    /* leftover from an earlier crash (no committed row) */
    if (bbf_rename(stage, final)) { rc = bbf_err(err, BBF_E_IO, "pkg", "cannot move staged package into the store"); goto fail; }
    tx_state(pm, txid, "moved", NULL);
    bbf_crash_point("pkg.install.moved");
    /* commit: one SQLite transaction makes the package installed and (unless loaded) active */
    exec_sql(pm, "BEGIN IMMEDIATE");
    sqlite3_prepare_v2(pm->db, "INSERT INTO installed VALUES(?,?,?,?, 'installed', ?, ?, ?, ?, ?)", -1, &st, NULL);
    sqlite3_bind_text(st, 1, id, -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 2, ver, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 3, class_name(cls), -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 4, js(m, "kind"), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 5, final, -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 6, mbytes, (int)mlen, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 7, source, -1, SQLITE_TRANSIENT); sqlite3_bind_int64(st, 8, bbf_unix_ms()); sqlite3_bind_int64(st, 9, (sqlite3_int64)bytes);
    rc = sqlite3_step(st) == SQLITE_DONE ? 0 : -1; sqlite3_finalize(st);
    bbf_pkg_active(pm, id, prev, sizeof prev, NULL, 0);
    if (prev[0] && bbf_version_cmp(prev, ver) > 0) {
        /* installing an older version side by side (e.g. pinned by a project): keep the newer one active */
    } else if (prev[0] && loaded(pm, id)) {
        sqlite3_prepare_v2(pm->db, "UPDATE active SET pending=? WHERE id=?", -1, &st, NULL);
        sqlite3_bind_text(st, 1, ver, -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 2, id, -1, SQLITE_TRANSIENT); sqlite3_step(st); sqlite3_finalize(st);
        bbf_log(BBF_LOG_INFO, "pkg", "%s is loaded: %s installed side by side, activation deferred until unload", id, ver);
    } else {
        sqlite3_prepare_v2(pm->db, "INSERT INTO active(id,version,previous) VALUES(?,?,NULL) ON CONFLICT(id) DO UPDATE SET previous=active.version, version=excluded.version, pending=NULL", -1, &st, NULL);
        sqlite3_bind_text(st, 1, id, -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 2, ver, -1, SQLITE_TRANSIENT); sqlite3_step(st); sqlite3_finalize(st);
    }
    tx_state(pm, txid, "committed", NULL);
    if (rc || exec_sql(pm, "COMMIT")) { exec_sql(pm, "ROLLBACK"); rc = bbf_err(err, BBF_E_DB, "pkg", "commit failed"); goto fail; }
    bbf_crash_point("pkg.install.committed");
    bbf_log(BBF_LOG_INFO, "pkg", "installed %s@%s (%s, signed by %s, %llu bytes)", id, ver, class_name(cls), signer, (unsigned long long)bytes);
    cJSON_Delete(m);
    return BBF_OK;
fail:
    bbf_rmtree(stage);
    tx_state(pm, txid, "rolled_back", err ? err->message : "failed");
    bbf_log(BBF_LOG_WARN, "pkg", "install of %s@%s rolled back: %s", id, ver, err ? err->message : "");
    cJSON_Delete(m);
    return rc ? rc : BBF_E_INTERNAL;
}

int bbf_pkg_install(bbf_pkgmgr *pm, const char *id, const char *constraint, const bbf_progress *pr, bbf_error *err) {
    plan *p = (plan *)calloc(1, sizeof *p); int rc, i;
    if (!pm->catalog) { free(p); return bbf_err(err, BBF_E_STATE, "pkg", "no catalogue loaded"); }
    if ((rc = resolve(pm, id, constraint, p, err))) { free(p); return rc; }
    for (i = 0; i < p->n && !rc; i++) {
        char pid[128], pver[64], murl[1200], surl[1300]; const cJSON *e, *x = NULL; char *mb, *sb; size_t ml = 0; char mhex[65];
        char *at = strrchr(p->items[i], '@');
        snprintf(pid, sizeof pid, "%.*s", (int)(at - p->items[i]), p->items[i]); bbf_strlcpy(pver, at + 1, sizeof pver);
        cJSON_ArrayForEach(e, cat_pkgs(pm)) if (!strcmp(js(e, "id"), pid) && !strcmp(js(e, "version"), pver)) x = e;
        url_join(pm->catalog_base, js(x, "manifest"), murl, sizeof murl);
        snprintf(surl, sizeof surl, "%s.sig", murl);
        mb = bbf_http_get_small(murl, 1u << 20, &ml, err);
        sb = mb ? bbf_http_get_small(surl, 4096, NULL, err) : NULL;
        if (!mb || !sb) { free(mb); free(sb); rc = err && err->code ? err->code : BBF_E_NETWORK; break; }
        bbf_sha256_hex(mb, ml, mhex);
        if (strcmp(mhex, js(x, "manifest_sha256"))) rc = bbf_err(err, BBF_E_VERIFY, "pkg", "manifest of %s does not match the catalogue hash", pid);
        else {
            char base[1200]; url_dir(murl, base, sizeof base);
            rc = install_from_manifest(pm, mb, ml, sb, base, "catalog", pr, err);
        }
        free(mb); free(sb);
    }
    free(p);
    return rc;
}
int bbf_pkg_import(bbf_pkgmgr *pm, const char *dir, const char *id, const char *version, const bbf_progress *pr, bbf_error *err) {
    char mp[1200], sp[1300], name[256]; size_t ml = 0; char *mb, *sb; int rc;
    snprintf(name, sizeof name, "%s-%s.manifest.json", id, version);
    bbf_path_join(mp, sizeof mp, dir, name); snprintf(sp, sizeof sp, "%s.sig", mp);
    mb = bbf_read_file(mp, &ml); sb = bbf_read_file(sp, NULL);
    if (!mb || !sb) { free(mb); free(sb); return bbf_err(err, BBF_E_NOT_FOUND, "pkg", "offline import needs %s and its .sig in %s", name, dir); }
    rc = install_from_manifest(pm, mb, ml, sb, dir, "offline-import", pr, err);
    free(mb); free(sb);
    return rc;
}

/* ------------------------------------------------------------------ remove / rollback / pins / activation */
static int dependents(bbf_pkgmgr *pm, const char *id, char *out, size_t cap) {
    sqlite3_stmt *st; int n = 0; if (cap) out[0] = 0;
    sqlite3_prepare_v2(pm->db, "SELECT a.id, i.manifest FROM active a JOIN installed i ON i.id=a.id AND i.version=a.version WHERE a.id<>?", -1, &st, NULL);
    sqlite3_bind_text(st, 1, id, -1, SQLITE_TRANSIENT);
    while (sqlite3_step(st) == SQLITE_ROW) {
        cJSON *m = cJSON_Parse((const char *)sqlite3_column_text(st, 1)); const cJSON *d;
        cJSON_ArrayForEach(d, (m ? cJSON_GetObjectItemCaseSensitive(m, "dependencies") : (cJSON *)NULL)) if (!strcmp(js(d, "id"), id)) {
            size_t u = strlen(out); snprintf(out + u, cap - u, "%s%s", n ? ", " : "", (const char *)sqlite3_column_text(st, 0)); n++;
        }
        cJSON_Delete(m);
    }
    sqlite3_finalize(st);
    return n;
}
static int pins_of(bbf_pkgmgr *pm, const char *id, const char *ver, char *out, size_t cap) {
    sqlite3_stmt *st; int n = 0; if (cap) out[0] = 0;
    sqlite3_prepare_v2(pm->db, ver ? "SELECT project_id, version FROM pins WHERE id=? AND version=?" : "SELECT project_id, version FROM pins WHERE id=?", -1, &st, NULL);
    sqlite3_bind_text(st, 1, id, -1, SQLITE_TRANSIENT); if (ver) sqlite3_bind_text(st, 2, ver, -1, SQLITE_TRANSIENT);
    while (sqlite3_step(st) == SQLITE_ROW) { size_t u = strlen(out); snprintf(out + u, cap - u, "%sproject %.8s@%s", n ? ", " : "", (const char *)sqlite3_column_text(st, 0), (const char *)sqlite3_column_text(st, 1)); n++; }
    sqlite3_finalize(st);
    return n;
}
int bbf_pkg_remove(bbf_pkgmgr *pm, const char *id, const char *version, int force, char *impact, size_t icap, bbf_error *err) {
    char deps[512], pins[512], txid[37], av[64] = ""; sqlite3_stmt *st; char *mj; cJSON *m; int n = 0;
    if (impact && icap) impact[0] = 0;
    if (loaded(pm, id)) return bbf_err(err, BBF_E_BUSY, "pkg", "%s is loaded; close the module before removing it", id);
    mj = manifest_of(pm, id, version);
    if (!mj) return bbf_err(err, BBF_E_NOT_FOUND, "pkg", "%s%s%s is not installed", id, version ? "@" : "", version ? version : "");
    m = cJSON_Parse(mj); free(mj);
    bbf_pkg_active(pm, id, av, sizeof av, NULL, 0);
    if ((!version || !strcmp(version, av)) && dependents(pm, id, deps, sizeof deps) && !force) {
        cJSON_Delete(m);
        return bbf_err(err, BBF_E_DEPENDENCY, "pkg", "required by: %s", deps);
    }
    if (pins_of(pm, id, version, pins, sizeof pins) && !force) {
        cJSON_Delete(m);
        return bbf_err(err, BBF_E_BUSY, "pkg", "pinned by %s (projects keep their template/asset version)", pins);
    }
    if (impact) snprintf(impact, icap, "%s", m ? js(cJSON_GetObjectItemCaseSensitive(m, "removal"), "impact") : "");
    cJSON_Delete(m);
    bbf_uuid_v4(txid);
    exec_sql(pm, "BEGIN IMMEDIATE");
    sqlite3_prepare_v2(pm->db, "INSERT INTO txlog VALUES(?, 'remove', ?, ?, 'removing', '', ?, '')", -1, &st, NULL);
    sqlite3_bind_text(st, 1, txid, -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 2, id, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 3, version ? version : "*", -1, SQLITE_TRANSIENT); sqlite3_bind_int64(st, 4, bbf_unix_ms()); sqlite3_step(st); sqlite3_finalize(st);
    sqlite3_prepare_v2(pm->db, version ? "DELETE FROM installed WHERE id=? AND version=?" : "DELETE FROM installed WHERE id=?", -1, &st, NULL);
    sqlite3_bind_text(st, 1, id, -1, SQLITE_TRANSIENT); if (version) sqlite3_bind_text(st, 2, version, -1, SQLITE_TRANSIENT); sqlite3_step(st); n = sqlite3_changes(pm->db); sqlite3_finalize(st);
    if (!version || !strcmp(version, av)) {
        /* fall back to the newest remaining version, else no active row */
        char best[64] = "";
        sqlite3_prepare_v2(pm->db, "SELECT version FROM installed WHERE id=? AND state='installed'", -1, &st, NULL);
        sqlite3_bind_text(st, 1, id, -1, SQLITE_TRANSIENT);
        while (sqlite3_step(st) == SQLITE_ROW) { const char *v = (const char *)sqlite3_column_text(st, 0); if (!best[0] || bbf_version_cmp(v, best) > 0) bbf_strlcpy(best, v, sizeof best); }
        sqlite3_finalize(st);
        if (best[0]) {
            sqlite3_prepare_v2(pm->db, "UPDATE active SET version=?, previous=NULL, pending=NULL WHERE id=?", -1, &st, NULL);
            sqlite3_bind_text(st, 1, best, -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 2, id, -1, SQLITE_TRANSIENT);
        } else {
            sqlite3_prepare_v2(pm->db, "DELETE FROM active WHERE id=?", -1, &st, NULL);
            sqlite3_bind_text(st, 1, id, -1, SQLITE_TRANSIENT);
        }
        sqlite3_step(st); sqlite3_finalize(st);
    }
    if (force) { sqlite3_prepare_v2(pm->db, version ? "DELETE FROM pins WHERE id=? AND version=?" : "DELETE FROM pins WHERE id=?", -1, &st, NULL);
        sqlite3_bind_text(st, 1, id, -1, SQLITE_TRANSIENT); if (version) sqlite3_bind_text(st, 2, version, -1, SQLITE_TRANSIENT); sqlite3_step(st); sqlite3_finalize(st); }
    exec_sql(pm, "COMMIT");
    bbf_crash_point("pkg.remove.committed");
    /* files: move whatever is no longer referenced to trash and delete */
    { sweep s; s.pm = pm; s.id = NULL; s.moved = 0; bbf_dir_list(pm->store, sweep_id, &s); bbf_dir_list(pm->trash, rm_child, pm->trash); }
    { char idd[1200]; bbf_path_join(idd, sizeof idd, pm->store, id); if (!version) bbf_rmtree(idd); }
    tx_state(pm, txid, "done", NULL);
    bbf_log(BBF_LOG_INFO, "pkg", "removed %s%s%s (%d version(s))", id, version ? "@" : "", version ? version : "", n);
    return BBF_OK;
}
int bbf_pkg_rollback(bbf_pkgmgr *pm, const char *id, bbf_error *err) {
    sqlite3_stmt *st; char cur[64] = "", prev[64] = "";
    if (loaded(pm, id)) return bbf_err(err, BBF_E_BUSY, "pkg", "%s is loaded; close it before rolling back", id);
    sqlite3_prepare_v2(pm->db, "SELECT version, previous FROM active WHERE id=?", -1, &st, NULL);
    sqlite3_bind_text(st, 1, id, -1, SQLITE_TRANSIENT);
    if (sqlite3_step(st) == SQLITE_ROW) { bbf_strlcpy(cur, (const char *)sqlite3_column_text(st, 0), sizeof cur); if (sqlite3_column_text(st, 1)) bbf_strlcpy(prev, (const char *)sqlite3_column_text(st, 1), sizeof prev); }
    sqlite3_finalize(st);
    if (!prev[0] || !has_installed(pm, id, prev)) return bbf_err(err, BBF_E_STATE, "pkg", "%s has no previous version to roll back to", id);
    sqlite3_prepare_v2(pm->db, "UPDATE active SET version=?, previous=?, pending=NULL WHERE id=?", -1, &st, NULL);
    sqlite3_bind_text(st, 1, prev, -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 2, cur, -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 3, id, -1, SQLITE_TRANSIENT);
    sqlite3_step(st); sqlite3_finalize(st);
    bbf_log(BBF_LOG_INFO, "pkg", "rolled back %s: %s -> %s", id, cur, prev);
    return BBF_OK;
}
int bbf_pkg_activate_pending(bbf_pkgmgr *pm, const char *id) {
    sqlite3_stmt *st; int n;
    if (loaded(pm, id)) return 0;
    sqlite3_prepare_v2(pm->db, "UPDATE active SET previous=version, version=pending, pending=NULL WHERE id=? AND pending IS NOT NULL", -1, &st, NULL);
    sqlite3_bind_text(st, 1, id, -1, SQLITE_TRANSIENT); sqlite3_step(st); sqlite3_finalize(st);
    n = sqlite3_changes(pm->db);
    if (n) bbf_log(BBF_LOG_INFO, "pkg", "activated deferred update of %s", id);
    return n;
}
int bbf_pkg_verify(bbf_pkgmgr *pm, const char *id, bbf_error *err) {
    char dir[1200]; char *mj; cJSON *m; int rc;
    if (!bbf_pkg_active(pm, id, NULL, 0, dir, sizeof dir)) return bbf_err(err, BBF_E_NOT_FOUND, "pkg", "%s not installed", id);
    mj = manifest_of(pm, id, NULL); m = cJSON_Parse(mj); free(mj);
    rc = verify_inventory(m, dir, 0, err);
    cJSON_Delete(m);
    return rc;
}
int bbf_pkg_pin(bbf_pkgmgr *pm, const char *project_id, const char *id, const char *version) {
    sqlite3_stmt *st; int rc;
    sqlite3_prepare_v2(pm->db, "INSERT OR REPLACE INTO pins VALUES(?,?,?)", -1, &st, NULL);
    sqlite3_bind_text(st, 1, project_id, -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 2, id, -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 3, version, -1, SQLITE_TRANSIENT);
    rc = sqlite3_step(st) == SQLITE_DONE ? 0 : BBF_E_DB; sqlite3_finalize(st);
    return rc;
}
int bbf_pkg_unpin_project(bbf_pkgmgr *pm, const char *project_id) {
    sqlite3_stmt *st;
    sqlite3_prepare_v2(pm->db, "DELETE FROM pins WHERE project_id=?", -1, &st, NULL);
    sqlite3_bind_text(st, 1, project_id, -1, SQLITE_TRANSIENT); sqlite3_step(st); sqlite3_finalize(st);
    return BBF_OK;
}
int bbf_pkg_native_entry(bbf_pkgmgr *pm, const char *id, char *dll_path, size_t cap, bbf_error *err) {
    char dir[1200]; char *mj; cJSON *m; const cJSON *f, *e; int rc = BBF_OK;
    if (!bbf_pkg_active(pm, id, NULL, 0, dir, sizeof dir)) return bbf_err(err, BBF_E_NOT_FOUND, "pkg", "%s is not installed", id);
    mj = manifest_of(pm, id, NULL); m = cJSON_Parse(mj); free(mj);
    if (!m || bbf_pkg_class_of(js(m, "kind")) != BBF_PKG_NATIVE) { cJSON_Delete(m); return bbf_err(err, BBF_E_UNTRUSTED, "pkg", "%s is not an approved native package", id); }
    e = cJSON_GetObjectItemCaseSensitive(m, "entry");
    if (!e || !*js(e, "native")) { cJSON_Delete(m); return bbf_err(err, BBF_E_NOT_FOUND, "pkg", "%s has no native entry", id); }
    /* re-hash every binary of the package right before mapping it (tamper check after install) */
    cJSON_ArrayForEach(f, cJSON_GetObjectItemCaseSensitive(m, "files")) {
        char p[1400], hex[65];
        if (!bbf_is_executable_content(js(f, "path"), NULL, 0)) continue;
        bbf_path_join(p, sizeof p, dir, js(f, "path"));
        if (bbf_sha256_file(p, hex, NULL) || strcmp(hex, js(f, "sha256"))) { rc = bbf_err(err, BBF_E_VERIFY, "pkg", "%s: %s modified after installation, refusing to load", id, js(f, "path")); break; }
    }
    if (!rc) bbf_path_join(dll_path, cap, dir, js(e, "native"));
    cJSON_Delete(m);
    return rc;
}
