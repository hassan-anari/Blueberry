/* C-STORAGE PH03-W02-I01 (Content Domain R-01/R-02): exact historical revision read, truthful revision state, manual
 * restore against an exact current base, compare-and-apply undo, and restore/undo provenance (m0009).
 *
 * Normative behaviour: src/storage/bb_storage_sync.h section "PH03-W02-I01". Design: #78 REVISION_AND_UNDO §2-§5;
 * owner disposition: issue #79 (OD-RU-01/02/03). Storage-private (not native contract 1.5.0).
 *
 * Every write goes through the one entity writer (bb_stg_entity_write: immutable revision row, Phase 02 projection,
 * head, outbox op when linked) inside ONE BEGIN IMMEDIATE transaction that also verifies the base and writes the
 * provenance row; a concurrent writer on another handle either commits before (stale base -> refused) or after (its own
 * stale base -> refused). No retry, no merge, no server contact. */
#include "bb_stg_internal.h"
#include "bb_stg_json.h"
#include "bb_stg_sync_internal.h"
#include "bb_stg_policy.h"
#include <stdlib.h>
#include <string.h>

/* stage-controlled members of a kind: kept from the base head by restore/undo (CONTENT_DOMAIN §3: stage moves only
 * through the stage gate; legacy_status is the Phase 02 mirror of the stage) */
static const char *const KEEP_CONTENT[] = { "stage", "legacy_status", NULL };
static const char *const *kept_of(const char *kind) { return !strcmp(kind, "content_item") ? KEEP_CONTENT : NULL; }

typedef struct rev_row {
    int found;
    char workspace_id[37], brand_id[37];
    int brand_null;
    int64_t rev, parent_rev;
    char sha256[65], parent_sha256[65];   /* parent "" when NULL */
    char op[8];
    int deleted, purged;
    char *data;                           /* owned, NULL when none */
} rev_row;

static void row_free(rev_row *r) { if (r) { bbf_free(r->data); r->data = NULL; } }

static int sha_ok(const char *h) {
    int i;
    if (!h) return 0;
    for (i = 0; i < 64; i++) if (!((h[i] >= '0' && h[i] <= '9') || (h[i] >= 'a' && h[i] <= 'f'))) return 0;
    return h[64] == 0;
}

static void row_load(bbf_store *s, const char *kind, const char *id, int64_t rev, const char *sha, rev_row *r) {
    sqlite3_stmt *st = bb_stg_prep(s->db, "SELECT workspace_id, brand_id, parent_rev, parent_sha256, op, deleted, payload_purged, data"
                                          " FROM entity_revision WHERE kind=? AND id=? AND rev=? AND sha256=?", "ssIs", kind, id, rev, sha);
    memset(r, 0, sizeof *r);
    if (st && sqlite3_step(st) == SQLITE_ROW) {
        r->found = 1;
        bbf_strlcpy(r->workspace_id, bb_stg_col(st, 0), sizeof r->workspace_id);
        r->brand_null = sqlite3_column_type(st, 1) == SQLITE_NULL;
        bbf_strlcpy(r->brand_id, bb_stg_col(st, 1), sizeof r->brand_id);
        r->rev = rev;
        bbf_strlcpy(r->sha256, sha, sizeof r->sha256);
        r->parent_rev = sqlite3_column_type(st, 2) == SQLITE_NULL ? 0 : sqlite3_column_int64(st, 2);
        bbf_strlcpy(r->parent_sha256, bb_stg_col(st, 3), sizeof r->parent_sha256);
        bbf_strlcpy(r->op, bb_stg_col(st, 4), sizeof r->op);
        r->deleted = sqlite3_column_int(st, 5);
        r->purged = sqlite3_column_int(st, 6);
        r->data = sqlite3_column_type(st, 7) == SQLITE_NULL ? NULL : bbf_strdup(bb_stg_col(st, 7));
    }
    sqlite3_finalize(st);
}

/* the revision row must lie in the caller's scope too (defence in depth: rows of one entity never change scope) */
static int row_in_scope(const rev_row *r, const char *kind, const bbf_scope *sc) {
    if (!r->found || strcmp(r->workspace_id, sc->workspace_id)) return 0;
    if (!strcmp(kind, "workspace")) return r->brand_null;
    return !r->brand_null && !strcmp(r->brand_id, sc->brand_id);
}

static const char *row_state(const rev_row *r, const char *kind, const bbf_scope *sc) {
    char sha[65];
    if (!row_in_scope(r, kind, sc)) return "unavailable";
    if (r->deleted) return "tombstone";
    if (r->purged || !r->data) return "purged";
    if (bb_jcs_sha256(r->data, sha) || strcmp(sha, r->sha256)) return "mismatched";
    return "available";
}

static int state_err(const char *state, const char *what, int64_t rev, bbf_error *err) {
    if (!strcmp(state, "unavailable"))
        return bbf_err(err, BBF_E_NOT_FOUND, "storage", "unavailable: %s revision %lld with this digest is not stored on this device", what, (long long)rev);
    if (!strcmp(state, "mismatched"))
        return bbf_err(err, BBF_E_VERIFY, "storage", "mismatched: the stored payload of %s revision %lld does not hash to its digest", what, (long long)rev);
    if (!strcmp(state, "purged"))
        return bbf_err(err, BBF_E_STATE, "storage", "purged: the payload of %s revision %lld was removed by retention", what, (long long)rev);
    if (!strcmp(state, "tombstone"))
        return bbf_err(err, BBF_E_STATE, "storage", "tombstone: %s revision %lld is a delete (no resurrection)", what, (long long)rev);
    return BBF_OK;
}

/* common entry checks: handle, scope, schema, kind/id/ref shape; loads the head and applies the head scope rule */
static int enter(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, int64_t rev, const char *sha, int need_schema,
                 bb_stg_head *h, bbf_error *err) {
    int rc;
    memset(h, 0, sizeof *h);
    if (!s) return bbf_err(err, BBF_E_ARG, "storage", "NULL handle");
    if ((rc = bb_stg_check_scope(s, sc, err))) return rc;
    if (s->schema < need_schema)
        return bbf_err(err, BBF_E_STATE, "storage", "requires workspace schema %d (this workspace is at %d)", need_schema, s->schema);
    if (!bb_stg_kind_valid(kind) || !bb_stg_valid_id(id)) return bbf_err(err, BBF_E_ARG, "storage", "invalid entity reference");
    if (rev < 1 || !sha_ok(sha)) return bbf_err(err, BBF_E_ARG, "storage", "a revision is (rev >= 1, sha256 = 64 lowercase hex)");
    bb_stg_head_load(s, kind, id, h);
    if ((rc = bb_stg_head_scope(h, kind, sc, err))) { bb_stg_head_free(h); return rc; }
    return BBF_OK;
}

/* "true" / "false" / "null": is (rev, sha) on the acknowledged chain? walks parent links down from the synced ref */
static const char *ack_of(bbf_store *s, const char *kind, const char *id, const bb_stg_head *h, int64_t rev, const char *sha) {
    char cur[65];
    int64_t at = h->synced_rev;
    if (at <= 0 || !h->synced_sha256[0] || rev > at) return "false";
    bbf_strlcpy(cur, h->synced_sha256, sizeof cur);
    while (at > rev) {
        sqlite3_stmt *st = bb_stg_prep(s->db, "SELECT parent_sha256 FROM entity_revision WHERE kind=? AND id=? AND rev=? AND sha256=?", "ssIs",
                                       kind, id, at, cur);
        int ok = st && sqlite3_step(st) == SQLITE_ROW && sqlite3_column_type(st, 0) != SQLITE_NULL;
        if (ok) bbf_strlcpy(cur, bb_stg_col(st, 0), sizeof cur);
        sqlite3_finalize(st);
        if (!ok) return "null";   /* a missing link (e.g. a pulled row without parent digest): cannot prove either */
        at--;
    }
    return strcmp(cur, sha) ? "false" : "true";
}

int bb_entity_revision_state(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, int64_t rev, const char *sha256,
                             char out_state[16], bbf_error *err) {
    bb_stg_head h;
    rev_row r;
    int rc;
    if (out_state) out_state[0] = 0;
    if (!out_state) return bbf_err(err, BBF_E_ARG, "storage", "out_state is required");
    if ((rc = enter(s, sc, kind, id, rev, sha256, BB_STG_SCHEMA_SYNC, &h, err))) return rc;
    bb_stg_head_free(&h);
    row_load(s, kind, id, rev, sha256, &r);
    bbf_strlcpy(out_state, row_state(&r, kind, sc), 16);
    row_free(&r);
    return BBF_OK;
}

char *bb_entity_revision_get_json(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, int64_t rev, const char *sha256,
                                  bbf_error *err) {
    bb_stg_head h;
    rev_row r;
    const char *state, *ack;
    char *out;
    if (enter(s, sc, kind, id, rev, sha256, BB_STG_SCHEMA_SYNC, &h, err)) return NULL;
    row_load(s, kind, id, rev, sha256, &r);
    state = row_state(&r, kind, sc);
    row_free(&r);
    if (!strcmp(state, "unavailable") || !strcmp(state, "mismatched")) { state_err(state, kind, rev, err); bb_stg_head_free(&h); return NULL; }
    ack = ack_of(s, kind, id, &h, rev, sha256);
    bb_stg_head_free(&h);
    out = bb_stg_query_json(s->db,
        s->schema >= BB_STG_SCHEMA_PROVENANCE
        ? "SELECT json_object('kind',r.kind,'id',r.id,'rev',r.rev,'sha256',r.sha256,'parent_rev',r.parent_rev,'parent_sha256',r.parent_sha256,"
          "'op',r.op,'origin',r.origin,'op_id',r.op_id,'origin_device_id',r.origin_device_id,'created_at',bb_utc(r.created_ms),"
          "'changed_fields',json(r.changed_fields),'state',?5,'payload',CASE WHEN r.deleted=1 THEN 'tombstone' WHEN r.payload_purged=1 THEN 'purged' ELSE 'present' END,"
          "'data',json(CASE WHEN ?5='available' THEN r.data END),'is_head',json(CASE WHEN h.rev=r.rev AND h.sha256=r.sha256 THEN 'true' ELSE 'false' END),"
          "'acknowledged',json(?6),'provenance',json((SELECT json_object('action',p.action,'source',json(CASE WHEN p.source_rev IS NULL THEN NULL ELSE"
          " json_object('rev',p.source_rev,'sha256',p.source_sha256) END),'base',json_object('rev',p.base_rev,'sha256',p.base_sha256),'actor',p.actor,"
          "'kept_fields',json(p.kept_fields),'op_id',p.op_id,'created_at',bb_utc(p.created_ms)) FROM entity_revision_provenance p"
          " WHERE p.kind=r.kind AND p.id=r.id AND p.rev=r.rev AND p.sha256=r.sha256)))"
          " FROM entity_revision r JOIN entity_head h ON h.kind=r.kind AND h.id=r.id WHERE r.kind=?1 AND r.id=?2 AND r.rev=?3 AND r.sha256=?4"
        : "SELECT json_object('kind',r.kind,'id',r.id,'rev',r.rev,'sha256',r.sha256,'parent_rev',r.parent_rev,'parent_sha256',r.parent_sha256,"
          "'op',r.op,'origin',r.origin,'op_id',r.op_id,'origin_device_id',r.origin_device_id,'created_at',bb_utc(r.created_ms),"
          "'changed_fields',json(r.changed_fields),'state',?5,'payload',CASE WHEN r.deleted=1 THEN 'tombstone' WHEN r.payload_purged=1 THEN 'purged' ELSE 'present' END,"
          "'data',json(CASE WHEN ?5='available' THEN r.data END),'is_head',json(CASE WHEN h.rev=r.rev AND h.sha256=r.sha256 THEN 'true' ELSE 'false' END),"
          "'acknowledged',json(?6),'provenance',NULL)"
          " FROM entity_revision r JOIN entity_head h ON h.kind=r.kind AND h.id=r.id WHERE r.kind=?1 AND r.id=?2 AND r.rev=?3 AND r.sha256=?4",
        "ssIsss", kind, id, rev, sha256, state, ack);
    if (!out) bbf_err(err, BBF_E_DB, "storage", "revision read failed");
    return out;
}

char *bb_entity_history_ex_json(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, bbf_error *err) {
    bb_stg_head h;
    char *out;
    if (!s) { bbf_err(err, BBF_E_ARG, "storage", "NULL handle"); return NULL; }
    if (bb_stg_check_scope(s, sc, err)) return NULL;
    if (s->schema < BB_STG_SCHEMA_SYNC) { bbf_err(err, BBF_E_STATE, "storage", "entities require schema 5"); return NULL; }
    if (!bb_stg_kind_valid(kind) || !bb_stg_valid_id(id)) { bbf_err(err, BBF_E_ARG, "storage", "invalid entity reference"); return NULL; }
    bb_stg_head_load(s, kind, id, &h);
    if (bb_stg_head_scope(&h, kind, sc, err)) { bb_stg_head_free(&h); return NULL; }
    bb_stg_head_free(&h);
    out = bb_stg_query_json(s->db,
        s->schema >= BB_STG_SCHEMA_PROVENANCE
        ? "SELECT COALESCE(json_group_array(json_object('rev',r.rev,'sha256',r.sha256,'parent_rev',r.parent_rev,'parent_sha256',r.parent_sha256,"
          "'op',r.op,'deleted',json(CASE r.deleted WHEN 1 THEN 'true' ELSE 'false' END),'payload_purged',json(CASE r.payload_purged WHEN 1 THEN 'true' ELSE 'false' END),"
          "'origin',r.origin,'op_id',r.op_id,'changed_fields',json(r.changed_fields),'created_at',bb_utc(r.created_ms),'on_head',"
          "json(CASE WHEN r.rev=h.rev AND r.sha256=h.sha256 THEN 'true' ELSE 'false' END),"
          "'payload',CASE WHEN r.deleted=1 THEN 'tombstone' WHEN r.payload_purged=1 THEN 'purged' ELSE 'present' END,"
          "'provenance',json((SELECT json_object('action',p.action,'source_rev',p.source_rev,'source_sha256',p.source_sha256,'base_rev',p.base_rev,"
          "'base_sha256',p.base_sha256) FROM entity_revision_provenance p WHERE p.kind=r.kind AND p.id=r.id AND p.rev=r.rev AND p.sha256=r.sha256)))),'[]')"
          " FROM (SELECT * FROM entity_revision WHERE kind=?1 AND id=?2 ORDER BY rev, created_ms, sha256) r JOIN entity_head h ON h.kind=r.kind AND h.id=r.id"
        : "SELECT COALESCE(json_group_array(json_object('rev',r.rev,'sha256',r.sha256,'parent_rev',r.parent_rev,'parent_sha256',r.parent_sha256,"
          "'op',r.op,'deleted',json(CASE r.deleted WHEN 1 THEN 'true' ELSE 'false' END),'payload_purged',json(CASE r.payload_purged WHEN 1 THEN 'true' ELSE 'false' END),"
          "'origin',r.origin,'op_id',r.op_id,'changed_fields',json(r.changed_fields),'created_at',bb_utc(r.created_ms),'on_head',"
          "json(CASE WHEN r.rev=h.rev AND r.sha256=h.sha256 THEN 'true' ELSE 'false' END),"
          "'payload',CASE WHEN r.deleted=1 THEN 'tombstone' WHEN r.payload_purged=1 THEN 'purged' ELSE 'present' END,'provenance',NULL)),'[]')"
          " FROM (SELECT * FROM entity_revision WHERE kind=?1 AND id=?2 ORDER BY rev, created_ms, sha256) r JOIN entity_head h ON h.kind=r.kind AND h.id=r.id",
        "ss", kind, id);
    if (!out) bbf_err(err, BBF_E_DB, "storage", "history read failed");
    return out;
}

int bb_entity_head_check(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, int64_t rev, const char *sha256,
                         bb_rev_ref *out_head, bbf_error *err) {
    bb_stg_head h;
    int rc;
    if (out_head) memset(out_head, 0, sizeof *out_head);
    if ((rc = enter(s, sc, kind, id, rev, sha256, BB_STG_SCHEMA_SYNC, &h, err))) return rc;
    if (out_head) { out_head->rev = h.rev; bbf_strlcpy(out_head->sha256, h.sha256, sizeof out_head->sha256); }
    if (h.rev != rev || strcmp(h.sha256, sha256))
        rc = bbf_err(err, BBF_E_CONFLICT, "storage", "stale_base: expected rev %lld, head rev %lld", (long long)rev, (long long)h.rev);
    else if (h.deleted) rc = bbf_err(err, BBF_E_STATE, "storage", "deleted: %s %s is a tombstone", kind, id);
    bb_stg_head_free(&h);
    return rc;
}

/* ---------------------------------------------------------------- restore / undo core (inside the write transaction) */
static int actor_ok(const char *a) {
    size_t n, i;
    if (!a) return 0;
    n = strlen(a);
    if (n < 1 || n > 200) return 0;
    for (i = 0; i < n; i++) if ((unsigned char)a[i] < 0x20 || a[i] == 0x7f) return 0;
    return 1;
}

/* source document with the stage-controlled members of the head; kept = JSON array of the pointers whose source value
 * differed (they were NOT restored). Both owned. */
static int build_doc(bbf_store *s, const char *kind, const char *src, const char *head, char **out_doc, char **out_kept, bbf_error *err) {
    const char *const *keep = kept_of(kind);
    bb_json *js = bb_json_parse(src, strlen(src), NULL, 0), *jh = bb_json_parse(head, strlen(head), NULL, 0);
    bb_stg_buf k;
    char *doc = bbf_strdup(src);
    int i, n = 0, rc = BBF_OK;
    memset(&k, 0, sizeof k);
    bb_stg_buf_add(&k, "[");
    if (!js || !jh || !doc) rc = bbf_err(err, BBF_E_INTERNAL, "storage", "restore documents");
    for (i = 0; !rc && keep && keep[i]; i++) {
        const bb_json *a = bb_json_get(js, keep[i]), *b = bb_json_get(jh, keep[i]);
        char path[80], *next;
        if ((a == NULL) == (b == NULL) && (!a || bb_json_equal(a, b))) continue;
        snprintf(path, sizeof path, "$.%s", keep[i]);
        if (!b) next = bb_stg_query_json(s->db, "SELECT json_remove(?1, ?2)", "ss", doc, path);
        else next = bb_stg_query_json(s->db, "SELECT json_set(?1, ?2, json_extract(?3, ?2))", "sss", doc, path, head);
        if (!next) { rc = bbf_err(err, BBF_E_DB, "storage", "restore document"); break; }
        bbf_free(doc);
        doc = next;
        if (n++) bb_stg_buf_add(&k, ",");
        { char ptr[80]; snprintf(ptr, sizeof ptr, "/%s", keep[i]); bb_stg_buf_json_str(&k, ptr); }
    }
    bb_stg_buf_add(&k, "]");
    bb_json_free(js); bb_json_free(jh);
    *out_kept = bb_stg_buf_take(&k);
    if (!rc && !*out_kept) rc = bbf_err(err, BBF_E_INTERNAL, "storage", "out of memory");
    if (rc) { bbf_free(doc); bbf_free(*out_kept); *out_kept = NULL; doc = NULL; }
    *out_doc = doc;
    return rc;
}

static int immutable_equal(const char *kind, const char *src, const char *head, bbf_error *err) {
    const char *const *f = bb_stg_immutable_fields(kind);
    bb_json *a = bb_json_parse(src, strlen(src), NULL, 0), *b = bb_json_parse(head, strlen(head), NULL, 0);
    int i, rc = (!a || !b) ? bbf_err(err, BBF_E_INTERNAL, "storage", "restore documents") : BBF_OK;
    for (i = 0; !rc && f && f[i]; i++) {
        const bb_json *x = bb_json_get(a, f[i]), *y = bb_json_get(b, f[i]);
        if ((x == NULL) != (y == NULL) || (x && !bb_json_equal(x, y)))
            rc = bbf_err(err, BBF_E_STATE, "storage", "immutable_differs: data.%s of the source differs from the head (merge.v1 immutable_fields)", f[i]);
    }
    bb_json_free(a); bb_json_free(b);
    return rc;
}

static int canon_equal(const char *x, const char *y) {
    char a[65], b[65];
    return !bb_jcs_sha256(x, a) && !bb_jcs_sha256(y, b) && !strcmp(a, b);
}

/* undo: applied_* = the applied result (must be the head); restore: base_* = the supplied head */
static int write_core(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, int undo, int64_t src_rev, const char *src_sha,
                      int64_t base_rev, const char *base_sha, int64_t prev_rev, const char *prev_sha, const char *actor, bb_rev_ref *out,
                      char out_op_id[37], bbf_error *err) {
    bb_stg_head h;
    rev_row src, applied;
    char *doc = NULL, *kept = NULL, opid[37] = "", s_sha[65] = "";
    const char *op = "update";
    bb_rev_ref ref;
    int rc = BBF_OK, have_src = !undo;
    int64_t s_rev = src_rev;
    memset(&src, 0, sizeof src);
    memset(&applied, 0, sizeof applied);
    memset(&ref, 0, sizeof ref);
    bb_stg_head_load(s, kind, id, &h);
    if ((rc = bb_stg_head_scope(&h, kind, sc, err))) goto done;
    if (h.rev != base_rev || strcmp(h.sha256, base_sha)) {
        rc = undo ? bbf_err(err, BBF_E_CONFLICT, "storage", "target_changed_since_apply: applied rev %lld, head rev %lld", (long long)base_rev, (long long)h.rev)
                  : bbf_err(err, BBF_E_CONFLICT, "storage", "stale_base: base rev %lld, head rev %lld", (long long)base_rev, (long long)h.rev);
        goto done;
    }
    if (undo) {
        row_load(s, kind, id, base_rev, base_sha, &applied);
        if (!row_in_scope(&applied, kind, sc)) { rc = state_err("unavailable", kind, base_rev, err); goto done; }
        if (!strcmp(applied.op, "delete") || h.deleted) { rc = bbf_err(err, BBF_E_STATE, "storage", "not_undoable: a delete is never undone (no resurrection)"); goto done; }
        if (!strcmp(applied.op, "create")) {
            if (prev_rev != 0 || (prev_sha && prev_sha[0])) { rc = bbf_err(err, BBF_E_CONFLICT, "storage", "previous_mismatch: a create has no previous revision"); goto done; }
            op = "delete";
        } else {
            if (!applied.parent_sha256[0]) { rc = bbf_err(err, BBF_E_STATE, "storage", "previous_unknown: the applied revision does not record its parent digest"); goto done; }
            if ((prev_rev && prev_rev != applied.parent_rev) || (prev_sha && prev_sha[0] && strcmp(prev_sha, applied.parent_sha256))) {
                rc = bbf_err(err, BBF_E_CONFLICT, "storage", "previous_mismatch: the applied revision's parent is rev %lld", (long long)applied.parent_rev);
                goto done;
            }
            s_rev = applied.parent_rev;
            bbf_strlcpy(s_sha, applied.parent_sha256, sizeof s_sha);
            have_src = 1;
        }
    } else bbf_strlcpy(s_sha, src_sha, sizeof s_sha);
    if (h.deleted) { rc = bbf_err(err, BBF_E_STATE, "storage", "deleted: %s %s is a tombstone", kind, id); goto done; }
    if (have_src) {
        const char *st;
        row_load(s, kind, id, s_rev, s_sha, &src);
        st = row_state(&src, kind, sc);
        if ((rc = state_err(st, undo ? "the previous" : "the source", s_rev, err))) goto done;
        if (!h.data) { rc = bbf_err(err, BBF_E_STATE, "storage", "deleted: no head document"); goto done; }
        if ((rc = immutable_equal(kind, src.data, h.data, err))) goto done;
        if ((rc = build_doc(s, kind, src.data, h.data, &doc, &kept, err))) goto done;
        if (canon_equal(doc, h.data)) {
            rc = bbf_err(err, BBF_E_STATE, "storage", undo ? "nothing_to_undo: only stage-controlled fields changed (they are not undone)"
                                                           : "no_change: the restored document equals the head");
            goto done;
        }
    } else {
        kept = bbf_strdup("[]");
        if (!kept) { rc = bbf_err(err, BBF_E_INTERNAL, "storage", "out of memory"); goto done; }
    }
    rc = bb_stg_entity_write(s, sc, kind, id, op, doc, base_rev, base_sha, "local", 1, 1, &ref, opid, err);
    if (!rc) bbf_crash_point("storage.restore.after_revision");
    if (!rc) {
        int q = bb_stg_step_done(bb_stg_prep(s->db,
            "INSERT INTO entity_revision_provenance(kind,id,rev,sha256,workspace_id,brand_id,action,source_rev,source_sha256,base_rev,base_sha256,"
            "actor,kept_fields,op_id,created_ms) VALUES(?,?,?,?,?,?,?,NULLIF(?,0),?,?,?,?,json(?),NULLIF(?,''),?)",
            "ssIssssIsIssssI", kind, id, ref.rev, ref.sha256, sc->workspace_id, !strcmp(kind, "workspace") ? NULL : sc->brand_id,
            undo ? "undo" : "restore", have_src ? s_rev : (int64_t)0, have_src ? s_sha : NULL, base_rev, base_sha, actor, kept, opid,
            bbf_unix_ms()));
        if (q) rc = bb_stg_map(s->db, q, err, "revision provenance");
    }
    if (!rc) {
        if (out) *out = ref;
        if (out_op_id) bbf_strlcpy(out_op_id, opid, 37);
    }
done:
    bbf_free(doc); bbf_free(kept); row_free(&src); row_free(&applied); bb_stg_head_free(&h);
    return rc;
}

static int write_entry(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, int undo, int64_t src_rev, const char *src_sha,
                       int64_t base_rev, const char *base_sha, int64_t prev_rev, const char *prev_sha, const char *actor, bb_rev_ref *out,
                       char out_op_id[37], bbf_error *err) {
    bb_stg_head h;
    int rc;
    if (out) memset(out, 0, sizeof *out);
    if (out_op_id) out_op_id[0] = 0;
    if (kind && (!strcmp(kind, "workspace") || !strcmp(kind, "brand") || !strcmp(kind, "approval")))
        return bbf_err(err, BBF_E_UNSUPPORTED, "storage", "%s revisions are not restored or undone (lifecycle is not a document restore)", kind);
    if ((rc = enter(s, sc, kind, id, base_rev, base_sha, BB_STG_SCHEMA_PROVENANCE, &h, err))) return rc;
    bb_stg_head_free(&h);
    if (!undo && (src_rev < 1 || !sha_ok(src_sha))) return bbf_err(err, BBF_E_ARG, "storage", "the source is (rev >= 1, sha256 = 64 lowercase hex)");
    if (undo && (prev_rev < 0 || (prev_sha && prev_sha[0] && !sha_ok(prev_sha))))
        return bbf_err(err, BBF_E_ARG, "storage", "the expected previous revision is (rev >= 0, sha256 = 64 lowercase hex or empty)");
    if (!actor_ok(actor)) return bbf_err(err, BBF_E_ARG, "storage", "actor must be 1..200 bytes without control characters");
    if ((rc = bb_stg_authz(s, "write", err))) return rc;   /* PH03-W02-I02 P-01 (closes QA F-04): before any content outcome */
    if ((rc = bb_stg_wbegin(s, err))) return rc;
    rc = write_core(s, sc, kind, id, undo, src_rev, src_sha, base_rev, base_sha, prev_rev, prev_sha, actor, out, out_op_id, err);
    rc = bb_stg_wend(s, rc, err);
    if (rc) {
        if (out) memset(out, 0, sizeof *out);
        if (out_op_id) out_op_id[0] = 0;
    }
    return rc;
}

int bb_entity_restore(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, int64_t source_rev, const char *source_sha256,
                      int64_t base_rev, const char *base_sha256, const char *actor, bb_rev_ref *out, char out_op_id[37], bbf_error *err) {
    return write_entry(s, sc, kind, id, 0, source_rev, source_sha256, base_rev, base_sha256, 0, NULL, actor, out, out_op_id, err);
}

int bb_entity_undo(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, int64_t applied_rev, const char *applied_sha256,
                   int64_t expect_prev_rev, const char *expect_prev_sha256, const char *actor, bb_rev_ref *out, char out_op_id[37],
                   bbf_error *err) {
    return write_entry(s, sc, kind, id, 1, 0, NULL, applied_rev, applied_sha256, expect_prev_rev, expect_prev_sha256, actor, out, out_op_id, err);
}
