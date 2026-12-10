/* C-STORAGE workspace lifecycle: create, open (integrity -> migrate -> recover), close, list; brands and scope.
 * Layout: <user_root>/workspaces/<workspace_id>/workspace.db (+ -wal/-shm while open). Media never enters the DB.
 * Backups: <backups_root>/<workspace_id>/. One SQLite WAL database per workspace (bbf_storage.h, PH02-DEC-011).
 * Provenance: integrity-first open, recovery of interrupted work and open report from PR #9
 * src/core/bbf_project.c bbf_ws_open/recover @ e078bf7; atomic directory creation and open registry are new. */
#include "bb_stg_internal.h"
#include "bb_stg_sync_internal.h"
#include "bb_stg_policy.h"
#include <stdlib.h>
#include <string.h>

/* ---------------------------------------------------------------- in-process open registry (restore safety) */
#define BB_STG_MAX_OPEN 256
static char g_open_ids[BB_STG_MAX_OPEN][37];
static int g_open_n[BB_STG_MAX_OPEN];

static void reg_open(const char *id, int delta) {
    sqlite3_mutex *m = sqlite3_mutex_alloc(SQLITE_MUTEX_STATIC_APP1);
    int i, free_slot = -1;
    sqlite3_mutex_enter(m);
    for (i = 0; i < BB_STG_MAX_OPEN; i++) {
        if (g_open_n[i] > 0 && strcmp(g_open_ids[i], id) == 0) { g_open_n[i] += delta; free_slot = -2; break; }
        if (g_open_n[i] <= 0 && free_slot == -1) free_slot = i;
    }
    if (free_slot >= 0 && delta > 0) { memcpy(g_open_ids[free_slot], id, 37); g_open_n[free_slot] = delta; }
    sqlite3_mutex_leave(m);
}
int bb_stg_open_count(const char *id) {
    sqlite3_mutex *m = sqlite3_mutex_alloc(SQLITE_MUTEX_STATIC_APP1);
    int i, n = 0;
    sqlite3_mutex_enter(m);
    for (i = 0; i < BB_STG_MAX_OPEN; i++) if (g_open_n[i] > 0 && strcmp(g_open_ids[i], id) == 0) n = g_open_n[i];
    sqlite3_mutex_leave(m);
    return n;
}

/* ---------------------------------------------------------------- config + paths */
int bb_stg_cfg_ok(const bbf_store_config *cfg, bbf_error *err) {
    if (!cfg) return bbf_err(err, BBF_E_ARG, "storage", "NULL config");
    if (cfg->abi != 1 || cfg->size < (uint32_t)(offsetof(bbf_store_config, temp_root) + sizeof(const char *)))
        return bbf_err(err, BBF_E_INCOMPATIBLE, "storage", "bbf_store_config abi/size not supported");
    if (!cfg->user_root || !cfg->user_root[0]) return bbf_err(err, BBF_E_ARG, "storage", "user_root is required");
    if (sqlite3_initialize() != SQLITE_OK) return bbf_err(err, BBF_E_DB, "storage", "SQLite initialisation failed");
    return BBF_OK;
}

int bb_stg_ws_dir(const bbf_store_config *cfg, const char *id, char *out, size_t cap) {
    char w[BB_STG_PATH_MAX];
    if (bb_stg_join(w, sizeof w, cfg->user_root, "workspaces")) return BBF_E_ARG;
    return bb_stg_join(out, cap, w, id);
}

static void remove_db_files(const char *dbpath) {
    char p[BB_STG_PATH_MAX + 8];
    bb_stg_remove(dbpath);
    snprintf(p, sizeof p, "%s-wal", dbpath); bb_stg_remove(p);
    snprintf(p, sizeof p, "%s-shm", dbpath); bb_stg_remove(p);
}

/* ---------------------------------------------------------------- create */
int bbf_store_create_workspace(const bbf_store_config *cfg, const char *name, char out_workspace_id[37], bbf_error *err) {
    char base[BB_STG_PATH_MAX], tmpdir[BB_STG_PATH_MAX], final[BB_STG_PATH_MAX], dbp[BB_STG_PATH_MAX], tname[64];
    bbf_store tmp;
    int rc;
    if (out_workspace_id) out_workspace_id[0] = 0;
    rc = bb_stg_cfg_ok(cfg, err);
    if (rc) return rc;
    if (!name || !name[0] || strlen(name) > 200 || !out_workspace_id) return bbf_err(err, BBF_E_ARG, "storage", "invalid workspace name");
    if (bb_stg_uuid(out_workspace_id)) return bbf_err(err, BBF_E_INTERNAL, "storage", "no OS randomness for ids");
    if (bb_stg_join(base, sizeof base, cfg->user_root, "workspaces")) return bbf_err(err, BBF_E_ARG, "storage", "path too long");
    snprintf(tname, sizeof tname, ".creating-%s", out_workspace_id);
    if (bb_stg_join(tmpdir, sizeof tmpdir, base, tname) || bb_stg_join(final, sizeof final, base, out_workspace_id) ||
        bb_stg_join(dbp, sizeof dbp, tmpdir, BB_STG_DB_NAME))
        return bbf_err(err, BBF_E_ARG, "storage", "path too long");
    rc = bb_stg_mkdirs(tmpdir);
    if (rc) return bbf_err(err, rc, "storage", "cannot create workspace directory");
    memset(&tmp, 0, sizeof tmp);
    bbf_strlcpy(tmp.id, out_workspace_id, sizeof tmp.id);
    rc = bb_stg_db_open(dbp, 1, BB_STG_DEFAULT_BUSY_MS, &tmp.db, err);
    if (!rc) rc = bb_stg_migrate(&tmp, bb_stg_target_schema(), err);
    if (!rc) {
        int64_t now = bbf_unix_ms();
        int src = bb_stg_exec(tmp.db, "BEGIN IMMEDIATE");
        if (!src) src = bb_stg_step_done(bb_stg_prep(tmp.db, "INSERT INTO workspace(id,name,created_ms) VALUES(?,?,?)", "ssI",
                                                     out_workspace_id, name, now));
        if (!src) src = bb_stg_step_done(bb_stg_prep(tmp.db, "INSERT INTO meta VALUES('created_by', ?)", "s", bbf_build()->core_version));
        if (!src && tmp.schema >= BB_STG_SCHEMA_SYNC && bb_stg_bridge_workspace_create(tmp.db, out_workspace_id, name, now, err) != BBF_OK)
            src = SQLITE_ERROR;
        if (!src) src = bb_stg_exec(tmp.db, "COMMIT");
        if (src) { rc = bb_stg_map(tmp.db, src, err, "create workspace"); if (!sqlite3_get_autocommit(tmp.db)) bb_stg_exec(tmp.db, "ROLLBACK"); }
    }
    if (tmp.db) {
        sqlite3_exec(tmp.db, "PRAGMA wal_checkpoint(TRUNCATE)", NULL, NULL, NULL);
        bb_stg_db_close(tmp.db);
    }
    bbf_crash_point("storage.create.before_publish");
    if (!rc) {
        rc = bb_stg_rename(tmpdir, final);   /* publish atomically: a half-created workspace is never listed */
        if (rc) bbf_err(err, rc, "storage", "cannot publish workspace directory");
    }
    /* D11-1: record it in the persistent workspace set. A crash before this leaves a published but unrecorded workspace,
     * which every reference check still counts (directory enumeration) and records then. */
    if (!rc && bb_stg_ws_mark_known(cfg, out_workspace_id) != BBF_OK)
        bbf_log(BBF_LOG_WARN, "storage", "workspace %s created; recording it in the workspace set failed (retried on open)", out_workspace_id);
    if (rc) {
        remove_db_files(dbp);
        bb_stg_rmdir(tmpdir);
        out_workspace_id[0] = 0;
        return rc;
    }
    return BBF_OK;
}

/* ---------------------------------------------------------------- open / close */
const char *bbf_store_id(bbf_store *s) { return s ? s->id : ""; }
const char *bbf_store_db_path(bbf_store *s) { return s ? s->dbpath : ""; }
int bbf_store_schema_version(bbf_store *s) { return s ? s->schema : BBF_E_ARG; }
const char *bbf_store_open_report(bbf_store *s) { return s ? s->report : ""; }
#if defined(BB_STG_TEST_HOOKS)
void *bb_stg_test_sqlite(bbf_store *s) { return s ? s->db : NULL; }
#endif

int bbf_store_integrity(bbf_store *s, char *out, size_t cap) {
    sqlite3_stmt *st;
    int bad = 1;
    if (!s) return BBF_E_ARG;
    st = bb_stg_prep(s->db, "PRAGMA integrity_check", "");
    if (st && sqlite3_step(st) == SQLITE_ROW) {
        if (out && cap) bbf_strlcpy(out, bb_stg_col(st, 0), cap);
        bad = strcmp(bb_stg_col(st, 0), "ok") != 0;
    } else if (out && cap) bbf_strlcpy(out, sqlite3_errmsg(s->db), cap);
    sqlite3_finalize(st);
    if (!bad) {
        st = bb_stg_prep(s->db, "PRAGMA foreign_key_check", "");
        if (st && sqlite3_step(st) == SQLITE_ROW) { bad = 1; if (out && cap) bbf_strlcpy(out, "foreign key violation", cap); }
        sqlite3_finalize(st);
    }
    return bad ? BBF_E_FORMAT : BBF_OK;
}

typedef struct sweep_ctx { const char *dir; int n, live_dir; } sweep_ctx;
static void sweep_tmp(const char *name, int is_dir, void *u) {
    sweep_ctx *c = (sweep_ctx *)u;
    size_t l = strlen(name);
    char p[BB_STG_PATH_MAX];
    if (is_dir) return;
    /* "<db>.restoring" (workspace directory only) is a restore staged by a process that ended before activating it: we
     * hold the workspace lock shared, so no restore is running, and the live database is intact */
    if (c->live_dir && l > 10 && !strcmp(name + l - 10, ".restoring")) {
        if (bb_stg_join(p, sizeof p, c->dir, name) == BBF_OK && bb_stg_remove(p) == BBF_OK) c->n++;
        return;
    }
    /* F-34: atomic-writer temps "<t>.<pid>-<n>.tmp" and legacy "<t>.tmp" / "<t>.bbtmp" only when certainly orphaned
     * (bb_stg_tmp_orphan): a concurrent writer (another process sharing this workspace, the backups or temp root) keeps
     * its file */
    if (!bb_stg_tmp_orphan(c->dir, name, NULL)) return;
    if (bb_stg_join(p, sizeof p, c->dir, name) == BBF_OK && bb_stg_remove(p) == BBF_OK) c->n++;
}

void bb_stg_recover(bbf_store *s) {
    sweep_ctx sc;
    if (s->schema >= 2) {
        int n = 0;
        sqlite3_stmt *st = bb_stg_prep(s->db, "SELECT count(*) FROM pending_operation WHERE state='in_flight'", "");
        if (st && sqlite3_step(st) == SQLITE_ROW) n = sqlite3_column_int(st, 0);
        sqlite3_finalize(st);
        if (n > 0) {
            /* the request may or may not have reached the remote: never blind-retry, reconcile instead */
            if (bb_stg_step_done(bb_stg_prep(s->db, "UPDATE pending_operation SET state='unknown', last_error='process ended while in flight',"
                                                    " updated_ms=? WHERE state='in_flight'", "I", bbf_unix_ms())) == SQLITE_OK)
                bb_stg_report(s, "%d in-flight operation(s) marked unknown (needs reconciliation)", n);
        }
    }
    if (s->schema >= 3) {
        /* D11-6: a restored workspace database brings back pins that never passed the fence check against the current
         * registry. bbf_store_restore leaves pins.reconcile (written before the restored file is activated); here every
         * unreleased, otherwise verified pin is marked 'restored': still counted as a reference, listed as restored with its
         * current fence state, never verified implicitly, never released or collected silently. The marker goes only
         * after the marking commits. */
        char mk[BB_STG_PATH_MAX];
        if (bb_stg_join(mk, sizeof mk, s->dir, BB_STG_PIN_RECONCILE) == BBF_OK && bb_stg_exists(mk) == 1) {
            int rc = bb_stg_exec(s->db, "BEGIN IMMEDIATE"), n = 0;
            if (!rc) rc = bb_stg_step_done(bb_stg_prep(s->db, "INSERT INTO package_pin_state(pin_id,state,epoch,reason,updated_ms)"
                                                              " SELECT id,'restored',NULL,NULL,? FROM package_pin WHERE released_ms IS NULL"
                                                              " AND id NOT IN (SELECT pin_id FROM package_pin_state)", "I", bbf_unix_ms()));
            if (!rc) n = sqlite3_changes(s->db);
            if (!rc) rc = bb_stg_exec(s->db, "COMMIT");
            if (rc) { if (!sqlite3_get_autocommit(s->db)) bb_stg_exec(s->db, "ROLLBACK"); bb_stg_report(s, "restored pins not yet reconciled (retried on next open)"); }
            else {
                bb_stg_remove(mk);
                bb_stg_report(s, "%d pin(s) restored with the workspace: listed as \"restored\" until the package manager reconciles them", n);
            }
        }
    }
    sc.n = 0;
    sc.dir = s->dir; sc.live_dir = 1; bb_stg_list_dir(s->dir, sweep_tmp, &sc);
    sc.live_dir = 0;
    if (s->backups[0] && bb_stg_exists(s->backups) == 2) { sc.dir = s->backups; bb_stg_list_dir(s->backups, sweep_tmp, &sc); }
    if (s->temp[0] && bb_stg_exists(s->temp) == 2) { sc.dir = s->temp; bb_stg_list_dir(s->temp, sweep_tmp, &sc); }
    if (sc.n) bb_stg_report(s, "removed %d interrupted temporary file(s)", sc.n);
}

bbf_store *bbf_store_open(const bbf_store_config *cfg, const char *workspace_id, bbf_error *err) {
    bbf_store *s;
    int rc;
    char ic[256];
    if (bb_stg_cfg_ok(cfg, err)) return NULL;
    if (!bb_stg_valid_id(workspace_id)) { bbf_err(err, BBF_E_ARG, "storage", "invalid workspace id"); return NULL; }
    s = (bbf_store *)bbf_alloc(sizeof *s);
    if (!s) { bbf_err(err, BBF_E_INTERNAL, "storage", "out of memory"); return NULL; }
    memset(s, 0, sizeof *s);
    bbf_strlcpy(s->id, workspace_id, sizeof s->id);
    s->busy_ms = BB_STG_DEFAULT_BUSY_MS;
    if (bb_stg_ws_dir(cfg, workspace_id, s->dir, sizeof s->dir) || bb_stg_join(s->dbpath, sizeof s->dbpath, s->dir, BB_STG_DB_NAME) ||
        (cfg->backups_root && cfg->backups_root[0] && bb_stg_join(s->backups, sizeof s->backups, cfg->backups_root, workspace_id))) {
        bbf_err(err, BBF_E_ARG, "storage", "path too long");
        bbf_free(s);
        return NULL;
    }
    if (cfg->temp_root) bbf_strlcpy(s->temp, cfg->temp_root, sizeof s->temp);
    if (bb_stg_exists(s->dbpath) != 1) { bbf_err(err, BBF_E_NOT_FOUND, "storage", "workspace %s not found", workspace_id); bbf_free(s); return NULL; }
    /* shared OS lock for the life of the handle: a restore/downgrade in progress anywhere makes this BBF_E_BUSY */
    rc = bb_stg_lock_acquire(s->dir, 0, &s->lock);
    if (rc) {
        bbf_err(err, rc, "storage", rc == BBF_E_BUSY ? "workspace %s is being restored or downgraded" : "cannot lock workspace %s", workspace_id);
        bbf_free(s);
        return NULL;
    }
    rc = bb_stg_db_open(s->dbpath, 0, s->busy_ms, &s->db, err);
    if (rc) { bb_stg_lock_release(&s->lock); bbf_free(s); return NULL; }
    {   /* integrity first: a damaged file is reported, never silently "repaired" */
        sqlite3_stmt *st = bb_stg_prep(s->db, "PRAGMA quick_check", "");
        int good = 0;
        if (st && sqlite3_step(st) == SQLITE_ROW) { good = strcmp(bb_stg_col(st, 0), "ok") == 0; bbf_strlcpy(ic, bb_stg_col(st, 0), sizeof ic); }
        else bbf_strlcpy(ic, sqlite3_errmsg(s->db), sizeof ic);
        sqlite3_finalize(st);
        if (!good) {
            bbf_err(err, BBF_E_FORMAT, "storage", "workspace database failed integrity check (%s): restore from backup", ic);
            bb_stg_db_close(s->db); bb_stg_lock_release(&s->lock); bbf_free(s); return NULL;
        }
    }
    rc = bb_stg_migrate(s, bb_stg_target_schema(), err);
    if (!rc) {
        sqlite3_stmt *st = bb_stg_prep(s->db, "SELECT count(*) FROM workspace WHERE id=?", "s", workspace_id);
        int n = 0;
        if (st && sqlite3_step(st) == SQLITE_ROW) n = sqlite3_column_int(st, 0);
        sqlite3_finalize(st);
        if (n != 1) rc = bbf_err(err, BBF_E_FORMAT, "storage", "database does not belong to workspace %s", workspace_id);
    }
    if (rc) { bb_stg_db_close(s->db); bb_stg_lock_release(&s->lock); bbf_free(s); return NULL; }
    bb_stg_recover(s);
    if (bb_stg_ws_mark_known(cfg, s->id) != BBF_OK) bb_stg_report(s, "workspace not yet recorded in the workspace set (retried)");
    reg_open(s->id, 1);
    if (s->report[0]) bbf_log(BBF_LOG_INFO, "storage", "open %s: %s", s->id, s->report);
    return s;
}

void bbf_store_close(bbf_store *s) {
    if (!s) return;
    while (s->tx_depth > 0) bbf_tx_rollback(s);   /* an unfinished explicit transaction is never committed implicitly */
    sqlite3_exec(s->db, "PRAGMA optimize", NULL, NULL, NULL);
    sqlite3_exec(s->db, "PRAGMA wal_checkpoint(PASSIVE)", NULL, NULL, NULL);
    bb_stg_db_close(s->db);
    bb_stg_lock_release(&s->lock);   /* after the database handle is closed */
    reg_open(s->id, -1);
    bbf_free(s);
}

/* ---------------------------------------------------------------- list */
typedef struct list_ctx { const bbf_store_config *cfg; bb_stg_buf *b; int n; } list_ctx;
static void list_one(const char *name, int is_dir, void *u) {
    list_ctx *c = (list_ctx *)u;
    char dir[BB_STG_PATH_MAX], dbp[BB_STG_PATH_MAX];
    sqlite3 *db = NULL;
    int schema = -1;
    char wsname[256] = "";
    const char *state = "ok";
    if (!is_dir || !bb_stg_valid_id(name)) return;   /* skips .creating-* and foreign entries */
    if (bb_stg_ws_dir(c->cfg, name, dir, sizeof dir) || bb_stg_join(dbp, sizeof dbp, dir, BB_STG_DB_NAME)) return;
    if (bb_stg_exists(dbp) != 1) state = "missing_database";
    else if (bb_stg_sqlite_open(dbp, &db, SQLITE_OPEN_READONLY, NULL) != SQLITE_OK) state = "unreadable";
    else {
        sqlite3_stmt *st;
        sqlite3_busy_timeout(db, 1000);
        schema = bb_stg_read_schema(db);
        if (schema < 0) state = "unreadable";
        else if (schema > bb_stg_latest_schema()) state = "newer_schema";
        st = bb_stg_prep(db, "SELECT name FROM workspace WHERE id=?", "s", name);
        if (st && sqlite3_step(st) == SQLITE_ROW) bbf_strlcpy(wsname, bb_stg_col(st, 0), sizeof wsname);
        sqlite3_finalize(st);
    }
    sqlite3_close(db);
    bb_stg_buf_add(c->b, c->n++ ? ",{\"id\":" : "{\"id\":");
    bb_stg_buf_json_str(c->b, name);
    bb_stg_buf_add(c->b, ",\"name\":");
    bb_stg_buf_json_str(c->b, wsname);
    bb_stg_buf_fmt(c->b, ",\"schema\":%d,\"state\":\"%s\"}", schema < 0 ? 0 : schema, state);
}

char *bbf_store_list_workspaces_json(const bbf_store_config *cfg, bbf_error *err) {
    char base[BB_STG_PATH_MAX];
    bb_stg_buf b;
    list_ctx c;
    if (bb_stg_cfg_ok(cfg, err)) return NULL;
    memset(&b, 0, sizeof b);
    bb_stg_buf_add(&b, "[");
    if (bb_stg_join(base, sizeof base, cfg->user_root, "workspaces") == BBF_OK && bb_stg_exists(base) == 2) {
        c.cfg = cfg; c.b = &b; c.n = 0;
        bb_stg_list_dir(base, list_one, &c);   /* read-only: listing never creates or migrates anything */
    }
    bb_stg_buf_add(&b, "]");
    {
        char *out = bb_stg_buf_take(&b);
        if (!out) bbf_err(err, BBF_E_INTERNAL, "storage", "out of memory");
        return out;
    }
}

/* ---------------------------------------------------------------- brands + scope */
int bbf_brand_create(bbf_store *s, const char *name, const char *locale, char out_brand_id[37], bbf_error *err) {
    int rc;
    int64_t now = bbf_unix_ms();
    if (!s) return bbf_err(err, BBF_E_ARG, "storage", "NULL handle");
    if (out_brand_id) out_brand_id[0] = 0;
    if (!name || !name[0] || strlen(name) > 200 || !out_brand_id) return bbf_err(err, BBF_E_ARG, "storage", "invalid brand name");
    if (!locale) locale = "fa";
    if (strcmp(locale, "fa") != 0 && strcmp(locale, "en") != 0) return bbf_err(err, BBF_E_ARG, "storage", "locale must be fa or en");
    if (bb_stg_uuid(out_brand_id)) return bbf_err(err, BBF_E_INTERNAL, "storage", "no OS randomness for ids");
    rc = bb_stg_wbegin(s, err);
    if (rc) return rc;
    rc = bb_stg_step_done(bb_stg_prep(s->db, "INSERT INTO brand(id,workspace_id,name,locale,created_ms,updated_ms) VALUES(?,?,?,?,?,?)",
                                      "ssssII", out_brand_id, s->id, name, locale, now, now));
    if (rc) rc = bb_stg_map(s->db, rc, err, "create brand");
    if (!rc) rc = bb_stg_bridge_brand_create(s, out_brand_id, name, locale, err);   /* schema 5: entity revision (+op when linked) */
    rc = bb_stg_wend(s, rc, err);
    if (rc) out_brand_id[0] = 0;
    return rc;
}

int bbf_scope_for(bbf_store *s, const char *brand_id, bbf_scope *out, bbf_error *err) {
    bbf_scope sc;
    int rc;
    if (!s) return bbf_err(err, BBF_E_ARG, "storage", "NULL handle");
    if (!out || !bb_stg_valid_id(brand_id)) return bbf_err(err, BBF_E_ARG, "storage", "invalid brand id");
    memset(&sc, 0, sizeof sc);
    bbf_strlcpy(sc.workspace_id, s->id, sizeof sc.workspace_id);
    bbf_strlcpy(sc.brand_id, brand_id, sizeof sc.brand_id);
    rc = bb_stg_check_scope(s, &sc, err);
    if (rc) return rc == BBF_E_FORBIDDEN ? bbf_err(err, BBF_E_NOT_FOUND, "storage", "brand not found in this workspace") : rc;
    *out = sc;
    return BBF_OK;
}

/* ---------------------------------------------------------------- workspace-scope settings */
char *bbf_ws_setting_get(bbf_store *s, const char *key, const char *def) {
    char *v;
    if (!s || !key || s->schema < 2) return bbf_strdup(def);
    v = bb_stg_query_json(s->db, "SELECT v FROM workspace_setting WHERE k=?", "s", key);
    return v ? v : bbf_strdup(def);
}

int bbf_ws_setting_set(bbf_store *s, const char *key, const char *value, bbf_error *err) {
    int rc;
    if (!s) return bbf_err(err, BBF_E_ARG, "storage", "NULL handle");
    if (!key || !key[0] || strlen(key) > 128 || !value) return bbf_err(err, BBF_E_ARG, "storage", "invalid setting");
    /* PH03-W02-I02-R01 B-2: the authority namespace is managed only by storage's trusted authority entry points
     * (bb_store_set_authority, bb_stg_authority_on_link, bb_store_authority_reclaim_local), never by a caller's setting */
    if (bb_stg_setting_reserved(key)) return bbf_err(err, BBF_E_FORBIDDEN, "storage", "reserved_setting: %s is managed by storage", key);
    rc = bb_stg_wbegin(s, err);
    if (rc) return rc;
    rc = bb_stg_step_done(bb_stg_prep(s->db, "INSERT INTO workspace_setting VALUES(?,?,?) ON CONFLICT(k) DO UPDATE SET v=excluded.v,"
                                             " updated_ms=excluded.updated_ms", "ssI", key, value, bbf_unix_ms()));
    if (rc) rc = bb_stg_map(s->db, rc, err, "workspace setting");
    return bb_stg_wend(s, rc, err);
}
