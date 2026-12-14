/* C-STORAGE canonical content item: create / get / optimistic update / tombstone, immutable revision history,
 * exact-revision approvals and typed references. Every statement binds workspace_id AND brand_id.
 * Provenance: optimistic-concurrency update and tombstones from PR #9 src/core/bbf_project.c @ e078bf7 (content
 * functions); Phase 02 keeps only identity/title/status (feature fields are Phase 03 extensions via new migrations). */
#include "bb_stg_internal.h"
#include "bb_stg_sync_internal.h"
#include "bb_stg_policy.h"
#include <string.h>

#define SNAPSHOT_SQL "json_object('id',id,'title',title,'status',status,'rev',rev,'created_ms',created_ms,'updated_ms',updated_ms,'deleted_ms',deleted_ms)"

/* NOT_FOUND when the id is absent from the workspace; FORBIDDEN when it exists under another brand */
static int locate(bbf_store *s, const bbf_scope *sc, const char *table, const char *id, bbf_error *err) {
    char sql[160];
    sqlite3_stmt *st;
    int found = 0, same = 0;
    snprintf(sql, sizeof sql, "SELECT brand_id FROM %s WHERE id=? AND workspace_id=?", table);   /* constant table names */
    st = bb_stg_prep(s->db, sql, "ss", id, sc->workspace_id);
    if (st && sqlite3_step(st) == SQLITE_ROW) { found = 1; same = strcmp(bb_stg_col(st, 0), sc->brand_id) == 0; }
    sqlite3_finalize(st);
    if (!found) return bbf_err(err, BBF_E_NOT_FOUND, "storage", "%s not found", table);
    if (!same) return bbf_err(err, BBF_E_FORBIDDEN, "storage", "%s belongs to another brand", table);
    return BBF_OK;
}

static int insert_revision(bbf_store *s, const bbf_scope *sc, const char *id, const char *op, bbf_error *err) {
    int rc = bb_stg_step_done(bb_stg_prep(s->db,
        "INSERT INTO content_revision(content_id,rev,parent_rev,workspace_id,brand_id,op,snapshot,created_ms)"
        " SELECT id, rev, CASE WHEN rev=1 THEN NULL ELSE rev-1 END, workspace_id, brand_id, ?, " SNAPSHOT_SQL ", updated_ms"
        " FROM content_item WHERE id=? AND workspace_id=? AND brand_id=?", "ssss", op, id, sc->workspace_id, sc->brand_id));
    return rc ? bb_stg_map(s->db, rc, err, "content revision") : BBF_OK;
}

int bbf_content_create(bbf_store *s, const bbf_scope *sc, const char *title, char out_id[37], int64_t *rev, bbf_error *err) {
    int rc;
    int64_t now = bbf_unix_ms();
    if (!s) return bbf_err(err, BBF_E_ARG, "storage", "NULL handle");
    if (out_id) out_id[0] = 0;
    rc = bb_stg_check_scope(s, sc, err);
    if (rc) return rc;
    if (!out_id || !title || !title[0] || strlen(title) > 500) return bbf_err(err, BBF_E_ARG, "storage", "invalid title");
    if (bb_stg_uuid(out_id)) return bbf_err(err, BBF_E_INTERNAL, "storage", "no OS randomness for ids");
    rc = bb_stg_wbegin(s, err);
    if (rc) return rc;
    rc = bb_stg_step_done(bb_stg_prep(s->db, "INSERT INTO content_item(id,workspace_id,brand_id,title,rev,created_ms,updated_ms)"
                                             " VALUES(?,?,?,?,1,?,?)", "ssssII", out_id, sc->workspace_id, sc->brand_id, title, now, now));
    if (rc) rc = bb_stg_map(s->db, rc, err, "create content");
    if (!rc) rc = insert_revision(s, sc, out_id, "create", err);
    if (!rc) rc = bb_stg_bridge_content(s, sc, out_id, "create", 1, NULL, NULL, err);   /* schema 5: entity revision (+op when linked) */
    rc = bb_stg_wend(s, rc, err);
    if (rc) { out_id[0] = 0; return rc; }
    if (rev) *rev = 1;
    return BBF_OK;
}

char *bbf_content_get_json(bbf_store *s, const bbf_scope *sc, const char *content_id, bbf_error *err) {
    char *out;
    if (!s) { bbf_err(err, BBF_E_ARG, "storage", "NULL handle"); return NULL; }
    if (bb_stg_check_scope(s, sc, err)) return NULL;
    if (!bb_stg_valid_id(content_id)) { bbf_err(err, BBF_E_ARG, "storage", "invalid content id"); return NULL; }
    out = bb_stg_query_json(s->db, "SELECT json_object('id',id,'workspace_id',workspace_id,'brand_id',brand_id,'title',title,"
                                   "'status',status,'rev',rev,'created_ms',created_ms,'updated_ms',updated_ms,'deleted_ms',deleted_ms)"
                                   " FROM content_item WHERE id=? AND workspace_id=? AND brand_id=?",
                            "sss", content_id, sc->workspace_id, sc->brand_id);
    if (!out) locate(s, sc, "content_item", content_id, err);
    return out;
}

/* patch: JSON object with only "title" and/or "status" string members; anything else is refused (no silent drop) */
static int parse_patch(bbf_store *s, const char *patch, char **title, char **status, bbf_error *err) {
    sqlite3_stmt *st;
    int ok = 0, bad = 1;
    *title = *status = NULL;
    if (!patch) return bbf_err(err, BBF_E_ARG, "storage", "patch is required");
    st = bb_stg_prep(s->db, "SELECT json_valid(?1) AND json_type(?1)='object'", "s", patch);
    if (st && sqlite3_step(st) == SQLITE_ROW) ok = sqlite3_column_int(st, 0);
    sqlite3_finalize(st);
    if (!ok) return bbf_err(err, BBF_E_FORMAT, "storage", "patch must be a JSON object");
    st = bb_stg_prep(s->db, "SELECT count(*) FROM json_each(?1) WHERE key NOT IN ('title','status') OR type <> 'text'", "s", patch);
    if (st && sqlite3_step(st) == SQLITE_ROW) bad = sqlite3_column_int(st, 0);
    sqlite3_finalize(st);
    if (bad) return bbf_err(err, BBF_E_ARG, "storage", "patch may only set string fields title, status");
    *title = bb_stg_query_json(s->db, "SELECT json_extract(?1,'$.title')", "s", patch);
    *status = bb_stg_query_json(s->db, "SELECT json_extract(?1,'$.status')", "s", patch);
    if ((*title && (!(*title)[0] || strlen(*title) > 500)) || (*status && (!(*status)[0] || strlen(*status) > 40))) {
        bbf_free(*title); bbf_free(*status); *title = *status = NULL;
        return bbf_err(err, BBF_E_ARG, "storage", "title/status length out of range");
    }
    return BBF_OK;
}

/* inside a write transaction */
static int mutate(bbf_store *s, const bbf_scope *sc, const char *id, int64_t base_rev, const char *title, const char *status,
                  int del, int64_t *new_rev, bbf_error *err) {
    int rc;
    int64_t now = bbf_unix_ms(), cur = -1, dms = 0;
    sqlite3_stmt *st = bb_stg_prep(s->db, "SELECT rev, COALESCE(deleted_ms,0) FROM content_item WHERE id=? AND workspace_id=? AND brand_id=?",
                                   "sss", id, sc->workspace_id, sc->brand_id);
    if (st && sqlite3_step(st) == SQLITE_ROW) { cur = sqlite3_column_int64(st, 0); dms = sqlite3_column_int64(st, 1); }
    sqlite3_finalize(st);
    if (cur < 0) return locate(s, sc, "content_item", id, err);
    if (dms) return bbf_err(err, BBF_E_STATE, "storage", "content item is deleted");
    if (cur != base_rev) return bbf_err(err, BBF_E_CONFLICT, "storage", "stale revision: base %lld, current %lld", (long long)base_rev, (long long)cur);
    if (del)
        rc = bb_stg_step_done(bb_stg_prep(s->db, "UPDATE content_item SET rev=rev+1, updated_ms=?, deleted_ms=? WHERE id=? AND workspace_id=?"
                                                 " AND brand_id=? AND rev=?", "IIsssI", now, now, id, sc->workspace_id, sc->brand_id, base_rev));
    else
        rc = bb_stg_step_done(bb_stg_prep(s->db, "UPDATE content_item SET title=COALESCE(?,title), status=COALESCE(?,status), rev=rev+1,"
                                                 " updated_ms=? WHERE id=? AND workspace_id=? AND brand_id=? AND rev=?",
                                          "ssIsssI", title, status, now, id, sc->workspace_id, sc->brand_id, base_rev));
    /* schema 5: a Phase 02 status is the stage when it is a ContentStage value, otherwise it is kept as legacy_status */
    if (!rc && !del && status && s->schema >= BB_STG_SCHEMA_SYNC)
        rc = bb_stg_step_done(bb_stg_prep(s->db, bb_stg_stage_valid(status)
                                              ? "UPDATE content_item SET stage=?, legacy_status=NULL WHERE id=? AND workspace_id=? AND brand_id=?"
                                              : "UPDATE content_item SET legacy_status=? WHERE id=? AND workspace_id=? AND brand_id=?",
                                          "ssss", status, id, sc->workspace_id, sc->brand_id));
    if (rc) return bb_stg_map(s->db, rc, err, "update content");
    if (sqlite3_changes(s->db) != 1) return bbf_err(err, BBF_E_CONFLICT, "storage", "concurrent modification");
    rc = insert_revision(s, sc, id, del ? "delete" : "update", err);
    if (!rc && new_rev) *new_rev = base_rev + 1;
    return rc;
}

static int update_common(bbf_store *s, const bbf_scope *sc, const char *content_id, int64_t base_rev, const char *patch_json,
                         int del, const char *op_kind, int64_t *new_rev, char out_op_id[37], bbf_error *err) {
    char *title = NULL, *status = NULL;
    int64_t r = 0;
    int rc;
    if (!s) return bbf_err(err, BBF_E_ARG, "storage", "NULL handle");
    if (out_op_id) out_op_id[0] = 0;
    rc = bb_stg_check_scope(s, sc, err);
    if (rc) return rc;
    if (!bb_stg_valid_id(content_id) || base_rev < 1) return bbf_err(err, BBF_E_ARG, "storage", "invalid content id or base revision");
    if (!del) { rc = parse_patch(s, patch_json, &title, &status, err); if (rc) return rc; }
    rc = bb_stg_wbegin(s, err);
    if (!rc) {
        rc = mutate(s, sc, content_id, base_rev, title, status, del, &r, err);
        if (!rc && op_kind) {
            bb_rev_ref ref;
            memset(&ref, 0, sizeof ref);
            bbf_crash_point("storage.atomic.after_change");
            rc = bbf_outbox_enqueue(s, sc, "content_item", content_id, r, op_kind, patch_json && !del ? patch_json : "{}", out_op_id, err);
            /* schema 5: the entity revision of the same change, and the op's revision identity when the numbers agree
             * (they differ only after a rebase; the Phase 02 op then stays a legacy row and the entity op is queued) */
            if (!rc) rc = bb_stg_bridge_content(s, sc, content_id, del ? "delete" : "update", 0, &ref, NULL, err);
            if (!rc && s->schema >= BB_STG_SCHEMA_SYNC) {
                int attached = 0;
                rc = bb_stg_step_done(bb_stg_prep(s->db,
                    "UPDATE pending_operation SET op_kind=r.op, sha256=CASE r.deleted WHEN 1 THEN NULL ELSE r.sha256 END, base_rev=r.parent_rev,"
                    " base_sha256=r.parent_sha256, changed_fields=r.changed_fields FROM entity_revision r WHERE pending_operation.op_id=?"
                    " AND pending_operation.op_kind IS NULL AND r.kind='content_item' AND r.id=pending_operation.entity_id"
                    " AND r.rev=pending_operation.entity_rev AND r.sha256=?", "ss", out_op_id, ref.sha256));
                if (rc) rc = bb_stg_map(s->db, rc, err, "outbox revision identity");
                else attached = sqlite3_changes(s->db) == 1;
                if (!rc && !attached && bb_stg_sync_active(s)) {
                    bb_stg_head h;
                    bb_stg_head_load(s, "content_item", content_id, &h);
                    if (h.found) {
                        bb_stg_rev_in ri;
                        char tmp[37];
                        memset(&ri, 0, sizeof ri);
                        ri.kind = "content_item"; ri.id = content_id; ri.op = del ? "delete" : "update"; ri.rev = h.rev;
                        ri.sha256 = h.sha256; ri.deleted = h.deleted;
                        rc = bb_stg_enqueue_rev(s, sc, &ri, h.rev - 1, NULL, tmp, err);
                    }
                    bb_stg_head_free(&h);
                }
            }
            if (!rc) bbf_crash_point("storage.atomic.after_enqueue");
        } else if (!rc) {
            rc = bb_stg_bridge_content(s, sc, content_id, del ? "delete" : "update", 1, NULL, NULL, err);
        }
        rc = bb_stg_wend(s, rc, err);
    }
    bbf_free(title);
    bbf_free(status);
    if (rc) { if (out_op_id) out_op_id[0] = 0; return rc; }
    if (new_rev) *new_rev = r;
    return BBF_OK;
}

int bbf_content_update(bbf_store *s, const bbf_scope *sc, const char *content_id, int64_t base_rev, const char *patch_json,
                       int64_t *new_rev, bbf_error *err) {
    return update_common(s, sc, content_id, base_rev, patch_json, 0, NULL, new_rev, NULL, err);
}

int bbf_content_delete(bbf_store *s, const bbf_scope *sc, const char *content_id, int64_t base_rev, bbf_error *err) {
    return update_common(s, sc, content_id, base_rev, NULL, 1, NULL, NULL, NULL, err);
}

int bbf_content_update_synced(bbf_store *s, const bbf_scope *sc, const char *content_id, int64_t base_rev, const char *patch_json,
                              const char *op_kind, int64_t *new_rev, char out_op_id[37], bbf_error *err) {
    if (!s) return bbf_err(err, BBF_E_ARG, "storage", "NULL handle");
    if (!out_op_id) return bbf_err(err, BBF_E_ARG, "storage", "out_op_id is required");
    if (s->schema < 2) return bbf_err(err, BBF_E_STATE, "storage", "outbox requires schema 2");
    return update_common(s, sc, content_id, base_rev, patch_json, 0, op_kind ? op_kind : "metadata.update", new_rev, out_op_id, err);
}

char *bbf_content_list_json(bbf_store *s, const bbf_scope *sc, int include_deleted, bbf_error *err) {
    char *out;
    if (bb_stg_check_scope(s, sc, err)) return NULL;
    out = bb_stg_query_json(s->db, "SELECT COALESCE(json_group_array(json(j)),'[]') FROM (SELECT " SNAPSHOT_SQL " AS j FROM content_item"
                                   " WHERE workspace_id=? AND brand_id=? AND (?=1 OR deleted_ms IS NULL) ORDER BY created_ms, id)",
                            "ssi", sc->workspace_id, sc->brand_id, include_deleted ? 1 : 0);
    if (!out) bbf_err(err, BBF_E_DB, "storage", "list failed");
    return out;
}

char *bbf_content_revisions_json(bbf_store *s, const bbf_scope *sc, const char *content_id, bbf_error *err) {
    if (bb_stg_check_scope(s, sc, err)) return NULL;
    if (!bb_stg_valid_id(content_id)) { bbf_err(err, BBF_E_ARG, "storage", "invalid content id"); return NULL; }
    if (locate(s, sc, "content_item", content_id, err)) return NULL;
    return bb_stg_query_json(s->db, "SELECT COALESCE(json_group_array(json_object('rev',rev,'parent_rev',parent_rev,'op',op,"
                                    "'snapshot',json(snapshot),'created_ms',created_ms)),'[]') FROM (SELECT * FROM content_revision"
                                    " WHERE content_id=? AND workspace_id=? AND brand_id=? ORDER BY rev)",
                             "sss", content_id, sc->workspace_id, sc->brand_id);
}

/* ---------------------------------------------------------------- approvals (exact revision binding) */
/* m0006 (O-2): a revision whose payload was purged takes no new approval or reference */
static int purged_rev(bbf_store *s, const char *content_id, int64_t rev) {
    sqlite3_stmt *st;
    int p = 0;
    if (s->schema < 6) return 0;
    st = bb_stg_prep(s->db, "SELECT 1 FROM content_revision_meta WHERE content_id=? AND rev=? AND payload_purged=1", "sI", content_id, rev);
    p = st && sqlite3_step(st) == SQLITE_ROW;
    sqlite3_finalize(st);
    return p;
}

/* PH03-W02-I02-R01 B-3 (OD-PL-04): a linked workspace has no server-authoritative approval until W-5. Every admitted
 * approval entry point, legacy (bbf_approval_grant/check) and 1.4.0 (bbf_approval_grant_ref/check_ref), refuses to
 * grant and never reports an approval as valid there: BBF_E_UNSUPPORTED "linked_approval_unavailable". Existing approval
 * records are kept untouched (history; bb_content_approval_state_json lists them), revocation stays available. */
static int linked_unavailable(bbf_store *s) {
#ifdef BB_STG_TEST_HOOKS
    if (s->test_linked_approval_primitives) return 0;   /* test fixtures: pre-R01 linked approval records (binding layer) */
#endif
    return s->schema >= BB_STG_SCHEMA_SYNC && bb_stg_sync_active(s);
}
#ifdef BB_STG_TEST_HOOKS
void bb_stg_test_linked_approval_primitives(bbf_store *s, int on) { if (s) s->test_linked_approval_primitives = on; }
#endif
#define LINKED_REFUSAL(err) bbf_err((err), BBF_E_UNSUPPORTED, "storage", "linked_approval_unavailable: approval of linked content needs server-authoritative approval")

int bbf_approval_grant(bbf_store *s, const bbf_scope *sc, const char *content_id, int64_t content_rev, const char *approver,
                      char out_id[37], bbf_error *err) {
    int rc;
    if (out_id) out_id[0] = 0;
    rc = bb_stg_check_scope(s, sc, err);
    if (rc) return rc;
    if (!out_id || !bb_stg_valid_id(content_id) || content_rev < 1 || !approver || !approver[0] || strlen(approver) > 200)
        return bbf_err(err, BBF_E_ARG, "storage", "invalid approval");
    rc = locate(s, sc, "content_item", content_id, err);
    if (rc) return rc;
    if (s->schema >= BB_STG_SCHEMA_SYNC && (rc = bb_stg_authz(s, "approve", err))) return rc;   /* PH03-W02-I02 P-01 */
    if (linked_unavailable(s)) return LINKED_REFUSAL(err);   /* PH03-W02-I02-R01 B-3 (OD-PL-04, W-5) */
    if (purged_rev(s, content_id, content_rev)) return bbf_err(err, BBF_E_STATE, "storage", "revision payload was purged: it cannot be approved");
    if (bb_stg_uuid(out_id)) return bbf_err(err, BBF_E_INTERNAL, "storage", "no OS randomness for ids");
    rc = bb_stg_wbegin(s, err);
    if (rc) return rc;
    rc = bb_stg_step_done(bb_stg_prep(s->db, "INSERT INTO approval(id,workspace_id,brand_id,content_id,content_rev,approver,granted_ms)"
                                             " VALUES(?,?,?,?,?,?,?)", "ssssIsI", out_id, sc->workspace_id, sc->brand_id, content_id,
                                      content_rev, approver, bbf_unix_ms()));
    if (rc) rc = (rc == SQLITE_CONSTRAINT_FOREIGNKEY) ? bbf_err(err, BBF_E_NOT_FOUND, "storage", "content revision %lld does not exist", (long long)content_rev)
                                                      : bb_stg_map(s->db, rc, err, "grant approval");
    rc = bb_stg_wend(s, rc, err);
    if (rc) out_id[0] = 0;
    return rc;
}

int bbf_approval_revoke(bbf_store *s, const bbf_scope *sc, const char *approval_id, bbf_error *err) {
    int rc = bb_stg_check_scope(s, sc, err);
    if (rc) return rc;
    if (!bb_stg_valid_id(approval_id)) return bbf_err(err, BBF_E_ARG, "storage", "invalid approval id");
    rc = locate(s, sc, "approval", approval_id, err);
    if (rc) return rc;
    if (s->schema >= BB_STG_SCHEMA_SYNC && (rc = bb_stg_authz(s, "approve", err))) return rc;   /* PH03-W02-I02 P-01 */
    rc = bb_stg_wbegin(s, err);
    if (rc) return rc;
    rc = bb_stg_step_done(bb_stg_prep(s->db, "UPDATE approval SET revoked_ms=? WHERE id=? AND workspace_id=? AND brand_id=? AND revoked_ms IS NULL",
                                      "Isss", bbf_unix_ms(), approval_id, sc->workspace_id, sc->brand_id));
    if (rc) rc = bb_stg_map(s->db, rc, err, "revoke approval");
    else if (sqlite3_changes(s->db) != 1) rc = bbf_err(err, BBF_E_STATE, "storage", "approval already revoked");
    if (!rc) {   /* PH03-W02-I02 D-03: revoking the last effective approval of an approved head demotes it in this transaction */
        char *cid = bb_stg_query_json(s->db, "SELECT content_id FROM approval WHERE id=?", "s", approval_id);
        if (cid) { s->authz_checked = 1; rc = bb_stg_after_revoke(s, sc, cid, err); s->authz_checked = 0; }
        bbf_free(cid);
    }
    return bb_stg_wend(s, rc, err);
}

int bbf_approval_check(bbf_store *s, const bbf_scope *sc, const char *approval_id, bbf_error *err) {
    sqlite3_stmt *st;
    int rc = bb_stg_check_scope(s, sc, err), found = 0, revoked = 0;
    int64_t bound = 0, head = 0;
    if (rc) return rc;
    if (!bb_stg_valid_id(approval_id)) return bbf_err(err, BBF_E_ARG, "storage", "invalid approval id");
    st = bb_stg_prep(s->db, "SELECT a.content_rev, a.revoked_ms IS NOT NULL, c.rev FROM approval a JOIN content_item c ON c.id=a.content_id"
                            " AND c.workspace_id=a.workspace_id AND c.brand_id=a.brand_id WHERE a.id=? AND a.workspace_id=? AND a.brand_id=?",
                     "sss", approval_id, sc->workspace_id, sc->brand_id);
    if (st && sqlite3_step(st) == SQLITE_ROW) { found = 1; bound = sqlite3_column_int64(st, 0); revoked = sqlite3_column_int(st, 1); head = sqlite3_column_int64(st, 2); }
    sqlite3_finalize(st);
    if (!found) return locate(s, sc, "approval", approval_id, err);
    if (revoked) return bbf_err(err, BBF_E_STATE, "storage", "approval was revoked");
    if (linked_unavailable(s)) return LINKED_REFUSAL(err);   /* R01 B-3: never valid on a linked store */
    if (bound != head) return bbf_err(err, BBF_E_CONFLICT, "storage", "stale approval: bound to rev %lld, content is at rev %lld", (long long)bound, (long long)head);
    if (s->schema >= 6) {
        /* O-3: the entity RevisionRef is authoritative. An approval bound to (rev, sha256) is valid only while the content's
         * entity head is exactly that revision; the legacy counter alone never validates changed content (e.g. after a
         * rebase or a remote adoption that re-used a revision number). An unbound legacy approval keeps the counter rule. */
        int64_t brev = 0, hrev = 0;
        int bound_ref = 0, same = 0, purged = 0;
        st = bb_stg_prep(s->db, "SELECT b.entity_rev IS NOT NULL, b.entity_rev, h.rev, h.rev IS b.entity_rev AND h.sha256 IS b.entity_sha256,"
                                " EXISTS (SELECT 1 FROM content_revision_meta m WHERE m.content_id=a.content_id AND m.rev=a.content_rev AND m.payload_purged=1)"
                                " FROM approval a LEFT JOIN approval_binding b ON b.approval_id=a.id"
                                " LEFT JOIN entity_head h ON h.kind='content_item' AND h.id=a.content_id WHERE a.id=?", "s", approval_id);
        if (st && sqlite3_step(st) == SQLITE_ROW) {
            bound_ref = sqlite3_column_int(st, 0); brev = sqlite3_column_int64(st, 1); hrev = sqlite3_column_int64(st, 2);
            same = sqlite3_column_int(st, 3); purged = sqlite3_column_int(st, 4);
        }
        sqlite3_finalize(st);
        if (purged) return bbf_err(err, BBF_E_STATE, "storage", "approval refers to a purged revision");
        if (bound_ref && !same)
            return bbf_err(err, BBF_E_CONFLICT, "storage", "stale approval: bound to entity rev %lld, content is at entity rev %lld (different revision)",
                           (long long)brev, (long long)hrev);
    }
    return BBF_OK;
}

int bbf_content_ref_add(bbf_store *s, const bbf_scope *sc, const char *content_id, int64_t content_rev, const char *ref_kind,
                       const char *ref_id, int64_t ref_rev, char out_id[37], bbf_error *err) {
    int rc;
    if (out_id) out_id[0] = 0;
    rc = bb_stg_check_scope(s, sc, err);
    if (rc) return rc;
    if (s->schema < 2) return bbf_err(err, BBF_E_STATE, "storage", "references require schema 2");
    if (!out_id || !bb_stg_valid_id(content_id) || content_rev < 1 || !ref_kind || !ref_id || !ref_id[0])
        return bbf_err(err, BBF_E_ARG, "storage", "invalid reference");
    rc = locate(s, sc, "content_item", content_id, err);
    if (rc) return rc;
    if (purged_rev(s, content_id, content_rev)) return bbf_err(err, BBF_E_STATE, "storage", "revision payload was purged: it takes no new reference");
    if (bb_stg_uuid(out_id)) return bbf_err(err, BBF_E_INTERNAL, "storage", "no OS randomness for ids");
    rc = bb_stg_wbegin(s, err);
    if (rc) return rc;
    rc = bb_stg_step_done(bb_stg_prep(s->db, "INSERT INTO content_ref VALUES(?,?,?,?,?,?,?,?,?)", "ssssIssII", out_id, sc->workspace_id,
                                      sc->brand_id, content_id, content_rev, ref_kind, ref_id, ref_rev, bbf_unix_ms()));
    if (rc) rc = (rc == SQLITE_CONSTRAINT_CHECK) ? bbf_err(err, BBF_E_ARG, "storage", "unknown reference kind")
                                                 : bb_stg_map(s->db, rc, err, "content reference");
    rc = bb_stg_wend(s, rc, err);
    if (rc) out_id[0] = 0;
    return rc;
}

/* ---------------------------------------------------------------- OD-4 (S-4): RevisionRef-bound approvals (1.4.0)
 * Exact identity: (entity rev, sha256) of the CURRENT content entity head, the revision the caller displayed. */
int bb_approval_grant_ref(bbf_store *s, const bbf_scope *sc, const char *content_id, int64_t ref_rev, const char *ref_sha,
                          const char *approver, char out_id[37], bbf_error *err) {
    sqlite3_stmt *st;
    int rc, found = 0, deleted = 0, purged = 0, bound_ok = 0;
    int64_t hrev = 0, crev = 0;
    char hsha[65] = "";
    if (out_id) out_id[0] = 0;
    rc = bb_stg_check_scope(s, sc, err);
    if (rc) return rc;
    if (s->schema < 6) return bbf_err(err, BBF_E_STATE, "storage", "RevisionRef approvals require workspace schema 6");
    if (!out_id || !bb_stg_valid_id(content_id) || ref_rev < 1 || !ref_sha || strlen(ref_sha) != 64 || !approver || !approver[0] ||
        strlen(approver) > 200)
        return bbf_err(err, BBF_E_ARG, "storage", "invalid approval");
    rc = locate(s, sc, "content_item", content_id, err);
    if (rc) return rc;
    if (!s->authz_checked && (rc = bb_stg_authz(s, "approve", err))) return rc;   /* PH03-W02-I02 P-01 */
    if (linked_unavailable(s)) return LINKED_REFUSAL(err);   /* R01 B-3 (bb_content_approve refuses before reaching here) */
    rc = bb_stg_wbegin(s, err);
    if (rc) return rc;
    st = bb_stg_prep(s->db, "SELECT rev, sha256, deleted_ms IS NOT NULL FROM entity_head WHERE kind='content_item' AND id=? AND workspace_id=?"
                            " AND brand_id=?", "sss", content_id, sc->workspace_id, sc->brand_id);
    if (st && sqlite3_step(st) == SQLITE_ROW) {
        found = 1; hrev = sqlite3_column_int64(st, 0);
        snprintf(hsha, sizeof hsha, "%s", bb_stg_col(st, 1)); deleted = sqlite3_column_int(st, 2);
    }
    sqlite3_finalize(st);
    if (!found) rc = bbf_err(err, BBF_E_STATE, "storage", "content has no entity revision to approve");
    else if (deleted) rc = bbf_err(err, BBF_E_STATE, "storage", "content is deleted: it cannot be approved");
    else if (hrev != ref_rev || strcmp(hsha, ref_sha) != 0)
        rc = bbf_err(err, BBF_E_CONFLICT, "storage", "stale RevisionRef: content head is rev %lld (approval asked for rev %lld)", (long long)hrev,
                     (long long)ref_rev);
    if (!rc) {
        st = bb_stg_prep(s->db, "SELECT rev, payload_purged FROM content_revision_meta WHERE content_id=? AND entity_rev=? AND entity_sha256=?"
                                " ORDER BY rev DESC LIMIT 1", "sIs", content_id, ref_rev, ref_sha);
        if (st && sqlite3_step(st) == SQLITE_ROW) { crev = sqlite3_column_int64(st, 0); purged = sqlite3_column_int(st, 1); }
        sqlite3_finalize(st);
        if (!crev) rc = bbf_err(err, BBF_E_STATE, "storage", "no local content revision carries that RevisionRef");
        else if (purged) rc = bbf_err(err, BBF_E_STATE, "storage", "revision payload was purged: it cannot be approved");
    }
    if (!rc && bb_stg_uuid(out_id)) rc = bbf_err(err, BBF_E_INTERNAL, "storage", "no OS randomness for ids");
    if (!rc) {
        rc = bb_stg_step_done(bb_stg_prep(s->db, "INSERT INTO approval(id,workspace_id,brand_id,content_id,content_rev,approver,granted_ms)"
                                                 " VALUES(?,?,?,?,?,?,?)", "ssssIsI", out_id, sc->workspace_id, sc->brand_id, content_id,
                                          crev, approver, bbf_unix_ms()));
        if (rc) rc = bb_stg_map(s->db, rc, err, "grant approval");
    }
    if (!rc) {   /* the frozen binding must be exactly the requested ref (trigger-filled from content_revision_meta) */
        st = bb_stg_prep(s->db, "SELECT entity_rev IS ? AND entity_sha256 IS ? FROM approval_binding WHERE approval_id=?", "Iss", ref_rev, ref_sha, out_id);
        bound_ok = st && sqlite3_step(st) == SQLITE_ROW && sqlite3_column_int(st, 0);
        sqlite3_finalize(st);
        if (!bound_ok) rc = bbf_err(err, BBF_E_INTERNAL, "storage", "approval binding does not equal the requested RevisionRef");
    }
    rc = bb_stg_wend(s, rc, err);
    if (rc && out_id) out_id[0] = 0;
    return rc;
}

int bb_approval_check_ref(bbf_store *s, const bbf_scope *sc, const char *approval_id, int64_t *out_rev, char out_sha[65], bbf_error *err) {
    sqlite3_stmt *st;
    int rc, found = 0, revoked = 0, bound = 0, hfound = 0, hdel = 0, purged = 0;
    int64_t brev = 0, hrev = 0;
    char bsha[65] = "", hsha[65] = "";
    if (out_rev) *out_rev = 0;
    if (out_sha) out_sha[0] = 0;
    rc = bb_stg_check_scope(s, sc, err);
    if (rc) return rc;
    if (!bb_stg_valid_id(approval_id)) return bbf_err(err, BBF_E_ARG, "storage", "invalid approval id");
    rc = locate(s, sc, "approval", approval_id, err);
    if (rc) return rc;
    if (s->schema < 6) return bbf_err(err, BBF_E_STATE, "storage", "approval has no RevisionRef binding (schema < 6)");
    st = bb_stg_prep(s->db, "SELECT a.revoked_ms IS NOT NULL, b.entity_rev IS NOT NULL, b.entity_rev, b.entity_sha256, h.rev IS NOT NULL, h.rev, h.sha256,"
                            " h.deleted_ms IS NOT NULL,"
                            " EXISTS (SELECT 1 FROM content_revision_meta m WHERE m.content_id=a.content_id AND m.rev=a.content_rev AND m.payload_purged=1)"
                            " FROM approval a LEFT JOIN approval_binding b ON b.approval_id=a.id"
                            " LEFT JOIN entity_head h ON h.kind='content_item' AND h.id=a.content_id WHERE a.id=? AND a.workspace_id=? AND a.brand_id=?",
                     "sss", approval_id, sc->workspace_id, sc->brand_id);
    if (st && sqlite3_step(st) == SQLITE_ROW) {
        found = 1; revoked = sqlite3_column_int(st, 0); bound = sqlite3_column_int(st, 1); brev = sqlite3_column_int64(st, 2);
        snprintf(bsha, sizeof bsha, "%s", bb_stg_col(st, 3)); hfound = sqlite3_column_int(st, 4); hrev = sqlite3_column_int64(st, 5);
        snprintf(hsha, sizeof hsha, "%s", bb_stg_col(st, 6)); hdel = sqlite3_column_int(st, 7); purged = sqlite3_column_int(st, 8);
    }
    sqlite3_finalize(st);
    if (!found) return bbf_err(err, BBF_E_NOT_FOUND, "storage", "approval not found");
    if (bound) {
        if (out_rev) *out_rev = brev;
        if (out_sha) snprintf(out_sha, 65, "%s", bsha);
    }
    if (revoked) return bbf_err(err, BBF_E_STATE, "storage", "approval was revoked");
    if (linked_unavailable(s)) return LINKED_REFUSAL(err);   /* R01 B-3: never valid on a linked store (out_bound kept: provenance) */
    if (!bound) return bbf_err(err, BBF_E_STATE, "storage", "approval has no RevisionRef binding (legacy counter-only approval)");
    if (purged) return bbf_err(err, BBF_E_STATE, "storage", "approval refers to a purged revision");
    if (!hfound || hdel) return bbf_err(err, BBF_E_STATE, "storage", "approved content no longer has a live head");
    if (hrev != brev || strcmp(hsha, bsha) != 0)
        return bbf_err(err, BBF_E_CONFLICT, "storage", "stale approval: bound to rev %lld, content head is rev %lld (or another digest)",
                       (long long)brev, (long long)hrev);
    return BBF_OK;
}
