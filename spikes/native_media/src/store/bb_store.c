#include "bb_store.h"
#include "sqlite3.h"
#include <libavutil/sha.h>
#include <libavutil/mem.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

struct bb_store { sqlite3 *db; };

static void sha_hex(const char *s, char hex[65]) {
    struct AVSHA *sha = av_sha_alloc();
    av_sha_init(sha, 256);
    av_sha_update(sha, (const uint8_t *)s, (unsigned)strlen(s));
    uint8_t d[32]; av_sha_final(sha, d); av_free(sha);
    for (int i = 0; i < 32; i++) snprintf(hex + i * 2, 3, "%02x", d[i]);
}

static const char *schema =
    "PRAGMA journal_mode=WAL;"
    "CREATE TABLE IF NOT EXISTS meta(key TEXT PRIMARY KEY, value TEXT NOT NULL);"
    "INSERT OR IGNORE INTO meta VALUES('schema','bb.store.v0');"
    "CREATE TABLE IF NOT EXISTS asset(id TEXT PRIMARY KEY, path TEXT NOT NULL, size INTEGER NOT NULL,"
    " sha256 TEXT NOT NULL, probe_json TEXT, created INTEGER NOT NULL);"
    "CREATE TABLE IF NOT EXISTS revision(id INTEGER PRIMARY KEY AUTOINCREMENT, asset_id TEXT NOT NULL REFERENCES asset(id),"
    " kind TEXT NOT NULL, parent INTEGER, body TEXT NOT NULL, sha256 TEXT NOT NULL, created INTEGER NOT NULL);"
    "CREATE TABLE IF NOT EXISTS head(asset_id TEXT NOT NULL, kind TEXT NOT NULL, revision INTEGER NOT NULL REFERENCES revision(id),"
    " PRIMARY KEY(asset_id, kind));";

int bb_store_open(const char *path, bb_store **out, char *err, size_t cap) {
    *out = NULL;
    if (cap) err[0] = 0;
    sqlite3 *db = NULL;
    if (sqlite3_open_v2(path, &db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX, NULL) != SQLITE_OK) {
        snprintf(err, cap, "open: %s", db ? sqlite3_errmsg(db) : "oom"); sqlite3_close(db); return BB_STORE_ERR;
    }
    sqlite3_busy_timeout(db, 5000);
    /* integrity first, before any write (a corrupt file is never "repaired" by overwriting) */
    sqlite3_stmt *st = NULL; int corrupt = 0;
    if (sqlite3_prepare_v2(db, "PRAGMA integrity_check", -1, &st, NULL) == SQLITE_OK) {
        while (sqlite3_step(st) == SQLITE_ROW) {
            const char *r = (const char *)sqlite3_column_text(st, 0);
            if (r && strcmp(r, "ok")) { corrupt = 1; snprintf(err, cap, "integrity: %s", r); }
        }
        sqlite3_finalize(st);
    } else { corrupt = 1; snprintf(err, cap, "not a database: %s", sqlite3_errmsg(db)); }
    if (!corrupt && sqlite3_prepare_v2(db, "SELECT 1 FROM sqlite_master WHERE name='revision'", -1, &st, NULL) == SQLITE_OK) {
        int exists = sqlite3_step(st) == SQLITE_ROW;
        sqlite3_finalize(st);
        if (exists) {
            /* integrity_check validates b-tree structure only; damaged payload bytes inside a leaf
             * cell pass it. Every revision carries a SHA-256: verify them before any write. */
            bb_store tmp = { db };
            int bad = bb_store_verify(&tmp, NULL);
            if (bad) { corrupt = 1; snprintf(err, cap, "%d revision(s) fail their SHA-256 / head check", bad); }
        }
    }
    if (corrupt) { sqlite3_close(db); return BB_STORE_CORRUPT; }
    char *e = NULL;
    if (sqlite3_exec(db, "PRAGMA synchronous=FULL; PRAGMA foreign_keys=ON;", NULL, NULL, &e) != SQLITE_OK ||
        sqlite3_exec(db, schema, NULL, NULL, &e) != SQLITE_OK) {
        snprintf(err, cap, "schema: %s", e ? e : "?"); sqlite3_free(e); sqlite3_close(db); return BB_STORE_ERR;
    }
    bb_store *s = calloc(1, sizeof *s);
    s->db = db;
    *out = s;
    return BB_STORE_OK;
}

void bb_store_close(bb_store *s) { if (s) { sqlite3_close(s->db); free(s); } }

int bb_store_add_asset(bb_store *s, const char *id, const char *path, int64_t size, const char *sha, const char *probe) {
    sqlite3_stmt *st;
    if (sqlite3_prepare_v2(s->db, "INSERT OR IGNORE INTO asset VALUES(?,?,?,?,?,?)", -1, &st, NULL) != SQLITE_OK) return BB_STORE_ERR;
    sqlite3_bind_text(st, 1, id, -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 2, path, -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(st, 3, size); sqlite3_bind_text(st, 4, sha, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 5, probe ? probe : "", -1, SQLITE_TRANSIENT); sqlite3_bind_int64(st, 6, (int64_t)time(NULL));
    int r = sqlite3_step(st) == SQLITE_DONE ? BB_STORE_OK : BB_STORE_ERR;
    sqlite3_finalize(st);
    return r;
}

int64_t bb_store_commit(bb_store *s, const char *asset, const char *kind, const char *body) {
    char hex[65]; sha_hex(body, hex);
    if (sqlite3_exec(s->db, "BEGIN IMMEDIATE", NULL, NULL, NULL) != SQLITE_OK) return BB_STORE_ERR;
    int64_t parent = 0, id = -1;
    sqlite3_stmt *st;
    if (sqlite3_prepare_v2(s->db, "SELECT revision FROM head WHERE asset_id=? AND kind=?", -1, &st, NULL) == SQLITE_OK) {
        sqlite3_bind_text(st, 1, asset, -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 2, kind, -1, SQLITE_TRANSIENT);
        if (sqlite3_step(st) == SQLITE_ROW) parent = sqlite3_column_int64(st, 0);
        sqlite3_finalize(st);
    }
    if (sqlite3_prepare_v2(s->db, "INSERT INTO revision(asset_id,kind,parent,body,sha256,created) VALUES(?,?,?,?,?,?)", -1, &st, NULL) == SQLITE_OK) {
        sqlite3_bind_text(st, 1, asset, -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 2, kind, -1, SQLITE_TRANSIENT);
        if (parent) sqlite3_bind_int64(st, 3, parent); else sqlite3_bind_null(st, 3);
        sqlite3_bind_text(st, 4, body, -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 5, hex, -1, SQLITE_TRANSIENT);
        sqlite3_bind_int64(st, 6, (int64_t)time(NULL));
        if (sqlite3_step(st) == SQLITE_DONE) id = sqlite3_last_insert_rowid(s->db);
        sqlite3_finalize(st);
    }
    if (id > 0 && sqlite3_prepare_v2(s->db, "INSERT OR REPLACE INTO head VALUES(?,?,?)", -1, &st, NULL) == SQLITE_OK) {
        sqlite3_bind_text(st, 1, asset, -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 2, kind, -1, SQLITE_TRANSIENT);
        sqlite3_bind_int64(st, 3, id);
        if (sqlite3_step(st) != SQLITE_DONE) id = -1;
        sqlite3_finalize(st);
    }
    if (id <= 0) { sqlite3_exec(s->db, "ROLLBACK", NULL, NULL, NULL); return BB_STORE_ERR; }
    if (sqlite3_exec(s->db, "COMMIT", NULL, NULL, NULL) != SQLITE_OK) { sqlite3_exec(s->db, "ROLLBACK", NULL, NULL, NULL); return BB_STORE_ERR; }
    return id;
}

int bb_store_head(bb_store *s, const char *asset, const char *kind, int64_t *rev, char **body) {
    sqlite3_stmt *st;
    int r = BB_STORE_NOTFOUND;
    if (sqlite3_prepare_v2(s->db, "SELECT r.id, r.body FROM head h JOIN revision r ON r.id=h.revision WHERE h.asset_id=? AND h.kind=?", -1, &st, NULL) != SQLITE_OK) return BB_STORE_ERR;
    sqlite3_bind_text(st, 1, asset, -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 2, kind, -1, SQLITE_TRANSIENT);
    if (sqlite3_step(st) == SQLITE_ROW) {
        if (rev) *rev = sqlite3_column_int64(st, 0);
        if (body) { const char *b = (const char *)sqlite3_column_text(st, 1); size_t n = strlen(b); *body = malloc(n + 1); memcpy(*body, b, n + 1); }
        r = BB_STORE_OK;
    }
    sqlite3_finalize(st);
    return r;
}

int bb_store_verify(bb_store *s, int64_t *revisions) {
    sqlite3_stmt *st; int bad = 0; int64_t n = 0;
    if (sqlite3_prepare_v2(s->db, "SELECT body, sha256 FROM revision", -1, &st, NULL) != SQLITE_OK) return -1;
    while (sqlite3_step(st) == SQLITE_ROW) {
        char hex[65]; sha_hex((const char *)sqlite3_column_text(st, 0), hex);
        if (strcmp(hex, (const char *)sqlite3_column_text(st, 1))) bad++;
        n++;
    }
    sqlite3_finalize(st);
    /* every head must point at the newest revision of its (asset, kind) */
    if (sqlite3_prepare_v2(s->db, "SELECT COUNT(*) FROM head h WHERE h.revision <> (SELECT MAX(id) FROM revision r WHERE r.asset_id=h.asset_id AND r.kind=h.kind)", -1, &st, NULL) == SQLITE_OK) {
        if (sqlite3_step(st) == SQLITE_ROW) bad += sqlite3_column_int(st, 0);
        sqlite3_finalize(st);
    }
    if (revisions) *revisions = n;
    return bad;
}

int bb_store_backup(bb_store *s, const char *dst) {
    sqlite3 *out;
    if (sqlite3_open(dst, &out) != SQLITE_OK) return BB_STORE_ERR;
    sqlite3_backup *b = sqlite3_backup_init(out, "main", s->db, "main");
    int r = BB_STORE_ERR;
    if (b) { sqlite3_backup_step(b, -1); r = sqlite3_backup_finish(b) == SQLITE_OK ? BB_STORE_OK : BB_STORE_ERR; }
    sqlite3_close(out);
    return r;
}
