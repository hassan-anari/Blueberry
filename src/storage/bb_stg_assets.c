/* C-STORAGE external asset registry: fingerprint (size, mtime, SHA-256) of user media that stays OUTSIDE the database,
 * explicit ok/stale/missing/mismatch status, checksum-verified relink with append-only history.
 * Storage never deletes, moves or writes user files: it only stats and reads them.
 * Provenance: media_asset fingerprint idea from PR #9 src/core/bbf_project.c (fp/sha256 columns) @ e078bf7; status
 * model, relink and history are new for Phase 02 (C2).
 * Path policy (v1.1.0 F-18.2): every asset path must pass bbf_path_is_local() (no UNC, device, NT namespace, mapped or
 * remote drive, no link resolving to a share or an unsupported reparse point) else BBF_E_FORBIDDEN and nothing is
 * recorded or changed. The check is repeated immediately before EVERY file access (stat and hash) in register, check
 * (deep and quick: a stat of a UNC path already reaches SMB) and relink, so a path that later becomes remote is refused
 * at use and never followed. Storage never creates, writes, moves or deletes the file. */
#include "bb_stg_internal.h"
#include "bb_storage_sync.h"
#include <string.h>

static int asset_kind_ok(const char *k) {
    size_t i, n = k ? strlen(k) : 0;
    if (n < 1 || n > 40) return 0;
    for (i = 0; i < n; i++) if (!((k[i] >= 'a' && k[i] <= 'z') || (k[i] >= '0' && k[i] <= '9') || k[i] == '_' || k[i] == '-')) return 0;
    return 1;
}

/* immediately before touching `path` on disk */
static int local_ok(const char *path, const char *what, bbf_error *err) {
    bbf_error pe;
    int rc;
    memset(&pe, 0, sizeof pe);
    rc = bbf_path_is_local(path, &pe);
    if (rc == BBF_OK) return BBF_OK;
    return bbf_err(err, rc == BBF_E_ARG ? BBF_E_ARG : BBF_E_FORBIDDEN, "storage", "%s refused: not a local path (%s)", what,
                   pe.message[0] ? pe.message : bbf_status_name(rc));
}

static int event(bbf_store *s, const bbf_scope *sc, const char *id, const char *ev, const char *op, const char *np, const char *os,
                 const char *ns, const char *status, bbf_error *err) {
    int rc = bb_stg_step_done(bb_stg_prep(s->db, "INSERT INTO asset_event(asset_id,workspace_id,brand_id,event,old_path,new_path,old_sha256,"
                                                 "new_sha256,status,at_ms) VALUES(?,?,?,?,?,?,?,?,?,?)", "sssssssssI", id, sc->workspace_id,
                                          sc->brand_id, ev, op, np, os, ns, status, bbf_unix_ms()));
    return rc ? bb_stg_map(s->db, rc, err, "asset history") : BBF_OK;
}

int bbf_asset_register(bbf_store *s, const bbf_scope *sc, const char *content_id, const char *kind, const char *path, char out_id[37],
                      bbf_error *err) {
    char sha[65];
    uint64_t size = 0, hashed = 0;
    int64_t mtime = 0, now = bbf_unix_ms();
    int rc;
    if (out_id) out_id[0] = 0;
    rc = bb_stg_check_scope(s, sc, err);
    if (rc) return rc;
    if (s->schema < 2) return bbf_err(err, BBF_E_STATE, "storage", "asset registry requires schema 2");
    if (!out_id || !asset_kind_ok(kind) || !path || !path[0] || strlen(path) > 4096 || (content_id && !bb_stg_valid_id(content_id)))
        return bbf_err(err, BBF_E_ARG, "storage", "invalid asset registration");
    if ((rc = local_ok(path, "asset registration", err)) != BBF_OK) return rc;
    rc = bb_stg_stat(path, &size, &mtime);
    if (rc) return bbf_err(err, rc, "storage", "asset file is not accessible");
    if ((rc = local_ok(path, "asset registration", err)) != BBF_OK) return rc;
    rc = bb_stg_sha256_file(path, sha, &hashed);
    if (rc) return bbf_err(err, rc, "storage", "cannot fingerprint asset");
    if (hashed != size) return bbf_err(err, BBF_E_STATE, "storage", "asset changed while it was being fingerprinted");
    rc = bb_stg_wbegin(s, err);
    if (rc) return rc;
    if (content_id) {
        /* PH07-PUB-I02 QA-B2: registration of a content item's file is idempotent. The SAME file (scope, content item,
         * kind, path as given, SHA-256 just computed) answers the id of its existing record, unless that record's asset
         * entity was deleted (ids are never reused: a new record is made). This is also how a record left without its
         * entity by an interrupted pre-I02 attach is adopted on the next attach of that file: never deleted, never
         * duplicated. A NULL content id keeps the v1.1.0 behaviour (a new record per call). */
        char *had = bb_stg_query_json(s->db, s->schema >= BB_STG_SCHEMA_SYNC
            ? "SELECT a.id FROM asset a WHERE a.workspace_id=?1 AND a.brand_id=?2 AND a.content_id=?3 AND a.kind=?4 AND a.path=?5 AND a.sha256=?6"
              " AND NOT EXISTS (SELECT 1 FROM entity_head e WHERE e.kind='asset' AND e.id=a.id AND e.deleted_ms IS NOT NULL) ORDER BY a.created_ms, a.id LIMIT 1"
            : "SELECT a.id FROM asset a WHERE a.workspace_id=?1 AND a.brand_id=?2 AND a.content_id=?3 AND a.kind=?4 AND a.path=?5 AND a.sha256=?6"
              " ORDER BY a.created_ms, a.id LIMIT 1",
            "ssssss", sc->workspace_id, sc->brand_id, content_id, kind, path, sha);
        if (had && bb_stg_valid_id(had)) {
            bbf_strlcpy(out_id, had, 37);
            bbf_free(had);
            /* the content was just proven identical: re-baseline size/mtime exactly as a deep OK check does */
            rc = bb_stg_step_done(bb_stg_prep(s->db, "UPDATE asset SET status='ok', verified_ms=?, updated_ms=?, size=?, mtime_ms=? WHERE id=?"
                                                     " AND (status<>'ok' OR size<>? OR mtime_ms<>?)", "IIIIsII", now, now, (int64_t)size, mtime, out_id,
                                              (int64_t)size, mtime));
            if (rc) rc = bb_stg_map(s->db, rc, err, "register asset");
            else if (sqlite3_changes(s->db) == 1) rc = event(s, sc, out_id, "verify", path, path, sha, sha, "ok", err);
            rc = bb_stg_wend(s, rc, err);
            if (rc) out_id[0] = 0;
            return rc;
        }
        bbf_free(had);
    }
    if (bb_stg_uuid(out_id)) return bb_stg_wend(s, bbf_err(err, BBF_E_INTERNAL, "storage", "no OS randomness for ids"), err);
    rc = bb_stg_step_done(bb_stg_prep(s->db, "INSERT INTO asset(id,workspace_id,brand_id,content_id,kind,path,size,mtime_ms,sha256,status,"
                                             "created_ms,updated_ms,verified_ms) VALUES(?,?,?,?,?,?,?,?,?,'ok',?,?,?)", "ssssssIIsIII",
                                      out_id, sc->workspace_id, sc->brand_id, content_id, kind, path, (int64_t)size, mtime, sha, now, now, now));
    if (rc) rc = bb_stg_map(s->db, rc, err, "register asset");   /* FK -> FORBIDDEN for a content item of another brand */
    if (!rc) rc = event(s, sc, out_id, "register", NULL, path, NULL, sha, "ok", err);
    rc = bb_stg_wend(s, rc, err);
    if (rc) out_id[0] = 0;
    return rc;
}

typedef struct asset_row { char path[4100], sha[65], status[16]; int64_t size, mtime; } asset_row;
static int load(bbf_store *s, const bbf_scope *sc, const char *id, asset_row *r, bbf_error *err) {
    sqlite3_stmt *st;
    int found = 0;
    if (!bb_stg_valid_id(id)) return bbf_err(err, BBF_E_ARG, "storage", "invalid asset id");
    st = bb_stg_prep(s->db, "SELECT path, sha256, status, size, mtime_ms FROM asset WHERE id=? AND workspace_id=? AND brand_id=?",
                     "sss", id, sc->workspace_id, sc->brand_id);
    if (st && sqlite3_step(st) == SQLITE_ROW) {
        found = 1;
        bbf_strlcpy(r->path, bb_stg_col(st, 0), sizeof r->path);
        bbf_strlcpy(r->sha, bb_stg_col(st, 1), sizeof r->sha);
        bbf_strlcpy(r->status, bb_stg_col(st, 2), sizeof r->status);
        r->size = sqlite3_column_int64(st, 3);
        r->mtime = sqlite3_column_int64(st, 4);
    }
    sqlite3_finalize(st);
    return found ? BBF_OK : bbf_err(err, BBF_E_NOT_FOUND, "storage", "asset not found in this scope");
}

int bbf_asset_check(bbf_store *s, const bbf_scope *sc, const char *asset_id, int deep, char out_status[16], bbf_error *err) {
    asset_row r;
    uint64_t size = 0;
    int64_t mtime = 0;
    const char *st = BBF_ASSET_OK;
    int rc = bb_stg_check_scope(s, sc, err), fs;
    if (rc) return rc;
    if (!out_status) return bbf_err(err, BBF_E_ARG, "storage", "out_status is required");
    rc = load(s, sc, asset_id, &r, err);
    if (rc) return rc;
    if ((rc = local_ok(r.path, "asset check", err)) != BBF_OK) return rc;   /* nothing changes: no status, no event */
    fs = bb_stg_stat(r.path, &size, &mtime);
    if (fs == BBF_E_NOT_FOUND) st = BBF_ASSET_MISSING;
    else if (fs) return bbf_err(err, fs, "storage", "cannot stat asset");
    else if (deep) {
        char sha[65];
        if ((rc = local_ok(r.path, "asset deep check", err)) != BBF_OK) return rc;
        rc = bb_stg_sha256_file(r.path, sha, NULL);
        if (rc == BBF_E_NOT_FOUND) st = BBF_ASSET_MISSING;
        else if (rc) return bbf_err(err, rc, "storage", "cannot hash asset");
        else st = strcmp(sha, r.sha) == 0 ? BBF_ASSET_OK : BBF_ASSET_MISMATCH;
    } else if (!strcmp(r.status, BBF_ASSET_MISMATCH)) {
        st = BBF_ASSET_MISMATCH;   /* a quick check never clears or softens a proven mismatch */
    } else if ((int64_t)size != r.size || mtime != r.mtime) {
        st = BBF_ASSET_STALE;
    }
    bbf_strlcpy(out_status, st, 16);
    rc = bb_stg_wbegin(s, err);
    if (rc) return rc;
    /* a deep OK re-baselines size/mtime (content proven identical); nothing else rewrites the fingerprint */
    rc = bb_stg_step_done(bb_stg_prep(s->db, "UPDATE asset SET status=?, verified_ms=?, updated_ms=?, size=CASE WHEN ?=1 THEN ? ELSE size END,"
                                             " mtime_ms=CASE WHEN ?=1 THEN ? ELSE mtime_ms END WHERE id=? AND workspace_id=? AND brand_id=?",
                                      "sIIiIiIsss", st, bbf_unix_ms(), bbf_unix_ms(), (deep && !strcmp(st, BBF_ASSET_OK)) ? 1 : 0, (int64_t)size,
                                      (deep && !strcmp(st, BBF_ASSET_OK)) ? 1 : 0, mtime, asset_id, sc->workspace_id, sc->brand_id));
    if (rc) rc = bb_stg_map(s->db, rc, err, "asset status");
    if (!rc && strcmp(r.status, st) != 0) rc = event(s, sc, asset_id, "verify", r.path, r.path, r.sha, r.sha, st, err);
    return bb_stg_wend(s, rc, err);
}

int bbf_asset_relink(bbf_store *s, const bbf_scope *sc, const char *asset_id, const char *new_path, int accept_changed, bbf_error *err) {
    asset_row r;
    char sha[65];
    uint64_t size = 0, hashed = 0;
    int64_t mtime = 0;
    int rc = bb_stg_check_scope(s, sc, err), same;
    if (rc) return rc;
    if (!new_path || !new_path[0] || strlen(new_path) > 4096) return bbf_err(err, BBF_E_ARG, "storage", "invalid path");
    rc = load(s, sc, asset_id, &r, err);
    if (rc) return rc;
    if ((rc = local_ok(new_path, "asset relink", err)) != BBF_OK) return rc;
    rc = bb_stg_stat(new_path, &size, &mtime);
    if (rc) return bbf_err(err, rc, "storage", "relink target is not accessible");
    if ((rc = local_ok(new_path, "asset relink", err)) != BBF_OK) return rc;
    rc = bb_stg_sha256_file(new_path, sha, &hashed);
    if (rc) return bbf_err(err, rc, "storage", "cannot fingerprint relink target");
    if (hashed != size) return bbf_err(err, BBF_E_STATE, "storage", "relink target changed while it was being fingerprinted");
    same = strcmp(sha, r.sha) == 0;
    if (!same && !accept_changed)
        return bbf_err(err, BBF_E_VERIFY, "storage", "relink refused: checksum differs from the recorded fingerprint");
    rc = bb_stg_wbegin(s, err);
    if (rc) return rc;
    rc = bb_stg_step_done(bb_stg_prep(s->db, "UPDATE asset SET path=?, size=?, mtime_ms=?, sha256=?, status='ok', rev=rev+1, updated_ms=?,"
                                             " verified_ms=? WHERE id=? AND workspace_id=? AND brand_id=?", "sIIsIIsss", new_path,
                                      (int64_t)size, mtime, sha, bbf_unix_ms(), bbf_unix_ms(), asset_id, sc->workspace_id, sc->brand_id));
    if (rc) rc = bb_stg_map(s->db, rc, err, "relink");
    if (!rc) rc = event(s, sc, asset_id, same ? "relink" : "relink_changed", r.path, new_path, r.sha, sha, "ok", err);
    return bb_stg_wend(s, rc, err);
}

char *bbf_asset_get_json(bbf_store *s, const bbf_scope *sc, const char *asset_id, bbf_error *err) {
    char *out;
    if (bb_stg_check_scope(s, sc, err)) return NULL;
    if (!bb_stg_valid_id(asset_id)) { bbf_err(err, BBF_E_ARG, "storage", "invalid asset id"); return NULL; }
    out = bb_stg_query_json(s->db, "SELECT json_object('id',a.id,'content_id',a.content_id,'kind',a.kind,'path',a.path,'size',a.size,"
                                   "'mtime_ms',a.mtime_ms,'sha256',a.sha256,'status',a.status,'rev',a.rev,'verified_ms',a.verified_ms,"
                                   "'history',json((SELECT json_group_array(json_object('event',event,'old_path',old_path,'new_path',new_path,"
                                   "'old_sha256',old_sha256,'new_sha256',new_sha256,'status',status,'at_ms',at_ms)) FROM"
                                   " (SELECT * FROM asset_event e WHERE e.asset_id=a.id ORDER BY seq))))"
                                   " FROM asset a WHERE a.id=? AND a.workspace_id=? AND a.brand_id=?",
                            "sss", asset_id, sc->workspace_id, sc->brand_id);
    if (!out) bbf_err(err, BBF_E_NOT_FOUND, "storage", "asset not found in this scope");
    return out;
}
