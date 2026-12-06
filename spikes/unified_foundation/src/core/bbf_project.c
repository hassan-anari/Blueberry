/* Canonical workspace store. Every statement is scoped by workspace_id + brand_id; triggers reject rows whose
 * brand differs from the content item they reference. Large media never enters SQLite. */
#include "bbf/bbf_project.h"
#include "cJSON.h"
#include "sqlite3.h"
#include "bbf/bbf_pkg.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>

extern FILE *bbf_fopen(const char *path, const char *mode);

struct bbf_ws {
    sqlite3 *db;
    char id[37], dir[1100], dbpath[1200], media_dir[1200], content_dir[1200], backups[1100], cache[1100];
    int schema;
    char report[2048];
};
const char *bbf_ws_dir(bbf_ws *ws) { return ws->dir; }
const char *bbf_ws_id(bbf_ws *ws) { return ws->id; }
int bbf_ws_schema_version(bbf_ws *ws) { return ws->schema; }
const char *bbf_ws_open_report(bbf_ws *ws) { return ws->report; }
void *bbf_ws_sqlite(bbf_ws *ws) { return ws->db; }
static void rep(bbf_ws *ws, const char *fmt, ...) {
    size_t u = strlen(ws->report); va_list ap;
    if (u + 2 >= sizeof ws->report) return;
    va_start(ap, fmt); vsnprintf(ws->report + u, sizeof ws->report - u - 1, fmt, ap); va_end(ap);
    strcat(ws->report, "\n");
}

/* ---------------------------------------------------------------- statement helper
 * fmt letters: s = const char* (NULL -> NULL), i = int, I = int64_t, d = double */
static sqlite3_stmt *prep(bbf_ws *ws, const char *sql, const char *fmt, ...) {
    sqlite3_stmt *st = NULL; va_list ap; int k = 1;
    if (sqlite3_prepare_v2(ws->db, sql, -1, &st, NULL) != SQLITE_OK) { bbf_log(BBF_LOG_ERROR, "project", "prepare: %s: %s", sqlite3_errmsg(ws->db), sql); return NULL; }
    va_start(ap, fmt);
    for (; fmt && *fmt; fmt++, k++) {
        switch (*fmt) {
        case 's': { const char *s = va_arg(ap, const char *); if (s) sqlite3_bind_text(st, k, s, -1, SQLITE_TRANSIENT); else sqlite3_bind_null(st, k); break; }
        case 'i': sqlite3_bind_int(st, k, va_arg(ap, int)); break;
        case 'I': sqlite3_bind_int64(st, k, (sqlite3_int64)va_arg(ap, int64_t)); break;
        case 'd': sqlite3_bind_double(st, k, va_arg(ap, double)); break;
        }
    }
    va_end(ap);
    return st;
}
static int run(sqlite3_stmt *st) { int rc; if (!st) return SQLITE_ERROR; rc = sqlite3_step(st); sqlite3_finalize(st); return rc == SQLITE_DONE || rc == SQLITE_ROW ? 0 : rc; }
static int exec(bbf_ws *ws, const char *sql) { char *e = NULL; int rc = sqlite3_exec(ws->db, sql, NULL, NULL, &e); if (rc) { bbf_log(BBF_LOG_ERROR, "project", "%s", e ? e : "?"); sqlite3_free(e); } return rc; }
static const char *col(sqlite3_stmt *st, int i) { const unsigned char *t = sqlite3_column_text(st, i); return t ? (const char *)t : ""; }
static int dberr(bbf_ws *ws, bbf_error *err, const char *what) {
    const char *m = sqlite3_errmsg(ws->db);
    if (strstr(m, "cross-brand") || strstr(m, "cross-workspace")) return bbf_err(err, BBF_E_FORBIDDEN, "project", "%s: %s", what, m);
    return bbf_err(err, BBF_E_DB, "project", "%s: %s", what, m);
}

/* ---------------------------------------------------------------- schema */
static const char *SCHEMA_V1 =
    "CREATE TABLE workspace(id TEXT PRIMARY KEY, name TEXT NOT NULL, created_ms INTEGER NOT NULL);"
    "CREATE TABLE meta(k TEXT PRIMARY KEY, v TEXT);"
    "CREATE TABLE brand(id TEXT PRIMARY KEY, workspace_id TEXT NOT NULL REFERENCES workspace(id), name TEXT NOT NULL, locale TEXT NOT NULL DEFAULT 'fa',"
    "  rev INTEGER NOT NULL DEFAULT 1, created_ms INTEGER NOT NULL, deleted_ms INTEGER);"
    "CREATE TABLE creator_profile(id TEXT PRIMARY KEY, workspace_id TEXT NOT NULL, brand_id TEXT NOT NULL REFERENCES brand(id), display_name TEXT NOT NULL, rev INTEGER NOT NULL DEFAULT 1);"
    "CREATE TABLE content_item(id TEXT PRIMARY KEY, workspace_id TEXT NOT NULL, brand_id TEXT NOT NULL REFERENCES brand(id), title TEXT NOT NULL,"
    "  status TEXT NOT NULL DEFAULT 'idea', board_column TEXT NOT NULL DEFAULT 'idea', board_rank REAL NOT NULL DEFAULT 0,"
    "  script_head INTEGER, shotplan_head INTEGER, caption_head INTEGER,"
    "  rev INTEGER NOT NULL DEFAULT 1, created_ms INTEGER NOT NULL, updated_ms INTEGER NOT NULL, deleted_ms INTEGER);"
    "CREATE INDEX content_brand ON content_item(brand_id, deleted_ms, board_column, board_rank);"
    "CREATE TABLE calendar_entry(id TEXT PRIMARY KEY, workspace_id TEXT NOT NULL, brand_id TEXT NOT NULL, content_id TEXT NOT NULL REFERENCES content_item(id),"
    "  start_utc_ms INTEGER NOT NULL, end_utc_ms INTEGER NOT NULL, tz TEXT NOT NULL, rev INTEGER NOT NULL DEFAULT 1);"
    "CREATE TABLE script_rev(content_id TEXT NOT NULL REFERENCES content_item(id), rev INTEGER NOT NULL, workspace_id TEXT NOT NULL, brand_id TEXT NOT NULL,"
    "  body TEXT NOT NULL, created_ms INTEGER NOT NULL, PRIMARY KEY(content_id, rev));"
    "CREATE TABLE shot_plan_rev(content_id TEXT NOT NULL REFERENCES content_item(id), rev INTEGER NOT NULL, workspace_id TEXT NOT NULL, brand_id TEXT NOT NULL,"
    "  json TEXT NOT NULL, created_ms INTEGER NOT NULL, PRIMARY KEY(content_id, rev));"
    "CREATE TABLE director_scene(id TEXT PRIMARY KEY, workspace_id TEXT NOT NULL, brand_id TEXT NOT NULL, content_id TEXT NOT NULL REFERENCES content_item(id),"
    "  rel_path TEXT NOT NULL, scene_hash TEXT NOT NULL, engine_build TEXT, rev INTEGER NOT NULL DEFAULT 1, updated_ms INTEGER NOT NULL);"
    "CREATE TABLE media_asset(id TEXT PRIMARY KEY, workspace_id TEXT NOT NULL, brand_id TEXT NOT NULL, content_id TEXT NOT NULL REFERENCES content_item(id),"
    "  mode TEXT NOT NULL CHECK(mode IN ('external','managed')), path TEXT NOT NULL, size INTEGER NOT NULL, fp TEXT NOT NULL, sha256 TEXT,"
    "  probe_json TEXT, rev INTEGER NOT NULL DEFAULT 1, created_ms INTEGER NOT NULL);"
    "CREATE TABLE take(id TEXT PRIMARY KEY, workspace_id TEXT NOT NULL, brand_id TEXT NOT NULL, content_id TEXT NOT NULL REFERENCES content_item(id),"
    "  asset_id TEXT NOT NULL REFERENCES media_asset(id), shot_ref TEXT, created_ms INTEGER NOT NULL);"
    "CREATE TABLE transcription_rev(id TEXT PRIMARY KEY, workspace_id TEXT NOT NULL, brand_id TEXT NOT NULL, content_id TEXT NOT NULL REFERENCES content_item(id),"
    "  asset_id TEXT REFERENCES media_asset(id), engine TEXT NOT NULL, package_id TEXT NOT NULL, package_version TEXT NOT NULL, result_json TEXT NOT NULL, created_ms INTEGER NOT NULL);"
    "CREATE TABLE caption_rev(content_id TEXT NOT NULL REFERENCES content_item(id), rev INTEGER NOT NULL, workspace_id TEXT NOT NULL, brand_id TEXT NOT NULL,"
    "  transcription_id TEXT REFERENCES transcription_rev(id), doc_json TEXT NOT NULL, template_id TEXT, template_version TEXT, created_ms INTEGER NOT NULL, PRIMARY KEY(content_id, rev));"
    "CREATE TABLE export_artifact(id TEXT PRIMARY KEY, workspace_id TEXT NOT NULL, brand_id TEXT NOT NULL, content_id TEXT NOT NULL REFERENCES content_item(id),"
    "  state TEXT NOT NULL, path TEXT NOT NULL, sha256 TEXT, bytes INTEGER, caption_ref TEXT, detail TEXT, created_ms INTEGER NOT NULL, finished_ms INTEGER);"
    "CREATE TABLE approval(id TEXT PRIMARY KEY, workspace_id TEXT NOT NULL, brand_id TEXT NOT NULL, content_id TEXT NOT NULL REFERENCES content_item(id),"
    "  export_id TEXT REFERENCES export_artifact(id), binding_hash TEXT NOT NULL, schedule_json TEXT, approver TEXT NOT NULL, granted_ms INTEGER NOT NULL, revoked_ms INTEGER);"
    "CREATE TABLE publishing_intent(id TEXT PRIMARY KEY, workspace_id TEXT NOT NULL, brand_id TEXT NOT NULL, content_id TEXT NOT NULL REFERENCES content_item(id),"
    "  platform TEXT NOT NULL, approval_id TEXT REFERENCES approval(id), state TEXT NOT NULL, rev INTEGER NOT NULL DEFAULT 1, created_ms INTEGER NOT NULL);"
    "CREATE TABLE analytics_snapshot(id TEXT PRIMARY KEY, workspace_id TEXT NOT NULL, brand_id TEXT NOT NULL, content_id TEXT NOT NULL REFERENCES content_item(id),"
    "  source TEXT NOT NULL, metrics_json TEXT NOT NULL, captured_ms INTEGER NOT NULL);"
    "CREATE TABLE ai_proposal(id TEXT PRIMARY KEY, workspace_id TEXT NOT NULL, brand_id TEXT NOT NULL, content_id TEXT NOT NULL REFERENCES content_item(id),"
    "  kind TEXT NOT NULL, provider TEXT NOT NULL, json TEXT NOT NULL, state TEXT NOT NULL DEFAULT 'proposed', created_ms INTEGER NOT NULL);"
    "CREATE TABLE draft(entity TEXT NOT NULL, entity_id TEXT NOT NULL, workspace_id TEXT NOT NULL, brand_id TEXT NOT NULL, body TEXT NOT NULL, saved_ms INTEGER NOT NULL,"
    "  PRIMARY KEY(entity, entity_id));"
    "CREATE TABLE tombstone(entity TEXT NOT NULL, entity_id TEXT NOT NULL, workspace_id TEXT NOT NULL, brand_id TEXT NOT NULL, rev INTEGER NOT NULL, deleted_ms INTEGER NOT NULL,"
    "  PRIMARY KEY(entity, entity_id));"
    "CREATE TABLE pending_operation(op_id TEXT PRIMARY KEY, workspace_id TEXT NOT NULL, brand_id TEXT NOT NULL, entity TEXT NOT NULL, entity_id TEXT NOT NULL,"
    "  entity_rev INTEGER NOT NULL, kind TEXT NOT NULL, idempotency_key TEXT NOT NULL UNIQUE, approval_id TEXT, payload TEXT NOT NULL,"
    "  state TEXT NOT NULL, attempts INTEGER NOT NULL DEFAULT 0, last_error TEXT, remote_ref TEXT, created_ms INTEGER NOT NULL, updated_ms INTEGER NOT NULL);"
    "CREATE TABLE conflict(id TEXT PRIMARY KEY, op_id TEXT NOT NULL, entity TEXT NOT NULL, entity_id TEXT NOT NULL, local_rev INTEGER, remote_rev INTEGER, detail TEXT, created_ms INTEGER NOT NULL);"
    "CREATE TABLE import_journal(id TEXT PRIMARY KEY, part_path TEXT NOT NULL, final_path TEXT NOT NULL, state TEXT NOT NULL, created_ms INTEGER NOT NULL);";
/* v2: content pillar + explicit package pins per content item (templates, fonts, 3D assets) */
static const char *MIGRATE_V1_V2 =
    "ALTER TABLE content_item ADD COLUMN pillar TEXT NOT NULL DEFAULT '';"
    "CREATE TABLE content_pin(content_id TEXT NOT NULL REFERENCES content_item(id), workspace_id TEXT NOT NULL, brand_id TEXT NOT NULL,"
    "  kind TEXT NOT NULL, package_id TEXT NOT NULL, version TEXT NOT NULL, PRIMARY KEY(content_id, package_id));"
    "INSERT OR IGNORE INTO content_pin SELECT c.content_id, c.workspace_id, c.brand_id, 'subtitle-template', c.template_id, c.template_version"
    "  FROM caption_rev c JOIN content_item i ON i.id=c.content_id AND i.caption_head=c.rev WHERE c.template_id IS NOT NULL;";
static const char *child_tables[] = { "calendar_entry", "script_rev", "shot_plan_rev", "director_scene", "media_asset", "take", "transcription_rev",
                                      "caption_rev", "export_artifact", "approval", "publishing_intent", "analytics_snapshot", "ai_proposal", NULL };
static int add_brand_triggers(bbf_ws *ws, int with_pins) {
    char sql[1600]; int i;
    for (i = 0; child_tables[i] || (with_pins && i == 13); i++) {
        const char *t = child_tables[i] ? child_tables[i] : "content_pin";
        snprintf(sql, sizeof sql,
                 "CREATE TRIGGER IF NOT EXISTS %s_brand_ins BEFORE INSERT ON %s BEGIN"
                 " SELECT RAISE(ABORT, 'cross-brand reference rejected') WHERE (SELECT brand_id FROM content_item WHERE id=NEW.content_id) IS NOT NEW.brand_id;"
                 " SELECT RAISE(ABORT, 'cross-workspace reference rejected') WHERE (SELECT workspace_id FROM content_item WHERE id=NEW.content_id) IS NOT NEW.workspace_id; END;"
                 "CREATE TRIGGER IF NOT EXISTS %s_brand_upd BEFORE UPDATE ON %s BEGIN"
                 " SELECT RAISE(ABORT, 'cross-brand reference rejected') WHERE NEW.brand_id IS NOT OLD.brand_id OR (SELECT brand_id FROM content_item WHERE id=NEW.content_id) IS NOT NEW.brand_id; END;",
                 t, t, t, t);
        if (exec(ws, sql)) return -1;
        if (!child_tables[i]) break;
    }
    return exec(ws, "CREATE TRIGGER IF NOT EXISTS content_brand_upd BEFORE UPDATE OF brand_id, workspace_id ON content_item BEGIN"
                    " SELECT RAISE(ABORT, 'cross-brand reference rejected: content cannot change brand'); END;"
                    "CREATE TRIGGER IF NOT EXISTS content_brand_ins BEFORE INSERT ON content_item BEGIN"
                    " SELECT RAISE(ABORT, 'cross-brand reference rejected') WHERE (SELECT workspace_id FROM brand WHERE id=NEW.brand_id) IS NOT NEW.workspace_id; END;");
}
static void ws_paths(const char *user_root, const char *id, char *dir, size_t cap) {
    char w[1100]; bbf_path_join(w, sizeof w, user_root, "workspaces"); bbf_path_join(dir, cap, w, id);
}
static int open_db(const char *path, sqlite3 **db) {
    if (sqlite3_open(path, db) != SQLITE_OK) return -1;
    sqlite3_busy_timeout(*db, 5000);
    sqlite3_exec(*db, "PRAGMA journal_mode=WAL; PRAGMA synchronous=FULL; PRAGMA foreign_keys=ON;", NULL, NULL, NULL);
    return 0;
}

int bbf_ws_create(const char *user_root, const char *name, int schema_version, char out_id[37], bbf_error *err) {
    char dir[1200], p[1300]; bbf_ws tmp; sqlite3_stmt *st;
    memset(&tmp, 0, sizeof tmp);
    bbf_uuid_v4(out_id);
    ws_paths(user_root, out_id, dir, sizeof dir);
    if (bbf_mkdirs(dir)) return bbf_err(err, BBF_E_IO, "project", "cannot create %s", dir);
    bbf_path_join(p, sizeof p, dir, "media"); bbf_mkdirs(p);
    bbf_path_join(p, sizeof p, dir, "content"); bbf_mkdirs(p);
    bbf_path_join(p, sizeof p, dir, "workspace.db");
    if (open_db(p, &tmp.db)) return bbf_err(err, BBF_E_DB, "project", "cannot create database");
    exec(&tmp, "BEGIN");
    if (exec(&tmp, SCHEMA_V1) || add_brand_triggers(&tmp, 0)) { exec(&tmp, "ROLLBACK"); sqlite3_close(tmp.db); return bbf_err(err, BBF_E_DB, "project", "schema creation failed"); }
    run(prep(&tmp, "INSERT INTO workspace VALUES(?,?,?)", "ssI", out_id, name, bbf_unix_ms()));
    run(prep(&tmp, "INSERT INTO meta VALUES('schema','1')", ""));
    if (schema_version == 0 || schema_version >= 2) {
        exec(&tmp, MIGRATE_V1_V2); add_brand_triggers(&tmp, 1);
        run(prep(&tmp, "UPDATE meta SET v='2' WHERE k='schema'", ""));
    }
    exec(&tmp, "COMMIT");
    (void)st;
    sqlite3_close(tmp.db);
    return BBF_OK;
}
static int read_schema(bbf_ws *ws) {
    sqlite3_stmt *st = prep(ws, "SELECT v FROM meta WHERE k='schema'", ""); int v = 0;
    if (st && sqlite3_step(st) == SQLITE_ROW) v = atoi(col(st, 0));
    sqlite3_finalize(st);
    return v;
}
static int backup_to(sqlite3 *src, const char *dst) {
    sqlite3 *d; sqlite3_backup *b; int rc;
    if (sqlite3_open(dst, &d) != SQLITE_OK) return -1;
    b = sqlite3_backup_init(d, "main", src, "main");
    if (!b) { sqlite3_close(d); return -1; }
    rc = sqlite3_backup_step(b, -1);
    sqlite3_backup_finish(b);
    sqlite3_close(d);
    return rc == SQLITE_DONE ? 0 : -1;
}
static int migrate(bbf_ws *ws, bbf_error *err) {
    char bk[1300], name[200];
    if (ws->schema >= BBF_SCHEMA_LATEST) return BBF_OK;
    if (ws->schema != 1) return bbf_err(err, BBF_E_INCOMPATIBLE, "project", "unknown schema %d (newer application?)", ws->schema);
    bbf_mkdirs(ws->backups);
    snprintf(name, sizeof name, "%s-pre-migration-v1-%lld.db", ws->id, (long long)bbf_unix_ms());
    bbf_path_join(bk, sizeof bk, ws->backups, name);
    if (backup_to(ws->db, bk)) return bbf_err(err, BBF_E_IO, "project", "pre-migration backup failed; not migrating");
    rep(ws, "pre-migration backup: %s", name);
    if (exec(ws, "BEGIN IMMEDIATE")) return dberr(ws, err, "migration begin");
    if (exec(ws, MIGRATE_V1_V2) || add_brand_triggers(ws, 1)) { exec(ws, "ROLLBACK"); return bbf_err(err, BBF_E_DB, "project", "migration v1->v2 failed; rolled back, workspace unchanged"); }
    bbf_crash_point("project.migrate.mid");          /* process dies inside the open transaction */
    run(prep(ws, "UPDATE meta SET v='2' WHERE k='schema'", ""));
    if (exec(ws, "COMMIT")) { exec(ws, "ROLLBACK"); return dberr(ws, err, "migration commit"); }
    ws->schema = 2;
    rep(ws, "migrated schema 1 -> 2");
    return BBF_OK;
}
typedef struct sweepc { bbf_ws *ws; const char *dir; int n; } sweepc;
static void part_sweep(const char *name, int is_dir, void *u) {
    sweepc *c = (sweepc *)u; char p[1400]; size_t l = strlen(name);
    bbf_path_join(p, sizeof p, c->dir, name);
    if (is_dir) { sweepc in = *c; in.dir = p; bbf_dir_list(p, part_sweep, &in); c->n += in.n; return; }
    if (l > 5 && !strcmp(name + l - 5, ".part")) { bbf_remove(p); c->n++; }
}
static void recover(bbf_ws *ws) {
    sqlite3_stmt *st; sweepc sc;
    /* interrupted media imports: the copy never got its row */
    st = prep(ws, "SELECT id, part_path FROM import_journal WHERE state='copying'", "");
    while (st && sqlite3_step(st) == SQLITE_ROW) { bbf_remove(col(st, 1)); rep(ws, "discarded interrupted media import (%s)", col(st, 0)); }
    sqlite3_finalize(st);
    run(prep(ws, "DELETE FROM import_journal WHERE state='copying'", ""));
    /* interrupted exports: the partial file is deleted, the artifact is marked, nothing claims success */
    st = prep(ws, "SELECT id, path FROM export_artifact WHERE state='rendering'", "");
    while (st && sqlite3_step(st) == SQLITE_ROW) {
        char part[1300]; snprintf(part, sizeof part, "%s.part", col(st, 1)); bbf_remove(part);
        rep(ws, "export %.8s was interrupted: marked failed, partial output removed", col(st, 0));
    }
    sqlite3_finalize(st);
    run(prep(ws, "UPDATE export_artifact SET state='failed', detail='interrupted (recovered at open)', finished_ms=? WHERE state='rendering'", "I", bbf_unix_ms()));
    /* in-flight sync operations: the request may or may not have reached the server */
    st = prep(ws, "SELECT COUNT(*) FROM pending_operation WHERE state='in_flight'", "");
    if (st && sqlite3_step(st) == SQLITE_ROW && sqlite3_column_int(st, 0) > 0) rep(ws, "%d in-flight operation(s) marked unknown (needs reconciliation)", sqlite3_column_int(st, 0));
    sqlite3_finalize(st);
    run(prep(ws, "UPDATE pending_operation SET state='unknown', last_error='process ended while in flight', updated_ms=? WHERE state='in_flight'", "I", bbf_unix_ms()));
    /* derived files and media copies left as .part */
    sc.ws = ws; sc.dir = ws->media_dir; sc.n = 0; bbf_dir_list(ws->media_dir, part_sweep, &sc);
    { char d[1200]; bbf_path_join(d, sizeof d, ws->cache, "derived"); sc.dir = d; bbf_dir_list(d, part_sweep, &sc); }
    sc.dir = ws->content_dir; bbf_dir_list(ws->content_dir, part_sweep, &sc);
    if (sc.n) rep(ws, "removed %d partial file(s)", sc.n);
}
bbf_ws *bbf_ws_open(const char *user_root, const char *id, const char *backups_root, const char *cache_root, bbf_error *err) {
    bbf_ws *ws = (bbf_ws *)calloc(1, sizeof *ws);
    bbf_strlcpy(ws->id, id, sizeof ws->id);
    ws_paths(user_root, id, ws->dir, sizeof ws->dir);
    bbf_path_join(ws->dbpath, sizeof ws->dbpath, ws->dir, "workspace.db");
    bbf_path_join(ws->media_dir, sizeof ws->media_dir, ws->dir, "media");
    bbf_path_join(ws->content_dir, sizeof ws->content_dir, ws->dir, "content");
    bbf_path_join(ws->backups, sizeof ws->backups, backups_root, id);
    bbf_path_join(ws->cache, sizeof ws->cache, cache_root, id);
    bbf_mkdirs(ws->cache);
    if (!bbf_exists(ws->dbpath) || open_db(ws->dbpath, &ws->db)) { bbf_err(err, BBF_E_NOT_FOUND, "project", "workspace %s not found", id); free(ws); return NULL; }
    {   /* integrity first: a damaged file is reported, never silently "repaired" */
        char ic[256]; if (bbf_ws_integrity(ws, ic, sizeof ic)) { bbf_err(err, BBF_E_DB, "project", "integrity check failed: %s (restore from backup)", ic); sqlite3_close(ws->db); free(ws); return NULL; }
    }
    ws->schema = read_schema(ws);
    if (migrate(ws, err)) { sqlite3_close(ws->db); free(ws); return NULL; }
    recover(ws);
    if (ws->report[0]) bbf_log(BBF_LOG_INFO, "project", "open %s: %s", id, ws->report);
    return ws;
}
void bbf_ws_close(bbf_ws *ws) { if (!ws) return; sqlite3_exec(ws->db, "PRAGMA wal_checkpoint(TRUNCATE)", NULL, NULL, NULL); sqlite3_close(ws->db); free(ws); }
int bbf_ws_integrity(bbf_ws *ws, char *out, size_t cap) {
    sqlite3_stmt *st; int bad = 0;
    if (sqlite3_prepare_v2(ws->db, "PRAGMA integrity_check", -1, &st, NULL) != SQLITE_OK) { bbf_strlcpy(out, sqlite3_errmsg(ws->db), cap); return -1; }
    if (sqlite3_step(st) == SQLITE_ROW) { bbf_strlcpy(out, col(st, 0), cap); bad = strcmp(col(st, 0), "ok") != 0; } else { bbf_strlcpy(out, sqlite3_errmsg(ws->db), cap); bad = 1; }
    sqlite3_finalize(st);
    return bad ? -1 : 0;
}
typedef struct lsws { const char *root; cJSON *arr; } lsws;
static void ws_ls(const char *name, int is_dir, void *u) {
    lsws *c = (lsws *)u; char d[1200], p[1300]; sqlite3 *db; sqlite3_stmt *st;
    if (!is_dir) return;
    ws_paths(c->root, name, d, sizeof d); bbf_path_join(p, sizeof p, d, "workspace.db");
    if (sqlite3_open_v2(p, &db, SQLITE_OPEN_READONLY, NULL) != SQLITE_OK) { sqlite3_close(db); return; }
    if (sqlite3_prepare_v2(db, "SELECT w.name, (SELECT v FROM meta WHERE k='schema') FROM workspace w", -1, &st, NULL) == SQLITE_OK && sqlite3_step(st) == SQLITE_ROW) {
        cJSON *o = cJSON_CreateObject(); cJSON_AddStringToObject(o, "id", name);
        cJSON_AddStringToObject(o, "name", (const char *)sqlite3_column_text(st, 0)); cJSON_AddNumberToObject(o, "schema", sqlite3_column_int(st, 1));
        cJSON_AddItemToArray(c->arr, o);
    }
    sqlite3_finalize(st); sqlite3_close(db);
}
char *bbf_ws_list_json(const char *user_root) {
    lsws c; char d[1100]; char *s; c.root = user_root; c.arr = cJSON_CreateArray();
    bbf_path_join(d, sizeof d, user_root, "workspaces"); bbf_dir_list(d, ws_ls, &c);
    s = cJSON_PrintUnformatted(c.arr); cJSON_Delete(c.arr); return s;
}

/* ---------------------------------------------------------------- brands / scope */
int bbf_brand_create(bbf_ws *ws, const char *name, const char *locale, char out_id[37], bbf_error *err) {
    bbf_uuid_v4(out_id);
    if (run(prep(ws, "INSERT INTO brand(id, workspace_id, name, locale, created_ms) VALUES(?,?,?,?,?)", "ssssI", out_id, ws->id, name, locale ? locale : "fa", bbf_unix_ms())))
        return dberr(ws, err, "brand create");
    return BBF_OK;
}
char *bbf_brand_list_json(bbf_ws *ws) {
    sqlite3_stmt *st = prep(ws, "SELECT id, name, locale FROM brand WHERE workspace_id=? AND deleted_ms IS NULL ORDER BY created_ms", "s", ws->id);
    cJSON *a = cJSON_CreateArray(); char *s;
    while (st && sqlite3_step(st) == SQLITE_ROW) { cJSON *o = cJSON_CreateObject(); cJSON_AddStringToObject(o, "id", col(st, 0)); cJSON_AddStringToObject(o, "name", col(st, 1)); cJSON_AddStringToObject(o, "locale", col(st, 2)); cJSON_AddItemToArray(a, o); }
    sqlite3_finalize(st);
    s = cJSON_PrintUnformatted(a); cJSON_Delete(a); return s;
}
int bbf_scope_for(bbf_ws *ws, const char *brand_id, bbf_scope *sc, bbf_error *err) {
    sqlite3_stmt *st = prep(ws, "SELECT 1 FROM brand WHERE id=? AND workspace_id=? AND deleted_ms IS NULL", "ss", brand_id, ws->id); int ok;
    ok = st && sqlite3_step(st) == SQLITE_ROW; sqlite3_finalize(st);
    if (!ok) return bbf_err(err, BBF_E_FORBIDDEN, "project", "brand %.8s is not part of workspace %.8s", brand_id, ws->id);
    bbf_strlcpy(sc->workspace_id, ws->id, sizeof sc->workspace_id); bbf_strlcpy(sc->brand_id, brand_id, sizeof sc->brand_id);
    return BBF_OK;
}
static int check_scope(bbf_ws *ws, const bbf_scope *sc, bbf_error *err) {
    if (!sc || strcmp(sc->workspace_id, ws->id)) return bbf_err(err, BBF_E_FORBIDDEN, "project", "scope is for another workspace");
    return BBF_OK;
}
/* content must exist in the caller's brand: the single gate for every content-related call */
static int own(bbf_ws *ws, const bbf_scope *sc, const char *content_id, bbf_error *err) {
    sqlite3_stmt *st; int ok;
    if (check_scope(ws, sc, err)) return err ? err->code : BBF_E_FORBIDDEN;
    st = prep(ws, "SELECT brand_id FROM content_item WHERE id=? AND workspace_id=?", "ss", content_id, ws->id);
    ok = st && sqlite3_step(st) == SQLITE_ROW;
    if (ok && strcmp(col(st, 0), sc->brand_id)) { sqlite3_finalize(st); bbf_log(BBF_LOG_WARN, "project", "cross-brand access to %.8s refused", content_id);
        return bbf_err(err, BBF_E_FORBIDDEN, "project", "content %.8s belongs to another brand", content_id); }
    sqlite3_finalize(st);
    if (!ok) return bbf_err(err, BBF_E_NOT_FOUND, "project", "content %.8s not found", content_id);
    return BBF_OK;
}
int bbf_creator_create(bbf_ws *ws, const bbf_scope *sc, const char *display_name, char out_id[37], bbf_error *err) {
    if (check_scope(ws, sc, err)) return BBF_E_FORBIDDEN;
    bbf_uuid_v4(out_id);
    if (run(prep(ws, "INSERT INTO creator_profile(id, workspace_id, brand_id, display_name) VALUES(?,?,?,?)", "ssss", out_id, ws->id, sc->brand_id, display_name))) return dberr(ws, err, "creator");
    return BBF_OK;
}

/* ---------------------------------------------------------------- content */
int bbf_content_create(bbf_ws *ws, const bbf_scope *sc, const char *title, const char *pillar, char out_id[37], bbf_error *err) {
    int64_t now = bbf_unix_ms(); char d[1300];
    if (check_scope(ws, sc, err)) return BBF_E_FORBIDDEN;
    bbf_uuid_v4(out_id);
    if (run(prep(ws, "INSERT INTO content_item(id, workspace_id, brand_id, title, pillar, created_ms, updated_ms, board_rank) VALUES(?,?,?,?,?,?,?,?)",
                 "sssssIId", out_id, ws->id, sc->brand_id, title, pillar ? pillar : "", now, now, (double)now)))
        return dberr(ws, err, "content create");
    bbf_path_join(d, sizeof d, ws->content_dir, out_id); bbf_mkdirs(d);
    return BBF_OK;
}
static cJSON *rows(bbf_ws *ws, const char *sql, const char *a, const char *b) {
    sqlite3_stmt *st = prep(ws, sql, b ? "ss" : "s", a, b); cJSON *arr = cJSON_CreateArray(); int i;
    while (st && sqlite3_step(st) == SQLITE_ROW) {
        cJSON *o = cJSON_CreateObject();
        for (i = 0; i < sqlite3_column_count(st); i++) {
            const char *n = sqlite3_column_name(st, i);
            switch (sqlite3_column_type(st, i)) {
            case SQLITE_INTEGER: cJSON_AddNumberToObject(o, n, (double)sqlite3_column_int64(st, i)); break;
            case SQLITE_FLOAT: cJSON_AddNumberToObject(o, n, sqlite3_column_double(st, i)); break;
            case SQLITE_NULL: cJSON_AddNullToObject(o, n); break;
            default: cJSON_AddStringToObject(o, n, col(st, i));
            }
        }
        cJSON_AddItemToArray(arr, o);
    }
    sqlite3_finalize(st);
    return arr;
}
char *bbf_content_get_json(bbf_ws *ws, const bbf_scope *sc, const char *cid, bbf_error *err) {
    cJSON *o, *it; char *s;
    if (own(ws, sc, cid, err)) return NULL;
    it = rows(ws, "SELECT id, brand_id, title, status, pillar, board_column, board_rank, rev, script_head, shotplan_head, caption_head, created_ms, updated_ms, deleted_ms FROM content_item WHERE id=?", cid, NULL);
    o = cJSON_DetachItemFromArray(it, 0); cJSON_Delete(it);
    cJSON_AddItemToObject(o, "calendar", rows(ws, "SELECT id, start_utc_ms, end_utc_ms, tz, rev FROM calendar_entry WHERE content_id=? AND brand_id=?", cid, sc->brand_id));
    cJSON_AddItemToObject(o, "scenes", rows(ws, "SELECT id, rel_path, scene_hash, engine_build, rev FROM director_scene WHERE content_id=? AND brand_id=?", cid, sc->brand_id));
    cJSON_AddItemToObject(o, "assets", rows(ws, "SELECT id, mode, path, size, rev FROM media_asset WHERE content_id=? AND brand_id=?", cid, sc->brand_id));
    cJSON_AddItemToObject(o, "takes", rows(ws, "SELECT id, asset_id, shot_ref FROM take WHERE content_id=? AND brand_id=?", cid, sc->brand_id));
    cJSON_AddItemToObject(o, "transcriptions", rows(ws, "SELECT id, engine, package_id, package_version, created_ms FROM transcription_rev WHERE content_id=? AND brand_id=?", cid, sc->brand_id));
    cJSON_AddItemToObject(o, "exports", rows(ws, "SELECT id, state, path, sha256, bytes, caption_ref FROM export_artifact WHERE content_id=? AND brand_id=?", cid, sc->brand_id));
    cJSON_AddItemToObject(o, "intents", rows(ws, "SELECT id, platform, approval_id, state, rev FROM publishing_intent WHERE content_id=? AND brand_id=?", cid, sc->brand_id));
    cJSON_AddItemToObject(o, "analytics", rows(ws, "SELECT id, source, metrics_json, captured_ms FROM analytics_snapshot WHERE content_id=? AND brand_id=?", cid, sc->brand_id));
    cJSON_AddItemToObject(o, "proposals", rows(ws, "SELECT id, kind, provider, state FROM ai_proposal WHERE content_id=? AND brand_id=?", cid, sc->brand_id));
    cJSON_AddItemToObject(o, "pins", rows(ws, "SELECT kind, package_id, version FROM content_pin WHERE content_id=? AND brand_id=?", cid, sc->brand_id));
    s = cJSON_PrintUnformatted(o); cJSON_Delete(o);
    return s;
}
char *bbf_content_list_json(bbf_ws *ws, const bbf_scope *sc, const char *filter, int offset, int limit, int *total) {
    sqlite3_stmt *st; cJSON *a = cJSON_CreateArray(); char like[300]; char *s;
    snprintf(like, sizeof like, "%%%s%%", filter ? filter : "");
    if (total) {
        st = prep(ws, "SELECT COUNT(*) FROM content_item WHERE workspace_id=? AND brand_id=? AND deleted_ms IS NULL AND title LIKE ?", "sss", ws->id, sc->brand_id, like);
        *total = st && sqlite3_step(st) == SQLITE_ROW ? sqlite3_column_int(st, 0) : 0; sqlite3_finalize(st);
    }
    st = prep(ws, "SELECT id, title, status, board_column, board_rank, rev FROM content_item WHERE workspace_id=? AND brand_id=? AND deleted_ms IS NULL AND title LIKE ?"
                  " ORDER BY board_column, board_rank LIMIT ? OFFSET ?", "sssii", ws->id, sc->brand_id, like, limit, offset);
    while (st && sqlite3_step(st) == SQLITE_ROW) {
        cJSON *o = cJSON_CreateObject();
        cJSON_AddStringToObject(o, "id", col(st, 0)); cJSON_AddStringToObject(o, "title", col(st, 1)); cJSON_AddStringToObject(o, "status", col(st, 2));
        cJSON_AddStringToObject(o, "column", col(st, 3)); cJSON_AddNumberToObject(o, "rank", sqlite3_column_double(st, 4)); cJSON_AddNumberToObject(o, "rev", (double)sqlite3_column_int64(st, 5));
        cJSON_AddItemToArray(a, o);
    }
    sqlite3_finalize(st);
    s = cJSON_PrintUnformatted(a); cJSON_Delete(a); return s;
}
static int bump(bbf_ws *ws, const bbf_scope *sc, const char *cid, int64_t base_rev, const char *set_sql, const char *fmt, const char *a, double b, int64_t *new_rev, bbf_error *err) {
    char sql[600]; sqlite3_stmt *st; int ch;
    if (own(ws, sc, cid, err)) return err ? err->code : BBF_E_FORBIDDEN;
    snprintf(sql, sizeof sql, "UPDATE content_item SET %s, rev=rev+1, updated_ms=? WHERE id=? AND brand_id=? AND rev=? AND deleted_ms IS NULL", set_sql);
    if (!strcmp(fmt, "s")) st = prep(ws, sql, "sIssI", a, bbf_unix_ms(), cid, sc->brand_id, base_rev);
    else if (!strcmp(fmt, "sd")) st = prep(ws, sql, "sdIssI", a, b, bbf_unix_ms(), cid, sc->brand_id, base_rev);
    else st = prep(ws, sql, "IssI", bbf_unix_ms(), cid, sc->brand_id, base_rev);
    if (run(st)) return dberr(ws, err, "content update");
    ch = sqlite3_changes(ws->db);
    if (!ch) {
        sqlite3_stmt *q = prep(ws, "SELECT rev FROM content_item WHERE id=?", "s", cid); int64_t cur = 0;
        if (q && sqlite3_step(q) == SQLITE_ROW) cur = sqlite3_column_int64(q, 0);
        sqlite3_finalize(q);
        return bbf_err(err, BBF_E_CONFLICT, "project", "content %.8s changed: base rev %lld, current rev %lld", cid, (long long)base_rev, (long long)cur);
    }
    if (new_rev) *new_rev = base_rev + 1;
    return BBF_OK;
}
int bbf_content_update(bbf_ws *ws, const bbf_scope *sc, const char *cid, int64_t base_rev, const char *title, const char *status, int64_t *new_rev, bbf_error *err) {
    int rc = BBF_OK; int64_t r = base_rev;
    if (exec(ws, "SAVEPOINT cu")) return dberr(ws, err, "savepoint");
    if (title) rc = bump(ws, sc, cid, r, "title=?", "s", title, 0, &r, err);
    if (!rc && status) rc = bump(ws, sc, cid, r, "status=?", "s", status, 0, &r, err);
    exec(ws, rc ? "ROLLBACK TO cu; RELEASE cu" : "RELEASE cu");
    if (!rc && new_rev) *new_rev = r;
    return rc;
}
int bbf_content_move(bbf_ws *ws, const bbf_scope *sc, const char *cid, int64_t base_rev, const char *column, double rank, int64_t *new_rev, bbf_error *err) {
    return bump(ws, sc, cid, base_rev, "board_column=?, board_rank=?", "sd", column, rank, new_rev, err);
}
int bbf_content_delete_in_tx(bbf_ws *ws, const bbf_scope *sc, const char *cid, int64_t base_rev, bbf_error *err) {
    int rc;
    if (exec(ws, "SAVEPOINT cd")) return dberr(ws, err, "savepoint");
    rc = bump(ws, sc, cid, base_rev, "deleted_ms=strftime('%s','now')*1000", "", NULL, 0, NULL, err);
    if (!rc) rc = run(prep(ws, "INSERT OR REPLACE INTO tombstone VALUES('content_item', ?, ?, ?, ?, ?)", "sssII", cid, ws->id, sc->brand_id, base_rev + 1, bbf_unix_ms())) ? dberr(ws, err, "tombstone") : 0;
    exec(ws, rc ? "ROLLBACK TO cd; RELEASE cd" : "RELEASE cd");
    return rc;
}
int bbf_content_delete(bbf_ws *ws, const bbf_scope *sc, const char *cid, int64_t base_rev, bbf_error *err) {
    return bbf_content_delete_in_tx(ws, sc, cid, base_rev, err);   /* a top-level SAVEPOINT is its own transaction */
}
int bbf_calendar_set(bbf_ws *ws, const bbf_scope *sc, const char *cid, int64_t s, int64_t e, const char *tz, char out_id[37], bbf_error *err) {
    if (own(ws, sc, cid, err)) return err->code;
    if (e < s) return bbf_err(err, BBF_E_ARG, "project", "calendar end before start");
    bbf_uuid_v4(out_id);
    if (run(prep(ws, "INSERT INTO calendar_entry(id, workspace_id, brand_id, content_id, start_utc_ms, end_utc_ms, tz) VALUES(?,?,?,?,?,?,?)", "ssssIIs", out_id, ws->id, sc->brand_id, cid, s, e, tz)))
        return dberr(ws, err, "calendar");
    return BBF_OK;
}
int bbf_calendar_move(bbf_ws *ws, const bbf_scope *sc, const char *eid, int64_t base_rev, int64_t s, int64_t e, bbf_error *err) {
    if (check_scope(ws, sc, err)) return BBF_E_FORBIDDEN;
    if (run(prep(ws, "UPDATE calendar_entry SET start_utc_ms=?, end_utc_ms=?, rev=rev+1 WHERE id=? AND brand_id=? AND rev=?", "IIssI", s, e, eid, sc->brand_id, base_rev))) return dberr(ws, err, "calendar move");
    if (!sqlite3_changes(ws->db)) return bbf_err(err, BBF_E_CONFLICT, "project", "calendar entry changed or belongs to another brand");
    return BBF_OK;
}
static int add_rev(bbf_ws *ws, const bbf_scope *sc, const char *cid, const char *table, const char *headcol, const char *body, int64_t *rev, bbf_error *err) {
    char sql[400]; sqlite3_stmt *st; int64_t r = 1;
    if (own(ws, sc, cid, err)) return err->code;
    if (exec(ws, "BEGIN IMMEDIATE")) return dberr(ws, err, "begin");
    snprintf(sql, sizeof sql, "SELECT COALESCE(MAX(rev),0)+1 FROM %s WHERE content_id=?", table);
    st = prep(ws, sql, "s", cid); if (st && sqlite3_step(st) == SQLITE_ROW) r = sqlite3_column_int64(st, 0); sqlite3_finalize(st);
    snprintf(sql, sizeof sql, "INSERT INTO %s VALUES(?,?,?,?,?,?)", table);
    if (run(prep(ws, sql, "sIsssI", cid, r, ws->id, sc->brand_id, body, bbf_unix_ms()))) { exec(ws, "ROLLBACK"); return dberr(ws, err, table); }
    bbf_crash_point("project.save.mid");
    snprintf(sql, sizeof sql, "UPDATE content_item SET %s=?, rev=rev+1, updated_ms=? WHERE id=?", headcol);
    run(prep(ws, sql, "IIs", r, bbf_unix_ms(), cid));
    if (exec(ws, "COMMIT")) { exec(ws, "ROLLBACK"); return dberr(ws, err, "commit"); }
    if (rev) *rev = r;
    return BBF_OK;
}
int bbf_script_save(bbf_ws *ws, const bbf_scope *sc, const char *cid, const char *body, int64_t *rev, bbf_error *err) {
    int rc = add_rev(ws, sc, cid, "script_rev", "script_head", body, rev, err);
    if (!rc) bbf_draft_clear(ws, sc, "script", cid);
    return rc;
}
char *bbf_script_head(bbf_ws *ws, const bbf_scope *sc, const char *cid, int64_t *rev, bbf_error *err) {
    sqlite3_stmt *st; char *r = NULL;
    if (own(ws, sc, cid, err)) return NULL;
    st = prep(ws, "SELECT s.body, s.rev FROM script_rev s JOIN content_item c ON c.id=s.content_id AND c.script_head=s.rev WHERE s.content_id=? AND s.brand_id=?", "ss", cid, sc->brand_id);
    if (st && sqlite3_step(st) == SQLITE_ROW) { r = bbf_strdup(col(st, 0)); if (rev) *rev = sqlite3_column_int64(st, 1); }
    sqlite3_finalize(st);
    return r;
}
int bbf_shotplan_save(bbf_ws *ws, const bbf_scope *sc, const char *cid, const char *json, int64_t *rev, bbf_error *err) {
    cJSON *j = cJSON_Parse(json);
    if (!j) return bbf_err(err, BBF_E_FORMAT, "project", "shot plan is not JSON");
    cJSON_Delete(j);
    return add_rev(ws, sc, cid, "shot_plan_rev", "shotplan_head", json, rev, err);
}
int bbf_scene_link(bbf_ws *ws, const bbf_scope *sc, const char *cid, const char *rel, uint64_t h, const char *build, char out_id[37], bbf_error *err) {
    char hx[17]; sqlite3_stmt *st; int found = 0;
    if (own(ws, sc, cid, err)) return err->code;
    if (!bbf_path_component_safe(rel)) return bbf_err(err, BBF_E_ARG, "project", "scene path must be relative to the content folder");
    snprintf(hx, sizeof hx, "%016llx", (unsigned long long)h);
    st = prep(ws, "SELECT id FROM director_scene WHERE content_id=? AND rel_path=?", "ss", cid, rel);
    if (st && sqlite3_step(st) == SQLITE_ROW) { bbf_strlcpy(out_id, col(st, 0), 37); found = 1; }
    sqlite3_finalize(st);
    if (found) { if (run(prep(ws, "UPDATE director_scene SET scene_hash=?, engine_build=?, rev=rev+1, updated_ms=? WHERE id=? AND brand_id=?", "ssIss", hx, build, bbf_unix_ms(), out_id, sc->brand_id))) return dberr(ws, err, "scene"); }
    else { bbf_uuid_v4(out_id);
        if (run(prep(ws, "INSERT INTO director_scene VALUES(?,?,?,?,?,?,?,1,?)", "sssssssI", out_id, ws->id, sc->brand_id, cid, rel, hx, build, bbf_unix_ms()))) return dberr(ws, err, "scene"); }
    return BBF_OK;
}
int bbf_draft_put(bbf_ws *ws, const bbf_scope *sc, const char *ent, const char *eid, const char *body, bbf_error *err) {
    if (check_scope(ws, sc, err)) return BBF_E_FORBIDDEN;
    if (run(prep(ws, "INSERT OR REPLACE INTO draft VALUES(?,?,?,?,?,?)", "sssssI", ent, eid, ws->id, sc->brand_id, body, bbf_unix_ms()))) return dberr(ws, err, "draft");
    bbf_crash_point("project.autosave.after");
    return BBF_OK;
}
char *bbf_draft_get(bbf_ws *ws, const bbf_scope *sc, const char *ent, const char *eid, int64_t *ms) {
    sqlite3_stmt *st = prep(ws, "SELECT body, saved_ms FROM draft WHERE entity=? AND entity_id=? AND brand_id=?", "sss", ent, eid, sc->brand_id); char *r = NULL;
    if (st && sqlite3_step(st) == SQLITE_ROW) { r = bbf_strdup(col(st, 0)); if (ms) *ms = sqlite3_column_int64(st, 1); }
    sqlite3_finalize(st);
    return r;
}
int bbf_draft_clear(bbf_ws *ws, const bbf_scope *sc, const char *ent, const char *eid) {
    return run(prep(ws, "DELETE FROM draft WHERE entity=? AND entity_id=? AND brand_id=?", "sss", ent, eid, sc->brand_id));
}

/* ---------------------------------------------------------------- media */
static int fingerprint(const char *path, char out[65], int64_t *size) {
    FILE *f = bbf_fopen(path, "rb"); bbf_sha256_ctx c; uint8_t h[32]; static unsigned char buf[1 << 20]; size_t n; int64_t sz = bbf_file_size(path); char szs[32];
    if (!f || sz < 0) { if (f) fclose(f); return -1; }
    bbf_sha256_init(&c);
    snprintf(szs, sizeof szs, "%lld:", (long long)sz); bbf_sha256_update(&c, szs, strlen(szs));
    n = fread(buf, 1, sizeof buf, f); bbf_sha256_update(&c, buf, n);
    if (sz > (int64_t)sizeof buf * 2) { fseek(f, -(long)sizeof buf, SEEK_END); n = fread(buf, 1, sizeof buf, f); bbf_sha256_update(&c, buf, n); }
    fclose(f);
    bbf_sha256_final(&c, h); bbf_hex_encode(h, 32, out);
    if (size) *size = sz;
    return 0;
}
int bbf_asset_import(bbf_ws *ws, const bbf_scope *sc, const char *cid, const char *path, bbf_media_mode mode, const char *probe, char out_id[37], bbf_error *err) {
    char fp[65], stored[1300]; int64_t size;
    if (own(ws, sc, cid, err)) return err->code;
    if (fingerprint(path, fp, &size)) return bbf_err(err, BBF_E_NOT_FOUND, "project", "cannot read %s", path);
    bbf_uuid_v4(out_id);
    if (mode == BBF_MEDIA_MANAGED) {
        char sha[65], sub[1200], part[1400], jid[37]; const char *ext = strrchr(path, '.');
        if (bbf_sha256_file(path, sha, NULL)) return bbf_err(err, BBF_E_IO, "project", "hash failed");
        snprintf(sub, sizeof sub, "%s%c%.2s", ws->media_dir,
#ifdef _WIN32
                 '\\',
#else
                 '/',
#endif
                 sha); bbf_mkdirs(sub);
        { char name[100]; snprintf(name, sizeof name, "%s%s", sha, ext && strlen(ext) < 8 ? ext : ""); bbf_path_join(stored, sizeof stored, sub, name); }
        if (!bbf_exists(stored)) {   /* content addressed: identical media is stored once */
            snprintf(part, sizeof part, "%s.part", stored);
            bbf_uuid_v4(jid);
            run(prep(ws, "INSERT INTO import_journal VALUES(?,?,?, 'copying', ?)", "sssI", jid, part, stored, bbf_unix_ms()));
            if (bbf_copy_file(path, part)) { bbf_remove(part); run(prep(ws, "DELETE FROM import_journal WHERE id=?", "s", jid)); return bbf_err(err, BBF_E_IO, "project", "copy failed"); }
            bbf_crash_point("project.import.copied");
            if (bbf_rename(part, stored)) return bbf_err(err, BBF_E_IO, "project", "rename failed");
            run(prep(ws, "DELETE FROM import_journal WHERE id=?", "s", jid));
        }
        if (run(prep(ws, "INSERT INTO media_asset(id, workspace_id, brand_id, content_id, mode, path, size, fp, sha256, probe_json, created_ms) VALUES(?,?,?,?, 'managed', ?, ?, ?, ?, ?, ?)",
                     "sssssIsssI", out_id, ws->id, sc->brand_id, cid, stored, size, fp, sha, probe, bbf_unix_ms()))) return dberr(ws, err, "asset");
    } else {
        if (run(prep(ws, "INSERT INTO media_asset(id, workspace_id, brand_id, content_id, mode, path, size, fp, probe_json, created_ms) VALUES(?,?,?,?, 'external', ?, ?, ?, ?, ?)",
                     "sssssIssI", out_id, ws->id, sc->brand_id, cid, path, size, fp, probe, bbf_unix_ms()))) return dberr(ws, err, "asset");
    }
    return BBF_OK;
}
int bbf_asset_check(bbf_ws *ws, const bbf_scope *sc, const char *aid, char *resolved, size_t cap, bbf_error *err) {
    sqlite3_stmt *st = prep(ws, "SELECT path, fp, brand_id FROM media_asset WHERE id=?", "s", aid); char fp[65]; int ok = 0;
    if (!st || sqlite3_step(st) != SQLITE_ROW) { sqlite3_finalize(st); return bbf_err(err, BBF_E_NOT_FOUND, "project", "asset not found"); }
    if (strcmp(col(st, 2), sc->brand_id)) { sqlite3_finalize(st); return bbf_err(err, BBF_E_FORBIDDEN, "project", "asset belongs to another brand"); }
    if (resolved) bbf_strlcpy(resolved, col(st, 0), cap);
    ok = !fingerprint(col(st, 0), fp, NULL) && !strcmp(fp, col(st, 1));
    sqlite3_finalize(st);
    return ok;
}
char *bbf_asset_status_json(bbf_ws *ws, const bbf_scope *sc, const char *cid) {
    sqlite3_stmt *st = prep(ws, "SELECT id, mode, path, fp FROM media_asset WHERE content_id=? AND brand_id=?", "ss", cid, sc->brand_id); cJSON *a = cJSON_CreateArray(); char *s;
    while (st && sqlite3_step(st) == SQLITE_ROW) {
        cJSON *o = cJSON_CreateObject(); char fp[65]; const char *status;
        if (!bbf_exists(col(st, 2))) status = "missing"; else if (fingerprint(col(st, 2), fp, NULL) || strcmp(fp, col(st, 3))) status = "changed"; else status = "ok";
        cJSON_AddStringToObject(o, "id", col(st, 0)); cJSON_AddStringToObject(o, "mode", col(st, 1)); cJSON_AddStringToObject(o, "path", col(st, 2)); cJSON_AddStringToObject(o, "status", status);
        cJSON_AddItemToArray(a, o);
    }
    sqlite3_finalize(st);
    s = cJSON_PrintUnformatted(a); cJSON_Delete(a); return s;
}
int bbf_asset_relink(bbf_ws *ws, const bbf_scope *sc, const char *aid, const char *np, bbf_error *err) {
    sqlite3_stmt *st = prep(ws, "SELECT fp, brand_id FROM media_asset WHERE id=?", "s", aid); char want[65], fp[65];
    if (!st || sqlite3_step(st) != SQLITE_ROW) { sqlite3_finalize(st); return bbf_err(err, BBF_E_NOT_FOUND, "project", "asset not found"); }
    if (strcmp(col(st, 1), sc->brand_id)) { sqlite3_finalize(st); return bbf_err(err, BBF_E_FORBIDDEN, "project", "asset belongs to another brand"); }
    bbf_strlcpy(want, col(st, 0), sizeof want); sqlite3_finalize(st);
    if (fingerprint(np, fp, NULL)) return bbf_err(err, BBF_E_NOT_FOUND, "project", "cannot read %s", np);
    if (strcmp(fp, want)) return bbf_err(err, BBF_E_VERIFY, "project", "%s is a different file (fingerprint mismatch); relink refused", np);
    if (run(prep(ws, "UPDATE media_asset SET path=?, rev=rev+1 WHERE id=? AND brand_id=?", "sss", np, aid, sc->brand_id))) return dberr(ws, err, "relink");
    return BBF_OK;
}
int bbf_take_add(bbf_ws *ws, const bbf_scope *sc, const char *cid, const char *aid, const char *shot, char out_id[37], bbf_error *err) {
    if (own(ws, sc, cid, err)) return err->code;
    bbf_uuid_v4(out_id);
    if (run(prep(ws, "INSERT INTO take VALUES(?,?,?,?,?,?,?)", "ssssssI", out_id, ws->id, sc->brand_id, cid, aid, shot, bbf_unix_ms()))) return dberr(ws, err, "take");
    return BBF_OK;
}
int bbf_derived_path(bbf_ws *ws, const bbf_scope *sc, const char *aid, const char *kind, int gen, const char *ext, char *out, size_t cap, int *exists, bbf_error *err) {
    sqlite3_stmt *st = prep(ws, "SELECT fp, brand_id FROM media_asset WHERE id=?", "s", aid); char d[1300], name[128];
    if (!st || sqlite3_step(st) != SQLITE_ROW) { sqlite3_finalize(st); return bbf_err(err, BBF_E_NOT_FOUND, "project", "asset not found"); }
    if (strcmp(col(st, 1), sc->brand_id)) { sqlite3_finalize(st); return bbf_err(err, BBF_E_FORBIDDEN, "project", "asset belongs to another brand"); }
    { char a[1200]; bbf_path_join(a, sizeof a, ws->cache, "derived"); bbf_path_join(d, sizeof d, a, col(st, 0)); }
    sqlite3_finalize(st);
    bbf_mkdirs(d);
    snprintf(name, sizeof name, "%s-v%d.%s", kind, gen, ext);
    bbf_path_join(out, cap, d, name);
    if (exists) *exists = bbf_exists(out);
    return BBF_OK;
}
int bbf_derived_commit(const char *path) { char part[1400]; snprintf(part, sizeof part, "%s.part", path); bbf_crash_point("project.derived.before_commit"); return bbf_rename(part, path); }

/* ---------------------------------------------------------------- captions */
int bbf_transcription_add(bbf_ws *ws, const bbf_scope *sc, const char *cid, const char *aid, const char *engine, const char *pid, const char *pver, const char *res, char out_id[37], bbf_error *err) {
    if (own(ws, sc, cid, err)) return err->code;
    bbf_uuid_v4(out_id);
    if (run(prep(ws, "INSERT INTO transcription_rev VALUES(?,?,?,?,?,?,?,?,?,?)", "sssssssssI", out_id, ws->id, sc->brand_id, cid, aid, engine, pid, pver, res, bbf_unix_ms())))
        return dberr(ws, err, "transcription");
    return BBF_OK;
}
int bbf_caption_save(bbf_ws *ws, const bbf_scope *sc, const char *cid, const char *tid, const char *doc, const char *tpl, const char *tplv, int64_t base_rev, int64_t *new_rev, bbf_error *err) {
    sqlite3_stmt *st; int64_t head = 0, r;
    if (own(ws, sc, cid, err)) return err->code;
    if (exec(ws, "BEGIN IMMEDIATE")) return dberr(ws, err, "begin");
    st = prep(ws, "SELECT COALESCE(caption_head,0) FROM content_item WHERE id=?", "s", cid);
    if (st && sqlite3_step(st) == SQLITE_ROW) head = sqlite3_column_int64(st, 0);
    sqlite3_finalize(st);
    if (head != base_rev) { exec(ws, "ROLLBACK"); return bbf_err(err, BBF_E_CONFLICT, "project", "caption document changed (base rev %lld, head %lld)", (long long)base_rev, (long long)head); }
    r = head + 1;
    if (run(prep(ws, "INSERT INTO caption_rev VALUES(?,?,?,?,?,?,?,?,?)", "sIssssssI", cid, r, ws->id, sc->brand_id, tid, doc, tpl, tplv, bbf_unix_ms()))) { exec(ws, "ROLLBACK"); return dberr(ws, err, "caption"); }
    if (tpl && *tpl) run(prep(ws, "INSERT OR REPLACE INTO content_pin VALUES(?,?,?, 'subtitle-template', ?, ?)", "sssss", cid, ws->id, sc->brand_id, tpl, tplv));
    run(prep(ws, "UPDATE content_item SET caption_head=?, rev=rev+1, updated_ms=? WHERE id=?", "IIs", r, bbf_unix_ms(), cid));
    if (exec(ws, "COMMIT")) { exec(ws, "ROLLBACK"); return dberr(ws, err, "commit"); }
    if (new_rev) *new_rev = r;
    return BBF_OK;
}
char *bbf_caption_head(bbf_ws *ws, const bbf_scope *sc, const char *cid, int64_t *rev, char *tpl, char *tplv, bbf_error *err) {
    sqlite3_stmt *st; char *r = NULL;
    if (own(ws, sc, cid, err)) return NULL;
    st = prep(ws, "SELECT c.doc_json, c.rev, COALESCE(c.template_id,''), COALESCE(c.template_version,'') FROM caption_rev c JOIN content_item i ON i.id=c.content_id AND i.caption_head=c.rev WHERE c.content_id=?", "s", cid);
    if (st && sqlite3_step(st) == SQLITE_ROW) { r = bbf_strdup(col(st, 0)); if (rev) *rev = sqlite3_column_int64(st, 1); if (tpl) bbf_strlcpy(tpl, col(st, 2), 128); if (tplv) bbf_strlcpy(tplv, col(st, 3), 64); }
    else if (rev) *rev = 0;
    sqlite3_finalize(st);
    return r;
}
char *bbf_pins_json(bbf_ws *ws) {
    cJSON *a = rows(ws, "SELECT kind, package_id AS id, version, COUNT(*) AS used_by FROM content_pin WHERE workspace_id=? GROUP BY kind, package_id, version", ws->id, NULL);
    char *s = cJSON_PrintUnformatted(a); cJSON_Delete(a); return s;
}

/* ---------------------------------------------------------------- exports / approvals / intents */
int bbf_export_begin(bbf_ws *ws, const bbf_scope *sc, const char *cid, const char *cref, char *out_path, size_t cap, char out_id[37], bbf_error *err) {
    char d[1300], name[64];
    if (own(ws, sc, cid, err)) return err->code;
    bbf_uuid_v4(out_id);
    bbf_path_join(d, sizeof d, ws->content_dir, cid); bbf_mkdirs(d);
    snprintf(name, sizeof name, "export-%.8s.mp4", out_id);
    bbf_path_join(out_path, cap, d, name);
    if (run(prep(ws, "INSERT INTO export_artifact(id, workspace_id, brand_id, content_id, state, path, caption_ref, created_ms) VALUES(?,?,?,?, 'rendering', ?, ?, ?)",
                 "ssssssI", out_id, ws->id, sc->brand_id, cid, out_path, cref, bbf_unix_ms()))) return dberr(ws, err, "export");
    return BBF_OK;
}
int bbf_export_finish(bbf_ws *ws, const bbf_scope *sc, const char *eid, int ok, const char *detail, bbf_error *err) {
    sqlite3_stmt *st = prep(ws, "SELECT path FROM export_artifact WHERE id=? AND brand_id=? AND state='rendering'", "ss", eid, sc->brand_id); char path[1300], sha[65] = ""; uint64_t bytes = 0;
    if (!st || sqlite3_step(st) != SQLITE_ROW) { sqlite3_finalize(st); return bbf_err(err, BBF_E_STATE, "project", "export not in progress"); }
    bbf_strlcpy(path, col(st, 0), sizeof path); sqlite3_finalize(st);
    if (ok && bbf_sha256_file(path, sha, &bytes)) ok = 0;
    if (run(prep(ws, "UPDATE export_artifact SET state=?, sha256=?, bytes=?, detail=?, finished_ms=? WHERE id=?", "ssIsIs", ok ? "complete" : "failed", ok ? sha : NULL, (int64_t)bytes, detail, bbf_unix_ms(), eid)))
        return dberr(ws, err, "export finish");
    return BBF_OK;
}
int bbf_proposal_add(bbf_ws *ws, const bbf_scope *sc, const char *cid, const char *kind, const char *prov, const char *json, char out_id[37], bbf_error *err) {
    if (own(ws, sc, cid, err)) return err->code;
    bbf_uuid_v4(out_id);
    if (run(prep(ws, "INSERT INTO ai_proposal(id, workspace_id, brand_id, content_id, kind, provider, json, created_ms) VALUES(?,?,?,?,?,?,?,?)", "sssssssI", out_id, ws->id, sc->brand_id, cid, kind, prov, json, bbf_unix_ms())))
        return dberr(ws, err, "proposal");
    return BBF_OK;
}
static int binding(bbf_ws *ws, const char *cid, const char *eid, const char *sched, char out[65]) {
    sqlite3_stmt *st = prep(ws, "SELECT e.sha256, COALESCE(i.caption_head,0), COALESCE((SELECT group_concat(package_id||'@'||version) FROM content_pin p WHERE p.content_id=i.id),''), i.title"
                                " FROM content_item i LEFT JOIN export_artifact e ON e.id=? AND e.state='complete' WHERE i.id=?", "ss", eid, cid);
    char buf[2048]; int ok = 0;
    if (st && sqlite3_step(st) == SQLITE_ROW && sqlite3_column_text(st, 0)) {
        snprintf(buf, sizeof buf, "blueberry.approval/1|%s|%s|%lld|%s|%s|%s", cid, col(st, 0), (long long)sqlite3_column_int64(st, 1), col(st, 2), col(st, 3), sched ? sched : "");
        bbf_sha256_hex(buf, strlen(buf), out); ok = 1;
    }
    sqlite3_finalize(st);
    return ok ? 0 : -1;
}
int bbf_approval_grant(bbf_ws *ws, const bbf_scope *sc, const char *cid, const char *eid, const char *sched, const char *approver, char out_id[37], bbf_error *err) {
    char h[65];
    if (own(ws, sc, cid, err)) return err->code;
    if (binding(ws, cid, eid, sched, h)) return bbf_err(err, BBF_E_STATE, "project", "approval needs a completed export");
    bbf_uuid_v4(out_id);
    if (run(prep(ws, "INSERT INTO approval VALUES(?,?,?,?,?,?,?,?,?,NULL)", "ssssssssI", out_id, ws->id, sc->brand_id, cid, eid, h, sched, approver, bbf_unix_ms()))) return dberr(ws, err, "approval");
    return BBF_OK;
}
int bbf_approval_check(bbf_ws *ws, const bbf_scope *sc, const char *aid, bbf_error *err) {
    sqlite3_stmt *st = prep(ws, "SELECT content_id, export_id, schedule_json, binding_hash, revoked_ms, brand_id FROM approval WHERE id=?", "s", aid); char h[65]; int rc = BBF_OK;
    if (!st || sqlite3_step(st) != SQLITE_ROW) { sqlite3_finalize(st); return bbf_err(err, BBF_E_NOT_FOUND, "project", "approval not found"); }
    if (strcmp(col(st, 5), sc->brand_id)) rc = bbf_err(err, BBF_E_FORBIDDEN, "project", "approval belongs to another brand");
    else if (sqlite3_column_type(st, 4) != SQLITE_NULL) rc = bbf_err(err, BBF_E_CONFLICT, "project", "approval was revoked");
    else if (binding(ws, col(st, 0), col(st, 1), col(st, 2), h) || strcmp(h, col(st, 3)))
        rc = bbf_err(err, BBF_E_CONFLICT, "project", "stale approval: the approved export, captions, pinned template or title changed after approval");
    sqlite3_finalize(st);
    return rc;
}
int bbf_intent_create(bbf_ws *ws, const bbf_scope *sc, const char *cid, const char *platform, const char *aid, char out_id[37], bbf_error *err) {
    if (own(ws, sc, cid, err)) return err->code;
    bbf_uuid_v4(out_id);
    if (run(prep(ws, "INSERT INTO publishing_intent(id, workspace_id, brand_id, content_id, platform, approval_id, state, created_ms) VALUES(?,?,?,?,?,?, 'draft', ?)",
                 "ssssssI", out_id, ws->id, sc->brand_id, cid, platform, aid, bbf_unix_ms()))) return dberr(ws, err, "intent");
    return BBF_OK;
}
int bbf_analytics_add(bbf_ws *ws, const bbf_scope *sc, const char *cid, const char *src, const char *m, bbf_error *err) {
    char id[37];
    if (own(ws, sc, cid, err)) return err->code;
    bbf_uuid_v4(id);
    if (run(prep(ws, "INSERT INTO analytics_snapshot VALUES(?,?,?,?,?,?,?)", "ssssssI", id, ws->id, sc->brand_id, cid, src, m, bbf_unix_ms()))) return dberr(ws, err, "analytics");
    return BBF_OK;
}

/* ---------------------------------------------------------------- backup / restore */
int bbf_ws_backup(bbf_ws *ws, char *out, size_t cap, bbf_error *err) {
    char name[160];
    bbf_mkdirs(ws->backups);
    snprintf(name, sizeof name, "%s-%lld.db", ws->id, (long long)bbf_unix_ms());
    bbf_path_join(out, cap, ws->backups, name);
    if (backup_to(ws->db, out)) return bbf_err(err, BBF_E_IO, "project", "backup failed");
    return BBF_OK;
}
int bbf_ws_restore(const char *user_root, const char *id, const char *bk, bbf_error *err) {
    char dir[1200], db[1300], tmp[1400], wal[1400], shm[1400], old[1400]; sqlite3 *b; sqlite3_stmt *st; int ok = 0;
    if (sqlite3_open_v2(bk, &b, SQLITE_OPEN_READONLY, NULL) != SQLITE_OK) { sqlite3_close(b); return bbf_err(err, BBF_E_NOT_FOUND, "project", "cannot open backup"); }
    if (sqlite3_prepare_v2(b, "PRAGMA integrity_check", -1, &st, NULL) == SQLITE_OK && sqlite3_step(st) == SQLITE_ROW) ok = !strcmp((const char *)sqlite3_column_text(st, 0), "ok");
    sqlite3_finalize(st);
    if (ok && sqlite3_prepare_v2(b, "SELECT id FROM workspace", -1, &st, NULL) == SQLITE_OK && sqlite3_step(st) == SQLITE_ROW) ok = !strcmp((const char *)sqlite3_column_text(st, 0), id); else ok = 0;
    sqlite3_finalize(st); sqlite3_close(b);
    if (!ok) return bbf_err(err, BBF_E_VERIFY, "project", "backup failed validation (integrity or workspace id)");
    ws_paths(user_root, id, dir, sizeof dir);
    bbf_path_join(db, sizeof db, dir, "workspace.db");
    snprintf(tmp, sizeof tmp, "%s.restore", db); snprintf(old, sizeof old, "%s.before-restore", db);
    snprintf(wal, sizeof wal, "%s-wal", db); snprintf(shm, sizeof shm, "%s-shm", db);
    if (bbf_copy_file(bk, tmp)) return bbf_err(err, BBF_E_IO, "project", "copy failed");
    bbf_remove(old);
    if (bbf_exists(db)) bbf_copy_file(db, old);          /* keep the replaced state, never destroy it */
    bbf_remove(wal); bbf_remove(shm);
    if (bbf_rename(tmp, db)) return bbf_err(err, BBF_E_IO, "project", "replace failed");
    return BBF_OK;
}
int bbf_ws_raw_exec(bbf_ws *ws, const char *sql, char *err, size_t el) {
    char *e = NULL; int rc = sqlite3_exec(ws->db, sql, NULL, NULL, &e);
    if (err) bbf_strlcpy(err, e ? e : "", el);
    sqlite3_free(e);
    return rc;
}
int bbf_ws_seed_synthetic(bbf_ws *ws, const bbf_scope *sc, int n, bbf_error *err) {
    static const char *cols[] = { "idea", "script", "shoot", "edit", "publish" };
    static const char *words[] = { "ویدیوی معرفی", "Behind the scenes", "آموزش قهوه", "Product demo", "پشت صحنهٔ کافه", "Q&A با مشتری‌ها", "Reel تابستانه", "داستان برند" };
    int i; int64_t now = bbf_unix_ms();
    if (check_scope(ws, sc, err)) return BBF_E_FORBIDDEN;
    exec(ws, "BEGIN");
    for (i = 0; i < n; i++) {
        char id[37], title[160];
        bbf_uuid_v4(id);
        snprintf(title, sizeof title, "%s #%d", words[i % 8], i + 1);
        run(prep(ws, "INSERT INTO content_item(id, workspace_id, brand_id, title, status, board_column, board_rank, created_ms, updated_ms) VALUES(?,?,?,?,?,?,?,?,?)",
                 "ssssssdII", id, ws->id, sc->brand_id, title, cols[i % 5], cols[i % 5], (double)i, now, now));
        if (i % 3 == 0) {
            char eid[37]; int64_t s = now + (int64_t)(i % 60) * 86400000LL / 2 + (int64_t)(i % 9) * 3600000LL;
            bbf_uuid_v4(eid);
            run(prep(ws, "INSERT INTO calendar_entry(id, workspace_id, brand_id, content_id, start_utc_ms, end_utc_ms, tz) VALUES(?,?,?,?,?,?,?)", "ssssIIs", eid, ws->id, sc->brand_id, id, s, s + 3600000LL, "Asia/Tehran"));
        }
    }
    return exec(ws, "COMMIT") ? dberr(ws, err, "seed") : BBF_OK;
}
