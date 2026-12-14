/* C-STORAGE backup, restore and migration rollback support for D's updater.
 *
 * Policy (documented for D in the C-STORAGE handoff):
 *  - Every upgrade of an existing workspace writes a verified pre-migration backup first (bb_stg_migrate).
 *  - A downgrade is offered only when every step above the target is reversible without data loss
 *    (bb_stg_step_reversible); otherwise rollback = restore the pre-migration backup (bbf_store_rollback_plan_json
 *    names it). A downgrade also writes its own backup first.
 *  - Restore verifies integrity, workspace identity and schema compatibility of the backup BEFORE touching the live
 *    database, keeps the replaced database as a pre-restore backup.
 *  - Exclusion (F-18.3): restore and downgrade take the workspace lock EXCLUSIVELY, without waiting, before touching
 *    any file, and hold it until the replacement is durable. Any bbf_store handle (this or another process) holds the
 *    lock shared, so either is BBF_E_BUSY with nothing changed. A killed holder's lock is released by the OS.
 * Crash safety of restore: the live DB is checkpointed (WAL emptied) and snapshotted; the verified copy is staged as
 * workspace.db.restoring; -wal/-shm are removed; the staged file is renamed over workspace.db. A crash at any point
 * leaves either the old database or the restored one, plus the pre-restore snapshot.
 * D11-6: before activation a pins.reconcile marker is written; the next open marks the restored unreleased pins
 * "restored" (bb_stg_recover). A crash before activation leaves the marker with the old database, whose pins are then
 * marked restored too: conservative (they stay counted and are only re-labelled). */
#include "bb_stg_internal.h"
#include <string.h>

int bbf_store_backup(bbf_store *s, const char *dest_path, bbf_error *err) {
    if (!s) return bbf_err(err, BBF_E_ARG, "storage", "NULL handle");
    if (!dest_path || !dest_path[0]) return bbf_err(err, BBF_E_ARG, "storage", "destination required");
    if (bb_stg_exists(dest_path)) return bbf_err(err, BBF_E_STATE, "storage", "backup destination already exists");
    if (s->tx_depth) return bbf_err(err, BBF_E_STATE, "storage", "finish the open transaction before a backup");
    return bb_stg_backup_raw(s->db, dest_path, err);
}

static int verify_backup(const char *path, const char *ws_id, int *schema, bbf_error *err) {
    sqlite3 *db = NULL;
    sqlite3_stmt *st;
    int ok = 0, n = 0;
    if (bb_stg_exists(path) != 1) return bbf_err(err, BBF_E_NOT_FOUND, "storage", "backup not found");
    if (bb_stg_sqlite_open(path, &db, SQLITE_OPEN_READONLY, NULL) != SQLITE_OK) {
        sqlite3_close(db);
        return bbf_err(err, BBF_E_VERIFY, "storage", "backup cannot be opened");
    }
    st = bb_stg_prep(db, "PRAGMA integrity_check", "");
    if (st && sqlite3_step(st) == SQLITE_ROW) ok = strcmp(bb_stg_col(st, 0), "ok") == 0;
    sqlite3_finalize(st);
    if (!ok) { sqlite3_close(db); return bbf_err(err, BBF_E_VERIFY, "storage", "backup failed integrity check"); }
    *schema = bb_stg_read_schema(db);
    if (*schema <= 0) { sqlite3_close(db); return bbf_err(err, BBF_E_VERIFY, "storage", "backup is not a Blueberry workspace"); }
    if (*schema > bb_stg_latest_schema()) { sqlite3_close(db); return bbf_err(err, BBF_E_INCOMPATIBLE, "storage", "backup schema %d is newer than this build", *schema); }
    st = bb_stg_prep(db, "SELECT count(*) FROM workspace WHERE id=?", "s", ws_id);
    if (st && sqlite3_step(st) == SQLITE_ROW) n = sqlite3_column_int(st, 0);
    sqlite3_finalize(st);
    sqlite3_close(db);
    if (n != 1) return bbf_err(err, BBF_E_VERIFY, "storage", "backup belongs to another workspace");
    return BBF_OK;
}

static int snapshot_live(const bbf_store_config *cfg, const char *ws, const char *dbp, const char *tag, char *out, size_t cap, bbf_error *err) {
    char dir[BB_STG_PATH_MAX], name[96];
    sqlite3 *db = NULL;
    int rc;
    if (!cfg->backups_root || !cfg->backups_root[0]) return bbf_err(err, BBF_E_ARG, "storage", "backups_root is required");
    if (bb_stg_join(dir, sizeof dir, cfg->backups_root, ws)) return bbf_err(err, BBF_E_ARG, "storage", "path too long");
    rc = bb_stg_mkdirs(dir);
    if (rc) return bbf_err(err, rc, "storage", "cannot create backup directory");
    snprintf(name, sizeof name, "%s-%lld.db", tag, (long long)bbf_unix_ms());
    if (bb_stg_join(out, cap, dir, name)) return bbf_err(err, BBF_E_ARG, "storage", "path too long");
    rc = bb_stg_db_open(dbp, 0, BB_STG_DEFAULT_BUSY_MS, &db, NULL);
    if (rc == BBF_OK) {
        sqlite3_exec(db, "PRAGMA wal_checkpoint(TRUNCATE)", NULL, NULL, NULL);
        rc = bb_stg_backup_raw(db, out, err);
        bb_stg_db_close(db);
        return rc;
    }
    /* the live database is unreadable (that is often why one restores): keep its raw bytes instead */
    return bb_stg_copy_file(dbp, out) == BBF_OK ? BBF_OK : bbf_err(err, BBF_E_IO, "storage", "cannot preserve the current database");
}

/* exclusive workspace lock, no wait; in-process handles also hold it shared, the registry check only names the cause */
static int exclusive(const char *dir, const char *ws, bb_stg_lock *lk, bbf_error *err) {
    int rc = bb_stg_lock_acquire(dir, 1, lk);
    if (rc == BBF_E_BUSY || (rc == BBF_OK && bb_stg_open_count(ws) > 0)) {
        bb_stg_lock_release(lk);
        return bbf_err(err, BBF_E_BUSY, "storage", "workspace %s is open (this or another process): close every handle first", ws);
    }
    if (rc) return bbf_err(err, rc, "storage", "cannot lock workspace %s", ws);
    return BBF_OK;
}

static int restore_locked(const bbf_store_config *cfg, const char *workspace_id, const char *backup_path, const char *dir,
                          const char *dbp, bbf_error *err);

int bbf_store_restore(const bbf_store_config *cfg, const char *workspace_id, const char *backup_path, bbf_error *err) {
    char dir[BB_STG_PATH_MAX], dbp[BB_STG_PATH_MAX];
    bb_stg_lock lk;
    int rc;
    rc = bb_stg_cfg_ok(cfg, err);
    if (rc) return rc;
    if (!bb_stg_valid_id(workspace_id) || !backup_path) return bbf_err(err, BBF_E_ARG, "storage", "invalid restore request");
    if (bb_stg_ws_dir(cfg, workspace_id, dir, sizeof dir) || bb_stg_join(dbp, sizeof dbp, dir, BB_STG_DB_NAME))
        return bbf_err(err, BBF_E_ARG, "storage", "path too long");
    rc = bb_stg_mkdirs(dir);   /* restoring a workspace whose directory was lost is allowed */
    if (rc) return bbf_err(err, rc, "storage", "cannot create workspace directory");
    rc = exclusive(dir, workspace_id, &lk, err);
    if (rc) return rc;
    rc = restore_locked(cfg, workspace_id, backup_path, dir, dbp, err);
    bb_stg_lock_release(&lk);
    return rc;
}

static int restore_locked(const bbf_store_config *cfg, const char *workspace_id, const char *backup_path, const char *dir,
                          const char *dbp, bbf_error *err) {
    char staged[BB_STG_PATH_MAX + 16], p[BB_STG_PATH_MAX + 8], keep[BB_STG_PATH_MAX];
    int rc, schema = 0;
    rc = verify_backup(backup_path, workspace_id, &schema, err);
    if (rc) return rc;
    if (bb_stg_exists(dbp) == 1) {
        rc = snapshot_live(cfg, workspace_id, dbp, "pre-restore", keep, sizeof keep, err);
        if (rc) return rc;
    }
    snprintf(staged, sizeof staged, "%s.restoring", dbp);
    rc = bb_stg_copy_file(backup_path, staged);
    if (rc) { bb_stg_remove(staged); return bbf_err(err, rc, "storage", rc == BBF_E_DISK_FULL ? "disk full while staging the restore" : "cannot stage restore"); }
    {   /* PH03-W02-I02-R01 B-2: a backup carries the authority of the time it was taken; a restored copy never revives it
         * (a revoked or downgraded role, an earlier clock high-water mark). Linked: unknown until the next /me; unlinked:
         * local owner again only with a new consent. Nothing else in the staged copy changes. */
        sqlite3 *db = NULL;
        bbf_error e2;
        memset(&e2, 0, sizeof e2);
        if (schema >= 5) {
            rc = bb_stg_db_open(staged, 0, BB_STG_DEFAULT_BUSY_MS, &db, &e2);
            if (!rc && sqlite3_exec(db, "DELETE FROM workspace_setting WHERE substr(k,1,10)='authority/'", NULL, NULL, NULL) != SQLITE_OK)
                rc = BBF_E_DB;
            if (db) bb_stg_db_close(db);
            if (rc) { bb_stg_remove(staged); return bbf_err(err, rc, "storage", "cannot reset the restored authority: restore not activated"); }
        }
    }
    bbf_crash_point("storage.restore.staged");
    {   /* D11-6: the restored pins must be reconciled at the next open; durable before the restored file goes live */
        char mk[BB_STG_PATH_MAX];
        if (bb_stg_join(mk, sizeof mk, dir, BB_STG_PIN_RECONCILE) || bb_stg_write_file_atomic(mk, "1\n", 2) != BBF_OK) {
            bb_stg_remove(staged);
            return bbf_err(err, BBF_E_IO, "storage", "cannot record pin reconciliation: restore not activated");
        }
    }
    snprintf(p, sizeof p, "%s-wal", dbp); bb_stg_remove(p);
    snprintf(p, sizeof p, "%s-shm", dbp); bb_stg_remove(p);
    rc = bb_stg_rename(staged, dbp);
    if (rc) return bbf_err(err, rc, "storage", "cannot activate restored database");
    return BBF_OK;
}

typedef struct find_ctx { int to, from_max; char best[256]; int64_t best_ms; } find_ctx;
static void find_backup(const char *name, int is_dir, void *u) {
    find_ctx *c = (find_ctx *)u;
    int from = 0, to = 0;
    long long ms = 0;
    if (is_dir) return;
    if (sscanf(name, "pre-migration-v%d-to-v%d-%lld.db", &from, &to, &ms) == 3 && to == c->to && from <= c->from_max && ms > c->best_ms) {
        c->best_ms = ms;
        bbf_strlcpy(c->best, name, sizeof c->best);
    }
}

char *bbf_store_rollback_plan_json(const bbf_store_config *cfg, const char *workspace_id, int target_version, bbf_error *err) {
    char dir[BB_STG_PATH_MAX], dbp[BB_STG_PATH_MAX], bdir[BB_STG_PATH_MAX], bpath[BB_STG_PATH_MAX];
    sqlite3 *db = NULL;
    int cur, v, reversible = 1;
    bb_stg_buf b;
    find_ctx fc;
    if (bb_stg_cfg_ok(cfg, err)) return NULL;
    if (!bb_stg_valid_id(workspace_id) || target_version < 0) { bbf_err(err, BBF_E_ARG, "storage", "invalid rollback request"); return NULL; }
    if (bb_stg_ws_dir(cfg, workspace_id, dir, sizeof dir) || bb_stg_join(dbp, sizeof dbp, dir, BB_STG_DB_NAME)) { bbf_err(err, BBF_E_ARG, "storage", "path too long"); return NULL; }
    if (bb_stg_db_open(dbp, 0, BB_STG_DEFAULT_BUSY_MS, &db, err)) return NULL;
    cur = bb_stg_read_schema(db);
    if (cur < 0) { bb_stg_db_close(db); bbf_err(err, BBF_E_FORMAT, "storage", "unreadable schema"); return NULL; }
    memset(&b, 0, sizeof b);
    bb_stg_buf_fmt(&b, "{\"current\":%d,\"target\":%d,\"steps\":[", cur, target_version);
    for (v = cur; v > target_version; v--) {
        char why[256];
        int r = bb_stg_step_reversible(db, v, why, sizeof why);
        reversible &= r;
        bb_stg_buf_fmt(&b, "%s{\"version\":%d,\"reversible\":%s,\"reason\":", v == cur ? "" : ",", v, r ? "true" : "false");
        bb_stg_buf_json_str(&b, why);
        bb_stg_buf_add(&b, "}");
    }
    bb_stg_db_close(db);
    memset(&fc, 0, sizeof fc);
    fc.to = cur; fc.from_max = target_version;
    bpath[0] = 0;
    if (cfg->backups_root && cfg->backups_root[0] && bb_stg_join(bdir, sizeof bdir, cfg->backups_root, workspace_id) == BBF_OK &&
        bb_stg_exists(bdir) == 2) {
        bb_stg_list_dir(bdir, find_backup, &fc);
        if (fc.best[0]) bb_stg_join(bpath, sizeof bpath, bdir, fc.best);
    }
    bb_stg_buf_fmt(&b, "],\"reversible\":%s,\"backup\":", (cur <= target_version || reversible) ? "true" : "false");
    bb_stg_buf_json_str(&b, bpath);
    bb_stg_buf_add(&b, "}");
    return bb_stg_buf_take(&b);
}

static int downgrade_locked(const bbf_store_config *cfg, const char *workspace_id, int target_version, const char *dbp, bbf_error *err);

int bbf_store_downgrade(const bbf_store_config *cfg, const char *workspace_id, int target_version, bbf_error *err) {
    char dir[BB_STG_PATH_MAX], dbp[BB_STG_PATH_MAX];
    bb_stg_lock lk;
    int rc;
    rc = bb_stg_cfg_ok(cfg, err);
    if (rc) return rc;
    if (!bb_stg_valid_id(workspace_id) || target_version < 0) return bbf_err(err, BBF_E_ARG, "storage", "invalid downgrade request");
    if (bb_stg_ws_dir(cfg, workspace_id, dir, sizeof dir) || bb_stg_join(dbp, sizeof dbp, dir, BB_STG_DB_NAME))
        return bbf_err(err, BBF_E_ARG, "storage", "path too long");
    if (bb_stg_exists(dbp) != 1) return bbf_err(err, BBF_E_NOT_FOUND, "storage", "workspace %s not found", workspace_id);
    rc = exclusive(dir, workspace_id, &lk, err);   /* before any read: a held workspace is BUSY, never "unsupported" */
    if (rc) return rc;
    rc = downgrade_locked(cfg, workspace_id, target_version, dbp, err);
    bb_stg_lock_release(&lk);
    return rc;
}

static int downgrade_locked(const bbf_store_config *cfg, const char *workspace_id, int target_version, const char *dbp, bbf_error *err) {
    char keep[BB_STG_PATH_MAX], why[256];
    sqlite3 *db = NULL;
    int rc, cur, v;
    rc = bb_stg_db_open(dbp, 0, BB_STG_DEFAULT_BUSY_MS, &db, err);
    if (rc) return rc;
    cur = bb_stg_read_schema(db);
    if (cur < 0) { bb_stg_db_close(db); return bbf_err(err, BBF_E_FORMAT, "storage", "unreadable schema"); }
    if (cur <= target_version) { bb_stg_db_close(db); return BBF_OK; }
    for (v = cur; v > target_version; v--) {
        if (!bb_stg_step_reversible(db, v, why, sizeof why)) { bb_stg_db_close(db); return bbf_err(err, BBF_E_UNSUPPORTED, "storage", "%s", why); }
    }
    bb_stg_db_close(db);
    rc = snapshot_live(cfg, workspace_id, dbp, "pre-downgrade", keep, sizeof keep, err);
    if (rc) return rc;
    rc = bb_stg_db_open(dbp, 0, BB_STG_DEFAULT_BUSY_MS, &db, err);
    if (rc) return rc;
    for (v = cur; v > target_version && !rc; v--) rc = bb_stg_step_down(db, v, err);
    bb_stg_db_close(db);
    return rc;
}
