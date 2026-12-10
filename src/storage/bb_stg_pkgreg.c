/* C-STORAGE implementation of the shared package registry persistence (include/bbf/bbf_pkgreg.h, PH02-DEC-011,
 * contract v1.2.0 / PH02-CR-002 r2; derived from the reviewed storage-private proposal bb_storage_pkgreg.h @ 599fdae,
 * which this file replaces).
 *
 * One app-scope SQLite WAL database <packages_root>/packages.db (synchronous=FULL: every commit is durable at return,
 * D11-3), its own versioned migrations (PKGREG_STEPS), integrity-first open and the shared connection helpers
 * (bb_stg_db.c, the single bbf_sqlite3). Storage persists D's document, journal and fences; it never interprets the
 * document beyond "is a JSON object" and never interprets journal entries.
 *
 * Schema (user_version):
 *   1  pkgreg_meta, pkgreg_doc (one row, rev), pkgreg_journal (seq = first-put order)  [the proposal, kept verbatim]
 *   2  pkgreg_fence (active fences, one per (package_id, version)), pkgreg_fence_event (append-only history of every
 *      fence set/clear with the document rev of its commit), meta "incarnation" (random id, renewed by every restore)
 *      and "legacy_checked" (the one-time legacy import decision, D11-8).
 *   3  (contract v1.3.0, PH02-CR-003 r2, CR3-01) installed-version membership: pkgreg_member (the authoritative set of
 *      installed (package_id, version) pairs, written only by D through bbf_pkgreg_commit_ex, never derived from the
 *      document), pkgreg_member_event (append-only history of every add/remove/reset/valid/invalid with its commit rev),
 *      meta "membership_valid" (0/1) and pkgreg_migration (registered steps with their SHA-256 checksums, verified at
 *      every open). The migration to 3 runs only after a verified pre-migration backup kept beside the database
 *      (packages.db.pre-migration-s<from>-<ms>); the migrated set starts INVALID, so does a new database, a legacy
 *      import, a restore and a reset, until D commits mark_valid. A database whose schema is newer than this build is
 *      refused (BBF_E_INCOMPATIBLE) before anything is read beyond its user_version, written or migrated.
 * Registry epoch for bbf_pin_add_verified (V0..V4): "<incarnation>:<max fence_event seq>:<max member_event seq>" over
 * ALL versions, so any fence or membership event, and any restore (new incarnation), between V0 and V2 is detected.
 * Fence epoch (D11-2, adversarial interleaving "fence read after fence retirement"): for one (package_id, version) the
 * epoch is "<incarnation>:<max fence_event seq>". bbf_pin_add reads it before committing the pin and again, in a fresh
 * read, after the commit; any difference (a fence was set or cleared, or packages.db was restored, in between) means
 * the pin cannot be shown to be safe and it is released (an absent fence alone never proves that a version is installed).
 * Locks: every handle holds <packages_root>/packages.lock SHARED for its lifetime and every fence probe holds it shared
 * for the read; bbf_pkgreg_restore takes it EXCLUSIVELY without waiting (BBF_E_BUSY while any handle or probe is open,
 * in any process). Writers wait at most 2 s for SQLite (BBF_E_BUSY afterwards). */
#include "bb_stg_internal.h"
#include "bbf/bbf_pkgreg.h"
#include "bbf/bbf_crypto.h"
#include "bbf/bbf_file.h"
#include "../platform/bbf_platform_internal.h"   /* A04: bbf__wpath (A-internal helper, not contract) */
#include <stddef.h>
#include <string.h>
#if defined(_WIN32)
#include <windows.h>
#else
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#if defined(__linux__) && !defined(F_OFD_SETLK)
#define F_OFD_SETLK 37   /* Linux open-file-description lock (glibc exposes it only with _GNU_SOURCE) */
#endif
#endif

#define PKGREG_BUSY_MS 2000
#define PKGREG_LATEST 3

struct bbf_pkgreg {
    sqlite3 *db;
    bb_stg_lock lock;
    char root[BB_STG_PATH_MAX];
    char path[BB_STG_PATH_MAX];
    int schema;
    int imported;
    char report[512];
};

static const char *const PKGREG_M1 =
    "CREATE TABLE pkgreg_meta(k TEXT PRIMARY KEY, v TEXT NOT NULL) STRICT;"
    "CREATE TABLE pkgreg_doc(id INTEGER PRIMARY KEY CHECK(id = 1), body TEXT NOT NULL CHECK(json_valid(body) AND"
    "  json_type(body) = 'object'), rev INTEGER NOT NULL CHECK(rev >= 1), updated_ms INTEGER NOT NULL) STRICT;"
    "CREATE TABLE pkgreg_journal(seq INTEGER PRIMARY KEY AUTOINCREMENT, txid TEXT NOT NULL UNIQUE CHECK(length(txid)"
    "  BETWEEN 1 AND 64 AND txid NOT GLOB '*[^A-Za-z0-9._-]*'), entry TEXT NOT NULL CHECK(json_valid(entry) AND"
    "  json_type(entry) = 'object'), updated_ms INTEGER NOT NULL);"
    "PRAGMA user_version = 1;";
static const char *const PKGREG_M2 =
    "CREATE TABLE pkgreg_fence(package_id TEXT NOT NULL CHECK(length(package_id) BETWEEN 1 AND 128 AND"
    "  package_id NOT GLOB '*[^a-z0-9._-]*'), version TEXT NOT NULL CHECK(length(version) BETWEEN 1 AND 64),"
    "  txid TEXT NOT NULL CHECK(length(txid) BETWEEN 1 AND 64 AND txid NOT GLOB '*[^A-Za-z0-9._-]*'),"
    "  created_ms INTEGER NOT NULL, PRIMARY KEY(package_id, version)) STRICT;"
    "CREATE TABLE pkgreg_fence_event(seq INTEGER PRIMARY KEY AUTOINCREMENT, package_id TEXT NOT NULL, version TEXT NOT NULL,"
    "  txid TEXT NOT NULL, kind TEXT NOT NULL CHECK(kind IN ('set','clear')), rev INTEGER NOT NULL, ms INTEGER NOT NULL);"
    "CREATE INDEX pkgreg_fence_event_pv ON pkgreg_fence_event(package_id, version, seq);"
    "CREATE TRIGGER pkgreg_fence_event_no_update BEFORE UPDATE ON pkgreg_fence_event BEGIN"
    "  SELECT RAISE(ABORT, 'immutable: fence history is append-only'); END;"
    "CREATE TRIGGER pkgreg_fence_event_no_delete BEFORE DELETE ON pkgreg_fence_event BEGIN"
    "  SELECT RAISE(ABORT, 'immutable: fence history is append-only'); END;"
    "PRAGMA user_version = 2;";
static const char *const PKGREG_M3 =
    "CREATE TABLE pkgreg_migration(version INTEGER PRIMARY KEY, checksum TEXT NOT NULL CHECK(length(checksum) = 64),"
    "  applied_ms INTEGER NOT NULL) STRICT;"
    "CREATE TABLE pkgreg_member(package_id TEXT NOT NULL CHECK(length(package_id) BETWEEN 1 AND 128 AND"
    "  package_id NOT GLOB '*[^a-z0-9._-]*'), version TEXT NOT NULL CHECK(length(version) BETWEEN 1 AND 64),"
    "  since_rev INTEGER NOT NULL, PRIMARY KEY(package_id, version)) STRICT;"
    "CREATE TABLE pkgreg_member_event(seq INTEGER PRIMARY KEY AUTOINCREMENT, package_id TEXT, version TEXT,"
    "  kind TEXT NOT NULL CHECK(kind IN ('add','remove','reset','valid','invalid')), note TEXT, rev INTEGER NOT NULL,"
    "  ms INTEGER NOT NULL);"
    "CREATE TRIGGER pkgreg_member_event_no_update BEFORE UPDATE ON pkgreg_member_event BEGIN"
    "  SELECT RAISE(ABORT, 'immutable: membership history is append-only'); END;"
    "CREATE TRIGGER pkgreg_member_event_no_delete BEFORE DELETE ON pkgreg_member_event BEGIN"
    "  SELECT RAISE(ABORT, 'immutable: membership history is append-only'); END;"
    "PRAGMA user_version = 3;";

/* ---------------------------------------------------------------- storage binding (bbf_pkgreg_bind_storage) */
static char g_bound[BB_STG_PATH_MAX];
static int g_bound_set;

int bbf_pkgreg_bind_storage(const char *packages_root, bbf_error *err) {
    sqlite3_mutex *m;
    int rc = BBF_OK;
    if (!packages_root || !packages_root[0] || strlen(packages_root) + 16 >= sizeof g_bound)
        return bbf_err(err, BBF_E_ARG, "storage", "packages_root is required");
    if (bbf_path_is_local(packages_root, err) != BBF_OK) return bbf_err(err, BBF_E_FORBIDDEN, "storage", "packages_root is not on a local volume");
    if (sqlite3_initialize() != SQLITE_OK) return bbf_err(err, BBF_E_DB, "storage", "SQLite initialisation failed");
    m = sqlite3_mutex_alloc(SQLITE_MUTEX_STATIC_APP2);
    sqlite3_mutex_enter(m);
    if (g_bound_set && strcmp(g_bound, packages_root) != 0)
        rc = bbf_err(err, BBF_E_STATE, "storage", "storage is already bound to another packages root (bind once at startup)");
    else { bbf_strlcpy(g_bound, packages_root, sizeof g_bound); g_bound_set = 1; }
    sqlite3_mutex_leave(m);
    return rc;
}

int bb_stg_pkgreg_bound(char *out, size_t cap) {
    sqlite3_mutex *m;
    int rc;
    if (sqlite3_initialize() != SQLITE_OK) return BBF_E_DB;
    m = sqlite3_mutex_alloc(SQLITE_MUTEX_STATIC_APP2);
    sqlite3_mutex_enter(m);
    rc = g_bound_set ? BBF_OK : BBF_E_UNAVAILABLE;
    if (!rc && out) bbf_strlcpy(out, g_bound, cap);
    sqlite3_mutex_leave(m);
    return rc;
}

#if defined(BB_STG_TEST_HOOKS)
void bb_stg_test_unbind_pkgreg(void) {
    sqlite3_mutex *m;
    sqlite3_initialize();
    m = sqlite3_mutex_alloc(SQLITE_MUTEX_STATIC_APP2);
    sqlite3_mutex_enter(m);
    g_bound_set = 0;
    g_bound[0] = 0;
    sqlite3_mutex_leave(m);
}
#endif

/* ---------------------------------------------------------------- helpers */
static void rep(bbf_pkgreg *r, const char *m) {
    size_t u = strlen(r->report);
    if (u + strlen(m) + 2 < sizeof r->report) { if (u) r->report[u++] = ';'; bbf_strlcpy(r->report + u, m, sizeof r->report - u); }
}
static int user_version(sqlite3 *db) {
    sqlite3_stmt *st = bb_stg_prep(db, "PRAGMA user_version", "");
    int v = -1;
    if (st && sqlite3_step(st) == SQLITE_ROW) v = sqlite3_column_int(st, 0);
    sqlite3_finalize(st);
    return v;
}
static int64_t q_int(sqlite3 *db, const char *sql, int64_t def) {
    sqlite3_stmt *st = bb_stg_prep(db, sql, "");
    int64_t v = def;
    if (st && sqlite3_step(st) == SQLITE_ROW) v = sqlite3_column_int64(st, 0);
    sqlite3_finalize(st);
    return v;
}
static int64_t q_int_ss(sqlite3 *db, const char *sql, const char *a, const char *b) {
    sqlite3_stmt *st = bb_stg_prep(db, sql, "ss", a, b);
    int64_t v = -1;
    if (st && sqlite3_step(st) == SQLITE_ROW) v = sqlite3_column_int64(st, 0);
    sqlite3_finalize(st);
    return v;
}
static int meta_get(sqlite3 *db, const char *k, char *out, size_t cap) {
    sqlite3_stmt *st = bb_stg_prep(db, "SELECT v FROM pkgreg_meta WHERE k=?", "s", k);
    int found = 0;
    if (out && cap) out[0] = 0;
    if (st && sqlite3_step(st) == SQLITE_ROW) { found = 1; if (out) bbf_strlcpy(out, bb_stg_col(st, 0), cap); }
    sqlite3_finalize(st);
    return found;
}
static int meta_get_is(sqlite3 *db, const char *k, const char *want) {
    char v[40];
    return meta_get(db, k, v, sizeof v) && !strcmp(v, want);
}
static int meta_put(sqlite3 *db, const char *k, const char *v) {
    return bb_stg_step_done(bb_stg_prep(db, "INSERT INTO pkgreg_meta(k, v) VALUES(?, ?) ON CONFLICT(k) DO UPDATE SET v=excluded.v", "ss", k, v));
}
static int txid_ok(const char *t) {
    size_t i, n = t ? strlen(t) : 0;
    if (n < 1 || n > 64) return 0;
    for (i = 0; i < n; i++)
        if (!((t[i] >= 'a' && t[i] <= 'z') || (t[i] >= 'A' && t[i] <= 'Z') || (t[i] >= '0' && t[i] <= '9') || t[i] == '.' || t[i] == '_' || t[i] == '-')) return 0;
    return 1;
}
static int pkg_id_ok(const char *p) {
    size_t i, n = p ? strlen(p) : 0;
    if (n < 1 || n > 128) return 0;
    for (i = 0; i < n; i++) if (!((p[i] >= 'a' && p[i] <= 'z') || (p[i] >= '0' && p[i] <= '9') || p[i] == '.' || p[i] == '_' || p[i] == '-')) return 0;
    return 1;
}
static int obj_ok(sqlite3 *db, const char *j) {
    char *v;
    int ok;
    if (!j || strlen(j) > BBF_PKGREG_DOC_MAX) return 0;
    v = bb_stg_query_json(db, "SELECT CASE WHEN json_valid(?1) AND json_type(?1)='object' THEN '1' ELSE '0' END", "s", j);
    ok = v && v[0] == '1';
    bbf_free(v);
    return ok;
}
static int new_incarnation(sqlite3 *db) {
    char id[37];
    if (bb_stg_uuid(id)) return SQLITE_ERROR;
    return meta_put(db, "incarnation", id);
}
static int rollback_map(sqlite3 *db, int rc, bbf_error *err, const char *what) {
    int code = bb_stg_map(db, rc, err, what);
    if (!sqlite3_get_autocommit(db)) bb_stg_exec(db, "ROLLBACK");
    return code ? code : bbf_err(err, BBF_E_DB, "storage", "%s failed", what);
}

static int64_t doc_rev(sqlite3 *db) { return q_int(db, "SELECT COALESCE((SELECT rev FROM pkgreg_doc WHERE id=1), 0)", 0); }
static int member_event(sqlite3 *db, const char *id, const char *ver, const char *kind, const char *note, int64_t rev) {
    return bb_stg_step_done(bb_stg_prep(db, "INSERT INTO pkgreg_member_event(package_id, version, kind, note, rev, ms) VALUES(?,?,?,?,?,?)",
                                        "ssssII", id, ver, kind, note, rev, bbf_unix_ms()));
}
/* mark the membership set INVALID (inside the caller's transaction) and record why */
static int membership_invalidate(sqlite3 *db, const char *note, int64_t rev) {
    int rc = meta_put(db, "membership_valid", "0");
    if (!rc) rc = member_event(db, NULL, NULL, "invalid", note, rev);
    return rc;
}
/* registered steps: SHA-256 of each step's SQL is the step's recorded identity (pkgreg_migration, schema >= 3) */
static const char *step_sql(int v) { return v == 1 ? PKGREG_M1 : v == 2 ? PKGREG_M2 : v == 3 ? PKGREG_M3 : NULL; }
static void step_sum(int v, char out[65]) {
    const char *q = step_sql(v);
    if (bbf_sha256_hex(q, strlen(q), out) != BBF_OK) out[0] = 0;
    out[64] = 0;
}
/* schema step 3 inside the caller's transaction: membership tables, registered checksums of steps 1..3, set INVALID */
static int apply_m3(sqlite3 *db, const char *note) {
    int rc = sqlite3_exec(db, PKGREG_M3, NULL, NULL, NULL), v;
    for (v = 1; !rc && v <= 3; v++) {
        char sum[65];
        step_sum(v, sum);
        rc = bb_stg_step_done(bb_stg_prep(db, "INSERT INTO pkgreg_migration(version, checksum, applied_ms) VALUES(?,?,?)", "isI", v, sum, bbf_unix_ms()));
    }
    if (!rc) rc = membership_invalidate(db, note, doc_rev(db));
    return rc;
}
static int verify_steps(sqlite3 *db, int v, bbf_error *err) {
    int i;
    if (v < 3) return BBF_OK;   /* steps 1 and 2 predate the registry; they are registered when step 3 runs */
    for (i = 1; i <= v; i++) {
        char sum[65], have[80];
        sqlite3_stmt *st = bb_stg_prep(db, "SELECT checksum FROM pkgreg_migration WHERE version=?", "i", i);
        int ok = st && sqlite3_step(st) == SQLITE_ROW;
        if (ok) bbf_strlcpy(have, bb_stg_col(st, 0), sizeof have);
        sqlite3_finalize(st);
        step_sum(i, sum);
        if (!ok || strcmp(have, sum) != 0)
            return bbf_err(err, BBF_E_FORMAT, "storage", "packages.db schema step %d checksum mismatch (database from a different build): refused", i);
    }
    return BBF_OK;
}
#if defined(BB_STG_TEST_HOOKS)
static int g_pkgreg_fail_backup;
void bb_stg_test_pkgreg_fail_premigration_backup(int on) { g_pkgreg_fail_backup = on; }
#endif
/* verified pre-migration backup beside packages.db, named with its source schema (CR3-01) */
static int premigration_backup(bbf_pkgreg *r, int from, bbf_error *err);
static int verify_pkg_backup(const char *path, int *schema, int64_t *rev, bbf_error *err);

/* ---------------------------------------------------------------- migrations (each step one transaction) */
static int migrate(bbf_pkgreg *r, bbf_error *err) {
    int v = user_version(r->db), rc;
    if (v < 0) return bbf_err(err, BBF_E_FORMAT, "storage", "packages.db: unreadable schema");
    if (v > PKGREG_LATEST) return bbf_err(err, BBF_E_INCOMPATIBLE, "storage", "packages.db schema %d is newer than this build (%d)", v, PKGREG_LATEST);
    if (v >= 1 && v < PKGREG_LATEST) {   /* an existing older registry: never migrated without a verified backup */
        rc = premigration_backup(r, v, err);
        if (rc) return rc;
    }
    if (v > 0 && !q_int(r->db, "SELECT count(*) FROM sqlite_schema WHERE type='table' AND name='pkgreg_meta'", 0))
        return bbf_err(err, BBF_E_FORMAT, "storage", "packages.db is not a Blueberry package registry");
    if (v == 0 && q_int(r->db, "SELECT count(*) FROM sqlite_schema", 0) != 0)
        return bbf_err(err, BBF_E_FORMAT, "storage", "packages.db is not a Blueberry package registry");
    if (v == 0) {
        rc = bb_stg_exec(r->db, "BEGIN IMMEDIATE");
        if (!rc) rc = sqlite3_exec(r->db, PKGREG_M1, NULL, NULL, NULL);
        if (!rc) rc = meta_put(r->db, "created_by", bbf_build()->core_version);
        bbf_crash_point("storage.pkgreg.migrate.before_commit");
        if (!rc) rc = bb_stg_exec(r->db, "COMMIT");
        if (rc) return rollback_map(r->db, rc, err, "packages.db migration 1");
        rep(r, "migrated packages.db 0 -> 1");
        v = 1;
    }
    if (v == 1) {
        rc = bb_stg_exec(r->db, "BEGIN IMMEDIATE");
        if (!rc) rc = sqlite3_exec(r->db, PKGREG_M2, NULL, NULL, NULL);
        if (!rc) rc = new_incarnation(r->db);
        /* a schema-1 database (storage-private proposal) holding a document has already decided its import */
        if (!rc && q_int(r->db, "SELECT count(*) FROM pkgreg_doc", 0) > 0) rc = meta_put(r->db, "legacy_checked", "1");
        bbf_crash_point("storage.pkgreg.migrate2.before_commit");
        if (!rc) rc = bb_stg_exec(r->db, "COMMIT");
        if (rc) return rollback_map(r->db, rc, err, "packages.db migration 2");
        rep(r, "migrated packages.db 1 -> 2");
        v = 2;
    }
    if (v == 2) {
        rc = bb_stg_exec(r->db, "BEGIN IMMEDIATE");
        if (!rc) rc = apply_m3(r->db, q_int(r->db, "SELECT count(*) FROM pkgreg_doc", 0) || meta_get(r->db, "legacy_checked", NULL, 0) ? "migrated" : "created");
        bbf_crash_point("storage.pkgreg.migrate3.before_commit");
        if (!rc) rc = bb_stg_exec(r->db, "COMMIT");
        if (rc) return rollback_map(r->db, rc, err, "packages.db migration 3");
        rep(r, "migrated packages.db 2 -> 3 (installed-version membership INVALID until verified)");
        v = 3;
    }
    rc = verify_steps(r->db, v, err);
    if (rc) return rc;
    r->schema = v;
    return BBF_OK;
}

/* ---------------------------------------------------------------- legacy import (once) and divergence (D11-8) */
static int legacy_journal_empty(bbf_pkgreg *r, const char *jnl) {
    char *j = NULL, *v;
    size_t jn = 0;
    int empty = 0;
    if (bb_stg_read_file(jnl, &j, &jn, BBF_PKGREG_DOC_MAX) != BBF_OK) return 0;
    v = bb_stg_query_json(r->db, "SELECT CASE WHEN json_valid(?1) AND (json_type(?1)='array' AND json_array_length(?1)=0"
                                 " OR json_type(?1)='object' AND (SELECT count(*) FROM json_each(?1, '$.entries'))=0"
                                 " AND (SELECT count(*) FROM json_each(?1))<=1) THEN '1' ELSE '0' END", "s", j);
    empty = v && v[0] == '1';
    bbf_free(v);
    bbf_free(j);
    return empty;
}

static int import_legacy(bbf_pkgreg *r, bbf_error *err) {
    char reg[BB_STG_PATH_MAX], jnl[BB_STG_PATH_MAX], sha[65], old[80], note[200], *d = NULL;
    size_t n = 0;
    int rc, have_file;
    if (bb_stg_join(reg, sizeof reg, r->root, "registry.json") || bb_stg_join(jnl, sizeof jnl, r->root, "journal.json"))
        return bbf_err(err, BBF_E_ARG, "storage", "path too long");
    have_file = bb_stg_exists(reg) == 1;
    if (meta_get(r->db, "legacy_checked", NULL, 0)) {
        /* D11-8: never re-import; record a registry.json written after the decision (a rollback to a pre-DEC-011 build) */
        int known = meta_get(r->db, "legacy_sha256", old, sizeof old);
        if (!have_file || bb_stg_sha256_file(reg, sha, NULL) != BBF_OK) return BBF_OK;
        if (known && !strcmp(old, sha)) return BBF_OK;
        if (meta_get(r->db, "legacy_divergence_sha256", old, sizeof old) && !strcmp(old, sha)) { rep(r, "registry.json diverged after import (recorded earlier): reconcile, it is never re-imported"); return BBF_OK; }
        rc = bb_stg_exec(r->db, "BEGIN IMMEDIATE");
        if (!rc) rc = meta_put(r->db, "legacy_divergence_sha256", sha);
        if (!rc) { snprintf(note, sizeof note, "%lld", (long long)bbf_unix_ms()); rc = meta_put(r->db, "legacy_divergence_ms", note); }
        if (!rc) rc = bb_stg_exec(r->db, "COMMIT");
        if (rc) return rollback_map(r->db, rc, err, "record registry.json divergence");
        rep(r, "registry.json changed after the DEC-011 import (rollback to an older build?): recorded, never re-imported; "
               "the package manager must reconcile");
        return BBF_OK;
    }
    if (have_file && bb_stg_exists(jnl) == 1 && !legacy_journal_empty(r, jnl))
        return bbf_err(err, BBF_E_STATE, "storage", "journal.json holds unfinished package transactions: "
                       "let the package manager recover before migrating the registry");
    if (have_file) {
        rc = bb_stg_read_file(reg, &d, &n, BBF_PKGREG_DOC_MAX);
        if (rc) return bbf_err(err, rc, "storage", "cannot read registry.json for migration");
        if (!obj_ok(r->db, d)) { bbf_free(d); return bbf_err(err, BBF_E_FORMAT, "storage", "registry.json is not a valid JSON object: not imported (kept)"); }
        if (bb_stg_sha256_file(reg, sha, NULL) != BBF_OK) { bbf_free(d); return bbf_err(err, BBF_E_IO, "storage", "cannot hash registry.json"); }
    }
    rc = bb_stg_exec(r->db, "BEGIN IMMEDIATE");
    if (!rc && meta_get(r->db, "legacy_checked", NULL, 0)) {   /* A04: decided by a peer meanwhile - exactly once */
        bbf_free(d);
        bb_stg_exec(r->db, "ROLLBACK");
        return BBF_OK;
    }
    if (!rc && have_file && q_int(r->db, "SELECT count(*) FROM pkgreg_doc", 0) == 0)
        rc = bb_stg_step_done(bb_stg_prep(r->db, "INSERT INTO pkgreg_doc(id, body, rev, updated_ms) VALUES(1, json(?), 1, ?)", "sI", d, bbf_unix_ms()));
    if (!rc && have_file) rc = meta_put(r->db, "legacy_sha256", sha);
    if (!rc && have_file) rc = meta_put(r->db, "legacy_path", reg);
    if (!rc) rc = meta_put(r->db, "legacy_checked", "1");
    if (!rc && have_file) rc = membership_invalidate(r->db, "legacy_import", doc_rev(r->db));   /* S17: no implicit trust */
    bbf_crash_point("storage.pkgreg.import.before_commit");
    if (!rc) rc = bb_stg_exec(r->db, "COMMIT");
    bbf_free(d);
    if (rc) return rollback_map(r->db, rc, err, "registry.json import");
    if (have_file) { r->imported = 1; rep(r, "imported registry.json as rev 1 (file left untouched)"); }
    return BBF_OK;
}

/* ---------------------------------------------------------------- open / close / info */
static void fill_info(bbf_pkgreg *r, bbf_pkgreg_info *info) {
    if (!info) return;
    memset(info, 0, sizeof *info);
    info->abi = 1;
    info->size = (uint32_t)sizeof *info;
    if (!r) return;
    info->schema_version = r->schema;
    info->legacy_imported = r->imported;
    info->journal_entries = (int)q_int(r->db, "SELECT count(*) FROM pkgreg_journal", 0);
    info->fences = (int)q_int(r->db, "SELECT count(*) FROM pkgreg_fence", 0);
    info->rev = q_int(r->db, "SELECT COALESCE((SELECT rev FROM pkgreg_doc WHERE id=1), 0)", 0);
    if (r->schema >= 3 && !meta_get_is(r->db, "membership_valid", "1"))
        rep(r, "installed-version membership INVALID: the package manager must verify inventories and mark it valid");
    if (info->journal_entries) {
        char m[96];
        snprintf(m, sizeof m, "%d open journal entr%s: the package manager must recover", info->journal_entries, info->journal_entries == 1 ? "y" : "ies");
        rep(r, m);
    }
    bbf_strlcpy(info->report, r->report, sizeof info->report);
}

/* PH03 A03 R4/R6 (authorised registry-storage remediation): byte-level pre-open check of the packages.db file set,
 * BEFORE any SQLite connection (which could run WAL recovery, checkpoint, create -shm or delete -wal/-shm):
 *   set-aside.pending.json (an unfinished set-aside)         -> BBF_E_STATE
 *   -wal / -shm / -journal without packages.db (orphans)     -> BBF_E_STATE (never adopted, never deleted)
 *   a non-empty -journal beside packages.db (hot journal)    -> BBF_E_STATE
 *   not SQLite / bad header / truncated / unusable WAL       -> BBF_E_FORMAT
 *   effective (WAL-aware) user_version > PKGREG_LATEST       -> BBF_E_INCOMPATIBLE
 *   user_version 0 with tables on page 1                     -> BBF_E_FORMAT (not a Blueberry package registry)
 * Uses bbf_sqlite_peek (A platform, no SQLite). Nothing is written, created or locked. */
static int pre_open_once(const char *root, const char *path, int *transient, int *setup, bbf_error *err) {
    char mk[BB_STG_PATH_MAX];
    unsigned char *pg;
    size_t n = 0, i;
    bbf_sqlite_peek_info pi;
    int rc = BBF_OK, tables = 0;
    if (!bb_stg_join(mk, sizeof mk, root, "set-aside.pending.json") && bb_stg_exists(mk) == 1)
        return bbf_err(err, BBF_E_STATE, "storage", "an unfinished registry set-aside exists: refused before any database access (nothing changed)");
    pg = (unsigned char *)bbf_alloc(65536);
    if (!pg) return bbf_err(err, BBF_E_INTERNAL, "storage", "out of memory");
    *transient = 0;
    *setup = 0;
    if (bbf_sqlite_peek(path, pg, 65536, &n, &pi, NULL) != BBF_OK) { bbf_free(pg); *transient = 1; return bbf_err(err, BBF_E_IO, "storage", "packages.db files cannot be inspected: refused (nothing changed)"); }
    if (pi.main_state == BBF_SQLITE_MAIN_ABSENT) {
        if (pi.wal_bytes >= 0 || pi.shm_bytes >= 0 || pi.journal_bytes >= 0)
            rc = bbf_err(err, BBF_E_STATE, "storage", "packages.db companion files exist without packages.db (interrupted copy/move/set-aside): refused, nothing created or deleted");
    } else if (pi.journal_bytes > 0) {
        rc = bbf_err(err, BBF_E_STATE, "storage", "a hot rollback journal exists beside packages.db: refused before SQLite would roll it back (nothing changed)");
    } else if (pi.main_state == BBF_SQLITE_MAIN_NOT_SQLITE || pi.main_state == BBF_SQLITE_MAIN_BAD_HEADER || pi.main_state == BBF_SQLITE_MAIN_TRUNCATED) {
        *transient = pi.main_state == BBF_SQLITE_MAIN_TRUNCATED;
        rc = bbf_err(err, BBF_E_FORMAT, "storage", "packages.db is not a complete SQLite database: refused, never reset (nothing changed)");
    } else if (pi.wal_state == BBF_SQLITE_WAL_INVALID || pi.wal_state == BBF_SQLITE_WAL_AMBIGUOUS) {
        *transient = 1;
        rc = bbf_err(err, BBF_E_FORMAT, "storage", "packages.db-wal cannot be established read-only: refused (nothing changed)");
    } else if (pi.main_state == BBF_SQLITE_MAIN_OK || pi.page1_from_wal) {
        if (pi.user_version > PKGREG_LATEST) {
            rc = bbf_err(err, BBF_E_INCOMPATIBLE, "storage", "packages.db schema %u is newer than this build (%d): refused, nothing changed", (unsigned)pi.user_version, PKGREG_LATEST);
        } else if (pi.user_version == 0) {
            for (i = 0; i + 12 <= n && !tables; i++) if (!memcmp(pg + i, "CREATE TABLE", 12)) tables = 1;
            if (tables) rc = bbf_err(err, BBF_E_FORMAT, "storage", "packages.db is not a Blueberry package registry (tables without a registry schema version): refused, nothing changed");
        }
    }
    /* A04 (QA-D-1): an open that would CREATE or MIGRATE the registry (absent/empty main file, or an effective schema
     * older than this build) runs under the registry init lock (see pkgreg_init_lock) */
    if (!rc && (pi.main_state == BBF_SQLITE_MAIN_ABSENT || pi.main_state == BBF_SQLITE_MAIN_EMPTY || pi.user_version < PKGREG_LATEST))
        *setup = 1;
    bbf_free(pg);
    return rc;
}

/* Other Blueberry processes may hold live connections to packages.db while this check runs (it only takes the shared
 * packages.lock): SQLite can be appending to, resetting or deleting -wal/-shm, or extending packages.db, mid-read.
 * Such a moving file set can look unreadable, truncated or carry an unusable WAL for an instant; those outcomes are
 * re-examined and only a result that persists refuses. A04 (QA ΔO2): the bound is ELAPSED time, measured with the
 * monotonic clock - PRE_OPEN_REEXAMINE_S (0.4 s) from the first examination, plus at most one final examination
 * (one peek of <= 64 KiB of the main file and <= 64 MiB of WAL) - not a count of sleeps, whose real length on Windows
 * follows the timer resolution (80 x Sleep(5) measured 1.08-1.18 s). A refusal that does not depend on a moving file
 * (pending marker, orphans, hot journal, foreign/newer schema) is returned at once. Still SQLite-free. */
#define PRE_OPEN_REEXAMINE_S 0.4
static int pre_open_check(const char *root, const char *path, int *setup, bbf_error *err) {
    double t0 = bbf_now();
    int rc, transient = 0;
    for (;;) {
        rc = pre_open_once(root, path, &transient, setup, err);
        if (rc == BBF_OK || !transient || bbf_now() - t0 >= PRE_OPEN_REEXAMINE_S) return rc;
        bbf_sleep_ms(2);
    }
}

/* ---------------------------------------------------------------- A04 (QA-D-1): registry init lock
 * Creation and migration of packages.db are serialised across processes by an EXCLUSIVE lock on byte 1 of the existing
 * <packages_root>/packages.lock (byte 0 stays the shared-handle / exclusive-restore lock; no new file is created, so a
 * refused open still leaves the profile's file set as it was). Order is always: packages.lock byte 0 SHARED (held by
 * the caller) -> byte 1 EXCLUSIVE (this lock); restore and set-aside take only byte 0, so there is no inversion and no
 * recursive acquisition. Holders: an open that must create/migrate (for the whole create/quick_check/migrate/import),
 * and any open or probe whose first, unlocked pre-open examination refused - its verdict is re-taken under the lock,
 * where no creator or migrator of a peer can be mid-way (its transient rollback -journal, half-written schema or
 * pre-migration backup are never judged). Waiting is bounded: PKGREG_INIT_WAIT_S, then BBF_E_BUSY (fail closed).
 * Windows: LockFileEx(byte 1, exclusive, fail-immediately) on its own handle. Linux: an open-file-description fcntl lock
 * (F_OFD_SETLK, excludes other descriptors in this process too); other POSIX: F_SETLK (process-scoped). */
#define PKGREG_INIT_WAIT_S 15.0
typedef struct pkgreg_init { intptr_t h; int held; } pkgreg_init;
static int init_try(const char *lp, pkgreg_init *l) {
#if defined(_WIN32)
    wchar_t *w = bbf__wpath(lp);
    HANDLE h;
    OVERLAPPED ov;
    DWORD e;
    if (!w) return BBF_E_ARG;
    h = CreateFileW(w, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                    FILE_ATTRIBUTE_NORMAL, NULL);
    e = GetLastError();
    free(w);
    if (h == INVALID_HANDLE_VALUE) return (e == ERROR_SHARING_VIOLATION) ? BBF_E_BUSY : BBF_E_IO;
    memset(&ov, 0, sizeof ov);
    ov.Offset = 1;
    if (!LockFileEx(h, LOCKFILE_FAIL_IMMEDIATELY | LOCKFILE_EXCLUSIVE_LOCK, 0, 1, 0, &ov)) {
        e = GetLastError();
        CloseHandle(h);
        return (e == ERROR_LOCK_VIOLATION || e == ERROR_IO_PENDING) ? BBF_E_BUSY : BBF_E_IO;
    }
    l->h = (intptr_t)h;
#else
    struct flock fl;
    int fd = open(lp, O_RDWR);
    if (fd < 0) return BBF_E_IO;
    memset(&fl, 0, sizeof fl);
    fl.l_type = F_WRLCK;
    fl.l_whence = SEEK_SET;
    fl.l_start = 1;
    fl.l_len = 1;
#if defined(F_OFD_SETLK)
    if (fcntl(fd, F_OFD_SETLK, &fl) != 0) {
#else
    if (fcntl(fd, F_SETLK, &fl) != 0) {
#endif
        int e = errno;
        close(fd);
        return (e == EAGAIN || e == EACCES) ? BBF_E_BUSY : BBF_E_IO;
    }
    l->h = (intptr_t)fd;
#endif
    l->held = 1;
    return BBF_OK;
}
static void init_release(pkgreg_init *l) {
    if (!l || !l->held) return;
#if defined(_WIN32)
    {
        OVERLAPPED ov;
        memset(&ov, 0, sizeof ov);
        ov.Offset = 1;
        UnlockFileEx((HANDLE)l->h, 0, 1, 0, &ov);
        CloseHandle((HANDLE)l->h);
    }
#else
    close((int)l->h);   /* drops the OFD / POSIX record lock */
#endif
    l->held = 0;
}
static int init_acquire(const char *root, pkgreg_init *l, bbf_error *err) {
    char lp[BB_STG_PATH_MAX];
    double t0 = bbf_now();
    int rc;
    l->held = 0;
    if (bb_stg_join(lp, sizeof lp, root, BB_STG_PKGREG_LOCK)) return bbf_err(err, BBF_E_ARG, "storage", "path too long");
    for (;;) {
        rc = init_try(lp, l);
        if (rc != BBF_E_BUSY) break;
        if (bbf_now() - t0 >= PKGREG_INIT_WAIT_S)
            return bbf_err(err, BBF_E_BUSY, "storage", "packages.db is being created or migrated by another process: try again (nothing changed)");
        bbf_sleep_ms(5);
    }
    if (rc) return bbf_err(err, rc, "storage", "cannot take the registry init lock");
    return BBF_OK;
}

/* the pre-open gate shared by bbf_pkgreg_open and the fence/membership probes (caller holds packages.lock byte 0
 * shared). OK + !*init->held: proceed without the init lock. OK + held: the caller must create/migrate and then release
 * it (allow_setup; probes never create, they release it at once). Any refusal is the verdict taken under the init lock. */
static int pre_open_gate(const char *root, const char *path, int allow_setup, pkgreg_init *init, bbf_error *err) {
    int rc, transient = 0, setup = 0;
    init->held = 0;
    rc = pre_open_once(root, path, &transient, &setup, NULL);   /* fast path: one unlocked examination */
    if (rc == BBF_OK && !setup) return BBF_OK;
    rc = init_acquire(root, init, err);
    if (rc) return rc;
    rc = pre_open_check(root, path, &setup, err);              /* authoritative verdict: no peer is creating/migrating */
    if (rc || !setup || !allow_setup) init_release(init);
    return rc;
}

bbf_pkgreg *bbf_pkgreg_open(const char *packages_root, bbf_pkgreg_info *info, bbf_error *err) {
    bbf_pkgreg *r;
    pkgreg_init init;
    int rc;
    init.held = 0;
    if (info) fill_info(NULL, info);
    if (!packages_root || !packages_root[0]) { bbf_err(err, BBF_E_ARG, "storage", "packages_root is required"); return NULL; }
    if (bbf_path_is_local(packages_root, err) != BBF_OK) { bbf_err(err, BBF_E_FORBIDDEN, "storage", "packages_root is not on a local volume"); return NULL; }
    if (sqlite3_initialize() != SQLITE_OK) { bbf_err(err, BBF_E_DB, "storage", "SQLite initialisation failed"); return NULL; }
    r = (bbf_pkgreg *)bbf_alloc(sizeof *r);
    if (!r) { bbf_err(err, BBF_E_INTERNAL, "storage", "out of memory"); return NULL; }
    memset(r, 0, sizeof *r);
    bbf_strlcpy(r->root, packages_root, sizeof r->root);
    if (bb_stg_join(r->path, sizeof r->path, packages_root, BB_STG_PKGREG_DB)) { bbf_err(err, BBF_E_ARG, "storage", "path too long"); bbf_free(r); return NULL; }
    rc = bb_stg_mkdirs(packages_root);
    if (rc) { bbf_err(err, rc, "storage", "cannot create packages root"); bbf_free(r); return NULL; }
    rc = bb_stg_lock_named(packages_root, BB_STG_PKGREG_LOCK, 0, &r->lock);
    if (rc) { bbf_err(err, rc, "storage", rc == BBF_E_BUSY ? "packages.db is being restored" : "cannot lock packages.db"); bbf_free(r); return NULL; }
    rc = pre_open_gate(packages_root, r->path, 1, &init, err);   /* R4/R6: before any SQLite access; A04: init lock */
    /* (the former read-only SQLite peek_newer is subsumed by the byte-level check above: no connection at all) */
    if (!rc) rc = bb_stg_db_open(r->path, 1, PKGREG_BUSY_MS, &r->db, err);
    if (!rc) {   /* integrity first: a damaged registry is reported, never reset */
        sqlite3_stmt *st = bb_stg_prep(r->db, "PRAGMA quick_check", "");
        int good = st && sqlite3_step(st) == SQLITE_ROW && strcmp(bb_stg_col(st, 0), "ok") == 0;
        sqlite3_finalize(st);
        if (!good) rc = bbf_err(err, BBF_E_FORMAT, "storage", "packages.db failed its integrity check: restore it, never reset");
    }
    if (!rc) rc = migrate(r, err);
    if (!rc) rc = import_legacy(r, err);
    init_release(&init);   /* creation / migration / one-time import done (or not needed) */
    if (rc) { bb_stg_db_close(r->db); bb_stg_lock_release(&r->lock); bbf_free(r); return NULL; }
    fill_info(r, info);
    return r;
}

void bbf_pkgreg_close(bbf_pkgreg *r) {
    if (!r) return;
    sqlite3_exec(r->db, "PRAGMA wal_checkpoint(PASSIVE)", NULL, NULL, NULL);
    bb_stg_db_close(r->db);
    bb_stg_lock_release(&r->lock);
    bbf_free(r);
}

char *bbf_pkgreg_get(bbf_pkgreg *r, int64_t *rev, bbf_error *err) {
    sqlite3_stmt *st;
    char *out = NULL;
    if (rev) *rev = 0;
    if (!r) { bbf_err(err, BBF_E_ARG, "storage", "NULL registry"); return NULL; }
    st = bb_stg_prep(r->db, "SELECT body, rev FROM pkgreg_doc WHERE id=1", "");
    if (!st) { bbf_err(err, BBF_E_DB, "storage", "registry read failed"); return NULL; }
    {
        int src = sqlite3_step(st);
        if (src == SQLITE_ROW) {
            out = bbf_strdup(bb_stg_col(st, 0));
            if (rev) *rev = sqlite3_column_int64(st, 1);
        } else if (src == SQLITE_DONE) {
            out = bbf_strdup("{}");
        } else {
            bb_stg_map(r->db, src, err, "registry read");
            sqlite3_finalize(st);
            return NULL;
        }
    }
    sqlite3_finalize(st);
    if (!out) bbf_err(err, BBF_E_INTERNAL, "storage", "out of memory");
    return out;
}

/* ---------------------------------------------------------------- commit (one transaction) */
static int fence_event(sqlite3 *db, const char *id, const char *ver, const char *txid, const char *kind, int64_t rev) {
    return bb_stg_step_done(bb_stg_prep(db, "INSERT INTO pkgreg_fence_event(package_id, version, txid, kind, rev, ms) VALUES(?,?,?,?,?,?)",
                                        "ssssII", id, ver, txid, kind, rev, bbf_unix_ms()));
}

static int ver_ok(const char *v) { return v && bbf_version_package_valid(v); }
static int is_fenced(sqlite3 *db, const char *id, const char *ver) {
    return q_int_ss(db, "SELECT count(*) FROM pkgreg_fence WHERE package_id=? AND version=?", id, ver) > 0;
}
static int is_member(sqlite3 *db, const char *id, const char *ver) {
    return q_int_ss(db, "SELECT count(*) FROM pkgreg_member WHERE package_id=? AND version=?", id, ver) > 0;
}

/* v1.3.0 (PH02-CR-003): bbf_pkgreg_commit plus an optional installed-version membership change, ONE transaction.
 * Application order (header, normative): CAS, document, journal put, journal retire, fence clear, membership reset,
 * remove, add, fence set, mark_valid; then the invariant "no fenced member" over the resulting state. Every membership
 * change and every fence set/clear appends an event with the commit rev (cur + 1). Any error rolls everything back. */
int bbf_pkgreg_commit_ex(bbf_pkgreg *r, const bbf_pkgreg_commit_req *q, const bbf_pkgreg_installed_change *m,
                         int64_t *new_rev, bbf_error *err) {
    int64_t cur = 0;
    int rc;
    const char *step = "registry commit";
    if (new_rev) *new_rev = 0;
    if (!r || !q) return bbf_err(err, BBF_E_ARG, "storage", "NULL registry or request");
    if (q->abi != 1 || q->size < (uint32_t)sizeof *q) return bbf_err(err, BBF_E_ARG, "storage", "bbf_pkgreg_commit_req abi/size not supported");
    if (m && (m->abi != 1 || m->size < (uint32_t)sizeof *m))
        return bbf_err(err, BBF_E_INCOMPATIBLE, "storage", "bbf_pkgreg_installed_change abi/size not supported");
    if (q->expected_rev < 0) return bbf_err(err, BBF_E_ARG, "storage", "expected_rev must be >= 0");
    if (q->doc && !obj_ok(r->db, q->doc)) return bbf_err(err, BBF_E_FORMAT, "storage", "registry document must be a JSON object of at most 16 MiB");
    if ((q->journal_put_txid != NULL) != (q->journal_put_entry != NULL)) return bbf_err(err, BBF_E_ARG, "storage", "journal put needs txid and entry");
    if (q->journal_put_txid && !txid_ok(q->journal_put_txid)) return bbf_err(err, BBF_E_ARG, "storage", "invalid transaction id");
    if (q->journal_put_entry && !obj_ok(r->db, q->journal_put_entry)) return bbf_err(err, BBF_E_FORMAT, "storage", "journal entry must be a JSON object");
    if (q->journal_retire_txid && !txid_ok(q->journal_retire_txid)) return bbf_err(err, BBF_E_ARG, "storage", "invalid transaction id");
    if (q->fence_set_id || q->fence_set_version || q->fence_txid) {
        if (!pkg_id_ok(q->fence_set_id) || !ver_ok(q->fence_set_version) || !txid_ok(q->fence_txid))
            return bbf_err(err, BBF_E_ARG, "storage", "fence set needs a package id, a canonical version and a transaction id");
    }
    if (q->fence_clear_id || q->fence_clear_version) {
        if (!pkg_id_ok(q->fence_clear_id) || !ver_ok(q->fence_clear_version))
            return bbf_err(err, BBF_E_ARG, "storage", "fence clear needs a package id and a canonical version");
    }
    if (m && (m->remove_id || m->remove_version) && (!pkg_id_ok(m->remove_id) || !ver_ok(m->remove_version)))
        return bbf_err(err, BBF_E_ARG, "storage", "membership remove needs a package id and a canonical version");
    if (m && (m->add_id || m->add_version) && (!pkg_id_ok(m->add_id) || !ver_ok(m->add_version)))
        return bbf_err(err, BBF_E_ARG, "storage", "membership add needs a package id and a canonical version");
    if (m && r->schema < 3) return bbf_err(err, BBF_E_STATE, "storage", "packages.db has no installed-version membership (schema %d)", r->schema);
    rc = bb_stg_exec(r->db, "BEGIN IMMEDIATE");
    if (rc) return bb_stg_map(r->db, rc, err, "registry transaction");
#define FAIL(code, ...) do { bb_stg_exec(r->db, "ROLLBACK"); return bbf_err(err, code, "storage", __VA_ARGS__); } while (0)
    cur = q_int(r->db, "SELECT COALESCE((SELECT rev FROM pkgreg_doc WHERE id=1), 0)", -1);
    if (cur < 0) FAIL(BBF_E_DB, "registry read failed");
    if (cur != q->expected_rev) FAIL(BBF_E_CONFLICT, "registry changed (rev %lld, expected %lld)", (long long)cur, (long long)q->expected_rev);
    /* document: replace, or keep the body and still advance rev */
    if (cur == 0) rc = bb_stg_step_done(bb_stg_prep(r->db, "INSERT INTO pkgreg_doc(id, body, rev, updated_ms) VALUES(1, json(?), 1, ?)",
                                                    "sI", q->doc ? q->doc : "{}", bbf_unix_ms()));
    else if (q->doc) rc = bb_stg_step_done(bb_stg_prep(r->db, "UPDATE pkgreg_doc SET body=json(?), rev=rev+1, updated_ms=? WHERE id=1", "sI", q->doc, bbf_unix_ms()));
    else rc = bb_stg_step_done(bb_stg_prep(r->db, "UPDATE pkgreg_doc SET rev=rev+1, updated_ms=? WHERE id=1", "I", bbf_unix_ms()));
    bbf_crash_point("storage.pkgreg.commit.after_doc");
    if (!rc && q->journal_put_txid) {
        step = "journal write";
        rc = bb_stg_step_done(bb_stg_prep(r->db, "INSERT INTO pkgreg_journal(txid, entry, updated_ms) VALUES(?, json(?), ?)"
                                                 " ON CONFLICT(txid) DO UPDATE SET entry=excluded.entry, updated_ms=excluded.updated_ms",
                                          "ssI", q->journal_put_txid, q->journal_put_entry, bbf_unix_ms()));
    }
    if (!rc && q->journal_retire_txid) {
        step = "journal retire";
        rc = bb_stg_step_done(bb_stg_prep(r->db, "DELETE FROM pkgreg_journal WHERE txid=?", "s", q->journal_retire_txid));
        if (!rc && sqlite3_changes(r->db) != 1) FAIL(BBF_E_NOT_FOUND, "journal entry %s not found (nothing changed)", q->journal_retire_txid);
    }
    if (!rc && q->fence_clear_id) {
        char txid[80];
        sqlite3_stmt *st = bb_stg_prep(r->db, "SELECT txid FROM pkgreg_fence WHERE package_id=? AND version=?", "ss", q->fence_clear_id, q->fence_clear_version);
        int exists = st && sqlite3_step(st) == SQLITE_ROW;
        if (exists) bbf_strlcpy(txid, bb_stg_col(st, 0), sizeof txid);
        sqlite3_finalize(st);
        step = "fence clear";
        if (!exists) FAIL(BBF_E_NOT_FOUND, "%s %s is not fenced (nothing changed)", q->fence_clear_id, q->fence_clear_version);
        rc = bb_stg_step_done(bb_stg_prep(r->db, "DELETE FROM pkgreg_fence WHERE package_id=? AND version=?", "ss", q->fence_clear_id, q->fence_clear_version));
        if (!rc) rc = fence_event(r->db, q->fence_clear_id, q->fence_clear_version, txid, "clear", cur + 1);
    }
    if (!rc && m && m->reset) {
        step = "membership reset";
        rc = bb_stg_exec(r->db, "DELETE FROM pkgreg_member");
        if (!rc) rc = member_event(r->db, NULL, NULL, "reset", NULL, cur + 1);
        if (!rc) rc = membership_invalidate(r->db, "reset", cur + 1);
    }
    if (!rc && m && m->remove_id) {
        step = "membership remove";
        rc = bb_stg_step_done(bb_stg_prep(r->db, "DELETE FROM pkgreg_member WHERE package_id=? AND version=?", "ss", m->remove_id, m->remove_version));
        if (!rc && sqlite3_changes(r->db) != 1) FAIL(BBF_E_NOT_FOUND, "%s %s is not an installed member (nothing changed)", m->remove_id, m->remove_version);
        if (!rc) rc = member_event(r->db, m->remove_id, m->remove_version, "remove", NULL, cur + 1);
    }
    if (!rc && m && m->add_id) {
        step = "membership add";
        if (is_member(r->db, m->add_id, m->add_version)) FAIL(BBF_E_CONFLICT, "%s %s is already an installed member (nothing changed)", m->add_id, m->add_version);
        if (is_fenced(r->db, m->add_id, m->add_version))   /* D11-5: never installed while being removed */
            FAIL(BBF_E_STATE, "%s %s is fenced (being removed): membership add refused, nothing changed", m->add_id, m->add_version);
        rc = bb_stg_step_done(bb_stg_prep(r->db, "INSERT INTO pkgreg_member(package_id, version, since_rev) VALUES(?,?,?)", "ssI", m->add_id, m->add_version, cur + 1));
        if (!rc) rc = member_event(r->db, m->add_id, m->add_version, "add", NULL, cur + 1);
    }
    if (!rc && q->fence_set_id) {
        step = "fence set";
        if (is_fenced(r->db, q->fence_set_id, q->fence_set_version)) FAIL(BBF_E_CONFLICT, "%s %s is already fenced (nothing changed)", q->fence_set_id, q->fence_set_version);
        rc = bb_stg_step_done(bb_stg_prep(r->db, "INSERT INTO pkgreg_fence(package_id, version, txid, created_ms) VALUES(?,?,?,?)",
                                          "sssI", q->fence_set_id, q->fence_set_version, q->fence_txid, bbf_unix_ms()));
        if (!rc) rc = fence_event(r->db, q->fence_set_id, q->fence_set_version, q->fence_txid, "set", cur + 1);
    }
    if (!rc && m && m->mark_valid) {
        step = "membership mark_valid";
        rc = meta_put(r->db, "membership_valid", "1");
        if (!rc) rc = member_event(r->db, NULL, NULL, "valid", NULL, cur + 1);
    }
    if (!rc && r->schema >= 3) {   /* invariant over the resulting state: a member is never fenced */
        int64_t bad = q_int(r->db, "SELECT count(*) FROM pkgreg_member mb JOIN pkgreg_fence f ON f.package_id=mb.package_id AND f.version=mb.version", -1);
        if (bad != 0) FAIL(bad < 0 ? BBF_E_DB : BBF_E_STATE, "%s", bad < 0 ? "registry invariant check failed" :
                           "an installed member would be fenced: remove the membership in the same commit as fence_set (nothing changed)");
    }
#undef FAIL
    if (!rc) {
        bbf_crash_point("storage.pkgreg.commit.before_commit");
        rc = bb_stg_exec(r->db, "COMMIT");
    }
    if (rc) return rollback_map(r->db, rc, err, step);
    if (new_rev) *new_rev = cur + 1;
    return BBF_OK;
}

int bbf_pkgreg_commit(bbf_pkgreg *r, const bbf_pkgreg_commit_req *q, int64_t *new_rev, bbf_error *err) {
    return bbf_pkgreg_commit_ex(r, q, NULL, new_rev, err);
}

/* fresh read: autocommit handle, so this one statement is its own new read transaction (never a cached snapshot) */
int bbf_pkgreg_installed(bbf_pkgreg *r, const char *package_id, const char *version) {
    sqlite3_stmt *st;
    int rc, out;
    if (!r) return BBF_E_ARG;
    if (!pkg_id_ok(package_id) || !ver_ok(version)) return BBF_E_ARG;
    if (r->schema < 3) return BBF_E_STATE;
    if (!sqlite3_get_autocommit(r->db)) return BBF_E_STATE;
    st = bb_stg_prep(r->db, "SELECT COALESCE((SELECT v FROM pkgreg_meta WHERE k='membership_valid'), '0'),"
                            " (SELECT count(*) FROM pkgreg_member WHERE package_id=?1 AND version=?2),"
                            " (SELECT count(*) FROM pkgreg_fence WHERE package_id=?1 AND version=?2)", "ss", package_id, version);
    if (!st) return BBF_E_DB;
    rc = sqlite3_step(st);
    if (rc == SQLITE_ROW) {
        if (strcmp(bb_stg_col(st, 0), "1") != 0) out = BBF_E_STATE;
        else out = sqlite3_column_int(st, 1) > 0 && sqlite3_column_int(st, 2) == 0;
    } else out = (rc & 0xff) == SQLITE_BUSY ? BBF_E_BUSY : BBF_E_DB;
    sqlite3_finalize(st);
    return out;
}

char *bbf_pkgreg_membership_json(bbf_pkgreg *r, bbf_error *err) {
    char *out;
    if (!r) { bbf_err(err, BBF_E_ARG, "storage", "NULL registry"); return NULL; }
    if (r->schema < 3) { bbf_err(err, BBF_E_STATE, "storage", "packages.db has no installed-version membership"); return NULL; }
    out = bb_stg_query_json(r->db, "SELECT json_object('valid', json(CASE WHEN COALESCE((SELECT v FROM pkgreg_meta WHERE k='membership_valid'),'0')='1'"
                                   " THEN 'true' ELSE 'false' END), 'rev', COALESCE((SELECT rev FROM pkgreg_doc WHERE id=1), 0),"
                                   " 'installed', json(COALESCE((SELECT json_group_array(json_object('package_id',package_id,'version',version,"
                                   "'since_rev',since_rev)) FROM (SELECT * FROM pkgreg_member ORDER BY package_id, version)), '[]')))", "");
    if (!out) bbf_err(err, BBF_E_DB, "storage", "membership read failed");
    return out;
}

/* ---------------------------------------------------------------- listings and the fence predicate */
char *bbf_pkgreg_journal_json(bbf_pkgreg *r, bbf_error *err) {
    char *out;
    if (!r) { bbf_err(err, BBF_E_ARG, "storage", "NULL registry"); return NULL; }
    out = bb_stg_query_json(r->db, "SELECT COALESCE((SELECT json_group_array(json_object('txid',txid,'entry',json(entry),'updated_ms',updated_ms))"
                                   " FROM (SELECT * FROM pkgreg_journal ORDER BY seq)),'[]')", "");
    if (!out) bbf_err(err, BBF_E_DB, "storage", "journal read failed");
    return out;
}

char *bbf_pkgreg_fences_json(bbf_pkgreg *r, bbf_error *err) {
    char *out;
    if (!r) { bbf_err(err, BBF_E_ARG, "storage", "NULL registry"); return NULL; }
    out = bb_stg_query_json(r->db, "SELECT COALESCE((SELECT json_group_array(json_object('package_id',package_id,'version',version,'txid',txid,"
                                   "'created_ms',created_ms)) FROM (SELECT * FROM pkgreg_fence ORDER BY created_ms, package_id, version)),'[]')", "");
    if (!out) bbf_err(err, BBF_E_DB, "storage", "fence read failed");
    return out;
}

int bbf_pkgreg_fenced(bbf_pkgreg *r, const char *package_id, const char *version) {
    sqlite3_stmt *st;
    int rc, out;
    if (!r) return BBF_E_ARG;
    if (!pkg_id_ok(package_id) || !version || !bbf_version_package_valid(version)) return BBF_E_ARG;
    /* autocommit handle: this statement is its own new read transaction (never a cached snapshot) */
    st = bb_stg_prep(r->db, "SELECT count(*) FROM pkgreg_fence WHERE package_id=? AND version=?", "ss", package_id, version);
    if (!st) return BBF_E_DB;
    rc = sqlite3_step(st);
    out = rc == SQLITE_ROW ? (sqlite3_column_int(st, 0) > 0) : ((rc & 0xff) == SQLITE_BUSY ? BBF_E_BUSY : BBF_E_DB);
    sqlite3_finalize(st);
    return out;
}

/* ---------------------------------------------------------------- fence probe for bbf_pin_add (D11-2) */
int bb_stg_fence_probe(const char *package_id, const char *version, int *fenced, char epoch[80], bbf_error *err) {
    char root[BB_STG_PATH_MAX], path[BB_STG_PATH_MAX], inc[40];
    bb_stg_lock lk;
    sqlite3 *db = NULL;
    sqlite3_stmt *st;
    int rc, f = -1;
    int64_t seq = -1;
    if (fenced) *fenced = 1;
    if (epoch) epoch[0] = 0;
    if (bb_stg_pkgreg_bound(root, sizeof root) != BBF_OK)
        return bbf_err(err, BBF_E_UNAVAILABLE, "storage", "package registry not bound (bbf_pkgreg_bind_storage): pins refused");
    if (bb_stg_join(path, sizeof path, root, BB_STG_PKGREG_DB) || bb_stg_exists(path) != 1)
        return bbf_err(err, BBF_E_UNAVAILABLE, "storage", "package registry database not found: fence state unknown, pin refused");
    rc = bb_stg_lock_named(root, BB_STG_PKGREG_LOCK, 0, &lk);   /* a restore in progress: unknown, fail closed */
    if (rc) return bbf_err(err, rc == BBF_E_BUSY ? BBF_E_BUSY : BBF_E_UNAVAILABLE, "storage", "package registry locked or unreadable: pin refused");
    {   /* A04: the refusal verdict is taken under the registry init lock (never a peer's creation window) */
        pkgreg_init init;
        int g = pre_open_gate(root, path, 0, &init, NULL);
        if (g != BBF_OK) { bb_stg_lock_release(&lk); return bbf_err(err, g == BBF_E_BUSY ? BBF_E_BUSY : BBF_E_UNAVAILABLE, "storage", "package registry refused by its pre-open check: pin refused"); }
    }
    rc = bb_stg_db_open(path, 0, PKGREG_BUSY_MS, &db, NULL);   /* a NEW connection: its first read is a NEW transaction */
    if (rc) { bb_stg_lock_release(&lk); return bbf_err(err, rc == BBF_E_BUSY ? BBF_E_BUSY : BBF_E_UNAVAILABLE, "storage", "package registry unreadable: pin refused"); }
    rc = bb_stg_exec(db, "BEGIN");   /* one snapshot for the fence and the epoch */
    if (!rc && user_version(db) >= 2 && meta_get(db, "incarnation", inc, sizeof inc)) {
        st = bb_stg_prep(db, "SELECT (SELECT count(*) FROM pkgreg_fence WHERE package_id=?1 AND version=?2),"
                             " (SELECT COALESCE(MAX(seq), 0) FROM pkgreg_fence_event WHERE package_id=?1 AND version=?2)", "ss", package_id, version);
        if (st && sqlite3_step(st) == SQLITE_ROW) { f = sqlite3_column_int(st, 0) > 0; seq = sqlite3_column_int64(st, 1); }
        else rc = st ? sqlite3_errcode(db) : SQLITE_ERROR;
        sqlite3_finalize(st);
    } else if (!rc) rc = SQLITE_ERROR;
    if (!sqlite3_get_autocommit(db)) bb_stg_exec(db, "COMMIT");
    bb_stg_db_close(db);
    bb_stg_lock_release(&lk);
    if (f < 0 || seq < 0)
        return bbf_err(err, (rc & 0xff) == SQLITE_BUSY ? BBF_E_BUSY : BBF_E_UNAVAILABLE, "storage", "fence state cannot be established: pin refused");
    if (fenced) *fenced = f;
    if (epoch) snprintf(epoch, 80, "%s:%lld", inc, (long long)seq);
    return BBF_OK;
}

/* ---------------------------------------------------------------- membership probe for bbf_pin_add_verified (V0/V2) */
int bb_stg_member_probe(const char *package_id, const char *version, bb_stg_member_state *out, bbf_error *err) {
    char root[BB_STG_PATH_MAX], path[BB_STG_PATH_MAX], inc[40];
    bb_stg_lock lk;
    sqlite3 *db = NULL;
    sqlite3_stmt *st;
    int rc, ok = 0, uv;
    memset(out, 0, sizeof *out);
    if (bb_stg_pkgreg_bound(root, sizeof root) != BBF_OK)
        return bbf_err(err, BBF_E_UNAVAILABLE, "storage", "package registry not bound (bbf_pkgreg_bind_storage): pins refused");
    if (bb_stg_join(path, sizeof path, root, BB_STG_PKGREG_DB) || bb_stg_exists(path) != 1)
        return bbf_err(err, BBF_E_UNAVAILABLE, "storage", "package registry database not found: installation unknown, pin refused");
    rc = bb_stg_lock_named(root, BB_STG_PKGREG_LOCK, 0, &lk);   /* a restore in progress: unknown, fail closed */
    if (rc) return bbf_err(err, rc == BBF_E_BUSY ? BBF_E_BUSY : BBF_E_UNAVAILABLE, "storage", "package registry locked or unreadable: pin refused");
    {   /* A04: the refusal verdict is taken under the registry init lock (never a peer's creation window) */
        pkgreg_init init;
        int g = pre_open_gate(root, path, 0, &init, NULL);
        if (g != BBF_OK) { bb_stg_lock_release(&lk); return bbf_err(err, g == BBF_E_BUSY ? BBF_E_BUSY : BBF_E_UNAVAILABLE, "storage", "package registry refused by its pre-open check: pin refused"); }
    }
    rc = bb_stg_db_open(path, 0, PKGREG_BUSY_MS, &db, NULL);   /* a NEW connection: its first read is a NEW transaction */
    if (rc) { bb_stg_lock_release(&lk); return bbf_err(err, rc == BBF_E_BUSY ? BBF_E_BUSY : BBF_E_UNAVAILABLE, "storage", "package registry unreadable: pin refused"); }
    rc = bb_stg_exec(db, "BEGIN");   /* one snapshot for validity, membership, fence and epoch */
    uv = rc ? -1 : user_version(db);
    if (!rc && uv >= 2 && uv <= PKGREG_LATEST && meta_get(db, "incarnation", inc, sizeof inc)) {
        if (uv < 3) {   /* not migrated by a v1.3.0+ build yet: no membership exists, so nothing is provably installed */
            st = bb_stg_prep(db, "SELECT (SELECT count(*) FROM pkgreg_fence WHERE package_id=?1 AND version=?2),"
                                 " (SELECT COALESCE(MAX(seq), 0) FROM pkgreg_fence_event)", "ss", package_id, version);
            if (st && sqlite3_step(st) == SQLITE_ROW) {
                ok = 1; out->valid = 0; out->member = 0; out->fenced = sqlite3_column_int(st, 0) > 0;
                snprintf(out->epoch, sizeof out->epoch, "%s:%lld:0", inc, (long long)sqlite3_column_int64(st, 1));
            } else rc = st ? sqlite3_errcode(db) : SQLITE_ERROR;
        } else {
            st = bb_stg_prep(db, "SELECT COALESCE((SELECT v FROM pkgreg_meta WHERE k='membership_valid'), '0'),"
                                 " (SELECT count(*) FROM pkgreg_member WHERE package_id=?1 AND version=?2),"
                                 " (SELECT count(*) FROM pkgreg_fence WHERE package_id=?1 AND version=?2),"
                                 " (SELECT COALESCE(MAX(seq), 0) FROM pkgreg_fence_event),"
                                 " (SELECT COALESCE(MAX(seq), 0) FROM pkgreg_member_event)", "ss", package_id, version);
            if (st && sqlite3_step(st) == SQLITE_ROW) {
                ok = 1;
                out->valid = strcmp(bb_stg_col(st, 0), "1") == 0;
                out->member = sqlite3_column_int(st, 1) > 0;
                out->fenced = sqlite3_column_int(st, 2) > 0;
                snprintf(out->epoch, sizeof out->epoch, "%s:%lld:%lld", inc, (long long)sqlite3_column_int64(st, 3), (long long)sqlite3_column_int64(st, 4));
            } else rc = st ? sqlite3_errcode(db) : SQLITE_ERROR;
        }
        sqlite3_finalize(st);
    } else if (!rc) rc = SQLITE_ERROR;
    if (!sqlite3_get_autocommit(db)) bb_stg_exec(db, "COMMIT");
    bb_stg_db_close(db);
    bb_stg_lock_release(&lk);
    if (!ok) return bbf_err(err, (rc & 0xff) == SQLITE_BUSY ? BBF_E_BUSY : BBF_E_UNAVAILABLE, "storage", "installation state cannot be established: pin refused");
    bbf_strlcpy(out->incarnation, inc, sizeof out->incarnation);
    return BBF_OK;
}

/* ---------------------------------------------------------------- backup / restore (D11-7) */
int bbf_pkgreg_backup(bbf_pkgreg *r, const char *dest_path, bbf_error *err) {
    if (!r) return bbf_err(err, BBF_E_ARG, "storage", "NULL registry");
    if (!dest_path || !dest_path[0]) return bbf_err(err, BBF_E_ARG, "storage", "destination required");
    if (bbf_path_is_local(dest_path, err) != BBF_OK) return bbf_err(err, BBF_E_FORBIDDEN, "storage", "backup destination is not on a local volume");
    if (bb_stg_exists(dest_path)) return bbf_err(err, BBF_E_STATE, "storage", "backup destination already exists");
    return bb_stg_backup_raw(r->db, dest_path, err);   /* online backup + integrity check, single self-contained file */
}

/* a packages.db backup: integrity ok, Blueberry registry schema, not newer than this build */
static int verify_pkg_backup(const char *path, int *schema, int64_t *rev, bbf_error *err) {
    sqlite3 *db = NULL;
    sqlite3_stmt *st;
    int ok = 0, v;
    if (bb_stg_exists(path) != 1) return bbf_err(err, BBF_E_NOT_FOUND, "storage", "backup not found");
    if (bb_stg_sqlite_open(path, &db, SQLITE_OPEN_READONLY, NULL) != SQLITE_OK) { sqlite3_close(db); return bbf_err(err, BBF_E_VERIFY, "storage", "backup cannot be opened"); }
    st = bb_stg_prep(db, "PRAGMA integrity_check", "");
    if (st && sqlite3_step(st) == SQLITE_ROW) ok = strcmp(bb_stg_col(st, 0), "ok") == 0;
    sqlite3_finalize(st);
    if (!ok) { sqlite3_close(db); return bbf_err(err, BBF_E_VERIFY, "storage", "backup is damaged (integrity check failed)"); }
    v = user_version(db);
    /* identity first (a workspace or any other SQLite file is foreign whatever its user_version), then compatibility */
    if (v < 1 || q_int(db, "SELECT count(*) FROM sqlite_schema WHERE type='table' AND name IN ('pkgreg_meta','pkgreg_doc','pkgreg_journal')", 0) != 3 ||
        !meta_get(db, "created_by", NULL, 0)) {
        sqlite3_close(db);
        return bbf_err(err, BBF_E_VERIFY, "storage", "backup is not a Blueberry package registry");
    }
    if (v > PKGREG_LATEST) { sqlite3_close(db); return bbf_err(err, BBF_E_INCOMPATIBLE, "storage", "backup schema %d is newer than this build (%d)", v, PKGREG_LATEST); }
    if (verify_steps(db, v, NULL) != BBF_OK) { sqlite3_close(db); return bbf_err(err, BBF_E_VERIFY, "storage", "backup schema steps do not match this build"); }
    *schema = v;
    *rev = q_int(db, "SELECT COALESCE((SELECT rev FROM pkgreg_doc WHERE id=1), 0)", 0);
    sqlite3_close(db);
    return BBF_OK;
}

static int premigration_backup(bbf_pkgreg *r, int from, bbf_error *err) {
    char dst[BB_STG_PATH_MAX + 64];
    int rc, bs = 0;
    int64_t brev = 0;
    snprintf(dst, sizeof dst, "%s.pre-migration-s%d-%lld", r->path, from, (long long)bbf_unix_ms());
    if (bb_stg_exists(dst)) return bbf_err(err, BBF_E_STATE, "storage", "pre-migration backup name already in use: retry");
#if defined(BB_STG_TEST_HOOKS)
    if (g_pkgreg_fail_backup) return bbf_err(err, BBF_E_DISK_FULL, "storage", "pre-migration backup failed (test): packages.db not migrated");
#endif
    rc = bb_stg_backup_raw(r->db, dst, err);   /* online snapshot + integrity check */
    if (!rc) rc = verify_pkg_backup(dst, &bs, &brev, err);
    if (!rc && bs != from) rc = bbf_err(err, BBF_E_VERIFY, "storage", "pre-migration backup has schema %d, expected %d", bs, from);
    if (rc) {
        bb_stg_remove(dst);
        return bbf_err(err, rc, "storage", "no verified pre-migration backup of packages.db (schema %d): not migrated, nothing changed", from);
    }
    bbf_crash_point("storage.pkgreg.premigration.after_backup");
    {
        char m[96];
        snprintf(m, sizeof m, "pre-migration backup of schema %d kept beside packages.db", from);
        rep(r, m);
    }
    return BBF_OK;
}

static int restore_locked(const char *root, const char *live, const char *backup_path, bbf_error *err) {
    char staged[BB_STG_PATH_MAX + 16], keep[BB_STG_PATH_MAX + 48], p[BB_STG_PATH_MAX + 24];
    sqlite3 *db = NULL;
    int rc, bschema = 0;
    int64_t brev = 0, lrev = 0;
    rc = verify_pkg_backup(backup_path, &bschema, &brev, err);
    if (rc) return rc;
    if (bb_stg_exists(live) == 1) {
        int jn = -1, fn = -1;
        rc = bb_stg_db_open(live, 0, PKGREG_BUSY_MS, &db, NULL);
        if (rc == BBF_OK && user_version(db) >= 1) {
            jn = (int)q_int(db, "SELECT count(*) FROM pkgreg_journal", -1);
            fn = user_version(db) >= 2 ? (int)q_int(db, "SELECT count(*) FROM pkgreg_fence", -1) : 0;
            lrev = q_int(db, "SELECT COALESCE((SELECT rev FROM pkgreg_doc WHERE id=1), 0)", 0);
        }
        if (db && (jn != 0 || fn != 0)) {
            bb_stg_db_close(db);
            if (jn < 0 || fn < 0) return bbf_err(err, BBF_E_STATE, "storage", "current packages.db cannot be read: its journal and fences are unknown, restore refused");
            return bbf_err(err, BBF_E_STATE, "storage", "packages.db has %d open journal entr%s and %d active fence(s): let the package manager "
                           "recover them first (restore refused, nothing changed)", jn, jn == 1 ? "y" : "ies", fn);
        }
        /* keep the replaced database as a backup (an unreadable one byte for byte) */
        snprintf(keep, sizeof keep, "%s.pre-restore-%lld", live, (long long)bbf_unix_ms());
        if (db) {
            sqlite3_exec(db, "PRAGMA wal_checkpoint(TRUNCATE)", NULL, NULL, NULL);
            rc = bb_stg_backup_raw(db, keep, err);
            bb_stg_db_close(db);
            db = NULL;
        } else rc = bb_stg_copy_file(live, keep);
        if (rc) return bbf_err(err, rc, "storage", "cannot preserve the current packages.db: restore refused");
    }
    snprintf(staged, sizeof staged, "%s.restoring", live);
    bb_stg_remove(staged);
    rc = bb_stg_copy_file(backup_path, staged);
    if (rc) { bb_stg_remove(staged); return bbf_err(err, rc, "storage", rc == BBF_E_DISK_FULL ? "disk full while staging the restore" : "cannot stage restore"); }
    /* adjust the staged copy before activation, in one transaction:
     *  - rev continues ABOVE both the live and the backup rev, so a CAS based on any rev read before the restore fails;
     *  - a new incarnation, so a pin straddling the restore sees its fence epoch change (D11-2);
     *  - the legacy import decision stays taken (a restore never re-imports registry.json, D11-8);
     *  - an older backup is brought to this build's schema (the backup file itself stays untouched: it is the verified
     *    pre-migration copy) and the restored installed-version membership is INVALID until D re-verifies (D11-7, S8). */
    rc = bb_stg_db_open(staged, 0, PKGREG_BUSY_MS, &db, err);
    if (!rc) {
        int64_t nrev = (lrev > brev ? lrev : brev) + 1;
        int src = bb_stg_exec(db, "BEGIN IMMEDIATE");
        if (!src && user_version(db) == 1) src = sqlite3_exec(db, PKGREG_M2, NULL, NULL, NULL);
        if (!src) src = new_incarnation(db);
        if (!src) src = meta_put(db, "legacy_checked", "1");
        if (!src) { snprintf(p, sizeof p, "%lld", (long long)bbf_unix_ms()); src = meta_put(db, "restored_ms", p); }
        if (!src) src = bb_stg_step_done(bb_stg_prep(db, q_int(db, "SELECT count(*) FROM pkgreg_doc", 0) ?
                                                         "UPDATE pkgreg_doc SET rev=?, updated_ms=? WHERE id=1" :
                                                         "INSERT INTO pkgreg_doc(id, body, rev, updated_ms) VALUES(1, '{}', ?, ?)", "II", nrev, bbf_unix_ms()));
        if (!src) src = user_version(db) < 3 ? apply_m3(db, "restore") : membership_invalidate(db, "restore", nrev);
        if (!src) src = bb_stg_exec(db, "COMMIT");
        if (src) rc = rollback_map(db, src, err, "stage restore");
        if (!rc) {
            sqlite3_exec(db, "PRAGMA wal_checkpoint(TRUNCATE)", NULL, NULL, NULL);
            sqlite3_exec(db, "PRAGMA journal_mode=DELETE", NULL, NULL, NULL);
        }
        bb_stg_db_close(db);
    }
    snprintf(p, sizeof p, "%s-wal", staged); bb_stg_remove(p);
    snprintf(p, sizeof p, "%s-shm", staged); bb_stg_remove(p);
    if (rc) { bb_stg_remove(staged); return rc; }
    bbf_crash_point("storage.pkgreg.restore.staged");
    snprintf(p, sizeof p, "%s-wal", live); bb_stg_remove(p);
    snprintf(p, sizeof p, "%s-shm", live); bb_stg_remove(p);
    rc = bb_stg_rename(staged, live);
    if (rc) return bbf_err(err, rc, "storage", "cannot activate the restored packages.db");
    (void)root;
    return BBF_OK;
}

int bbf_pkgreg_restore(const char *packages_root, const char *backup_path, bbf_error *err) {
    char live[BB_STG_PATH_MAX];
    bb_stg_lock lk;
    int rc;
    if (!packages_root || !packages_root[0] || !backup_path || !backup_path[0]) return bbf_err(err, BBF_E_ARG, "storage", "packages_root and backup_path are required");
    if (bbf_path_is_local(packages_root, err) != BBF_OK || bbf_path_is_local(backup_path, err) != BBF_OK)
        return bbf_err(err, BBF_E_FORBIDDEN, "storage", "restore paths must be on a local volume");
    if (sqlite3_initialize() != SQLITE_OK) return bbf_err(err, BBF_E_DB, "storage", "SQLite initialisation failed");
    if (bb_stg_join(live, sizeof live, packages_root, BB_STG_PKGREG_DB)) return bbf_err(err, BBF_E_ARG, "storage", "path too long");
    rc = bb_stg_mkdirs(packages_root);
    if (rc) return bbf_err(err, rc, "storage", "cannot create packages root");
    rc = bb_stg_lock_named(packages_root, BB_STG_PKGREG_LOCK, 1, &lk);
    if (rc == BBF_E_BUSY) return bbf_err(err, BBF_E_BUSY, "storage", "packages.db is open (this or another process): close every handle first");
    if (rc) return bbf_err(err, rc, "storage", "cannot lock packages.db");
    rc = restore_locked(packages_root, live, backup_path, err);
    bb_stg_lock_release(&lk);
    return rc;
}
