/* N-13 (Phase 03): read-only classification of an existing package root, and the explicit, non-destructive
 * "set aside" recovery for a registry this build can never open. Owner: D-PACKAGES.
 *
 * The owner observed Packages BBF_E_FORMAT on an existing engineering profile while a fresh profile started. Every
 * BBF_E_FORMAT the package side can return at startup comes from one of these artifacts under <packages_root>
 * (storage: src/storage/bb_stg_pkgreg.c; D: pkg_registry.c; updater: src/update/bbf_update.c):
 *   packages.db       not an SQLite file / integrity failure / user_version 0 with foreign tables ("not a Blueberry
 *                     package registry") / unreadable schema / step checksum mismatch
 *   registry.json     not a JSON object (storage refuses the legacy import) or an object without packages/pins (D)
 *   journal.json      not a JSON array (D never discards an unreadable write-ahead log)
 *   update-state.json not a JSON object, or a restore step this build cannot run (composition quarantines the registry
 *                     and reports the updater's status as the Packages status)
 * The classification below names which one, from file contents only:
 *   - NOTHING is opened through SQLite (D never opens SQLite): the SQLite header (magic, page size, user_version at
 *     offset 60) and the schema text stored on page 1 are read as bytes, bounded to 64 KiB;
 *   - NOTHING is written, created, migrated, locked or deleted.
 * Classes (stable strings, most severe wins): fresh, current, older_supported, newer_unsupported, foreign_prototype,
 * corrupt, incomplete, stale_binding, unknown. older_supported and current open normally (migration/import is storage's
 * and D's normal path); the others name why the open failed and what the owner can do, never an automatic reset.
 *
 * Set aside (bbf_pkg__set_aside_registry): only on an explicit request that names the class the user was shown, only
 * for foreign_prototype / corrupt / unknown registries, only with no package manager open on that root in this process.
 * The blocking files are RENAMED (never copied-and-deleted, never deleted) into <packages_root>/recovered/<ms>-<class>/
 * beside a RECOVERY.json with their original names, sizes and SHA-256; a partial move is rolled back. The installed
 * payloads under store/ are left in place. The next bbf_pkg_open then starts an empty registry, exactly like a fresh
 * profile. Supported (older/current) and newer registries are never set aside: they are migrated, or need a newer build. */
#include "pkg_internal.h"
#include "bbf/bbf_file.h"
#include <stdio.h>
#include <string.h>

#define DIAG_PAGE_MAX 65536u
#define PKGREG_KNOWN_LATEST 3   /* storage's PKGREG_LATEST in this tree (bb_stg_pkgreg.c); newer = newer build */

enum { C_FRESH, C_CURRENT, C_OLDER, C_STALE, C_INCOMPLETE, C_UNKNOWN, C_CORRUPT, C_FOREIGN, C_NEWER, C_COUNT };
static const char *const CLASS_NAME[C_COUNT] = { "fresh", "current", "older_supported", "stale_binding", "incomplete",
                                                 "unknown", "corrupt", "foreign_prototype", "newer_unsupported" };
/* severity order (index into the enum is NOT the severity): blocking classes outrank informational ones */
static int severity(int c) {
    switch (c) {
    case C_FRESH: return 0;
    case C_CURRENT: return 1;
    case C_OLDER: return 2;
    case C_STALE: return 5;
    case C_INCOMPLETE: return 6;
    case C_UNKNOWN: return 7;
    case C_CORRUPT: return 8;
    case C_FOREIGN: return 8;
    case C_NEWER: return 9;
    default: return 7;
    }
}
const char *pkg_diag_class_name(int c) { return c >= 0 && c < C_COUNT ? CLASS_NAME[c] : "unknown"; }

typedef struct diag { cJSON *findings; int cls; int blocking; } diag;

static void finding(diag *d, const char *artifact, int cls, int blocking, const char *detail, const char *path) {
    cJSON *f = cJSON_CreateObject();
    char h[65];
    uint64_t n = 0;
    cJSON_AddStringToObject(f, "artifact", artifact);
    cJSON_AddStringToObject(f, "class", pkg_diag_class_name(cls));
    cJSON_AddBoolToObject(f, "blocks_open", blocking);
    cJSON_AddStringToObject(f, "detail", detail);
    if (path && bbf_exists(path) && bbf_sha256_file(path, h, &n) == BBF_OK) {
        cJSON_AddNumberToObject(f, "bytes", (double)n);
        cJSON_AddStringToObject(f, "sha256", h);
    }
    cJSON_AddItemToArray(d->findings, f);
    if (blocking && (!d->blocking || severity(cls) > severity(d->cls))) { d->cls = cls; d->blocking = 1; }
    else if (!d->blocking && severity(cls) > severity(d->cls)) d->cls = cls;
}

/* first bytes of a file (bounded, read-only, final component never followed); *n = bytes read; BBF_E_NOT_FOUND */
static int head_bytes(const char *path, unsigned char *buf, size_t cap, size_t *n, uint64_t *size) {
    bbf_file *f = NULL;
    bbf_error e;
    size_t got = 0, total = 0;
    int rc;
    *n = 0;
    if (size) *size = 0;
    if (!bbf_exists(path)) return BBF_E_NOT_FOUND;
    if ((rc = bbf_file_open(path, BBF_FILE_READ, 0, &f, &e)) != BBF_OK) return rc;
    if (size) bbf_file_size(f, size);
    while (total < cap && (rc = bbf_file_read(f, buf + total, cap - total, &got, &e)) == BBF_OK && got) total += got;
    bbf_file_close(f);
    *n = total;
    return rc == BBF_OK ? BBF_OK : rc;
}

static int has_text(const unsigned char *b, size_t n, const char *s) {
    size_t i, k = strlen(s);
    if (k > n) return 0;
    for (i = 0; i + k <= n; i++) if (b[i] == (unsigned char)s[0] && !memcmp(b + i, s, k)) return 1;
    return 0;
}

static void diag_db_page(diag *d, const char *p, const char *w, int wal, int rc, unsigned char *page, size_t n, uint64_t size);
static void diag_db(diag *d, const char *root) {
    char p[PKG_PATH_MAX], w[PKG_PATH_MAX + 8];
    unsigned char *page = (unsigned char *)bbf_alloc(DIAG_PAGE_MAX);
    size_t n = 0;
    uint64_t size = 0;
    int rc, wal;
    bbf_path_join(p, sizeof p, root, "packages.db");
    snprintf(w, sizeof w, "%s-wal", p);
    wal = bbf_exists(w);
    if (!page) { finding(d, "packages.db", C_UNKNOWN, 1, "out of memory", NULL); return; }
    rc = head_bytes(p, page, DIAG_PAGE_MAX, &n, &size);
    diag_db_page(d, p, w, wal, rc, page, n, size);
    bbf_free(page);
}

static void diag_db_page(diag *d, const char *p, const char *w, int wal, int rc, unsigned char *page, size_t n, uint64_t size) {
    char msg[400];
    uint32_t uv, psz;
    if (rc == BBF_E_NOT_FOUND) {
        if (wal) finding(d, "packages.db", C_INCOMPLETE, 1, "packages.db-wal exists without packages.db (incomplete copy or interrupted move)", w);
        return;
    }
    if (rc != BBF_OK) { snprintf(msg, sizeof msg, "packages.db cannot be read (%s)", bbf_status_name(rc)); finding(d, "packages.db", C_UNKNOWN, 1, msg, NULL); return; }
    if (size == 0) { finding(d, "packages.db", C_FRESH, 0, "empty file: storage initialises it as a new registry", p); return; }
    if (n < 100 || memcmp(page, "SQLite format 3", 16)) {
        finding(d, "packages.db", C_CORRUPT, 1, n < 100 ? "shorter than an SQLite header (truncated)" : "not an SQLite database (header magic missing)", p);
        return;
    }
    psz = ((uint32_t)page[16] << 8) | page[17];
    if (psz == 1) psz = 65536;
    uv = ((uint32_t)page[60] << 24) | ((uint32_t)page[61] << 16) | ((uint32_t)page[62] << 8) | page[63];
    if (psz < 512 || (psz & (psz - 1))) { finding(d, "packages.db", C_CORRUPT, 1, "SQLite header has an invalid page size", p); return; }
    if (size % psz) { finding(d, "packages.db", C_INCOMPLETE, 1, "file size is not a whole number of pages (truncated copy)", p); return; }
    if (n > psz) n = psz;   /* schema text of a small schema lives on page 1 */
    if (uv > PKGREG_KNOWN_LATEST) {
        snprintf(msg, sizeof msg, "package registry schema %u is newer than this build (%d): refused untouched; run the newer build", (unsigned)uv, PKGREG_KNOWN_LATEST);
        finding(d, "packages.db", C_NEWER, 1, msg, p);
        return;
    }
    if (uv == 0) {
        int foreign = has_text(page, n, "CREATE TABLE");
        /* Phase 01R-E unified foundation prototype (spikes/unified_foundation/src/core/bbf_pkg.c @ 841f03f / PR #9
         * e078bf7): same data root layout (<LOCALAPPDATA>\Blueberry\packages\packages.db), its own SQLite schema
         * meta/installed/active/pins/txlog, user_version never set */
        if (has_text(page, n, "installed(id TEXT, version TEXT, class TEXT") && has_text(page, n, "txlog(")) {
            finding(d, "packages.db", C_FOREIGN, 1, "created by the Phase 01 unified-foundation prototype (tables meta/installed/active/pins/txlog, "
                    "no registry schema): never a Phase 02+ registry, not migratable; left untouched", p);
        } else if (foreign) {
            finding(d, "packages.db", C_UNKNOWN, 1, "SQLite database without a registry schema version but with tables: not a Blueberry package registry", p);
        } else {
            finding(d, "packages.db", C_FRESH, 0, wal ? "no schema yet (packages.db-wal present: header may lag the log)" : "no schema yet: initialised as a new registry", p);
        }
        return;
    }
    if (!has_text(page, n, "pkgreg_meta") && !wal) {
        finding(d, "packages.db", C_UNKNOWN, 1, "registry schema version set but the registry tables are missing", p);
        return;
    }
    snprintf(msg, sizeof msg, uv < PKGREG_KNOWN_LATEST ? "registry schema %u: migrated by storage after a verified backup (supported)"
                                                       : "registry schema %u (current)%s", (unsigned)uv, "");
    if (wal && uv == PKGREG_KNOWN_LATEST) bbf_strlcpy(msg + strlen(msg), "; packages.db-wal present (normal after a crash)", sizeof msg - strlen(msg));
    finding(d, "packages.db", uv < PKGREG_KNOWN_LATEST ? C_OLDER : C_CURRENT, 0, msg, p);
}

/* 1 when needle occurs in the file (bounded streaming scan, read-only); 0 otherwise */
static int file_contains(const char *path, const char *needle, uint64_t max_bytes) {
    bbf_file *f = NULL;
    bbf_error e;
    unsigned char buf[8192 + 64];
    size_t have = 0, got = 0, k = strlen(needle), n;
    uint64_t total = 0;
    int hit = 0;
    if (!k || k > 64 || !bbf_exists(path) || bbf_file_open(path, BBF_FILE_READ, 0, &f, &e) != BBF_OK) return 0;
    while (!hit && total < max_bytes && bbf_file_read(f, buf + have, 8192, &got, &e) == BBF_OK && got) {
        total += got;
        n = have + got;
        hit = has_text(buf, n, needle);
        have = n < k - 1 ? n : k - 1;      /* keep a tail so a match across reads is found */
        memmove(buf, buf + n - have, have);
    }
    bbf_file_close(f);
    return hit;
}

static cJSON *read_json(const char *path, int *exists, int *empty) {
    char *t = NULL;
    size_t n = 0;
    cJSON *j = NULL;
    *exists = bbf_exists(path);
    *empty = 0;
    if (!*exists) return NULL;
    if (bbf_read_file(path, &t, &n) != BBF_OK) { *exists = -1; return NULL; }
    if (!n) *empty = 1;
    else j = cJSON_ParseWithLength(t, n);
    bbf_free(t);
    return j;
}

static void diag_legacy(diag *d, const char *root, int have_db) {
    char p[PKG_PATH_MAX], q[PKG_PATH_MAX + 8];
    int ex, em;
    cJSON *j;
    /* storage records its one-time import decision as meta "legacy_checked"; until it is recorded a registry.json is
     * (re-)read at every open, so an unreadable one still blocks even though packages.db exists */
    if (have_db) {
        bbf_path_join(p, sizeof p, root, "packages.db");
        snprintf(q, sizeof q, "%s-wal", p);
        have_db = file_contains(p, "legacy_checked", (uint64_t)64 << 20) || file_contains(q, "legacy_checked", (uint64_t)64 << 20);
    }
    bbf_path_join(p, sizeof p, root, "registry.json");
    j = read_json(p, &ex, &em);
    if (ex < 0) finding(d, "registry.json", C_UNKNOWN, 1, "registry.json cannot be read", NULL);
    else if (ex && !em) {
        if (!cJSON_IsObject(j)) finding(d, "registry.json", C_CORRUPT, !have_db, have_db ? "not a JSON object (already superseded by packages.db; kept)" : "not a JSON object: storage refuses the one-time import (kept)", p);
        else if (!(cJSON_IsObject(cJSON_GetObjectItemCaseSensitive(j, "packages")) && cJSON_IsArray(cJSON_GetObjectItemCaseSensitive(j, "pins"))) && cJSON_GetArraySize(j))
            finding(d, "registry.json", C_CORRUPT, !have_db, "JSON object without the registry members packages{} and pins[]: not a Blueberry registry document", p);
        else finding(d, "registry.json", have_db ? C_CURRENT : C_OLDER, 0, have_db ? "pre-DEC-011 registry, already imported (never re-imported)" : "pre-DEC-011 interim registry: imported once into packages.db (supported)", p);
    }
    cJSON_Delete(j);
    bbf_path_join(p, sizeof p, root, "journal.json");
    j = read_json(p, &ex, &em);
    if (ex < 0) finding(d, "journal.json", C_UNKNOWN, 1, "journal.json cannot be read", NULL);
    else if (ex && !em) {
        if (!cJSON_IsArray(j)) finding(d, "journal.json", C_CORRUPT, 1, "legacy write-ahead journal is not a JSON array: never discarded, packages.db is not opened", p);
        else if (cJSON_GetArraySize(j)) finding(d, "journal.json", C_OLDER, 0, "unfinished legacy transactions: recovered before the registry opens (supported)", p);
    }
    cJSON_Delete(j);
    bbf_path_join(p, sizeof p, root, "verify-required");
    if (bbf_exists(p)) finding(d, "verify-required", C_STALE, 0, "post-restore inventory verification pending: runs at the next open (packages stay unloadable until verified)", p);
}

static void diag_update(diag *d, const char *app_root, const char *packages_root) {
    char p[PKG_PATH_MAX];
    int ex, em;
    cJSON *j, *x;
    if (!app_root || !*app_root) return;
    bbf_path_join(p, sizeof p, app_root, "update-state.json");
    j = read_json(p, &ex, &em);
    if (ex < 0) { finding(d, "update-state.json", C_UNKNOWN, 1, "update state cannot be read", NULL); return; }
    if (!ex || em) return;
    if (!cJSON_IsObject(j)) { finding(d, "update-state.json", C_CORRUPT, 1, "update state is not a JSON object: the registry stays quarantined (Packages reports the updater's status)", p); cJSON_Delete(j); return; }
    cJSON_ArrayForEach(x, cJSON_GetObjectItemCaseSensitive(j, "restore_plan")) {
        const cJSON *k = cJSON_GetObjectItemCaseSensitive(x, "kind"), *r = cJSON_GetObjectItemCaseSensitive(x, "packages_root");
        if (cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(x, "done"))) continue;
        if (!cJSON_IsString(k) || (strcmp(k->valuestring, "packages_db") && strcmp(k->valuestring, "workspace")))
            finding(d, "update-state.json", C_STALE, 1, "pending restore step of an unknown kind: registry quarantined", p);
        else if (!strcmp(k->valuestring, "packages_db") && !(cJSON_IsString(r) && r->valuestring[0]))
            finding(d, "update-state.json", C_STALE, 1, "pending packages.db restore step without packages_root (written by a pre-v1.3.0 build): registry quarantined", p);
        else if (!strcmp(k->valuestring, "packages_db") && packages_root && strcmp(r->valuestring, packages_root))
            finding(d, "update-state.json", C_STALE, 1, "pending packages.db restore step bound to another packages root (moved or copied profile)", p);
        else finding(d, "update-state.json", C_STALE, 1, "an updater rollback restore is pending: it runs before the registry opens", p);
    }
    cJSON_Delete(j);
}

static const char *advice(int cls) {
    switch (cls) {
    case C_FRESH: return "nothing to do";
    case C_CURRENT: return "nothing to do";
    case C_OLDER: return "nothing to do: the next start migrates or imports it (storage keeps a verified pre-migration backup)";
    case C_NEWER: return "use the newer Blueberry build that wrote it; this build never modifies it";
    case C_FOREIGN: return "pre-release prototype data with no compatibility promise: keep it, or set it aside (renamed into packages\\recovered\\, never deleted) and start an empty registry";
    case C_CORRUPT: return "restore packages.db from a backup if one exists; otherwise set the damaged files aside (renamed, never deleted) and start an empty registry";
    case C_INCOMPLETE: return "restore the missing file(s) of an interrupted copy/move; otherwise set the incomplete files aside manually with the application closed";
    case C_STALE: return "close every Blueberry window and start once more; if it persists, send the owner diagnostic report (docs/development/phase03/agents/D-PACKAGES/N13_RECOVERY.md)";
    default: return "send the owner diagnostic report (N13_RECOVERY.md); nothing was changed";
    }
}

int pkg_diag_classify(const char *packages_root, const char *app_root, cJSON **out_json, int *cls) {
    diag d;
    char p[PKG_PATH_MAX];
    int have_db;
    cJSON *o;
    if (out_json) *out_json = NULL;
    if (cls) *cls = C_UNKNOWN;
    if (!packages_root || !*packages_root) return BBF_E_ARG;
    memset(&d, 0, sizeof d);
    d.cls = C_FRESH;
    d.findings = cJSON_CreateArray();
    bbf_path_join(p, sizeof p, packages_root, "packages.db");
    have_db = bbf_exists(p);
    if (!bbf_exists(packages_root)) finding(&d, "packages_root", C_FRESH, 0, "package root does not exist yet", NULL);
    else {
        diag_db(&d, packages_root);
        diag_legacy(&d, packages_root, have_db);
    }
    diag_update(&d, app_root, packages_root);
    if (cls) *cls = d.cls;
    if (!out_json) { cJSON_Delete(d.findings); return BBF_OK; }
    o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "schema", "blueberry.pkg_diagnosis.v1");
    cJSON_AddStringToObject(o, "classification", pkg_diag_class_name(d.cls));
    cJSON_AddBoolToObject(o, "blocks_open", d.blocking);
    cJSON_AddStringToObject(o, "action", advice(d.cls));
    cJSON_AddBoolToObject(o, "set_aside_allowed", d.cls == C_FOREIGN || d.cls == C_CORRUPT || d.cls == C_UNKNOWN);
    if (d.cls == C_FOREIGN || d.cls == C_CORRUPT || d.cls == C_UNKNOWN) {   /* CR-D1: bound to this exact state */
        char tok[128];
        if (pkg_diag_confirmation(packages_root, d.cls, tok, sizeof tok) == BBF_OK) cJSON_AddStringToObject(o, "confirmation", tok);
    }
    cJSON_AddStringToObject(o, "registry_backend", pkg_reg_backend_name());
    cJSON_AddItemToObject(o, "findings", d.findings);
    *out_json = o;
    return BBF_OK;
}

/* one line for a failed bbf_pkg_open: appended to the error message (bbf_error.message is 480 bytes) */
void pkg_diag_annotate(const char *packages_root, bbf_error *err) {
    cJSON *j = NULL, *f;
    int cls;
    char line[200];
    size_t l;
    if (!err || !packages_root) return;
    if (pkg_diag_classify(packages_root, NULL, &j, &cls) != BBF_OK || !j) return;
    {
        char *s = cJSON_PrintUnformatted(j);
        if (s) { bbf_log(BBF_LOG_ERROR, "pkg", "N-13 registry diagnosis: %s", s); cJSON_free(s); }
    }
    f = NULL;
    {
        cJSON *x;
        cJSON_ArrayForEach(x, cJSON_GetObjectItemCaseSensitive(j, "findings"))
            if (cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(x, "blocks_open"))) { f = x; break; }
    }
    snprintf(line, sizeof line, " [registry: %s%s%s; existing files left untouched]", pkg_diag_class_name(cls), f ? " in " : "",
             f ? cJSON_GetObjectItemCaseSensitive(f, "artifact")->valuestring : "");
    l = strlen(err->message);
    if (l + strlen(line) >= sizeof err->message) l = sizeof err->message - strlen(line) - 1;
    bbf_strlcpy(err->message + l, line, sizeof err->message - l);
    cJSON_Delete(j);
}

/* ------------------------------------------------------------------ D-internal entry points (CR proposal: public) */
char *bbf_pkg__diagnose_json(const char *packages_root, const char *app_root, bbf_error *err) {
    cJSON *j = NULL;
    char *s;
    int rc;
    if (!packages_root || !*packages_root) { bbf_err(err, BBF_E_ARG, "pkg", "packages_root required"); return NULL; }
    if ((rc = pkg_path_local(packages_root, "packages_root", err)) != BBF_OK) return NULL;
    if (app_root && *app_root && pkg_path_local(app_root, "app_root", err) != BBF_OK) return NULL;
    if ((rc = pkg_diag_classify(packages_root, app_root, &j, NULL)) != BBF_OK) { bbf_err(err, rc, "pkg", "diagnosis failed"); return NULL; }
    s = cJSON_PrintUnformatted(j);
    cJSON_Delete(j);
    if (!s) { bbf_err(err, BBF_E_INTERNAL, "pkg", "out of memory"); return NULL; }
    {   /* bbf_free-compatible copy */
        size_t n = strlen(s);
        char *o = (char *)bbf_alloc(n + 1);
        if (o) memcpy(o, s, n + 1);
        cJSON_free(s);
        if (!o) bbf_err(err, BBF_E_INTERNAL, "pkg", "out of memory");
        else bbf_err_clear(err);
        return o;
    }
}

#if defined(BBF_PKG_TEST_TRUST)
static int g_fail_move_at = -1;   /* test hook: fail the n-th rename of a set-aside (rollback coverage) */
void bbf_pkg__test_fail_set_aside_move(int n) { g_fail_move_at = n; }
#endif

static const char *const SET_ASIDE_CANDIDATES[] = { "packages.db", "packages.db-wal", "packages.db-shm", "packages.db-journal",
                                                    "registry.json", "journal.json" };

/* CR-D1: "<class>:<sha256>" over the class and, for every file a set-aside could move, its presence, size and SHA-256.
 * Any change to those files (or a different classification) yields a different token: a stale confirmation is refused. */
int pkg_diag_confirmation(const char *packages_root, int cls, char *out, size_t cap) {
    bbf_sha256_ctx c;
    uint8_t dg[32];
    char hex[65], p[PKG_PATH_MAX], line[256];
    size_t i;
    if (!packages_root || !out || cap < 96) return BBF_E_ARG;
    bbf_sha256_init(&c);
    snprintf(line, sizeof line, "blueberry.pkg_set_aside_confirmation.v1\n%s\n", pkg_diag_class_name(cls));
    bbf_sha256_update(&c, line, strlen(line));
    for (i = 0; i < sizeof SET_ASIDE_CANDIDATES / sizeof SET_ASIDE_CANDIDATES[0]; i++) {
        char h[65] = "-";
        uint64_t n = 0;
        int ex;
        bbf_path_join(p, sizeof p, packages_root, SET_ASIDE_CANDIDATES[i]);
        ex = bbf_exists(p);
        if (ex && bbf_sha256_file(p, h, &n) != BBF_OK) return BBF_E_IO;   /* unreadable: no confirmation is possible */
        snprintf(line, sizeof line, "%s %d %llu %s\n", SET_ASIDE_CANDIDATES[i], ex ? 1 : 0, (unsigned long long)n, h);
        bbf_sha256_update(&c, line, strlen(line));
    }
    bbf_sha256_final(&c, dg);
    bbf_hex_encode(dg, 32, hex);
    snprintf(out, cap, "%s:%s", pkg_diag_class_name(cls), hex);
    return BBF_OK;
}

static int set_aside_locked(const char *packages_root, const char *confirm_class, const char *confirm_token, char **report_json, bbf_error *err);

/* exclusive registry lock (this and every other process), then the set-aside. No exclusivity -> BUSY, nothing moved. */
static int set_aside(const char *packages_root, const char *confirm_class, const char *confirm_token, char **report_json, bbf_error *err) {
    char lp[PKG_PATH_MAX];
    bbf_file_lock *lk = NULL;
    bbf_error le;
    int rc;
    if (report_json) *report_json = NULL;
    if (!packages_root || !*packages_root) return bbf_err(err, BBF_E_ARG, "pkg", "packages_root required");
    if ((rc = pkg_path_local(packages_root, "packages_root", err)) != BBF_OK) return rc;
    if (pkg_live_on_root(packages_root)) return bbf_err(err, BBF_E_BUSY, "pkg", "a package manager is open on this root: close it first (nothing changed)");
    if (!bbf_exists(packages_root)) return bbf_err(err, BBF_E_STATE, "pkg", "package root does not exist (nothing to set aside)");
    bbf_err_clear(&le);
    if (bbf_path_join(lp, sizeof lp, packages_root, PKG_ROOT_LOCK_NAME) != BBF_OK) return bbf_err(err, BBF_E_ARG, "pkg", "path too long");
    if ((rc = bbf_file_lock_acquire(lp, 0, &lk, &le)) != BBF_OK)
        return bbf_err(err, BBF_E_BUSY, "pkg", "exclusive access to the package registry could not be established (another Blueberry window, the updater or a restore holds it): nothing changed [%s]", le.message);
    rc = set_aside_locked(packages_root, confirm_class, confirm_token, report_json, err);
    bbf_file_unlock(lk);
    return rc;
}

int bbf_pkg__set_aside_registry(const char *packages_root, const char *confirm_class, char **report_json, bbf_error *err) {
    return set_aside(packages_root, confirm_class, NULL, report_json, err);
}

/* CR-D1 public: the confirmation must be the "confirmation" string of a diagnosis the user was shown */
int bbf_pkg_set_aside_registry(const char *packages_root, const char *confirmation, char **report_json, bbf_error *err) {
    char cls[48];
    const char *c = confirmation ? strchr(confirmation, ':') : NULL;
    if (report_json) *report_json = NULL;
    if (!c || c == confirmation || (size_t)(c - confirmation) >= sizeof cls || strlen(c + 1) != 64)
        return bbf_err(err, BBF_E_ARG, "pkg", "a confirmation token from bbf_pkg_diagnose_json is required (nothing changed)");
    memcpy(cls, confirmation, (size_t)(c - confirmation));
    cls[c - confirmation] = 0;
    return set_aside(packages_root, cls, confirmation, report_json, err);
}

char *bbf_pkg_diagnose_json(const char *packages_root, const char *app_root, bbf_error *err) {
    return bbf_pkg__diagnose_json(packages_root, app_root, err);
}

static int set_aside_locked(const char *packages_root, const char *confirm_class, const char *confirm_token, char **report_json, bbf_error *err) {
    static const char *const DB_FILES[] = { "packages.db", "packages.db-wal", "packages.db-shm", "packages.db-journal" };
    static const char *const JSON_FILES[] = { "registry.json", "journal.json" };
    const char *names[8];
    char src[8][PKG_PATH_MAX], dst[8][PKG_PATH_MAX], dir[PKG_PATH_MAX], rec[PKG_PATH_MAX], tag[96];
    cJSON *j = NULL, *rj, *moved, *x;
    int cls, i, n = 0, done = 0, rc = BBF_OK, db_blocks = 0, json_blocks = 0;
    if (report_json) *report_json = NULL;
    if (!packages_root || !*packages_root || !confirm_class || !*confirm_class) return bbf_err(err, BBF_E_ARG, "pkg", "packages_root and the confirmed class are required");
    /* re-diagnosed UNDER the exclusive lock: what is moved is what was confirmed */
    if (pkg_diag_classify(packages_root, NULL, &j, &cls) != BBF_OK || !j) return bbf_err(err, BBF_E_INTERNAL, "pkg", "diagnosis failed (nothing changed)");
    if (strcmp(confirm_class, pkg_diag_class_name(cls))) {
        cJSON_Delete(j);
        return bbf_err(err, BBF_E_CONFLICT, "pkg", "registry is now classified \"%s\", not the confirmed \"%s\": nothing changed", pkg_diag_class_name(cls), confirm_class);
    }
    if (confirm_token) {
        char now[128];
        if (pkg_diag_confirmation(packages_root, cls, now, sizeof now) != BBF_OK || strcmp(now, confirm_token)) {
            cJSON_Delete(j);
            return bbf_err(err, BBF_E_CONFLICT, "pkg", "the registry files changed after the diagnosis the user confirmed (stale confirmation): nothing changed");
        }
    }
    if (cls != C_FOREIGN && cls != C_CORRUPT && cls != C_UNKNOWN) {
        cJSON_Delete(j);
        return bbf_err(err, BBF_E_STATE, "pkg", "a %s registry is never set aside (%s): nothing changed", pkg_diag_class_name(cls), advice(cls));
    }
    cJSON_ArrayForEach(x, cJSON_GetObjectItemCaseSensitive(j, "findings")) {
        const char *a = cJSON_GetObjectItemCaseSensitive(x, "artifact")->valuestring;
        if (!cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(x, "blocks_open"))) continue;
        if (!strcmp(a, "packages.db")) db_blocks = 1;
        else if (!strcmp(a, "registry.json") || !strcmp(a, "journal.json")) json_blocks = 1;
        else { cJSON_Delete(j); return bbf_err(err, BBF_E_STATE, "pkg", "%s blocks the open: it is not set aside by this operation (nothing changed)", a); }
    }
    if (db_blocks) for (i = 0; i < 4; i++) names[n++] = DB_FILES[i];
    if (json_blocks) for (i = 0; i < 2; i++) names[n++] = JSON_FILES[i];
    bbf_path_join(rec, sizeof rec, packages_root, "recovered");
    for (i = 0; i < 100; i++) {   /* a unique, new folder: never reuse or merge into an earlier recovery */
        snprintf(tag, sizeof tag, "%lld-%s%s%d", (long long)bbf_unix_ms(), pkg_diag_class_name(cls), i ? "-" : "", i);
        if (!i) tag[strlen(tag) - 1] = 0;
        if (bbf_path_join(dir, sizeof dir, rec, tag) != BBF_OK || !bbf_exists(dir)) break;
    }
    if (i == 100 || bbf_exists(dir) || bbf_mkdirs(dir) != BBF_OK) {
        cJSON_Delete(j);
        return bbf_err(err, BBF_E_IO, "pkg", "cannot create the recovery folder (nothing changed)");
    }
    rj = cJSON_CreateObject();
    cJSON_AddStringToObject(rj, "schema", "blueberry.pkg_set_aside.v1");
    cJSON_AddStringToObject(rj, "classification", pkg_diag_class_name(cls));
    cJSON_AddNumberToObject(rj, "ms", (double)bbf_unix_ms());
    cJSON_AddStringToObject(rj, "packages_root", packages_root);
    cJSON_AddItemToObject(rj, "diagnosis", j);
    moved = cJSON_AddArrayToObject(rj, "moved");
    for (i = 0; i < n; i++) {   /* record first (hashes from the diagnosis findings), then move */
        bbf_path_join(src[i], sizeof src[i], packages_root, names[i]);
        bbf_path_join(dst[i], sizeof dst[i], dir, names[i]);
    }
    for (i = 0; i < n && rc == BBF_OK; i++) {
        char h[65];
        uint64_t b = 0;
        cJSON *m;
        if (!bbf_exists(src[i])) continue;
        m = cJSON_CreateObject();
        cJSON_AddStringToObject(m, "name", names[i]);
        if (bbf_sha256_file(src[i], h, &b) == BBF_OK) { cJSON_AddStringToObject(m, "sha256", h); cJSON_AddNumberToObject(m, "bytes", (double)b); }
        cJSON_AddItemToArray(moved, m);
    }
    {   /* the record is written BEFORE anything moves, so a crash mid-way leaves an explanation beside the files */
        char *s = cJSON_Print(rj);
        rc = s ? BBF_OK : BBF_E_INTERNAL;
        if (s) {
            char rp[PKG_PATH_MAX];
            bbf_path_join(rp, sizeof rp, dir, "RECOVERY.json");
            rc = bbf_write_file_atomic(rp, s, strlen(s));
            cJSON_free(s);
        }
        if (rc != BBF_OK) { cJSON_Delete(rj); bbf_rmtree(dir); return bbf_err(err, rc, "pkg", "cannot write RECOVERY.json (nothing changed)"); }
    }
    for (i = 0; i < n; i++) {
        if (!bbf_exists(src[i])) { dst[i][0] = 0; continue; }
#if defined(BBF_PKG_TEST_TRUST)
        if (g_fail_move_at >= 0 && done == g_fail_move_at) { g_fail_move_at = -1; rc = BBF_E_IO; break; }
#endif
        if ((rc = bbf_rename(src[i], dst[i])) != BBF_OK) break;
        done++;
    }
    if (rc != BBF_OK) {   /* roll back every rename that happened; the folder keeps RECOVERY.json as a trace */
        int k, back = 0;
        for (k = i - 1; k >= 0; k--) if (dst[k][0] && bbf_exists(dst[k]) && !bbf_exists(src[k]) && bbf_rename(dst[k], src[k]) == BBF_OK) back++;
        cJSON_Delete(rj);
        return bbf_err(err, rc == BBF_E_IO || rc == BBF_E_BUSY ? rc : BBF_E_IO, "pkg",
                       "set-aside interrupted (%s); %d of %d moved file(s) restored to their place: registry unchanged", bbf_status_name(rc), back, done);
    }
    pkg_log_set_aside(packages_root, dir, done);
    if (report_json) {
        cJSON_AddStringToObject(rj, "recovery_dir", dir);
        char *t = cJSON_PrintUnformatted(rj);
        if (t) { size_t l = strlen(t); *report_json = (char *)bbf_alloc(l + 1); if (*report_json) memcpy(*report_json, t, l + 1); cJSON_free(t); }
    }
    cJSON_Delete(rj);
    bbf_err_clear(err);
    return BBF_OK;
}

void pkg_log_set_aside(const char *root, const char *dir, int n) {
    bbf_log(BBF_LOG_WARN, "pkg", "N-13: %d registry file(s) under %s set aside (renamed, not deleted) into %s by explicit request", n, root, dir);
}
