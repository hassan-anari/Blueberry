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
#include "bbf/bbf_crypto.h"
#include "../platform/bbf_platform_internal.h"   /* A04: bbf__file_open_observer (A-internal, not contract) */
#include <stdio.h>
#include <string.h>

#define DIAG_PAGE_MAX 65536u
#define PKGREG_KNOWN_LATEST 3   /* storage's PKGREG_LATEST in this tree (bb_stg_pkgreg.c); newer = newer build */

enum { C_FRESH, C_CURRENT, C_OLDER, C_STALE, C_INCOMPLETE, C_UNKNOWN, C_CORRUPT, C_FOREIGN, C_NEWER, C_INTERRUPTED, C_COUNT };
static const char *const CLASS_NAME[C_COUNT] = { "fresh", "current", "older_supported", "stale_binding", "incomplete",
                                                 "unknown", "corrupt", "foreign_prototype", "newer_unsupported",
                                                 "interrupted_recovery" };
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
    case C_INTERRUPTED: return 10;   /* PH03 A03 R4: an unfinished set-aside outranks everything */
    default: return 7;
    }
}
const char *pkg_diag_class_name(int c) { return c >= 0 && c < C_COUNT ? CLASS_NAME[c] : "unknown"; }

typedef struct diag { cJSON *findings; int cls; int blocking; cJSON *recovery; } diag;
static void diag_interrupted(diag *d, const char *root);   /* PH03 A03 R4 */

/* PH03 A04 (QA-D-2): every read of the registry file set by the diagnosis goes through the platform observer open
 * (Windows FILE_SHARE_READ|WRITE, never DELETE). A share-read-only handle here (formerly BBF_FILE_READ in
 * file_contains) makes a concurrent peer's SQLite open of packages.db fail its read-write CreateFile, which SQLite then
 * silently reopens read-only -> its next commit fails SQLITE_READONLY. See src/platform/bbf_file.c. */
static int observe_sha256(const char *path, char out[65], uint64_t *bytes) {
    bbf_file *f = NULL;
    bbf_error e;
    bbf_sha256_ctx c;
    unsigned char buf[16384], dg[32];
    size_t got = 0;
    uint64_t total = 0;
    int rc;
    if ((rc = bbf__file_open_observer(path, &f, &e)) != BBF_OK) return rc;
    bbf_sha256_init(&c);
    while ((rc = bbf_file_read(f, buf, sizeof buf, &got, &e)) == BBF_OK && got) { bbf_sha256_update(&c, buf, got); total += got; }
    bbf_file_close(f);
    if (rc != BBF_OK) return rc;
    bbf_sha256_final(&c, dg);
    bbf_hex_encode(dg, 32, out);
    out[64] = 0;
    if (bytes) *bytes = total;
    return BBF_OK;
}
static void finding(diag *d, const char *artifact, int cls, int blocking, const char *detail, const char *path) {
    cJSON *f = cJSON_CreateObject();
    char h[65];
    uint64_t n = 0;
    cJSON_AddStringToObject(f, "artifact", artifact);
    cJSON_AddStringToObject(f, "class", pkg_diag_class_name(cls));
    cJSON_AddBoolToObject(f, "blocks_open", blocking);
    cJSON_AddStringToObject(f, "detail", detail);
    if (path && bbf_exists(path) && observe_sha256(path, h, &n) == BBF_OK) {
        cJSON_AddNumberToObject(f, "bytes", (double)n);
        cJSON_AddStringToObject(f, "sha256", h);
    }
    cJSON_AddItemToArray(d->findings, f);
    if (blocking && (!d->blocking || severity(cls) > severity(d->cls))) { d->cls = cls; d->blocking = 1; }
    else if (!d->blocking && severity(cls) > severity(d->cls)) d->cls = cls;
}

static int has_text(const unsigned char *b, size_t n, const char *s) {
    size_t i, k = strlen(s);
    if (k > n) return 0;
    for (i = 0; i + k <= n; i++) if (b[i] == (unsigned char)s[0] && !memcmp(b + i, s, k)) return 1;
    return 0;
}

/* PH03 A03 R5: WAL-aware, SQLite-free classification of packages.db and its companions (bbf_sqlite_peek replays the
 * WAL like SQLite's recovery; nothing is opened through SQLite, written, locked or created). Rules:
 *   - -wal / -shm / -journal without packages.db                      -> incomplete (blocking; never adopted or deleted)
 *   - non-empty -journal beside packages.db (a hot rollback journal)  -> incomplete (blocking: an open would roll back)
 *   - -wal with an invalid header, or not inspectable (size, page size mismatch, committed page 1 not a header)
 *                                                                      -> incomplete / unknown (blocking)
 *   - otherwise the effective page 1 (newest COMMITTED copy in the WAL, else the main file's) is classified. */
static void diag_db(diag *d, const char *root) {
    char p[PKG_PATH_MAX], w[PKG_PATH_MAX + 16], msg[400];
    unsigned char *page = (unsigned char *)bbf_alloc(DIAG_PAGE_MAX);
    size_t n = 0;
    bbf_sqlite_peek_info pi;
    bbf_error e;
    uint32_t uv;
    const char *src;
    int wal_invalid = 0, before = d->blocking;
    cJSON *last;
    bbf_path_join(p, sizeof p, root, "packages.db");
    snprintf(w, sizeof w, "%s-wal", p);
    if (!page) { finding(d, "packages.db", C_UNKNOWN, 1, "out of memory", NULL); return; }
    if (bbf_sqlite_peek(p, page, DIAG_PAGE_MAX, &n, &pi, &e) != BBF_OK) {
        snprintf(msg, sizeof msg, "registry files cannot be read (%s)", bbf_status_name(e.code));
        finding(d, "packages.db", C_UNKNOWN, 1, msg, NULL);
        goto out;
    }
    if (pi.main_state == BBF_SQLITE_MAIN_ABSENT) {
        if (pi.wal_bytes >= 0 || pi.shm_bytes >= 0 || pi.journal_bytes >= 0)
            finding(d, pi.wal_bytes >= 0 ? "packages.db-wal" : pi.shm_bytes >= 0 ? "packages.db-shm" : "packages.db-journal", C_INCOMPLETE, 1,
                    "registry companion file(s) exist without packages.db (interrupted copy, move or set-aside): never adopted, reset or deleted",
                    pi.wal_bytes >= 0 ? w : NULL);
        goto out;
    }
    if (pi.journal_bytes > 0) {
        finding(d, "packages.db-journal", C_INCOMPLETE, 1, "a hot rollback journal exists beside packages.db: an SQLite open would roll it back (refused untouched)", NULL);
        goto out;
    }
    if (pi.main_state == BBF_SQLITE_MAIN_NOT_SQLITE) {
        finding(d, "packages.db", C_CORRUPT, 1, pi.db_bytes < 100 ? "shorter than an SQLite header (truncated)" : "not an SQLite database (header magic missing)", p);
        goto out;
    }
    if (pi.main_state == BBF_SQLITE_MAIN_BAD_HEADER) { finding(d, "packages.db", C_CORRUPT, 1, "SQLite header has an invalid page size", p); goto out; }
    if (pi.main_state == BBF_SQLITE_MAIN_TRUNCATED) { finding(d, "packages.db", C_INCOMPLETE, 1, "file size is not a whole number of pages (truncated copy)", p); goto out; }
    /* an invalid WAL header carries no committed frame (SQLite's recovery ignores such a log): the main file is the
     * committed state. A blocking class of the main file is reported as such; a class that would let an SQLite open
     * proceed is reported incomplete instead, so the log is never rewritten by an open */
    wal_invalid = pi.wal_state == BBF_SQLITE_WAL_INVALID;
    if (pi.wal_state == BBF_SQLITE_WAL_AMBIGUOUS) {
        finding(d, "packages.db-wal", C_UNKNOWN, 1, "packages.db-wal cannot be inspected reliably (size, page size or committed page 1): refused untouched", w);
        goto out;
    }
    if (pi.main_state == BBF_SQLITE_MAIN_EMPTY && !pi.page1_from_wal) {
        finding(d, "packages.db", C_FRESH, 0, "empty file: storage initialises it as a new registry", p);
        goto out;
    }
    uv = pi.user_version;
    src = pi.page1_from_wal ? " (committed state in packages.db-wal)" : "";
    if (n > pi.page_size) n = pi.page_size;
    if (uv > PKGREG_KNOWN_LATEST) {
        snprintf(msg, sizeof msg, "package registry schema %u is newer than this build (%d)%s: refused untouched; run the newer build", (unsigned)uv, PKGREG_KNOWN_LATEST, src);
        finding(d, "packages.db", C_NEWER, 1, msg, p);
        goto out;
    }
    if (uv == 0) {
        int foreign = has_text(page, n, "CREATE TABLE");
        /* Phase 01R-E unified foundation prototype (spikes/unified_foundation/src/core/bbf_pkg.c @ 841f03f / PR #9
         * e078bf7): same data root layout, its own schema meta/installed/active/pins/txlog, user_version never set */
        if (has_text(page, n, "installed(id TEXT, version TEXT, class TEXT") && has_text(page, n, "txlog(")) {
            snprintf(msg, sizeof msg, "created by the Phase 01 unified-foundation prototype (tables meta/installed/active/pins/txlog, "
                     "no registry schema)%s: never a Phase 02+ registry, not migratable; left untouched", src);
            finding(d, "packages.db", C_FOREIGN, 1, msg, p);
        } else if (foreign) {
            snprintf(msg, sizeof msg, "SQLite database without a registry schema version but with tables%s: not a Blueberry package registry", src);
            finding(d, "packages.db", C_UNKNOWN, 1, msg, p);
        } else {
            finding(d, "packages.db", C_FRESH, 0, pi.wal_state == BBF_SQLITE_WAL_COMMITTED ? "no schema yet (committed WAL state inspected)" : "no schema yet: initialised as a new registry", p);
        }
        goto out;
    }
    if (!has_text(page, n, "pkgreg_meta")) {
        snprintf(msg, sizeof msg, "registry schema version set but the registry tables are missing%s", src);
        finding(d, "packages.db", C_UNKNOWN, 1, msg, p);
        goto out;
    }
    snprintf(msg, sizeof msg, uv < PKGREG_KNOWN_LATEST ? "registry schema %u%s: migrated by storage after a verified backup (supported)"
                                                       : "registry schema %u (current)%s", (unsigned)uv, src);
    if (pi.wal_bytes > 0 && uv == PKGREG_KNOWN_LATEST) bbf_strlcpy(msg + strlen(msg), "; packages.db-wal present (normal after a crash)", sizeof msg - strlen(msg));
    finding(d, "packages.db", uv < PKGREG_KNOWN_LATEST ? C_OLDER : C_CURRENT, 0, msg, p);
out:
    last = cJSON_GetArrayItem(d->findings, cJSON_GetArraySize(d->findings) - 1);
    if (wal_invalid && (!last || !cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(last, "blocks_open"))))
        finding(d, "packages.db-wal", C_INCOMPLETE, 1, "packages.db-wal has an invalid header beside a usable packages.db: refused untouched (an SQLite open would rewrite the log)", w);
    (void)before;
    bbf_free(page);
}

/* 1 when needle occurs in the file (bounded streaming scan, read-only); 0 otherwise */
static int file_contains(const char *path, const char *needle, uint64_t max_bytes) {
    bbf_file *f = NULL;
    bbf_error e;
    unsigned char buf[8192 + 64];
    size_t have = 0, got = 0, k = strlen(needle), n;
    uint64_t total = 0;
    int hit = 0;
    if (!k || k > 64 || !bbf_exists(path) || bbf__file_open_observer(path, &f, &e) != BBF_OK) return 0;   /* A04: observer open */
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
    case C_INCOMPLETE: return "restore the missing file(s) of an interrupted copy/move, or set the incomplete registry files aside (explicit confirmation; renamed into packages\\recovered\\, never deleted) and start an empty registry";
    case C_INTERRUPTED: return "a registry set-aside was interrupted: complete it or roll it back (explicit confirmation; nothing is deleted)";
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
        diag_interrupted(&d, packages_root);
        diag_db(&d, packages_root);
        diag_legacy(&d, packages_root, have_db);
    }
    diag_update(&d, app_root, packages_root);
    if (cls) *cls = d.cls;
    if (!out_json) { cJSON_Delete(d.findings); cJSON_Delete(d.recovery); return BBF_OK; }
    o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "schema", "blueberry.pkg_diagnosis.v1");
    cJSON_AddStringToObject(o, "classification", pkg_diag_class_name(d.cls));
    cJSON_AddBoolToObject(o, "blocks_open", d.blocking);
    cJSON_AddStringToObject(o, "action", advice(d.cls));
    /* PH03 A03 R4: an incomplete registry file set (orphan companions, invalid WAL, hot journal, truncated copy) can be set
     * aside as a whole, explicitly, like a foreign one - its files are renamed, never replayed, adopted or deleted */
    cJSON_AddBoolToObject(o, "set_aside_allowed", d.cls == C_FOREIGN || d.cls == C_CORRUPT || d.cls == C_UNKNOWN || d.cls == C_INCOMPLETE);
    if (d.cls == C_FOREIGN || d.cls == C_CORRUPT || d.cls == C_UNKNOWN || d.cls == C_INCOMPLETE) {   /* CR-D1: bound to this exact state */
        char tok[128];
        if (pkg_diag_confirmation(packages_root, d.cls, tok, sizeof tok) == BBF_OK) cJSON_AddStringToObject(o, "confirmation", tok);
    }
    cJSON_AddStringToObject(o, "registry_backend", pkg_reg_backend_name());
    if (d.recovery) cJSON_AddItemToObject(o, "recovery", d.recovery);   /* interrupted set-aside: state + resume token */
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

/* ================================================================== set-aside transaction (PH03 A03 R4)
 * Durable, recoverable, rename-only. Under <packages_root>/packages.lock held EXCLUSIVELY (every package manager and
 * storage registry handle in any process holds it shared):
 *   1. the recovery folder recovered/<ms>-<class>/ is created with RECOVERY.json (record) and SET_ASIDE.json (journal:
 *      every file's name, size and SHA-256, the order, state "prepared");
 *   2. the root marker set-aside.pending.json (atomic, flushed) names that folder: from here on every open (package
 *      manager and storage) refuses the root, so no registry can be created over an unfinished recovery;
 *   3. each file is re-hashed (must equal the journal) and renamed WITHOUT replacing, companions first and packages.db
 *      LAST; the journal records progress after each rename;
 *   4. journal + record state "complete", then the marker is removed (the commit point of the whole transaction).
 * A failure in 3 renames every moved file back and records "rolled_back" (O1). A crash anywhere leaves either no
 * marker (nothing moved, or everything finished) or a marker whose per-file state is derived from the file system
 * (source/destination presence + SHA-256 against the journal), which the diagnosis reports as interrupted_recovery with
 * a token bound to that exact state; bbf_pkg_set_aside_resume completes or rolls back explicitly. Ambiguous (a file in
 * both places), missing or altered files, or a damaged marker/journal are refused: never guessed, never deleted.
 * Crash points (BBF_CRASH_AT): pkg.setaside.{prepared,marked,moved.N,journal.N,completed,unmarked},
 * pkg.resume.{moved.N,journal.N,completed,unmarked}. */
#define SA_MARKER "set-aside.pending.json"
#define SA_JOURNAL "SET_ASIDE.json"
#define SA_RECORD "RECOVERY.json"
#define SA_MAXF 6
/* move order: companions first, the main database last */
static const char *const SA_ORDER[SA_MAXF] = { "packages.db-journal", "packages.db-shm", "packages.db-wal", "journal.json", "registry.json", "packages.db" };
static const char *const SET_ASIDE_CANDIDATES[] = { "packages.db", "packages.db-wal", "packages.db-shm", "packages.db-journal",
                                                    "registry.json", "journal.json" };

#if defined(BBF_PKG_TEST_TRUST)
static int g_fail_move_at = -1;   /* test hook: fail the n-th rename of a set-aside (rollback coverage) */
void bbf_pkg__test_fail_set_aside_move(int n) { g_fail_move_at = n; }
#endif

static void sa_crash(const char *what, int i) {
    char pt[128];
    if (i >= 0) { int k = snprintf(pt, sizeof pt, "%s.%d", what, i); if (k < 0 || (size_t)k >= sizeof pt) bbf_strlcpy(pt, what, sizeof pt); }
    else bbf_strlcpy(pt, what, sizeof pt);
    bbf_crash_point(pt);
}

static int sa_name_allowed(const char *n) {
    int i;
    for (i = 0; i < SA_MAXF; i++) if (!strcmp(n, SA_ORDER[i])) return 1;
    return 0;
}
static int sa_order_index(const char *n) {
    int i;
    for (i = 0; i < SA_MAXF; i++) if (!strcmp(n, SA_ORDER[i])) return i;
    return -1;
}
static int sa_tag_valid(const char *t) {   /* <digits>-<class>[-<digits>] */
    const char *p = t;
    if (!t || !*t || strlen(t) > 80) return 0;
    while (*p >= '0' && *p <= '9') p++;
    if (p == t || *p != '-') return 0;
    for (p++; *p; p++) if (!((*p >= 'a' && *p <= 'z') || *p == '_' || *p == '-' || (*p >= '0' && *p <= '9'))) return 0;
    return 1;
}

static int sa_write_json(const char *path, cJSON *j) {
    char *s = cJSON_Print(j);
    int rc;
    if (!s) return BBF_E_INTERNAL;
    rc = bbf_write_file_atomic(path, s, strlen(s));
    cJSON_free(s);
    return rc;
}
static cJSON *sa_read_json(const char *path, char **raw) {
    char *t = NULL;
    size_t n = 0;
    cJSON *j;
    if (raw) *raw = NULL;
    if (!bbf_exists(path) || bbf_read_file(path, &t, &n) != BBF_OK || n == 0 || n > 262144) { bbf_free(t); return NULL; }
    j = cJSON_ParseWithLength(t, n);
    if (raw && j) *raw = t; else bbf_free(t);
    return j;
}
static void sa_set_state(cJSON *j, const char *state) {
    cJSON_DeleteItemFromObjectCaseSensitive(j, "state");
    cJSON_AddStringToObject(j, "state", state);
}

/* CR-D1: "<class>:<sha256>" over the class and, for every file a set-aside could move, its presence, size and SHA-256. */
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
        if (ex && bbf_sha256_file(p, h, &n) != BBF_OK) return BBF_E_IO;
        snprintf(line, sizeof line, "%s %d %llu %s\n", SET_ASIDE_CANDIDATES[i], ex ? 1 : 0, (unsigned long long)n, h);
        bbf_sha256_update(&c, line, strlen(line));
    }
    bbf_sha256_final(&c, dg);
    bbf_hex_encode(dg, 32, hex);
    snprintf(out, cap, "%s:%s", pkg_diag_class_name(cls), hex);
    return BBF_OK;
}

/* ------------------------------------------------------------------ interrupted state (derived, never guessed) */
typedef struct sa_file { char name[32]; uint64_t bytes; char sha[65]; int src, dst; } sa_file;
typedef struct sa_state {
    char dir[PKG_PATH_MAX], tag[96], cls[48], token[160];
    sa_file f[SA_MAXF];
    int n, moved, pending, consistent;
    char why[200];
    cJSON *journal;      /* owned */
} sa_state;

/* reads marker + journal and derives every file's state; consistent only when each file is in exactly one place with
 * the journal's size and SHA-256. Token over marker bytes, journal identity and that per-file state. */
static int sa_load(const char *root, sa_state *st) {
    char mp[PKG_PATH_MAX], jp[PKG_PATH_MAX + 32], rec[PKG_PATH_MAX], *mraw = NULL, *jraw = NULL;
    cJSON *m, *x;
    const cJSON *v;
    bbf_sha256_ctx c;
    uint8_t dg[32];
    char hex[65], line[300];
    int i;
    memset(st, 0, sizeof *st);
    bbf_path_join(mp, sizeof mp, root, SA_MARKER);
    if (!bbf_exists(mp)) return BBF_E_NOT_FOUND;
    m = sa_read_json(mp, &mraw);
    v = m ? cJSON_GetObjectItemCaseSensitive(m, "dir") : NULL;
    if (!m || !cJSON_IsString(v) || !sa_tag_valid(v->valuestring) ||
        !cJSON_IsString(cJSON_GetObjectItemCaseSensitive(m, "schema")) ||
        strcmp(cJSON_GetObjectItemCaseSensitive(m, "schema")->valuestring, "blueberry.pkg_set_aside_pending.v1")) {
        snprintf(st->why, sizeof st->why, "the pending-recovery marker is damaged or not recognised");
        cJSON_Delete(m); bbf_free(mraw);
        return BBF_OK;
    }
    bbf_strlcpy(st->tag, v->valuestring, sizeof st->tag);
    bbf_path_join(rec, sizeof rec, root, "recovered");
    bbf_path_join(st->dir, sizeof st->dir, rec, st->tag);
    snprintf(jp, sizeof jp, "%s/%s", st->dir, SA_JOURNAL);
    st->journal = sa_read_json(jp, &jraw);
    if (!st->journal || !cJSON_IsString(cJSON_GetObjectItemCaseSensitive(st->journal, "schema")) ||
        strcmp(cJSON_GetObjectItemCaseSensitive(st->journal, "schema")->valuestring, "blueberry.pkg_set_aside_journal.v1") ||
        !cJSON_IsString(cJSON_GetObjectItemCaseSensitive(st->journal, "dir")) ||
        strcmp(cJSON_GetObjectItemCaseSensitive(st->journal, "dir")->valuestring, st->tag)) {
        snprintf(st->why, sizeof st->why, "the recovery journal of %s is missing, damaged or belongs to another recovery", st->tag);
        goto fin;
    }
    v = cJSON_GetObjectItemCaseSensitive(st->journal, "classification");
    bbf_strlcpy(st->cls, cJSON_IsString(v) ? v->valuestring : "", sizeof st->cls);
    cJSON_ArrayForEach(x, cJSON_GetObjectItemCaseSensitive(st->journal, "files")) {
        const cJSON *nm = cJSON_GetObjectItemCaseSensitive(x, "name"), *b = cJSON_GetObjectItemCaseSensitive(x, "bytes"),
                    *h = cJSON_GetObjectItemCaseSensitive(x, "sha256");
        char sp[PKG_PATH_MAX], dp[PKG_PATH_MAX + 32], hh[65];
        uint64_t nb = 0;
        sa_file *f;
        if (st->n >= SA_MAXF || !cJSON_IsString(nm) || !sa_name_allowed(nm->valuestring) || !cJSON_IsNumber(b) || !cJSON_IsString(h) ||
            strlen(h->valuestring) != 64) { snprintf(st->why, sizeof st->why, "the recovery journal lists an invalid file"); goto fin; }
        for (i = 0; i < st->n; i++) if (!strcmp(st->f[i].name, nm->valuestring)) { snprintf(st->why, sizeof st->why, "the recovery journal lists a file twice"); goto fin; }
        f = &st->f[st->n++];
        bbf_strlcpy(f->name, nm->valuestring, sizeof f->name);
        f->bytes = (uint64_t)b->valuedouble;
        bbf_strlcpy(f->sha, h->valuestring, sizeof f->sha);
        bbf_path_join(sp, sizeof sp, root, f->name);
        snprintf(dp, sizeof dp, "%s/%s", st->dir, f->name);
        f->src = bbf_exists(sp);
        f->dst = bbf_exists(dp);
        if (f->src && f->dst) { snprintf(st->why, sizeof st->why, "%s exists both in the package root and in the recovery folder (ambiguous)", f->name); goto fin; }
        if (!f->src && !f->dst) { snprintf(st->why, sizeof st->why, "%s is missing from both the package root and the recovery folder", f->name); goto fin; }
        if (bbf_sha256_file(f->src ? sp : dp, hh, &nb) != BBF_OK || nb != f->bytes || strcmp(hh, f->sha)) {
            snprintf(st->why, sizeof st->why, "%s does not match the recorded size/SHA-256 (altered after the recovery started)", f->name);
            goto fin;
        }
        if (f->dst) st->moved++; else st->pending++;
    }
    if (!st->n) { snprintf(st->why, sizeof st->why, "the recovery journal lists no file"); goto fin; }
    st->consistent = 1;
    bbf_sha256_init(&c);
    bbf_sha256_update(&c, "blueberry.pkg_set_aside_resume.v1\n", 34);
    bbf_sha256_update(&c, mraw, strlen(mraw));
    bbf_sha256_update(&c, "\n", 1);
    bbf_sha256_update(&c, st->tag, strlen(st->tag));
    for (i = 0; i < st->n; i++) {
        snprintf(line, sizeof line, "\n%s %d %d %llu %s", st->f[i].name, st->f[i].src, st->f[i].dst, (unsigned long long)st->f[i].bytes, st->f[i].sha);
        bbf_sha256_update(&c, line, strlen(line));
    }
    bbf_sha256_final(&c, dg);
    bbf_hex_encode(dg, 32, hex);
    snprintf(st->token, sizeof st->token, "interrupted_recovery:%s", hex);
fin:
    cJSON_Delete(m);
    bbf_free(mraw);
    bbf_free(jraw);
    return BBF_OK;
}

static void diag_interrupted(diag *d, const char *root) {
    sa_state st;
    char msg[400];
    if (sa_load(root, &st) == BBF_E_NOT_FOUND) return;
    if (st.consistent)
        snprintf(msg, sizeof msg, "set-aside into recovered/%s was interrupted: %d file(s) moved, %d still in place (state consistent: "
                 "explicit completion or rollback available)", st.tag, st.moved, st.pending);
    else
        snprintf(msg, sizeof msg, "an interrupted set-aside cannot be resumed automatically: %s (nothing will be changed; restore manually)", st.why);
    finding(d, SA_MARKER, C_INTERRUPTED, 1, msg, NULL);
    d->recovery = cJSON_CreateObject();
    cJSON_AddStringToObject(d->recovery, "dir", st.tag);
    cJSON_AddStringToObject(d->recovery, "classification", st.cls);
    cJSON_AddNumberToObject(d->recovery, "moved", st.moved);
    cJSON_AddNumberToObject(d->recovery, "pending", st.pending);
    cJSON_AddBoolToObject(d->recovery, "resume_allowed", st.consistent);
    if (st.consistent) cJSON_AddStringToObject(d->recovery, "confirmation", st.token);
    else cJSON_AddStringToObject(d->recovery, "reason", st.why);
    cJSON_Delete(st.journal);
}

/* journal progress (best effort: the file system is the truth; the journal is the identity record) */
static void sa_journal_progress(sa_state *st, const char *state, int crash_i, const char *crash_name) {
    char jp[PKG_PATH_MAX + 32];
    cJSON *mv;
    int i;
    if (!st->journal) return;
    sa_set_state(st->journal, state);
    cJSON_DeleteItemFromObjectCaseSensitive(st->journal, "moved");
    mv = cJSON_AddArrayToObject(st->journal, "moved");
    for (i = 0; i < st->n; i++) if (st->f[i].dst) cJSON_AddItemToArray(mv, cJSON_CreateString(st->f[i].name));
    snprintf(jp, sizeof jp, "%s/%s", st->dir, SA_JOURNAL);
    sa_write_json(jp, st->journal);
    if (crash_name) sa_crash(crash_name, crash_i);
}

/* RECOVERY.json outcome (O1: a rollback is recorded as such, never left listing files as moved) */
static void sa_record_outcome(const char *dir, const char *state, const char *detail) {
    char rp[PKG_PATH_MAX + 32];
    cJSON *r;
    snprintf(rp, sizeof rp, "%s/%s", dir, SA_RECORD);
    r = sa_read_json(rp, NULL);
    if (!r) return;
    sa_set_state(r, state);
    cJSON_DeleteItemFromObjectCaseSensitive(r, "outcome_detail");
    cJSON_AddStringToObject(r, "outcome_detail", detail ? detail : "");
    cJSON_DeleteItemFromObjectCaseSensitive(r, "outcome_ms");
    cJSON_AddNumberToObject(r, "outcome_ms", (double)bbf_unix_ms());
    sa_write_json(rp, r);
    cJSON_Delete(r);
}

static int sa_unmark(const char *root, const char *crash) {
    char mp[PKG_PATH_MAX];
    int rc;
    bbf_path_join(mp, sizeof mp, root, SA_MARKER);
    rc = bbf_remove(mp);
    if (rc == BBF_OK && crash) sa_crash(crash, -1);
    return rc;
}

/* move file i forward (root -> dir) or back (dir -> root), never replacing */
static int sa_move(const char *root, sa_state *st, int i, int forward) {
    char sp[PKG_PATH_MAX], dp[PKG_PATH_MAX + 32], h[65];
    uint64_t n = 0;
    int rc;
    bbf_path_join(sp, sizeof sp, root, st->f[i].name);
    snprintf(dp, sizeof dp, "%s/%s", st->dir, st->f[i].name);
    /* identity right before the move: exactly the recorded bytes */
    if (bbf_sha256_file(forward ? sp : dp, h, &n) != BBF_OK || n != st->f[i].bytes || strcmp(h, st->f[i].sha)) return BBF_E_CONFLICT;
#if defined(BBF_PKG_TEST_TRUST)
    if (forward && g_fail_move_at >= 0 && st->moved == g_fail_move_at) { g_fail_move_at = -1; return BBF_E_IO; }
#endif
    rc = forward ? bbf_rename_noreplace(sp, dp) : bbf_rename_noreplace(dp, sp);
    if (rc == BBF_OK) { st->f[i].dst = forward; st->f[i].src = !forward; if (forward) { st->moved++; st->pending--; } else { st->moved--; st->pending++; } }
    return rc;
}

static int sa_sorted(sa_state *st, int *idx) {   /* indices in SA_ORDER order */
    int k = 0, o, i;
    for (o = 0; o < SA_MAXF; o++) for (i = 0; i < st->n; i++) if (sa_order_index(st->f[i].name) == o) idx[k++] = i;
    return k;
}

/* rolls every moved file back; 0 on success. Marker kept on failure (the root stays refused). */
static int sa_rollback(const char *root, sa_state *st, const char *crash_prefix) {
    int idx[SA_MAXF], k = sa_sorted(st, idx), j, bad = 0;
    char cp[64];
    for (j = k - 1; j >= 0; j--) {   /* reverse order: the main database goes back first */
        int i = idx[j];
        if (!st->f[i].dst) continue;
        if (sa_move(root, st, i, 0) != BBF_OK) { bad++; continue; }
        snprintf(cp, sizeof cp, "%s.back", crash_prefix);
        sa_journal_progress(st, "rolling_back", j, cp);
    }
    return bad;
}


static int sa_report(sa_state *st, const char *root, const char *outcome, char **report_json) {
    cJSON *r;
    char *t;
    int i;
    (void)root;
    if (!report_json) return BBF_OK;
    r = cJSON_CreateObject();
    cJSON_AddStringToObject(r, "schema", "blueberry.pkg_set_aside.v1");
    cJSON_AddStringToObject(r, "state", outcome);
    cJSON_AddStringToObject(r, "classification", st->cls);
    cJSON_AddStringToObject(r, "recovery_dir", st->dir);
    {
        cJSON *a = cJSON_AddArrayToObject(r, "files");
        for (i = 0; i < st->n; i++) {
            cJSON *f = cJSON_CreateObject();
            cJSON_AddStringToObject(f, "name", st->f[i].name);
            cJSON_AddNumberToObject(f, "bytes", (double)st->f[i].bytes);
            cJSON_AddStringToObject(f, "sha256", st->f[i].sha);
            cJSON_AddStringToObject(f, "location", st->f[i].dst ? "recovered" : "packages_root");
            cJSON_AddItemToArray(a, f);
        }
    }
    t = cJSON_PrintUnformatted(r);
    cJSON_Delete(r);
    if (t) { size_t l = strlen(t); *report_json = (char *)bbf_alloc(l + 1); if (*report_json) memcpy(*report_json, t, l + 1); cJSON_free(t); }
    return BBF_OK;
}

/* forward moves of every pending file (companions first, packages.db last), then commit. On a move failure: roll back. */
static int sa_finish(const char *root, sa_state *st, const char *pfx, char **report_json, bbf_error *err) {
    int idx[SA_MAXF], k = sa_sorted(st, idx), j, rc = BBF_OK;
    char cp[64];
    for (j = 0; j < k; j++) {
        int i = idx[j];
        if (st->f[i].dst) continue;
        if ((rc = sa_move(root, st, i, 1)) != BBF_OK) break;
        snprintf(cp, sizeof cp, "%s.moved", pfx);
        sa_crash(cp, j);
        snprintf(cp, sizeof cp, "%s.journal", pfx);
        sa_journal_progress(st, "moving", j, cp);
    }
    if (rc != BBF_OK) {
        int was = st->moved, bad = sa_rollback(root, st, pfx);
        if (bad) {
            sa_journal_progress(st, "rollback_incomplete", -1, NULL);
            sa_record_outcome(st->dir, "rollback_incomplete", "a move failed and not every file could be renamed back: the root stays refused");
            return bbf_err(err, BBF_E_IO, "pkg", "set-aside interrupted (%s) and %d file(s) could not be restored: the registry stays refused until "
                           "the recovery is resumed (nothing deleted)", bbf_status_name(rc), bad);
        }
        sa_journal_progress(st, "rolled_back", -1, NULL);
        sa_record_outcome(st->dir, "rolled_back", "a move failed; every moved file was renamed back to its place");
        sa_unmark(root, NULL);
        return bbf_err(err, rc == BBF_E_CONFLICT ? BBF_E_CONFLICT : rc == BBF_E_BUSY ? BBF_E_BUSY : BBF_E_IO, "pkg",
                       "set-aside interrupted (%s); %d of %d moved file(s) restored to their place: registry unchanged", bbf_status_name(rc), was, was);
    }
    sa_journal_progress(st, "complete", -1, NULL);
    sa_record_outcome(st->dir, "complete", "every blocking file renamed into this folder; nothing deleted");
    snprintf(cp, sizeof cp, "%s.completed", pfx);
    sa_crash(cp, -1);
    snprintf(cp, sizeof cp, "%s.unmarked", pfx);
    if ((rc = sa_unmark(root, cp)) != BBF_OK) return bbf_err(err, rc, "pkg", "set-aside finished but the pending marker could not be removed");
    pkg_log_set_aside(root, st->dir, st->n);
    sa_report(st, root, "complete", report_json);
    bbf_err_clear(err);
    return BBF_OK;
}

/* a fresh set-aside under the exclusive lock */
static int set_aside_locked(const char *root, const char *confirm_class, const char *confirm_token, char **report_json, bbf_error *err) {
    char rec[PKG_PATH_MAX], tag[96], mp[PKG_PATH_MAX], jp[PKG_PATH_MAX + 32], rp[PKG_PATH_MAX + 32];
    cJSON *j = NULL, *x, *files, *rj, *mk;
    sa_state st;
    int cls, i, db_blocks = 0, json_blocks = 0, rc;
    if (report_json) *report_json = NULL;
    if (!confirm_class || !*confirm_class) return bbf_err(err, BBF_E_ARG, "pkg", "packages_root and the confirmed class are required");
    bbf_path_join(mp, sizeof mp, root, SA_MARKER);
    if (bbf_exists(mp)) return bbf_err(err, BBF_E_STATE, "pkg", "an earlier set-aside is unfinished: resume (complete or roll back) it first; nothing changed");
    if (pkg_diag_classify(root, NULL, &j, &cls) != BBF_OK || !j) return bbf_err(err, BBF_E_INTERNAL, "pkg", "diagnosis failed (nothing changed)");
    if (strcmp(confirm_class, pkg_diag_class_name(cls))) {
        cJSON_Delete(j);
        return bbf_err(err, BBF_E_CONFLICT, "pkg", "registry is now classified \"%s\", not the confirmed \"%s\": nothing changed", pkg_diag_class_name(cls), confirm_class);
    }
    if (confirm_token) {
        char now[128];
        if (pkg_diag_confirmation(root, cls, now, sizeof now) != BBF_OK || strcmp(now, confirm_token)) {
            cJSON_Delete(j);
            return bbf_err(err, BBF_E_CONFLICT, "pkg", "the registry files changed after the diagnosis the user confirmed (stale confirmation): nothing changed");
        }
    }
    if (cls != C_FOREIGN && cls != C_CORRUPT && cls != C_UNKNOWN && cls != C_INCOMPLETE) {
        cJSON_Delete(j);
        return bbf_err(err, BBF_E_STATE, "pkg", "a %s registry is never set aside (%s): nothing changed", pkg_diag_class_name(cls), advice(cls));
    }
    cJSON_ArrayForEach(x, cJSON_GetObjectItemCaseSensitive(j, "findings")) {
        const char *a = cJSON_GetObjectItemCaseSensitive(x, "artifact")->valuestring;
        if (!cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(x, "blocks_open"))) continue;
        if (!strncmp(a, "packages.db", 11) && sa_name_allowed(a)) db_blocks = 1;   /* the main file or a companion */
        else if (!strcmp(a, "registry.json") || !strcmp(a, "journal.json")) json_blocks = 1;
        else { cJSON_Delete(j); return bbf_err(err, BBF_E_STATE, "pkg", "%s blocks the open: it is not set aside by this operation (nothing changed)", a); }
    }
    memset(&st, 0, sizeof st);
    bbf_strlcpy(st.cls, pkg_diag_class_name(cls), sizeof st.cls);
    for (i = 0; i < SA_MAXF; i++) {
        const char *nm = SA_ORDER[i];
        int isdb = !strncmp(nm, "packages.db", 11);
        char sp[PKG_PATH_MAX];
        uint64_t n = 0;
        if ((isdb && !db_blocks) || (!isdb && !json_blocks)) continue;
        bbf_path_join(sp, sizeof sp, root, nm);
        if (!bbf_exists(sp)) continue;
        bbf_strlcpy(st.f[st.n].name, nm, sizeof st.f[st.n].name);
        if (bbf_sha256_file(sp, st.f[st.n].sha, &n) != BBF_OK) { cJSON_Delete(j); return bbf_err(err, BBF_E_IO, "pkg", "%s cannot be read (nothing changed)", nm); }
        st.f[st.n].bytes = n;
        st.f[st.n].src = 1;
        st.n++;
        st.pending++;
    }
    if (!st.n) { cJSON_Delete(j); return bbf_err(err, BBF_E_STATE, "pkg", "no blocking file to set aside (nothing changed)"); }
    bbf_path_join(rec, sizeof rec, root, "recovered");
    for (i = 0; i < 100; i++) {   /* a unique, new folder: never reuse or merge into an earlier recovery */
        if (i) snprintf(tag, sizeof tag, "%lld-%s-%d", (long long)bbf_unix_ms(), st.cls, i);
        else snprintf(tag, sizeof tag, "%lld-%s", (long long)bbf_unix_ms(), st.cls);
        if (bbf_path_join(st.dir, sizeof st.dir, rec, tag) != BBF_OK || !bbf_exists(st.dir)) break;
    }
    if (i == 100 || bbf_exists(st.dir) || bbf_mkdirs(st.dir) != BBF_OK) { cJSON_Delete(j); return bbf_err(err, BBF_E_IO, "pkg", "cannot create the recovery folder (nothing changed)"); }
    bbf_strlcpy(st.tag, tag, sizeof st.tag);
    /* 1. record + journal (nothing moved yet) */
    rj = cJSON_CreateObject();
    cJSON_AddStringToObject(rj, "schema", "blueberry.pkg_set_aside.v1");
    cJSON_AddStringToObject(rj, "classification", st.cls);
    cJSON_AddNumberToObject(rj, "ms", (double)bbf_unix_ms());
    cJSON_AddStringToObject(rj, "packages_root", root);
    cJSON_AddStringToObject(rj, "state", "in_progress");
    cJSON_AddItemToObject(rj, "diagnosis", j);
    st.journal = cJSON_CreateObject();
    cJSON_AddStringToObject(st.journal, "schema", "blueberry.pkg_set_aside_journal.v1");
    cJSON_AddStringToObject(st.journal, "dir", st.tag);
    cJSON_AddStringToObject(st.journal, "classification", st.cls);
    cJSON_AddStringToObject(st.journal, "state", "prepared");
    files = cJSON_AddArrayToObject(st.journal, "files");
    for (i = 0; i < st.n; i++) {
        cJSON *f = cJSON_CreateObject();
        cJSON_AddStringToObject(f, "name", st.f[i].name);
        cJSON_AddNumberToObject(f, "bytes", (double)st.f[i].bytes);
        cJSON_AddStringToObject(f, "sha256", st.f[i].sha);
        cJSON_AddItemToArray(files, f);
    }
    cJSON_AddItemReferenceToObject(rj, "files", files);
    snprintf(rp, sizeof rp, "%s/%s", st.dir, SA_RECORD);
    snprintf(jp, sizeof jp, "%s/%s", st.dir, SA_JOURNAL);
    rc = sa_write_json(rp, rj);
    if (rc == BBF_OK) rc = sa_write_json(jp, st.journal);
    cJSON_Delete(rj);
    if (rc != BBF_OK) { cJSON_Delete(st.journal); bbf_rmtree(st.dir); return bbf_err(err, rc, "pkg", "cannot write the recovery record (nothing changed)"); }
    sa_crash("pkg.setaside.prepared", -1);
    /* 2. the pending marker: from now on every open refuses this root */
    mk = cJSON_CreateObject();
    cJSON_AddStringToObject(mk, "schema", "blueberry.pkg_set_aside_pending.v1");
    cJSON_AddStringToObject(mk, "dir", st.tag);
    cJSON_AddNumberToObject(mk, "ms", (double)bbf_unix_ms());
    rc = sa_write_json(mp, mk);
    cJSON_Delete(mk);
    if (rc != BBF_OK) {
        sa_record_outcome(st.dir, "not_started", "the pending marker could not be written");
        cJSON_Delete(st.journal);
        return bbf_err(err, rc, "pkg", "cannot write the pending-recovery marker (nothing changed)");
    }
    sa_crash("pkg.setaside.marked", -1);
    /* 3. + 4. */
    rc = sa_finish(root, &st, "pkg.setaside", report_json, err);
    cJSON_Delete(st.journal);
    return rc;
}

/* exclusive registry lock (this and every other process), then fn. No exclusivity -> BUSY, nothing moved. */
static int with_exclusive(const char *root, int (*fn)(const char *, const void *, char **, bbf_error *), const void *arg, char **report_json, bbf_error *err) {
    char lp[PKG_PATH_MAX];
    bbf_file_lock *lk = NULL;
    bbf_error le;
    int rc;
    if (report_json) *report_json = NULL;
    if (!root || !*root) return bbf_err(err, BBF_E_ARG, "pkg", "packages_root required");
    if ((rc = pkg_path_local(root, "packages_root", err)) != BBF_OK) return rc;
    if (pkg_live_on_root(root)) return bbf_err(err, BBF_E_BUSY, "pkg", "a package manager is open on this root: close it first (nothing changed)");
    if (!bbf_exists(root)) return bbf_err(err, BBF_E_STATE, "pkg", "package root does not exist (nothing to set aside)");
    bbf_err_clear(&le);
    if (bbf_path_join(lp, sizeof lp, root, PKG_ROOT_LOCK_NAME) != BBF_OK) return bbf_err(err, BBF_E_ARG, "pkg", "path too long");
    if ((rc = bbf_file_lock_acquire(lp, 0, &lk, &le)) != BBF_OK)
        return bbf_err(err, BBF_E_BUSY, "pkg", "exclusive access to the package registry could not be established (another Blueberry window, the updater or a restore holds it): nothing changed [%s]", le.message);
    rc = fn(root, arg, report_json, err);
    bbf_file_unlock(lk);
    return rc;
}

typedef struct sa_args { const char *cls, *token; int action; } sa_args;
static int fn_set_aside(const char *root, const void *a, char **rep, bbf_error *err) {
    const sa_args *x = (const sa_args *)a;
    return set_aside_locked(root, x->cls, x->token, rep, err);
}

static int fn_resume(const char *root, const void *a, char **rep, bbf_error *err) {
    const sa_args *x = (const sa_args *)a;
    sa_state st;
    int rc;
    if (sa_load(root, &st) == BBF_E_NOT_FOUND) return bbf_err(err, BBF_E_STATE, "pkg", "no interrupted set-aside to resume (nothing changed)");
    if (!st.consistent) { cJSON_Delete(st.journal); return bbf_err(err, BBF_E_STATE, "pkg", "the interrupted set-aside cannot be resumed: %s (nothing changed)", st.why); }
    if (strcmp(st.token, x->token)) { cJSON_Delete(st.journal); return bbf_err(err, BBF_E_CONFLICT, "pkg", "the recovery state changed after the diagnosis the user confirmed (stale confirmation): nothing changed"); }
    if (x->action == BBF_PKG_RESUME_COMPLETE) {
        rc = sa_finish(root, &st, "pkg.resume", rep, err);
    } else {
        int bad = sa_rollback(root, &st, "pkg.resume");
        if (bad) {
            sa_journal_progress(&st, "rollback_incomplete", -1, NULL);
            rc = bbf_err(err, BBF_E_IO, "pkg", "%d file(s) could not be renamed back: the registry stays refused (nothing deleted)", bad);
        } else {
            sa_journal_progress(&st, "rolled_back", -1, NULL);
            sa_record_outcome(st.dir, "rolled_back", "explicit rollback of an interrupted set-aside: every file renamed back to its place");
            sa_crash("pkg.resume.rolledback", -1);
            rc = sa_unmark(root, NULL);
            if (rc == BBF_OK) { sa_report(&st, root, "rolled_back", rep); bbf_err_clear(err); }
            else rc = bbf_err(err, rc, "pkg", "rolled back but the pending marker could not be removed");
        }
    }
    cJSON_Delete(st.journal);
    return rc;
}

int bbf_pkg__set_aside_registry(const char *packages_root, const char *confirm_class, char **report_json, bbf_error *err) {
    sa_args a;
    if (!confirm_class || !*confirm_class) { if (report_json) *report_json = NULL; return bbf_err(err, BBF_E_ARG, "pkg", "packages_root and the confirmed class are required"); }
    a.cls = confirm_class; a.token = NULL; a.action = 0;
    return with_exclusive(packages_root, fn_set_aside, &a, report_json, err);
}

/* CR-D1 public: the confirmation must be the "confirmation" string of a diagnosis the user was shown */
int bbf_pkg_set_aside_registry(const char *packages_root, const char *confirmation, char **report_json, bbf_error *err) {
    char cls[48];
    const char *c = confirmation ? strchr(confirmation, ':') : NULL;
    sa_args a;
    if (report_json) *report_json = NULL;
    if (!c || c == confirmation || (size_t)(c - confirmation) >= sizeof cls || strlen(c + 1) != 64)
        return bbf_err(err, BBF_E_ARG, "pkg", "a confirmation token from bbf_pkg_diagnose_json is required (nothing changed)");
    memcpy(cls, confirmation, (size_t)(c - confirmation));
    cls[c - confirmation] = 0;
    if (!strcmp(cls, "interrupted_recovery")) return bbf_err(err, BBF_E_STATE, "pkg", "an interrupted set-aside is resumed with bbf_pkg_set_aside_resume (nothing changed)");
    a.cls = cls; a.token = confirmation; a.action = 0;
    return with_exclusive(packages_root, fn_set_aside, &a, report_json, err);
}

/* PH03 A03 R4 public: complete (BBF_PKG_RESUME_COMPLETE) or roll back (BBF_PKG_RESUME_ROLLBACK) an interrupted set-aside */
int bbf_pkg_set_aside_resume(const char *packages_root, const char *confirmation, int action, char **report_json, bbf_error *err) {
    sa_args a;
    if (report_json) *report_json = NULL;
    if (!confirmation || strncmp(confirmation, "interrupted_recovery:", 21) || strlen(confirmation) != 21 + 64)
        return bbf_err(err, BBF_E_ARG, "pkg", "the recovery confirmation from bbf_pkg_diagnose_json is required (nothing changed)");
    if (action != BBF_PKG_RESUME_COMPLETE && action != BBF_PKG_RESUME_ROLLBACK) return bbf_err(err, BBF_E_ARG, "pkg", "action must be complete or rollback");
    a.cls = NULL; a.token = confirmation; a.action = action;
    return with_exclusive(packages_root, fn_resume, &a, report_json, err);
}

char *bbf_pkg_diagnose_json(const char *packages_root, const char *app_root, bbf_error *err) {
    return bbf_pkg__diagnose_json(packages_root, app_root, err);
}

/* PH03 A03 R4/R6: the pre-open gate. 1 + err when the root must not be opened (no SQLite access has happened). */
int pkg_diag_open_gate(const char *packages_root, bbf_error *err) {
    cJSON *j = NULL, *x, *f = NULL;
    int cls, code;
    const char *detail = "";
    if (pkg_diag_classify(packages_root, NULL, &j, &cls) != BBF_OK || !j) { bbf_err(err, BBF_E_INTERNAL, "pkg", "registry diagnosis failed: refused before any registry access"); return 1; }
    if (!cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(j, "blocks_open"))) { cJSON_Delete(j); return 0; }
    cJSON_ArrayForEach(x, cJSON_GetObjectItemCaseSensitive(j, "findings"))
        if (cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(x, "blocks_open"))) { f = x; break; }
    if (f && cJSON_IsString(cJSON_GetObjectItemCaseSensitive(f, "detail"))) detail = cJSON_GetObjectItemCaseSensitive(f, "detail")->valuestring;
    code = cls == C_NEWER ? BBF_E_INCOMPATIBLE : cls == C_INTERRUPTED ? BBF_E_STATE : BBF_E_FORMAT;
    if (cls == C_FOREIGN || cls == C_UNKNOWN)
        bbf_err(err, code, "pkg", "packages.db is not a Blueberry package registry (%s): refused before any SQLite access", detail);
    else
        bbf_err(err, code, "pkg", "package registry refused before any SQLite access: %s", detail);
    cJSON_Delete(j);
    return 1;
}

void pkg_log_set_aside(const char *root, const char *dir, int n) {
    bbf_log(BBF_LOG_WARN, "pkg", "N-13: %d registry file(s) under %s set aside (renamed, not deleted) into %s by explicit request", n, root, dir);
}
