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
#include "bb_stg_sync_internal.h"
#include "bb_storage_pub.h"
#include "bb_stg_policy.h"
#include "bbf/bbf_storage_sync.h"
#include <stdio.h>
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
    if (bb_stg_uuid(out_id)) return bbf_err(err, BBF_E_INTERNAL, "storage", "no OS randomness for ids");
    rc = bb_stg_wbegin(s, err);
    if (rc) return rc;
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

/* ================================================================== PH07-PUB-INT01 publication attach (bb_storage_pub.h)
 * PRIVATE (PUB-CR-02 proposal, NOT admitted). bbf_asset_register above is the admitted v1.1.0 operation, unchanged: a new
 * record per call, with or without a content id. Publication idempotency, ownership and recovery live only here. */
#ifdef BBF_FAULT_INJECTION
static char g_pub_fi[32];
static void (*g_pub_after_hash)(const char *, void *);
static void *g_pub_after_hash_u;
void bb_stg_pub_test_fail_at(const char *point) { bbf_strlcpy(g_pub_fi, point ? point : "", sizeof g_pub_fi); }
void bb_stg_pub_test_after_hash(void (*fn)(const char *, void *), void *user) { g_pub_after_hash = fn; g_pub_after_hash_u = user; }
static int pub_fi(const char *point, bbf_error *err) {
    if (!g_pub_fi[0] || strcmp(g_pub_fi, point)) return BBF_OK;
    g_pub_fi[0] = 0;   /* one shot */
    return bbf_err(err, BBF_E_IO, "storage", "fault injected at %s", point);
}
static void pub_after_hash(const char *path) { if (g_pub_after_hash) g_pub_after_hash(path, g_pub_after_hash_u); }
#else
void bb_stg_pub_test_fail_at(const char *point) { (void)point; }
void bb_stg_pub_test_after_hash(void (*fn)(const char *, void *), void *user) { (void)fn; (void)user; }
static int pub_fi(const char *point, bbf_error *err) { (void)point; (void)err; return BBF_OK; }
static void pub_after_hash(const char *path) { (void)path; }
#endif

static void owner_key(const char *ns, const char *id, char out[64]) { snprintf(out, 64, BB_STG_PUB_OWNER_NS "%s/%s", ns, id); }

int bb_stg_pub_owned(bbf_store *s, const char *asset_id) {
    char k[64], *v;
    int yes;
    if (!s || !bb_stg_valid_id(asset_id) || s->schema < 2) return 0;
    owner_key("asset", asset_id, k);
    v = bb_stg_query_json(s->db, "SELECT v FROM workspace_setting WHERE k=?", "s", k);
    yes = v != NULL;
    bbf_free(v);
    return yes;
}

static int pub_mark(bbf_store *s, const char *ns, const char *id, const char *value_json, bbf_error *err) {
    char k[64];
    int rc;
    owner_key(ns, id, k);
    rc = bb_stg_step_done(bb_stg_prep(s->db, "INSERT INTO workspace_setting VALUES(?,?,?) ON CONFLICT(k) DO UPDATE SET v=excluded.v,"
                                             " updated_ms=excluded.updated_ms", "ssI", k, value_json, bbf_unix_ms()));
    return rc ? bb_stg_map(s->db, rc, err, "publication ownership") : BBF_OK;
}
static int pub_owner_mark(bbf_store *s, const char *id, const char *content_id, const char *sha, bbf_error *err) {
    char v[200];
    snprintf(v, sizeof v, "{\"owner\":\"publication\",\"v\":1,\"content_id\":\"%s\",\"sha256\":\"%s\"}", content_id, sha);
    return pub_mark(s, "asset", id, v, err);
}

/* the content item the attach binds: live and of this scope; else the refusal */
static int pub_content_ok(bbf_store *s, const bbf_scope *sc, const char *content_id, bbf_error *err) {
    bb_stg_head h;
    int rc = BBF_OK;
    bb_stg_head_load(s, "content_item", content_id, &h);
    if (!h.found || strcmp(h.workspace_id, sc->workspace_id)) rc = bbf_err(err, BBF_E_NOT_FOUND, "storage", "publication_content_missing: no such content item");
    else if (strcmp(h.brand_id, sc->brand_id)) rc = bbf_err(err, BBF_E_FORBIDDEN, "storage", "publication_content_scope: the content item belongs to another brand");
    else if (h.deleted) rc = bbf_err(err, BBF_E_STATE, "storage", "publication_content_deleted: the content item is deleted");
    bb_stg_head_free(&h);
    return rc;
}

typedef struct pub_snap { uint64_t size; int64_t mtime; char sha[65]; } pub_snap;

/* stat, hash, stat again: OUTSIDE any write lock. BBF_E_STATE when the file moved under the hash */
static int pub_fingerprint(const char *path, pub_snap *o, bbf_error *err) {
    uint64_t size2 = 0, hashed = 0;
    int64_t mtime2 = 0;
    int rc;
    if ((rc = local_ok(path, "publication attach", err)) != BBF_OK) return rc;
    if ((rc = bb_stg_stat(path, &o->size, &o->mtime))) return bbf_err(err, rc, "storage", "asset file is not accessible");
    if ((rc = local_ok(path, "publication attach", err)) != BBF_OK) return rc;
    if ((rc = bb_stg_sha256_file(path, o->sha, &hashed))) return bbf_err(err, rc, "storage", "cannot fingerprint asset");
    if ((rc = bb_stg_stat(path, &size2, &mtime2))) return bbf_err(err, rc, "storage", "asset file is not accessible");
    if (hashed != o->size || size2 != o->size || mtime2 != o->mtime)
        return bbf_err(err, BBF_E_STATE, "storage", "asset_changed: the file changed while it was being fingerprinted");
    pub_after_hash(path);
    return BBF_OK;
}

static int entity_of(bbf_store *s, const char *id, int *deleted, char content[37], char sha[65]) {
    bb_stg_head h;
    int found;
    content[0] = sha[0] = 0;
    bb_stg_head_load(s, "asset", id, &h);
    found = h.found;
    *deleted = h.deleted;
    if (h.found && h.data) {
        char *c = bb_stg_query_json(s->db, "SELECT json_extract(?1,'$.content_id')", "s", h.data);
        char *x = bb_stg_query_json(s->db, "SELECT json_extract(?1,'$.sha256')", "s", h.data);
        if (c) bbf_strlcpy(content, c, 37);
        if (x) bbf_strlcpy(sha, x, 65);
        bbf_free(c);
        bbf_free(x);
    }
    bb_stg_head_free(&h);
    return found;
}

/* one attempt inside the short write transaction (the caller holds it) */
static int pub_attach_tx(bbf_store *s, const bbf_scope *sc, const char *content_id, const char *kind, const char *path,
                         const char *display_name, const char *mime, const pub_snap *f, char out_id[37], int *existing,
                         bbf_error *err) {
    uint64_t size = 0;
    int64_t mtime = 0, now = bbf_unix_ms();
    char *had, ec[37], es[65];
    int rc, edel = 0;
    if ((rc = pub_content_ok(s, sc, content_id, err))) return rc;
    /* identity re-verified under the lock: the bytes hashed are the bytes registered */
    if ((rc = local_ok(path, "publication attach", err)) != BBF_OK) return rc;
    if (bb_stg_stat(path, &size, &mtime) || size != f->size || mtime != f->mtime)
        return bbf_err(err, BBF_E_STATE, "storage", "asset_changed: the file changed after it was fingerprinted");
    /* (a) the same file of this content, already publication-owned, entity live: its id, nothing new */
    had = bb_stg_query_json(s->db,
        "SELECT a.id FROM asset a JOIN workspace_setting m ON m.k='" BB_STG_PUB_OWNER_NS "asset/'||a.id"
        " WHERE a.workspace_id=?1 AND a.brand_id=?2 AND a.content_id=?3 AND a.kind=?4 AND a.path=?5 AND a.sha256=?6"
        " AND EXISTS (SELECT 1 FROM entity_head e WHERE e.kind='asset' AND e.id=a.id AND e.deleted_ms IS NULL)"
        " ORDER BY a.created_ms, a.id LIMIT 1", "ssssss", sc->workspace_id, sc->brand_id, content_id, kind, path, f->sha);
    if (had && bb_stg_valid_id(had)) {
        bbf_strlcpy(out_id, had, 37);
        bbf_free(had);
        if (!entity_of(s, out_id, &edel, ec, es) || edel || strcmp(ec, content_id) || strcmp(es, f->sha))
            return bbf_err(err, BBF_E_CONFLICT, "storage", "publication_asset_binding: the asset with this id is not this file of this content");
        rc = bb_stg_step_done(bb_stg_prep(s->db, "UPDATE asset SET status='ok', verified_ms=?, updated_ms=?, size=?, mtime_ms=? WHERE id=?"
                                                 " AND (status<>'ok' OR size<>? OR mtime_ms<>?)", "IIIIsII", now, now, (int64_t)f->size,
                                          f->mtime, out_id, (int64_t)f->size, f->mtime));
        if (rc) return bb_stg_map(s->db, rc, err, "publication attach");
        if (sqlite3_changes(s->db) == 1) rc = event(s, sc, out_id, "verify", path, path, f->sha, f->sha, "ok", err);
        *existing = 1;
        return rc;
    }
    bbf_free(had);
    /* (b) a NEW record, always. An UNMARKED row of the same file (an admitted bbf_asset_register row or a pre-I02
     * orphan) is never adopted: nothing proves it is publication's, and an admitted caller's id must never gain a
     * local-only entity. That row, its events and its sync state stay exactly as they are. */
    if (bb_stg_uuid(out_id)) rc = bbf_err(err, BBF_E_INTERNAL, "storage", "no OS randomness for ids");
    else {
        rc = bb_stg_step_done(bb_stg_prep(s->db, "INSERT INTO asset(id,workspace_id,brand_id,content_id,kind,path,size,mtime_ms,sha256,status,"
                                                 "created_ms,updated_ms,verified_ms) VALUES(?,?,?,?,?,?,?,?,?,'ok',?,?,?)", "ssssssIIsIII",
                                          out_id, sc->workspace_id, sc->brand_id, content_id, kind, path, (int64_t)f->size, f->mtime,
                                          f->sha, now, now, now));
        if (rc) rc = bb_stg_map(s->db, rc, err, "register asset");
        if (!rc) rc = event(s, sc, out_id, "register", NULL, path, NULL, f->sha, "ok", err);
    }
    if (!rc) { bbf_crash_point("pub.attach.after_register"); rc = pub_fi("after_register", err); }
    /* the ownership marker first, so the canonical write policy classifies the entity as publication-local */
    if (!rc) rc = pub_owner_mark(s, out_id, content_id, f->sha, err);
    if (!rc) {
        char *data = bb_stg_query_json(s->db, "SELECT json_object('content_id',?1,'kind',?2,'display_name',?3,'sha256',?4,'size',?5,"
                                              "'mime',?6,'media_info',json('null'),'object_id',json('null'))", "ssssIs",
                                       content_id, kind, display_name, f->sha, (int64_t)f->size, mime);
        char nid[37], op[37];
        bbf_rev_ref ref;
        if (!data) rc = bbf_err(err, BBF_E_INTERNAL, "storage", "asset serialisation");
        else {
            BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
            rc = bbf_entity_create(s, sc, "asset", out_id, data, nid, &ref, op, err);
        }
        bbf_free(data);
    }
    if (!rc) { bbf_crash_point("pub.attach.after_entity"); rc = pub_fi("after_entity", err); }
    if (!rc) rc = pub_fi("before_commit", err);
    return rc;
}

int bb_stg_pub_attach(bbf_store *s, const bbf_scope *sc, const char *content_id, const char *kind, const char *path,
                      const char *display_name, const char *mime, char out_id[37], int *out_existing, bbf_error *err) {
    pub_snap f;
    int rc = BBF_OK, tries, existing = 0;
    if (out_id) out_id[0] = 0;
    if (out_existing) *out_existing = 0;
    if (!s) return bbf_err(err, BBF_E_ARG, "storage", "NULL handle");
    if ((rc = bb_stg_check_scope(s, sc, err))) return rc;
    if (s->schema < BB_STG_SCHEMA_SYNC) return bbf_err(err, BBF_E_STATE, "storage", "publication attach requires schema 5");
    if (!out_id || !bb_stg_valid_id(content_id) || !kind || (strcmp(kind, "video") && strcmp(kind, "image")) || !path || !path[0] ||
        strlen(path) > 4096 || !display_name || !display_name[0])
        return bbf_err(err, BBF_E_ARG, "storage", "invalid publication attach");
    /* refused before any file is read: an unknown, foreign or deleted content item */
    if ((rc = pub_content_ok(s, sc, content_id, err))) return rc;
    for (tries = 0; tries < BB_STG_PUB_ATTACH_TRIES; tries++) {
        memset(&f, 0, sizeof f);
        existing = 0;
        rc = pub_fingerprint(path, &f, err);                     /* outside the workspace write lock */
        if (rc == BBF_OK) {
            if ((rc = bb_stg_wbegin(s, err))) return rc;           /* the short transaction */
            rc = pub_attach_tx(s, sc, content_id, kind, path, display_name, mime, &f, out_id, &existing, err);
            rc = bb_stg_wend(s, rc, err);
        }
        if (rc != BBF_E_STATE || !err || !strstr(err->message, "asset_changed")) break;
    }
    if (rc) { out_id[0] = 0; return rc; }
    if (out_existing) *out_existing = existing;
    return BBF_OK;
}

/* ------------------------------------------------------------------ recovery of pre-I02 rows (bounded, on demand) */
int bb_stg_pub_recovery_scan(bbf_store *s, const bbf_scope *sc, int max_rows, int *out_examined, bbf_error *err) {
    struct cand { char id[37], content[37], path[4100], sha[65]; int64_t size, mtime; const char *state; } *c;
    sqlite3_stmt *st;
    int n = 0, i, rc;
    if (out_examined) *out_examined = 0;
    if (!s) return bbf_err(err, BBF_E_ARG, "storage", "NULL handle");
    if ((rc = bb_stg_check_scope(s, sc, err))) return rc;
    if (max_rows < 1 || max_rows > 256) return bbf_err(err, BBF_E_ARG, "storage", "recovery scan: 1..256 rows");
    if (s->schema < BB_STG_SCHEMA_SYNC) return BBF_OK;
    c = (struct cand *)bbf_alloc(sizeof *c * (size_t)max_rows);
    if (!c) return bbf_err(err, BBF_E_INTERNAL, "storage", "recovery scan: out of memory");
    memset(c, 0, sizeof *c * (size_t)max_rows);
    st = bb_stg_prep(s->db, "SELECT a.id, a.content_id, a.path, a.sha256, a.size, a.mtime_ms FROM asset a"
                            " WHERE a.workspace_id=?1 AND a.brand_id=?2 AND a.content_id IS NOT NULL AND a.kind IN ('video','image')"
                            " AND NOT EXISTS (SELECT 1 FROM workspace_setting m WHERE m.k IN ('" BB_STG_PUB_OWNER_NS "asset/'||a.id,"
                            " '" BB_STG_PUB_OWNER_NS "recovery/'||a.id)) ORDER BY a.created_ms, a.id LIMIT ?3",
                     "ssi", sc->workspace_id, sc->brand_id, max_rows);
    while (st && n < max_rows && sqlite3_step(st) == SQLITE_ROW) {
        bbf_strlcpy(c[n].id, bb_stg_col(st, 0), sizeof c[n].id);
        bbf_strlcpy(c[n].content, bb_stg_col(st, 1), sizeof c[n].content);
        bbf_strlcpy(c[n].path, bb_stg_col(st, 2), sizeof c[n].path);
        bbf_strlcpy(c[n].sha, bb_stg_col(st, 3), sizeof c[n].sha);
        c[n].size = sqlite3_column_int64(st, 4);
        c[n].mtime = sqlite3_column_int64(st, 5);
        n++;
    }
    sqlite3_finalize(st);
    /* classify: entity facts from the database, file facts by stat only (no hashing, no write lock held) */
    for (i = 0; i < n; i++) {
        bb_stg_head h;
        bb_stg_head_load(s, "asset", c[i].id, &h);
        if (h.found) {
            /* bound to this content and file by its stored history (a tombstone keeps its earlier revisions) */
            char *ok = bb_stg_query_json(s->db, "SELECT 1 FROM entity_revision r WHERE r.kind='asset' AND r.id=?1 AND r.data IS NOT NULL"
                                                " AND json_extract(r.data,'$.content_id')=?2 AND json_extract(r.data,'$.sha256')=?3 LIMIT 1",
                                         "sss", c[i].id, c[i].content, c[i].sha);
            /* never adopted: an unmarked entity may be an admitted caller's (no stored provenance tells them apart) */
            c[i].state = h.synced_rev > 0 ? "synchronised" : ok ? "unowned" : "foreign";
            bbf_free(ok);
        } else {
            uint64_t sz = 0;
            int64_t mt = 0;
            bbf_error pe;
            memset(&pe, 0, sizeof pe);
            if (bbf_path_is_local(c[i].path, &pe) != BBF_OK || bb_stg_stat(c[i].path, &sz, &mt)) c[i].state = "unavailable";
            else c[i].state = ((int64_t)sz == c[i].size && mt == c[i].mtime) ? "recoverable" : "changed";
        }
        bb_stg_head_free(&h);
    }
    rc = BBF_OK;
    if (n > 0) {
        if ((rc = bb_stg_wbegin(s, err)) == BBF_OK) {
            for (i = 0; !rc && i < n; i++) {
                char v[96];
                snprintf(v, sizeof v, "{\"state\":\"%s\",\"checked_ms\":%lld}", c[i].state, (long long)bbf_unix_ms());
                rc = pub_mark(s, "recovery", c[i].id, v, err);   /* the private disposition only: no marker, no entity */
            }
            rc = bb_stg_wend(s, rc, err);
        }
    }
    bbf_free(c);
    if (!rc && out_examined) *out_examined = n;
    return rc;
}

char *bb_stg_pub_recovery_json(bbf_store *s, const bbf_scope *sc, bbf_error *err) {
    char *out;
    if (!s) { bbf_err(err, BBF_E_ARG, "storage", "NULL handle"); return NULL; }
    if (bb_stg_check_scope(s, sc, err)) return NULL;
    if (s->schema < 2) return bbf_strdup("[]");
    out = bb_stg_query_json(s->db,
        "SELECT COALESCE(json_group_array(json_object('asset_id',a.id,'content_id',a.content_id,'kind',a.kind,"
        " 'state',json_extract(m.v,'$.state'),'checked_ms',json_extract(m.v,'$.checked_ms'))),'[]')"
        " FROM (SELECT a.* FROM asset a WHERE a.workspace_id=?1 AND a.brand_id=?2 ORDER BY a.created_ms, a.id) a"
        " JOIN workspace_setting m ON m.k='" BB_STG_PUB_OWNER_NS "recovery/'||a.id", "ss", sc->workspace_id, sc->brand_id);
    if (!out) bbf_err(err, BBF_E_DB, "storage", "recovery list");
    return out;
}

/* ------------------------------------------------------------------ PH07-PUB-INT02 explicit legacy resolution */
static int pub_unresolved(bbf_store *s, const char *id) {
    char *v = bb_stg_query_json(s->db, "SELECT 1 FROM entity_head x WHERE x.kind='asset' AND x.id=?1 AND x.workspace_id=?2 AND "
                                       BB_STG_PUB_UNRESOLVED_SQL("x.kind", "x.id", "x.workspace_id"), "ss", id, s->id);
    int yes = v != NULL;
    bbf_free(v);
    return yes;
}
int bb_stg_pub_resolve_asset(bbf_store *s, const bbf_scope *sc, const char *asset_id, int choice, bbf_error *err) {
    bb_stg_head h;
    char cid[37], sha[65], v[300];
    int rc, found, del = 0;
    if (!s) return bbf_err(err, BBF_E_ARG, "storage", "NULL handle");
    if ((rc = bb_stg_check_scope(s, sc, err))) return rc;
    if (!bb_stg_valid_id(asset_id) || (choice != BB_STG_PUB_RESOLVE_LOCAL && choice != BB_STG_PUB_RESOLVE_SHARED))
        return bbf_err(err, BBF_E_ARG, "storage", "invalid publication asset resolution");
    if (s->schema < BB_STG_SCHEMA_SYNC) return bbf_err(err, BBF_E_STATE, "storage", "publication asset resolution requires schema 5");
    if ((rc = bb_stg_wbegin(s, err))) return rc;
    bb_stg_head_load(s, "asset", asset_id, &h);
    found = h.found && !strcmp(h.workspace_id, sc->workspace_id) && !strcmp(h.brand_id, sc->brand_id);
    bb_stg_head_free(&h);
    if (!found) rc = bbf_err(err, BBF_E_NOT_FOUND, "storage", "publication_asset_unresolved: no such asset in this scope");
    /* only an asset whose ownership storage cannot establish; a marked, resolved, acknowledged or unreferenced asset
     * keeps its classification (nothing is re-classified by this call) */
    else if (!pub_unresolved(s, asset_id))
        rc = bbf_err(err, BBF_E_STATE, "storage", "publication_asset_resolved: the asset's ownership is already established");
    else if (choice == BB_STG_PUB_RESOLVE_LOCAL) {
        char *x;
        /* it may already have left the device: an op in flight or of unknown outcome */
        x = bb_stg_query_json(s->db, "SELECT 1 FROM pending_operation WHERE entity='asset' AND entity_id=?1 AND state IN ('in_flight','unknown','succeeded')",
                              "s", asset_id);
        if (x) rc = bbf_err(err, BBF_E_STATE, "storage", "publication_asset_possibly_sent: an operation of this asset may have reached a server");
        bbf_free(x);
        /* keeping it on this device must not leave synchronisable data referencing it (it would dangle elsewhere) */
        if (!rc) {
            x = bb_stg_query_json(s->db,
                "SELECT x.kind||' '||x.id FROM entity_head x JOIN entity_revision xr ON xr.kind=x.kind AND xr.id=x.id AND xr.data IS NOT NULL"
                " JOIN" BB_STG_REF_TREE("xr.data", "rt") " WHERE x.workspace_id=?2 AND x.id<>?1 AND x.deleted_ms IS NULL AND rt.atom=?1 AND "
                BB_STG_REF_COND("xr.data", "rt") " AND NOT " BB_STG_LOCAL_ONLY_SQL("x.kind", "x.id", "x.workspace_id") " LIMIT 1",
                "ss", asset_id, s->id);
            if (x) rc = bbf_err(err, BBF_E_STATE, "storage", "publication_local_dependency: %s references the asset", x);
            bbf_free(x);
        }
        if (!rc) {
            found = entity_of(s, asset_id, &del, cid, sha);
            snprintf(v, sizeof v, "{\"owner\":\"publication\",\"v\":1,\"content_id\":\"%s\",\"sha256\":\"%s\",\"by\":\"user_resolution\"}",
                     found ? cid : "", found ? sha : "");
            rc = pub_mark(s, "asset", asset_id, v, err);
        }
    }
    if (!rc) {
        snprintf(v, sizeof v, "{\"choice\":\"%s\",\"resolved_ms\":%lld}", choice == BB_STG_PUB_RESOLVE_LOCAL ? "local" : "shared",
                 (long long)bbf_unix_ms());
        rc = pub_mark(s, "resolution", asset_id, v, err);
    }
    return bb_stg_wend(s, rc, err);
}
char *bb_stg_pub_unresolved_json(bbf_store *s, const bbf_scope *sc, bbf_error *err) {
    char *out;
    if (!s) { bbf_err(err, BBF_E_ARG, "storage", "NULL handle"); return NULL; }
    if (bb_stg_check_scope(s, sc, err)) return NULL;
    if (s->schema < BB_STG_SCHEMA_SYNC) return bbf_strdup("[]");
    out = bb_stg_query_json(s->db,
        "SELECT COALESCE(json_group_array(json_object('asset_id',x.id,'content_id',json_extract(x.data,'$.content_id'),"
        " 'display_name',json_extract(x.data,'$.display_name'),'kind',json_extract(x.data,'$.kind'),"
        " 'deleted',json(CASE WHEN x.deleted_ms IS NULL THEN 'false' ELSE 'true' END))),'[]')"
        " FROM (SELECT * FROM entity_head x WHERE x.workspace_id=?1 AND x.brand_id=?2 AND x.kind='asset' AND "
        BB_STG_PUB_UNRESOLVED_SQL("x.kind", "x.id", "x.workspace_id") " ORDER BY x.created_ms, x.id) x", "ss", sc->workspace_id, sc->brand_id);
    if (!out) bbf_err(err, BBF_E_DB, "storage", "unresolved list");
    return out;
}
