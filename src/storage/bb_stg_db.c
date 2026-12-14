/* C-STORAGE SQLite connection helpers: open/config, bounded busy handling, prepared statements with bound parameters,
 * error mapping, write transactions (BEGIN IMMEDIATE + nested SAVEPOINTs), cooperative cancel.
 * Provenance: prep()/run()/col() pattern from PR #9 src/core/bbf_project.c @ e078bf7, extended with error mapping,
 * busy/cancel handling and savepoint nesting for Phase 02. */
#include "bb_stg_internal.h"
#include "bb_stg_json.h"
#include "bb_stg_sync_internal.h"
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#if defined(BB_STG_TEST_HOOKS)
static const char *g_test_vfs;          /* tests only (bb_stg_test_set_vfs) */
void bb_stg_test_set_vfs(const char *vfs_name) { g_test_vfs = vfs_name; }
#else
#define g_test_vfs ((const char *)0)
#endif

/* Every SQLite open in storage goes through here. Windows drive paths of 240+ bytes are handed to SQLite in the
 * "\\?\X:\..." form through SQLite's own "win32-longpath" VFS (prefix accepted, -wal/-shm names derive from it), so
 * workspaces under a long user root work without a longPathAware manifest. POSIX: the unix VFS limits a database path
 * to 512 bytes (SQLITE_MAX_PATHNAME, A's compile options); a POSIX-only limit, reported by the tests. */
int bb_stg_sqlite_open(const char *path, sqlite3 **db, int flags, const char *vfs) {
#if defined(_WIN32)
    char buf[BB_STG_PATH_MAX + 8];
    size_t n = path ? strlen(path) : 0, i;
    if (n >= 240 && path[1] == ':' && (path[2] == '\\' || path[2] == '/') && n + 5 < sizeof buf) {
        memcpy(buf, "\\\\?\\", 4);
        memcpy(buf + 4, path, n + 1);
        for (i = 4; buf[i]; i++) if (buf[i] == '/') buf[i] = '\\';
        /* "win32-longpath" (SQLite's own win32 VFS with a 32767-character path limit) unless a test VFS is forced */
        if (!vfs && sqlite3_vfs_find("win32-longpath")) vfs = "win32-longpath";
        return sqlite3_open_v2(buf, db, flags, vfs);
    }
#endif
    return sqlite3_open_v2(path, db, flags, vfs);
}

int bb_stg_db_open(const char *path, int create, int busy_ms, sqlite3 **out, bbf_error *err) {
    sqlite3 *db = NULL;
    int flags = SQLITE_OPEN_READWRITE | SQLITE_OPEN_NOMUTEX | SQLITE_OPEN_EXRESCODE | (create ? SQLITE_OPEN_CREATE : 0);
    int rc;
    *out = NULL;
    rc = bb_stg_sqlite_open(path, &db, flags, g_test_vfs);
    if (rc != SQLITE_OK) {
        int code = (rc & 0xff) == SQLITE_CANTOPEN ? BBF_E_NOT_FOUND : (rc & 0xff) == SQLITE_NOTADB ? BBF_E_FORMAT : BBF_E_DB;
        bbf_err(err, code, "storage", "open failed: %s", db ? sqlite3_errmsg(db) : sqlite3_errstr(rc));
        sqlite3_close(db);
        return code;
    }
    sqlite3_busy_timeout(db, busy_ms > 0 ? busy_ms : BB_STG_DEFAULT_BUSY_MS);
    sqlite3_extended_result_codes(db, 1);
    bb_stg_register_sql_functions(db);
    /* journal_mode=WAL is persistent in the file; synchronous FULL for durability of each commit; FKs on;
     * trusted_schema off (no functions from schema in triggers/views beyond built-ins); secure_delete off for size. */
    rc = sqlite3_exec(db, "PRAGMA foreign_keys=ON; PRAGMA trusted_schema=OFF; PRAGMA synchronous=FULL;", NULL, NULL, NULL);
    if (rc == SQLITE_OK) {
        sqlite3_stmt *st = NULL;
        rc = sqlite3_prepare_v2(db, "PRAGMA journal_mode=WAL", -1, &st, NULL);
        if (rc == SQLITE_OK && sqlite3_step(st) == SQLITE_ROW) {
            const unsigned char *m = sqlite3_column_text(st, 0);
            if (!m || strcmp((const char *)m, "wal") != 0) rc = SQLITE_ERROR;
        } else if (rc == SQLITE_OK) rc = sqlite3_errcode(db);
        sqlite3_finalize(st);
    }
    if (rc != SQLITE_OK) {
        int code = bb_stg_map(db, rc, err, "configure (WAL/foreign keys)");
        if (code == BBF_OK) code = bbf_err(err, BBF_E_DB, "storage", "WAL mode unavailable");
        sqlite3_close(db);
        return code;
    }
    sqlite3_exec(db, "PRAGMA wal_autocheckpoint=1000; PRAGMA journal_size_limit=67108864;", NULL, NULL, NULL);
    *out = db;
    return BBF_OK;
}

void bb_stg_db_close(sqlite3 *db) {
    if (!db) return;
    sqlite3_close_v2(db);
}

sqlite3_stmt *bb_stg_prep(sqlite3 *db, const char *sql, const char *fmt, ...) {
    sqlite3_stmt *st = NULL;
    va_list ap;
    int k = 1;
    if (sqlite3_prepare_v2(db, sql, -1, &st, NULL) != SQLITE_OK) {
        bbf_log(BBF_LOG_ERROR, "storage", "prepare failed: %s", sqlite3_errmsg(db));
        return NULL;
    }
    va_start(ap, fmt);
    for (; fmt && *fmt; fmt++, k++) {
        switch (*fmt) {
        case 's': {
            const char *s = va_arg(ap, const char *);
            if (s) sqlite3_bind_text(st, k, s, -1, SQLITE_TRANSIENT);
            else sqlite3_bind_null(st, k);
            break;
        }
        case 'i': sqlite3_bind_int(st, k, va_arg(ap, int)); break;
        case 'I': sqlite3_bind_int64(st, k, (sqlite3_int64)va_arg(ap, int64_t)); break;
        default: break;
        }
    }
    va_end(ap);
    return st;
}

int bb_stg_exec(sqlite3 *db, const char *sql) { return sqlite3_exec(db, sql, NULL, NULL, NULL); }

int bb_stg_step_done(sqlite3_stmt *st) {
    int rc;
    if (!st) return SQLITE_ERROR;
    rc = sqlite3_step(st);
    sqlite3_finalize(st);
    return (rc == SQLITE_DONE || rc == SQLITE_ROW) ? SQLITE_OK : rc;
}

const char *bb_stg_col(sqlite3_stmt *st, int i) {
    const unsigned char *t = sqlite3_column_text(st, i);
    return t ? (const char *)t : "";
}

int bb_stg_map(sqlite3 *db, int rc, bbf_error *err, const char *what) {
    int prim = rc & 0xff;
    const char *m = db ? sqlite3_errmsg(db) : sqlite3_errstr(rc);
    switch (prim) {
    case SQLITE_OK: case SQLITE_DONE: case SQLITE_ROW: return BBF_OK;
    case SQLITE_FULL: return bbf_err(err, BBF_E_DISK_FULL, "storage", "%s: disk full (%s)", what, m);
    case SQLITE_BUSY: case SQLITE_LOCKED: return bbf_err(err, BBF_E_BUSY, "storage", "%s: database busy (bounded wait expired): %s", what, m);
    case SQLITE_INTERRUPT: return bbf_err(err, BBF_CANCELLED, "storage", "%s: cancelled", what);
    case SQLITE_CONSTRAINT:
        if (rc == SQLITE_CONSTRAINT_FOREIGNKEY) return bbf_err(err, BBF_E_FORBIDDEN, "storage", "%s: reference outside scope or to a missing row", what);
        if (strstr(m, "immutable") || strstr(m, "cross-")) return bbf_err(err, BBF_E_FORBIDDEN, "storage", "%s: %s", what, m);
        return bbf_err(err, BBF_E_CONFLICT, "storage", "%s: constraint: %s", what, m);
    case SQLITE_CORRUPT: case SQLITE_NOTADB: return bbf_err(err, BBF_E_FORMAT, "storage", "%s: database damaged: %s", what, m);
    case SQLITE_IOERR: case SQLITE_CANTOPEN: case SQLITE_READONLY:
        if (rc == SQLITE_IOERR_WRITE || rc == SQLITE_IOERR_FSYNC) {
            /* some VFS paths surface ENOSPC as a write error */
        }
        return bbf_err(err, BBF_E_IO, "storage", "%s: I/O: %s", what, m);
    default: return bbf_err(err, BBF_E_DB, "storage", "%s: %s", what, m);
    }
}

void bb_stg_report(bbf_store *s, const char *fmt, ...) {
    size_t u = strlen(s->report);
    va_list ap;
    if (u + 2 >= sizeof s->report) return;
    va_start(ap, fmt);
    vsnprintf(s->report + u, sizeof s->report - u - 1, fmt, ap);
    va_end(ap);
    u = strlen(s->report);
    if (u + 1 < sizeof s->report) { s->report[u] = '\n'; s->report[u + 1] = 0; }
}

int bb_stg_check_scope(bbf_store *s, const bbf_scope *sc, bbf_error *err) {
    sqlite3_stmt *st;
    int ok;
    if (!s) return bbf_err(err, BBF_E_ARG, "storage", "NULL handle");
    if (!sc || !bb_stg_valid_id(sc->workspace_id) || !bb_stg_valid_id(sc->brand_id))
        return bbf_err(err, BBF_E_ARG, "storage", "invalid scope");
    if (strcmp(sc->workspace_id, s->id) != 0)
        return bbf_err(err, BBF_E_FORBIDDEN, "storage", "scope belongs to another workspace");
    st = bb_stg_prep(s->db, "SELECT 1 FROM brand WHERE id=? AND workspace_id=?", "ss", sc->brand_id, sc->workspace_id);
    ok = st && sqlite3_step(st) == SQLITE_ROW;
    sqlite3_finalize(st);
    return ok ? BBF_OK : bbf_err(err, BBF_E_FORBIDDEN, "storage", "brand is not part of this workspace");
}

int bb_stg_check_scope_ws(bbf_store *s, const bbf_scope *sc, bbf_error *err) {
    if (s && sc && sc->brand_id[0] == 0 && s->schema >= 6) {
        if (!bb_stg_valid_id(sc->workspace_id)) return bbf_err(err, BBF_E_ARG, "storage", "invalid scope");
        if (strcmp(sc->workspace_id, s->id) != 0) return bbf_err(err, BBF_E_FORBIDDEN, "storage", "scope belongs to another workspace");
        return BBF_OK;
    }
    return bb_stg_check_scope(s, sc, err);
}

/* ---------------------------------------------------------------- transactions */
static int progress_cb(void *u) {
    bbf_store *s = (bbf_store *)u;
    return s->cancel && *s->cancel ? 1 : 0;
}

int bbf_store_set_cancel(bbf_store *s, volatile int *flag) {
    if (!s) return BBF_E_ARG;
    s->cancel = flag;
    sqlite3_progress_handler(s->db, flag ? 1000 : 0, flag ? progress_cb : NULL, s);
    return BBF_OK;
}

int bbf_store_set_busy_timeout(bbf_store *s, int ms) {
    if (!s || ms < 0 || ms > 60000) return BBF_E_ARG;
    s->busy_ms = ms;
    sqlite3_busy_timeout(s->db, ms);
    return BBF_OK;
}

int bbf_store_tx_depth(bbf_store *s) { return s ? s->tx_depth : 0; }

int bbf_tx_begin(bbf_store *s, bbf_error *err) {
    int rc;
    char sp[32];
    if (!s) return bbf_err(err, BBF_E_ARG, "storage", "NULL handle");
    if (s->cancel && *s->cancel) return bbf_err(err, BBF_CANCELLED, "storage", "cancelled");
    if (s->tx_depth == 0) {
        rc = bb_stg_exec(s->db, "BEGIN IMMEDIATE");
        if (rc != SQLITE_OK) return bb_stg_map(s->db, rc, err, "begin");
        s->tx_failed = 0;
    } else {
        snprintf(sp, sizeof sp, "SAVEPOINT bb%d", s->tx_depth);
        rc = bb_stg_exec(s->db, sp);
        if (rc != SQLITE_OK) return bb_stg_map(s->db, rc, err, "savepoint");
    }
    s->tx_depth++;
    return BBF_OK;
}

int bbf_tx_commit(bbf_store *s, bbf_error *err) {
    int rc;
    char sp[32];
    if (!s) return bbf_err(err, BBF_E_ARG, "storage", "NULL handle");
    if (s->tx_depth <= 0) return bbf_err(err, BBF_E_STATE, "storage", "no open transaction");
    if (s->tx_depth == 1) {
        bbf_crash_point("storage.tx.before_commit");
        rc = bb_stg_exec(s->db, "COMMIT");
        if (rc != SQLITE_OK) {
            int code = bb_stg_map(s->db, rc, err, "commit");
            bb_stg_exec(s->db, "ROLLBACK");
            s->tx_depth = 0;
            return code;
        }
    } else {
        snprintf(sp, sizeof sp, "RELEASE bb%d", s->tx_depth - 1);
        rc = bb_stg_exec(s->db, sp);
        if (rc != SQLITE_OK) return bb_stg_map(s->db, rc, err, "release savepoint");
    }
    s->tx_depth--;
    return BBF_OK;
}

int bbf_tx_rollback(bbf_store *s) {
    char sp[64];
    if (!s) return BBF_E_ARG;
    if (s->tx_depth <= 0) return BBF_E_STATE;
    if (s->tx_depth == 1) {
        if (sqlite3_get_autocommit(s->db) == 0) bb_stg_exec(s->db, "ROLLBACK");
    } else {
        snprintf(sp, sizeof sp, "ROLLBACK TO bb%d; RELEASE bb%d", s->tx_depth - 1, s->tx_depth - 1);
        bb_stg_exec(s->db, sp);
        s->tx_failed = 1;
    }
    s->tx_depth--;
    return BBF_OK;
}

int bb_stg_wbegin(bbf_store *s, bbf_error *err) { return bbf_tx_begin(s, err); }

int bb_stg_wend(bbf_store *s, int rc, bbf_error *err) {
    if (rc == BBF_OK) {
        rc = bbf_tx_commit(s, err);
        return rc;
    }
    /* SQLite may already have rolled back the whole transaction (e.g. SQLITE_FULL, interrupt) */
    if (s->tx_depth == 1 || sqlite3_get_autocommit(s->db)) {
        if (sqlite3_get_autocommit(s->db) == 0) bb_stg_exec(s->db, "ROLLBACK");
        if (s->tx_depth > 0) s->tx_depth--;
        if (sqlite3_get_autocommit(s->db)) s->tx_depth = 0;   /* outer tx is gone too: caller sees it on commit */
    } else {
        bbf_tx_rollback(s);
    }
    return rc;
}

char *bb_stg_query_json(sqlite3 *db, const char *sql, const char *fmt, ...) {
    sqlite3_stmt *st = NULL;
    va_list ap;
    int k = 1;
    char *out = NULL;
    if (sqlite3_prepare_v2(db, sql, -1, &st, NULL) != SQLITE_OK) return NULL;
    va_start(ap, fmt);
    for (; fmt && *fmt; fmt++, k++) {
        if (*fmt == 's') { const char *s = va_arg(ap, const char *); if (s) sqlite3_bind_text(st, k, s, -1, SQLITE_TRANSIENT); else sqlite3_bind_null(st, k); }
        else if (*fmt == 'i') sqlite3_bind_int(st, k, va_arg(ap, int));
        else if (*fmt == 'I') sqlite3_bind_int64(st, k, (sqlite3_int64)va_arg(ap, int64_t));
    }
    va_end(ap);
    if (sqlite3_step(st) == SQLITE_ROW && sqlite3_column_type(st, 0) != SQLITE_NULL) out = bbf_strdup(bb_stg_col(st, 0));
    sqlite3_finalize(st);
    return out;
}

/* ---------------------------------------------------------------- growable string */
static void buf_reserve(bb_stg_buf *b, size_t extra) {
    char *np;
    size_t want;
    if (b->oom) return;
    if (b->n + extra + 1 <= b->cap) return;
    want = b->cap ? b->cap * 2 : 256;
    while (want < b->n + extra + 1) want *= 2;
    np = (char *)bbf_alloc(want);
    if (!np) { b->oom = 1; return; }
    if (b->p) { memcpy(np, b->p, b->n); bbf_free(b->p); }
    b->p = np;
    b->cap = want;
    b->p[b->n] = 0;
}
void bb_stg_buf_add(bb_stg_buf *b, const char *s) {
    size_t l = s ? strlen(s) : 0;
    buf_reserve(b, l);
    if (b->oom) return;
    memcpy(b->p + b->n, s ? s : "", l);
    b->n += l;
    b->p[b->n] = 0;
}
void bb_stg_buf_fmt(bb_stg_buf *b, const char *fmt, ...) {
    char tmp[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(tmp, sizeof tmp, fmt, ap);
    va_end(ap);
    bb_stg_buf_add(b, tmp);
}
void bb_stg_buf_json_str(bb_stg_buf *b, const char *s) {
    char esc[8];
    const unsigned char *p = (const unsigned char *)(s ? s : "");
    bb_stg_buf_add(b, "\"");
    for (; *p; p++) {
        if (*p == '"' || *p == '\\') { esc[0] = '\\'; esc[1] = (char)*p; esc[2] = 0; bb_stg_buf_add(b, esc); }
        else if (*p < 0x20) { snprintf(esc, sizeof esc, "\\u%04x", *p); bb_stg_buf_add(b, esc); }
        else { esc[0] = (char)*p; esc[1] = 0; bb_stg_buf_add(b, esc); }
    }
    bb_stg_buf_add(b, "\"");
}
char *bb_stg_buf_take(bb_stg_buf *b) {
    char *p;
    if (b->oom) { bbf_free(b->p); memset(b, 0, sizeof *b); return NULL; }
    if (!b->p) bb_stg_buf_add(b, "");
    p = b->p;
    memset(b, 0, sizeof *b);
    return p;
}

/* ---------------------------------------------------------------- SQL helper functions (Phase 03) */
static void sql_bb_utc(sqlite3_context *c, int n, sqlite3_value **v) {
    char out[32];
    (void)n;
    if (sqlite3_value_type(v[0]) == SQLITE_NULL) { sqlite3_result_null(c); return; }
    if (bb_stg_ms_to_utc(sqlite3_value_int64(v[0]), out) != BBF_OK) { sqlite3_result_null(c); return; }
    sqlite3_result_text(c, out, -1, SQLITE_TRANSIENT);
}
/* bb_jcs_sha256(json text) -> lowercase hex SHA-256 of its RFC 8785 form, NULL for NULL or non-I-JSON input */
static void sql_bb_jcs_sha256(sqlite3_context *c, int n, sqlite3_value **v) {
    char out[65];
    const unsigned char *t;
    (void)n;
    if (sqlite3_value_type(v[0]) == SQLITE_NULL || !(t = sqlite3_value_text(v[0])) || bb_jcs_sha256((const char *)t, out)) { sqlite3_result_null(c); return; }
    sqlite3_result_text(c, out, 64, SQLITE_TRANSIENT);
}
int bb_stg_register_sql_functions(sqlite3 *db) {
    int rc = sqlite3_create_function(db, "bb_utc", 1, SQLITE_UTF8 | SQLITE_DETERMINISTIC | SQLITE_INNOCUOUS, NULL, sql_bb_utc, NULL, NULL);
    if (rc == SQLITE_OK)
        rc = sqlite3_create_function(db, "bb_jcs_sha256", 1, SQLITE_UTF8 | SQLITE_DETERMINISTIC | SQLITE_INNOCUOUS, NULL, sql_bb_jcs_sha256, NULL, NULL);
    return rc;
}
