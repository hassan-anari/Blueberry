/* C-STORAGE package-version pins: content/brand/workspace/template holders reference an EXACT package version.
 * D's garbage collector asks bbf_store_package_referenced() before removing a version; the answer covers every
 * workspace and fails closed when any workspace cannot be read. Pins are released, never deleted (history).
 * Provenance: content_pin table from PR #9 src/core/bbf_project.c migration v1->v2 @ e078bf7, generalised to typed
 * holders with release semantics (DEC-011: D persists through C's API, no private package DB handle).
 * Identity (v1.1.0 F-13/F-18.4): a pin names exactly one version. version must satisfy bbf_version_package_valid()
 * (canonical SemVer 2.0.0 without build metadata), else BBF_E_ARG; matching is byte-exact (BINARY collation on a STRICT
 * TEXT column, the same rule as bbf_version_identical), never precedence-equal and never a range. */
#include "bb_stg_internal.h"
#include <string.h>

static int pkg_id_ok(const char *p) {
    size_t i, n = p ? strlen(p) : 0;
    if (n < 1 || n > 128) return 0;
    for (i = 0; i < n; i++) if (!((p[i] >= 'a' && p[i] <= 'z') || (p[i] >= '0' && p[i] <= '9') || p[i] == '.' || p[i] == '_' || p[i] == '-')) return 0;
    return 1;
}

int bbf_pin_add(bbf_store *s, const bbf_scope *sc, const char *holder_kind, const char *holder_id, const char *package_id,
               const char *version, char out_pin_id[37], bbf_error *err) {
    int rc;
    if (out_pin_id) out_pin_id[0] = 0;
    rc = bb_stg_check_scope(s, sc, err);
    if (rc) return rc;
    if (s->schema < 2) return bbf_err(err, BBF_E_STATE, "storage", "pins require schema 2");
    if (!out_pin_id || !holder_kind || !bb_stg_valid_id(holder_id) || !pkg_id_ok(package_id) || !bbf_version_package_valid(version))
        return bbf_err(err, BBF_E_ARG, "storage", "invalid pin (package id a-z0-9._-, canonical SemVer without build metadata)");
    if (!strcmp(holder_kind, "content")) {
        sqlite3_stmt *st = bb_stg_prep(s->db, "SELECT 1 FROM content_item WHERE id=? AND workspace_id=? AND brand_id=?", "sss",
                                       holder_id, sc->workspace_id, sc->brand_id);
        int ok = st && sqlite3_step(st) == SQLITE_ROW;
        sqlite3_finalize(st);
        if (!ok) return bbf_err(err, BBF_E_FORBIDDEN, "storage", "pin holder is not a content item of this brand");
    } else if (!strcmp(holder_kind, "brand")) {
        if (strcmp(holder_id, sc->brand_id) != 0) return bbf_err(err, BBF_E_FORBIDDEN, "storage", "pin holder is another brand");
    } else if (!strcmp(holder_kind, "workspace")) {
        if (strcmp(holder_id, sc->workspace_id) != 0) return bbf_err(err, BBF_E_FORBIDDEN, "storage", "pin holder is another workspace");
    } else if (strcmp(holder_kind, "template") != 0) {
        return bbf_err(err, BBF_E_ARG, "storage", "unknown holder kind");
    }
    if (bb_stg_uuid(out_pin_id)) return bbf_err(err, BBF_E_INTERNAL, "storage", "no OS randomness for ids");
    rc = bb_stg_wbegin(s, err);
    if (rc) return rc;
    rc = bb_stg_step_done(bb_stg_prep(s->db, "INSERT INTO package_pin(id,workspace_id,brand_id,holder_kind,holder_id,package_id,version,created_ms)"
                                             " VALUES(?,?,?,?,?,?,?,?)", "sssssssI", out_pin_id, sc->workspace_id, sc->brand_id, holder_kind,
                                      holder_id, package_id, version, bbf_unix_ms()));
    if (rc) rc = bb_stg_map(s->db, rc, err, "pin");
    rc = bb_stg_wend(s, rc, err);
    if (rc) out_pin_id[0] = 0;
    return rc;
}

int bbf_pin_release(bbf_store *s, const bbf_scope *sc, const char *pin_id, bbf_error *err) {
    int rc = bb_stg_check_scope(s, sc, err);
    if (rc) return rc;
    if (!bb_stg_valid_id(pin_id)) return bbf_err(err, BBF_E_ARG, "storage", "invalid pin id");
    rc = bb_stg_wbegin(s, err);
    if (rc) return rc;
    rc = bb_stg_step_done(bb_stg_prep(s->db, "UPDATE package_pin SET released_ms=? WHERE id=? AND workspace_id=? AND brand_id=? AND released_ms IS NULL",
                                      "Isss", bbf_unix_ms(), pin_id, sc->workspace_id, sc->brand_id));
    if (rc) rc = bb_stg_map(s->db, rc, err, "release pin");
    else if (sqlite3_changes(s->db) != 1) rc = bbf_err(err, BBF_E_NOT_FOUND, "storage", "pin not found in this scope or already released");
    return bb_stg_wend(s, rc, err);
}

char *bbf_pin_list_json(bbf_store *s, const bbf_scope *sc, bbf_error *err) {
    char *out;
    if (bb_stg_check_scope(s, sc, err)) return NULL;
    out = bb_stg_query_json(s->db, "SELECT COALESCE(json_group_array(json_object('id',id,'holder_kind',holder_kind,'holder_id',holder_id,"
                                   "'package_id',package_id,'version',version,'created_ms',created_ms,'released_ms',released_ms)),'[]')"
                                   " FROM (SELECT * FROM package_pin WHERE workspace_id=? AND brand_id=? ORDER BY created_ms, id)",
                            "ss", sc->workspace_id, sc->brand_id);
    if (!out) bbf_err(err, BBF_E_DB, "storage", "pin list failed");
    return out;
}

typedef struct ref_ctx { const bbf_store_config *cfg; const char *pkg, *ver; int count, bad; bbf_error *err; } ref_ctx;
static void ref_one(const char *name, int is_dir, void *u) {
    ref_ctx *c = (ref_ctx *)u;
    char dir[BB_STG_PATH_MAX], dbp[BB_STG_PATH_MAX];
    sqlite3 *db = NULL;
    sqlite3_stmt *st;
    int schema;
    if (!is_dir || !bb_stg_valid_id(name) || c->bad) return;
    bb_stg_lock lk;
    int lrc;
    if (bb_stg_ws_dir(c->cfg, name, dir, sizeof dir) || bb_stg_join(dbp, sizeof dbp, dir, BB_STG_DB_NAME)) { c->bad = BBF_E_ARG; return; }
    if (bb_stg_exists(dbp) != 1) { c->bad = bbf_err(c->err, BBF_E_DB, "storage", "workspace %s has no database: not safe to collect", name); return; }
    lrc = bb_stg_lock_acquire(dir, 0, &lk);   /* a restore/downgrade in progress: unknown pins, fail closed */
    if (lrc) { c->bad = bbf_err(c->err, lrc, "storage", "workspace %s is locked (%s): not safe to collect", name, bbf_status_name(lrc)); return; }
    if (bb_stg_sqlite_open(dbp, &db, SQLITE_OPEN_READONLY, NULL) != SQLITE_OK) {
        sqlite3_close(db);
        bb_stg_lock_release(&lk);
        c->bad = bbf_err(c->err, BBF_E_DB, "storage", "workspace %s unreadable: not safe to collect", name);
        return;
    }
    sqlite3_busy_timeout(db, 2000);
    schema = bb_stg_read_schema(db);
    if (schema < 0 || schema > bb_stg_latest_schema()) {
        c->bad = bbf_err(c->err, schema < 0 ? BBF_E_DB : BBF_E_INCOMPATIBLE, "storage", "workspace %s schema not readable by this build", name);
    } else if (schema >= 2) {
        st = bb_stg_prep(db, "SELECT count(*) FROM package_pin WHERE package_id=? AND version=? AND released_ms IS NULL", "ss", c->pkg, c->ver);
        if (st && sqlite3_step(st) == SQLITE_ROW) c->count += sqlite3_column_int(st, 0);
        else c->bad = bbf_err(c->err, BBF_E_DB, "storage", "pin query failed in %s", name);
        sqlite3_finalize(st);
    }
    sqlite3_close(db);
    bb_stg_lock_release(&lk);
}

int bbf_store_package_referenced(const bbf_store_config *cfg, const char *package_id, const char *version, int *count, bbf_error *err) {
    char base[BB_STG_PATH_MAX];
    ref_ctx c;
    int rc = bb_stg_cfg_ok(cfg, err);
    if (count) *count = 0;
    if (rc) return rc;
    if (!count || !pkg_id_ok(package_id) || !bbf_version_package_valid(version))
        return bbf_err(err, BBF_E_ARG, "storage", "invalid package reference query (canonical SemVer without build metadata)");
    memset(&c, 0, sizeof c);
    c.cfg = cfg; c.pkg = package_id; c.ver = version; c.err = err;
    if (bb_stg_join(base, sizeof base, cfg->user_root, "workspaces") == BBF_OK && bb_stg_exists(base) == 2) {
        rc = bb_stg_list_dir(base, ref_one, &c);
        if (rc) return bbf_err(err, rc, "storage", "cannot enumerate workspaces: not safe to collect");
    }
    if (c.bad) return c.bad;
    *count = c.count;
    return BBF_OK;
}
