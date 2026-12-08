/* C-STORAGE package-registry persistence (storage-private proposal for D, bb_storage_pkgreg.h; CR-C-05, REQ D-03).
 * One app-scope SQLite WAL database <packages_root>/packages.db with its own versioned migrations (PKGREG_MIGRATIONS),
 * integrity-first open and the shared connection helpers (bb_stg_db.c). Storage stores D's registry document and
 * journal entries atomically; it never interprets them. Provenance: PR #9 spikes/unified_foundation/src/core/bbf_pkg.c
 * installed/txlog tables @ e078bf7 (D-owned semantics), persisted here as documents to keep D the owner of meaning. */
#include "bb_stg_internal.h"
#include "bb_storage_pkgreg.h"
#include <string.h>

#define PKGREG_DB "packages.db"
#define PKGREG_MAX_DOC (16 * 1024 * 1024)

struct bb_pkgreg {
    sqlite3 *db;
    char root[BB_STG_PATH_MAX];
    char path[BB_STG_PATH_MAX];
    int schema;
    char report[512];
};

/* migration 1: document + journal (STRICT, JSON validated by CHECK) */
static const char *const PKGREG_M1 =
    "CREATE TABLE pkgreg_meta(k TEXT PRIMARY KEY, v TEXT NOT NULL) STRICT;"
    "CREATE TABLE pkgreg_doc(id INTEGER PRIMARY KEY CHECK(id = 1), body TEXT NOT NULL CHECK(json_valid(body) AND"
    "  json_type(body) = 'object'), rev INTEGER NOT NULL CHECK(rev >= 1), updated_ms INTEGER NOT NULL) STRICT;"
    "CREATE TABLE pkgreg_journal(seq INTEGER PRIMARY KEY AUTOINCREMENT, txid TEXT NOT NULL UNIQUE CHECK(length(txid)"
    "  BETWEEN 1 AND 64 AND txid NOT GLOB '*[^A-Za-z0-9._-]*'), entry TEXT NOT NULL CHECK(json_valid(entry) AND"
    "  json_type(entry) = 'object'), updated_ms INTEGER NOT NULL);"
    "PRAGMA user_version = 1;";
#define PKGREG_LATEST 1

static void rep(bb_pkgreg *r, const char *m) {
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

static int migrate(bb_pkgreg *r, bbf_error *err) {
    int v = user_version(r->db), rc;
    if (v < 0) return bbf_err(err, BBF_E_FORMAT, "storage", "packages.db: unreadable schema");
    if (v > PKGREG_LATEST) return bbf_err(err, BBF_E_INCOMPATIBLE, "storage", "packages.db schema %d is newer than this build (%d)", v, PKGREG_LATEST);
    if (v == PKGREG_LATEST) { r->schema = v; return BBF_OK; }
    /* v == 0: new database. Each step is one transaction; an interrupted step leaves the previous version intact. */
    rc = bb_stg_exec(r->db, "BEGIN IMMEDIATE");
    if (!rc) rc = sqlite3_exec(r->db, PKGREG_M1, NULL, NULL, NULL);
    if (!rc) rc = bb_stg_step_done(bb_stg_prep(r->db, "INSERT INTO pkgreg_meta VALUES('created_by', ?)", "s", bbf_build()->core_version));
    bbf_crash_point("storage.pkgreg.migrate.before_commit");
    if (!rc) rc = bb_stg_exec(r->db, "COMMIT");
    if (rc) {
        int code = bb_stg_map(r->db, rc, err, "packages.db migration");
        if (!sqlite3_get_autocommit(r->db)) bb_stg_exec(r->db, "ROLLBACK");
        return code ? code : bbf_err(err, BBF_E_DB, "storage", "packages.db migration failed");
    }
    r->schema = PKGREG_LATEST;
    rep(r, "migrated packages.db 0 -> 1");
    return BBF_OK;
}

static int txid_ok(const char *t) {
    size_t i, n = t ? strlen(t) : 0;
    if (n < 1 || n > 64) return 0;
    for (i = 0; i < n; i++)
        if (!((t[i] >= 'a' && t[i] <= 'z') || (t[i] >= 'A' && t[i] <= 'Z') || (t[i] >= '0' && t[i] <= '9') || t[i] == '.' || t[i] == '_' || t[i] == '-')) return 0;
    return 1;
}
static int obj_ok(bb_pkgreg *r, const char *j) {
    char *v;
    int ok;
    if (!j || strlen(j) > PKGREG_MAX_DOC) return 0;
    v = bb_stg_query_json(r->db, "SELECT CASE WHEN json_valid(?1) AND json_type(?1)='object' THEN '1' ELSE '0' END", "s", j);
    ok = v && v[0] == '1';
    bbf_free(v);
    return ok;
}

/* first open only: adopt D's interim registry.json; refuse while D's file journal still holds entries */
static int import_legacy(bb_pkgreg *r, bbf_error *err) {
    char reg[BB_STG_PATH_MAX], jnl[BB_STG_PATH_MAX], *d = NULL;
    size_t n = 0;
    int64_t have = 0;
    int rc;
    sqlite3_stmt *st = bb_stg_prep(r->db, "SELECT count(*) FROM pkgreg_doc", "");
    if (st && sqlite3_step(st) == SQLITE_ROW) have = sqlite3_column_int64(st, 0);
    sqlite3_finalize(st);
    if (have) return BBF_OK;
    if (bb_stg_join(reg, sizeof reg, r->root, "registry.json") || bb_stg_join(jnl, sizeof jnl, r->root, "journal.json"))
        return bbf_err(err, BBF_E_ARG, "storage", "path too long");
    if (bb_stg_exists(reg) != 1) return BBF_OK;
    if (bb_stg_exists(jnl) == 1) {
        char *j = NULL;
        size_t jn = 0;
        int empty = 0;
        if (bb_stg_read_file(jnl, &j, &jn, PKGREG_MAX_DOC) == BBF_OK) {
            char *v = bb_stg_query_json(r->db, "SELECT CASE WHEN json_valid(?1) AND (json_type(?1)='array' AND json_array_length(?1)=0"
                                               " OR json_type(?1)='object' AND (SELECT count(*) FROM json_each(?1, '$.entries'))=0"
                                               " AND (SELECT count(*) FROM json_each(?1))<=1) THEN '1' ELSE '0' END", "s", j);
            empty = v && v[0] == '1';
            bbf_free(v);
        }
        bbf_free(j);
        if (!empty) return bbf_err(err, BBF_E_STATE, "storage", "journal.json holds unfinished package transactions: "
                                   "let the package manager recover before migrating the registry");
    }
    rc = bb_stg_read_file(reg, &d, &n, PKGREG_MAX_DOC);
    if (rc) return bbf_err(err, rc, "storage", "cannot read registry.json for migration");
    if (!obj_ok(r, d)) { bbf_free(d); return bbf_err(err, BBF_E_FORMAT, "storage", "registry.json is not a valid JSON object: not imported (kept)"); }
    rc = bb_stg_exec(r->db, "BEGIN IMMEDIATE");
    if (!rc) rc = bb_stg_step_done(bb_stg_prep(r->db, "INSERT INTO pkgreg_doc(id, body, rev, updated_ms) VALUES(1, json(?), 1, ?)", "sI", d, bbf_unix_ms()));
    if (!rc) rc = bb_stg_exec(r->db, "COMMIT");
    bbf_free(d);
    if (rc) {
        int code = bb_stg_map(r->db, rc, err, "registry.json import");
        if (!sqlite3_get_autocommit(r->db)) bb_stg_exec(r->db, "ROLLBACK");
        return code;
    }
    rep(r, "imported registry.json as rev 1 (file left untouched)");
    return BBF_OK;
}

bb_pkgreg *bb_pkgreg_open(const char *packages_root, bbf_error *err) {
    bb_pkgreg *r;
    int rc;
    if (!packages_root || !packages_root[0]) { bbf_err(err, BBF_E_ARG, "storage", "packages_root is required"); return NULL; }
    if (sqlite3_initialize() != SQLITE_OK) { bbf_err(err, BBF_E_DB, "storage", "SQLite initialisation failed"); return NULL; }
    r = (bb_pkgreg *)bbf_alloc(sizeof *r);
    if (!r) { bbf_err(err, BBF_E_INTERNAL, "storage", "out of memory"); return NULL; }
    memset(r, 0, sizeof *r);
    bbf_strlcpy(r->root, packages_root, sizeof r->root);
    if (bb_stg_join(r->path, sizeof r->path, packages_root, PKGREG_DB)) { bbf_err(err, BBF_E_ARG, "storage", "path too long"); bbf_free(r); return NULL; }
    rc = bb_stg_mkdirs(packages_root);
    if (!rc) rc = bb_stg_db_open(r->path, 1, BB_STG_DEFAULT_BUSY_MS, &r->db, err);
    else bbf_err(err, rc, "storage", "cannot create packages root");
    if (!rc) {   /* integrity first: a damaged registry is reported, never reset */
        sqlite3_stmt *st = bb_stg_prep(r->db, "PRAGMA quick_check", "");
        int good = st && sqlite3_step(st) == SQLITE_ROW && strcmp(bb_stg_col(st, 0), "ok") == 0;
        sqlite3_finalize(st);
        if (!good) rc = bbf_err(err, BBF_E_FORMAT, "storage", "packages.db failed its integrity check: restore it, never reset");
    }
    if (!rc) rc = migrate(r, err);
    if (!rc) rc = import_legacy(r, err);
    if (rc) { bb_stg_db_close(r->db); bbf_free(r); return NULL; }
    return r;
}

void bb_pkgreg_close(bb_pkgreg *r) {
    if (!r) return;
    sqlite3_exec(r->db, "PRAGMA wal_checkpoint(PASSIVE)", NULL, NULL, NULL);
    bb_stg_db_close(r->db);
    bbf_free(r);
}

int bb_pkgreg_schema_version(bb_pkgreg *r) { return r ? r->schema : BBF_E_ARG; }
const char *bb_pkgreg_open_report(bb_pkgreg *r) { return r ? r->report : ""; }

char *bb_pkgreg_get_json(bb_pkgreg *r, int64_t *rev, bbf_error *err) {
    sqlite3_stmt *st;
    char *out = NULL;
    if (rev) *rev = 0;
    if (!r) { bbf_err(err, BBF_E_ARG, "storage", "NULL registry"); return NULL; }
    st = bb_stg_prep(r->db, "SELECT body, rev FROM pkgreg_doc WHERE id=1", "");
    if (!st) { bbf_err(err, BBF_E_DB, "storage", "registry read failed"); return NULL; }
    if (sqlite3_step(st) == SQLITE_ROW) {
        out = bbf_strdup(bb_stg_col(st, 0));
        if (rev) *rev = sqlite3_column_int64(st, 1);
    } else out = bbf_strdup("{}");
    sqlite3_finalize(st);
    if (!out) bbf_err(err, BBF_E_INTERNAL, "storage", "out of memory");
    return out;
}

/* inside an open transaction */
static int put_doc(bb_pkgreg *r, const char *doc, int64_t expected_rev, int64_t *new_rev, bbf_error *err) {
    int64_t cur = 0;
    int rc;
    sqlite3_stmt *st = bb_stg_prep(r->db, "SELECT rev FROM pkgreg_doc WHERE id=1", "");
    if (st && sqlite3_step(st) == SQLITE_ROW) cur = sqlite3_column_int64(st, 0);
    sqlite3_finalize(st);
    if (cur != expected_rev) return bbf_err(err, BBF_E_CONFLICT, "storage", "registry changed (rev %lld, expected %lld)", (long long)cur, (long long)expected_rev);
    rc = bb_stg_step_done(bb_stg_prep(r->db, cur ? "UPDATE pkgreg_doc SET body=json(?), rev=rev+1, updated_ms=? WHERE id=1"
                                                 : "INSERT INTO pkgreg_doc(id, body, rev, updated_ms) VALUES(1, json(?), 1, ?)",
                                      "sI", doc, bbf_unix_ms()));
    if (rc) return bb_stg_map(r->db, rc, err, "registry write");
    if (new_rev) *new_rev = cur + 1;
    return BBF_OK;
}

static int finish(bb_pkgreg *r, int rc, bbf_error *err) {
    if (rc == BBF_OK) {
        int c = bb_stg_exec(r->db, "COMMIT");
        if (c == SQLITE_OK) return BBF_OK;
        rc = bb_stg_map(r->db, c, err, "registry commit");
    }
    if (!sqlite3_get_autocommit(r->db)) bb_stg_exec(r->db, "ROLLBACK");
    return rc;
}

int bb_pkgreg_commit(bb_pkgreg *r, const char *doc, int64_t expected_rev, const char *retire_txid, int64_t *new_rev, bbf_error *err) {
    int rc;
    if (new_rev) *new_rev = 0;
    if (!r) return bbf_err(err, BBF_E_ARG, "storage", "NULL registry");
    if (!obj_ok(r, doc)) return bbf_err(err, BBF_E_FORMAT, "storage", "registry document must be a JSON object of at most 16 MiB");
    if (retire_txid && !txid_ok(retire_txid)) return bbf_err(err, BBF_E_ARG, "storage", "invalid transaction id");
    rc = bb_stg_exec(r->db, "BEGIN IMMEDIATE");
    if (rc) return bb_stg_map(r->db, rc, err, "registry transaction");
    rc = put_doc(r, doc, expected_rev, new_rev, err);
    bbf_crash_point("storage.pkgreg.commit.after_doc");
    if (!rc && retire_txid) {
        rc = bb_stg_step_done(bb_stg_prep(r->db, "DELETE FROM pkgreg_journal WHERE txid=?", "s", retire_txid));
        if (rc) rc = bb_stg_map(r->db, rc, err, "journal retire");
        else if (sqlite3_changes(r->db) != 1) rc = bbf_err(err, BBF_E_NOT_FOUND, "storage", "journal entry %s not found", retire_txid);
    }
    rc = finish(r, rc, err);
    if (rc && new_rev) *new_rev = 0;
    return rc;
}

int bb_pkgreg_put_json(bb_pkgreg *r, const char *doc, int64_t expected_rev, int64_t *new_rev, bbf_error *err) {
    return bb_pkgreg_commit(r, doc, expected_rev, NULL, new_rev, err);
}

int bb_pkgreg_journal_put(bb_pkgreg *r, const char *txid, const char *entry_json, bbf_error *err) {
    int rc;
    if (!r) return bbf_err(err, BBF_E_ARG, "storage", "NULL registry");
    if (!txid_ok(txid)) return bbf_err(err, BBF_E_ARG, "storage", "invalid transaction id");
    if (!obj_ok(r, entry_json)) return bbf_err(err, BBF_E_FORMAT, "storage", "journal entry must be a JSON object");
    rc = bb_stg_exec(r->db, "BEGIN IMMEDIATE");
    if (rc) return bb_stg_map(r->db, rc, err, "journal transaction");
    rc = bb_stg_step_done(bb_stg_prep(r->db, "INSERT INTO pkgreg_journal(txid, entry, updated_ms) VALUES(?, json(?), ?)"
                                             " ON CONFLICT(txid) DO UPDATE SET entry=excluded.entry, updated_ms=excluded.updated_ms",
                                      "ssI", txid, entry_json, bbf_unix_ms()));
    if (rc) rc = bb_stg_map(r->db, rc, err, "journal write");
    return finish(r, rc, err);
}

int bb_pkgreg_journal_retire(bb_pkgreg *r, const char *txid, bbf_error *err) {
    int rc;
    if (!r) return bbf_err(err, BBF_E_ARG, "storage", "NULL registry");
    if (!txid_ok(txid)) return bbf_err(err, BBF_E_ARG, "storage", "invalid transaction id");
    rc = bb_stg_exec(r->db, "BEGIN IMMEDIATE");
    if (rc) return bb_stg_map(r->db, rc, err, "journal transaction");
    rc = bb_stg_step_done(bb_stg_prep(r->db, "DELETE FROM pkgreg_journal WHERE txid=?", "s", txid));
    if (rc) rc = bb_stg_map(r->db, rc, err, "journal retire");
    else if (sqlite3_changes(r->db) != 1) rc = bbf_err(err, BBF_E_NOT_FOUND, "storage", "journal entry %s not found", txid);
    return finish(r, rc, err);
}

char *bb_pkgreg_journal_list_json(bb_pkgreg *r, bbf_error *err) {
    char *out;
    if (!r) { bbf_err(err, BBF_E_ARG, "storage", "NULL registry"); return NULL; }
    out = bb_stg_query_json(r->db, "SELECT COALESCE(json_group_array(json_object('txid',txid,'entry',json(entry),'updated_ms',updated_ms)),'[]')"
                                   " FROM (SELECT * FROM pkgreg_journal ORDER BY seq)", "");
    if (!out) bbf_err(err, BBF_E_DB, "storage", "journal read failed");
    return out;
}
