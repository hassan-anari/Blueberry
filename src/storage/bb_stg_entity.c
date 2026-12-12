/* C-STORAGE Phase 03 revisioned domain entities (workspace schema 5): create / update / tombstone with RFC 8785 digests,
 * immutable revision history, projection onto the Phase 02 relational tables (workspace, brand, content_item and its
 * content_revision history) in the same transaction, the m0005 backfill, autosave, workspace/brand lifecycle and the
 * persistent selection. Every statement binds the workspace and (except workspace-kind rows) the brand. New for Phase 03. */
#include "bb_stg_internal.h"
#include "bb_stg_json.h"
#include "bb_stg_emit.h"
#include "bb_stg_sync_internal.h"
#include "bb_stg_policy.h"
#include <stdlib.h>
#include <string.h>
#define BB_STG_M0005_MACROS_ONLY
#include "migrations/m0005_sync.h"

/* ---------------------------------------------------------------- time (RFC 3339 UTC, ms) */
static int64_t days_from_civil(int64_t y, unsigned m, unsigned d) {
    int64_t era;
    unsigned yoe, doy, doe;
    y -= m <= 2;
    era = (y >= 0 ? y : y - 399) / 400;
    yoe = (unsigned)(y - era * 400);
    doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (int64_t)doe - 719468;
}
int bb_stg_ms_to_utc(int64_t ms, char out[32]) {
    int64_t z, era, days = ms >= 0 ? ms / 86400000 : -((-ms + 86399999) / 86400000), rem = ms - days * 86400000, y;
    unsigned doe, yoe, doy, mp, d, m;
    z = days + 719468;
    era = (z >= 0 ? z : z - 146096) / 146097;
    doe = (unsigned)(z - era * 146097);
    yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    y = (int64_t)yoe + era * 400;
    doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    mp = (5 * doy + 2) / 153;
    d = doy - (153 * mp + 2) / 5 + 1;
    m = mp < 10 ? mp + 3 : mp - 9;
    y += m <= 2;
    if (y < 0 || y > 9999) { out[0] = 0; return BBF_E_ARG; }
    snprintf(out, 32, "%04d-%02u-%02uT%02d:%02d:%02d.%03dZ", (int)y, m % 13u, d % 32u, (int)(rem / 3600000) % 24, (int)(rem / 60000 % 60),
             (int)(rem / 1000 % 60), (int)(rem % 1000));
    return BBF_OK;
}
int bb_stg_utc_to_ms(const char *t, int64_t *out) {
    int y, mo, d, h, mi, se, ms = 0, n = 0, i;
    size_t l;
    if (!t) return BBF_E_ARG;
    l = strlen(t);
    if (l < 20 || t[l - 1] != 'Z') return BBF_E_FORMAT;
    for (i = 0; i < 19; i++) {
        int digit = t[i] >= '0' && t[i] <= '9';
        if ((i == 4 || i == 7) ? t[i] != '-' : i == 10 ? t[i] != 'T' : (i == 13 || i == 16) ? t[i] != ':' : !digit) return BBF_E_FORMAT;
    }
    if (sscanf(t, "%4d-%2d-%2dT%2d:%2d:%2d", &y, &mo, &d, &h, &mi, &se) != 6) return BBF_E_FORMAT;
    if (l > 20) {
        if (t[19] != '.' || l < 22 || l > 24) return BBF_E_FORMAT;
        for (i = 20; i < (int)l - 1; i++) { if (t[i] < '0' || t[i] > '9') return BBF_E_FORMAT; ms = ms * 10 + (t[i] - '0'); n++; }
        while (n++ < 3) ms *= 10;
    }
    if (mo < 1 || mo > 12 || d < 1 || d > 31 || h > 23 || mi > 59 || se > 59) return BBF_E_FORMAT;
    *out = (days_from_civil(y, (unsigned)mo, (unsigned)d) * 86400 + h * 3600 + mi * 60 + se) * 1000 + ms;
    return BBF_OK;
}

/* ---------------------------------------------------------------- kinds and validation */
static const char *const KINDS[] = { "workspace", "brand", "brand_profile", "content_item", "plan", "brief",
                                     "calendar_entry", "document", "asset", "approval", NULL };
static const char *const STAGES[] = { "draft", "planned", "scripting", "pre_production", "filming", "editing",
                                      "post_production", "review", "approved", "scheduled", "published", "archived", NULL };
/* policy/merge.v1.json immutable_fields (fixed at create) */
static const char *const IMM_BRIEF[] = { "content_id", NULL };
static const char *const IMM_CAL[] = { "content_id", NULL };
static const char *const IMM_DOC[] = { "content_id", "doc_kind", NULL };
static const char *const IMM_ASSET[] = { "content_id", "sha256", "size", NULL };
static const char *const IMM_APPROVAL[] = { "target", "approver", "granted_at", NULL };

int bb_stg_kind_valid(const char *k) {
    int i;
    if (!k) return 0;
    for (i = 0; KINDS[i]; i++) if (!strcmp(KINDS[i], k)) return 1;
    return 0;
}
int bb_stg_stage_valid(const char *s) {
    int i;
    if (!s) return 0;
    for (i = 0; STAGES[i]; i++) if (!strcmp(STAGES[i], s)) return 1;
    return 0;
}
static const char *const *immutable_of(const char *kind) {
    if (!strcmp(kind, "brief")) return IMM_BRIEF;
    if (!strcmp(kind, "calendar_entry")) return IMM_CAL;
    if (!strcmp(kind, "document")) return IMM_DOC;
    if (!strcmp(kind, "asset")) return IMM_ASSET;
    if (!strcmp(kind, "approval")) return IMM_APPROVAL;
    return NULL;
}
const char *const *bb_stg_immutable_fields(const char *kind) { return kind ? immutable_of(kind) : NULL; }
static size_t cp_len(const char *s) {   /* code points of valid UTF-8 */
    size_t n = 0;
    for (; *s; s++) if (((unsigned char)*s & 0xC0) != 0x80) n++;
    return n;
}
static int str_member(const bb_json *d, const char *k, size_t minc, size_t maxc, int required, bbf_error *err) {
    const bb_json *v = bb_json_get(d, k);
    size_t n;
    if (!v) return required ? bbf_err(err, BBF_E_ARG, "storage", "data.%s is required", k) : BBF_OK;
    if (v->t != BB_JSTR) return bbf_err(err, BBF_E_ARG, "storage", "data.%s must be a string", k);
    n = cp_len(v->s);
    if (n < minc || n > maxc) return bbf_err(err, BBF_E_ARG, "storage", "data.%s length out of range", k);
    return BBF_OK;
}

/* storage-side guards of a <Kind>Data document (full schema validation is the contract reader/writer's job) */
static int token_ok(const char *t) {   /* compat.v1 token_pattern ^[a-z][a-z0-9_.]{0,63}$ */
    size_t i, n;
    if (!t || !(t[0] >= 'a' && t[0] <= 'z')) return 0;
    n = strlen(t);
    if (n > 64) return 0;
    for (i = 1; i < n; i++) if (!((t[i] >= 'a' && t[i] <= 'z') || (t[i] >= '0' && t[i] <= '9') || t[i] == '_' || t[i] == '.')) return 0;
    return 1;
}
/* keep_stage: an unknown (future) stage equal to it is accepted unchanged ("*": reader profile, any token) */
int bb_stg_validate_data(const char *kind, const char *id, const bbf_scope *sc, const bb_json *d, const char *keep_stage, bbf_error *err) {
    int rc;
    if (!d || d->t != BB_JOBJ) return bbf_err(err, BBF_E_FORMAT, "storage", "entity data must be a JSON object");
    if (!strcmp(kind, "workspace")) return str_member(d, "name", 1, 200, 1, err);
    if (!strcmp(kind, "brand")) {
        const char *loc = bb_json_get_str(d, "locale");
        const bb_json *a = bb_json_get(d, "archived_at");
        int64_t ms;
        if ((rc = str_member(d, "name", 1, 200, 1, err))) return rc;
        if (!loc || (strcmp(loc, "fa") && strcmp(loc, "en"))) return bbf_err(err, BBF_E_ARG, "storage", "data.locale must be fa or en");
        if (!a || (a->t != BB_JNULL && (a->t != BB_JSTR || bb_stg_utc_to_ms(a->s, &ms))))
            return bbf_err(err, BBF_E_ARG, "storage", "data.archived_at must be null or a UTC timestamp");
        return BBF_OK;
    }
    if (!strcmp(kind, "brand_profile")) {
        if (sc && id && strcmp(id, sc->brand_id)) return bbf_err(err, BBF_E_ARG, "storage", "brand_profile id must equal its brand id");
        return BBF_OK;
    }
    if (!strcmp(kind, "content_item")) {
        const bb_json *ls = bb_json_get(d, "legacy_status");
        if ((rc = str_member(d, "title", 1, 500, 1, err))) return rc;
        {
            const char *st = bb_json_get_str(d, "stage");
            int ok = bb_stg_stage_valid(st) || (keep_stage && st && token_ok(st) && (!strcmp(keep_stage, "*") || !strcmp(keep_stage, st)));
            if (!ok) return bbf_err(err, BBF_E_ARG, "storage", "data.stage is not a ContentStage (an unknown stage is read-only)");
        }
        if (ls && ls->t != BB_JNULL && (ls->t != BB_JSTR || !ls->s[0] || cp_len(ls->s) > 40))
            return bbf_err(err, BBF_E_ARG, "storage", "data.legacy_status must be null or a string of at most 40 characters");
        return BBF_OK;
    }
    return BBF_OK;
}

/* top-level JSON pointers whose canonical value differs (members added, removed or changed); owned JSON array text */
char *bb_stg_changed_fields(const bb_json *a, const bb_json *b) {
    bb_stg_buf o;
    size_t i;
    int n = 0;
    memset(&o, 0, sizeof o);
    bb_stg_buf_add(&o, "[");
    if (a && b && a->t == BB_JOBJ && b->t == BB_JOBJ) {
        for (i = 0; i < b->n; i++) {
            const bb_json *av = bb_json_get(a, b->keys[i]);
            if (!av || !bb_json_equal(av, b->v[i])) {
                char ptr[300];
                snprintf(ptr, sizeof ptr, "/%s", b->keys[i]);
                if (n++) bb_stg_buf_add(&o, ",");
                bb_stg_buf_json_str(&o, ptr);
            }
        }
        for (i = 0; i < a->n; i++)
            if (!bb_json_get(b, a->keys[i])) {
                char ptr[300];
                snprintf(ptr, sizeof ptr, "/%s", a->keys[i]);
                if (n++) bb_stg_buf_add(&o, ",");
                bb_stg_buf_json_str(&o, ptr);
            }
    }
    bb_stg_buf_add(&o, "]");
    return bb_stg_buf_take(&o);
}

static int check_immutable(const char *kind, const bb_json *base, const bb_json *next, bbf_error *err) {
    const char *const *f = immutable_of(kind);
    int i;
    for (i = 0; f && f[i]; i++) {
        const bb_json *a = bb_json_get(base, f[i]), *b = bb_json_get(next, f[i]);
        if ((a == NULL) != (b == NULL) || (a && !bb_json_equal(a, b)))
            return bbf_err(err, BBF_E_ARG, "storage", "data.%s is immutable after create (merge.v1 immutable_fields)", f[i]);
    }
    return BBF_OK;
}

/* ---------------------------------------------------------------- heads */
int bb_stg_head_load(bbf_store *s, const char *kind, const char *id, bb_stg_head *h) {
    sqlite3_stmt *st = bb_stg_prep(s->db, "SELECT workspace_id, brand_id, rev, sha256, data, deleted_ms IS NOT NULL, synced_rev,"
                                          " synced_sha256, created_ms, updated_ms, origin, parent_rev FROM entity_head WHERE kind=? AND id=?",
                                   "ss", kind, id);
    int found = 0;
    memset(h, 0, sizeof *h);
    if (st && sqlite3_step(st) == SQLITE_ROW) {
        found = 1;
        bbf_strlcpy(h->workspace_id, bb_stg_col(st, 0), sizeof h->workspace_id);
        bbf_strlcpy(h->brand_id, bb_stg_col(st, 1), sizeof h->brand_id);
        h->rev = sqlite3_column_int64(st, 2);
        bbf_strlcpy(h->sha256, bb_stg_col(st, 3), sizeof h->sha256);
        h->data = sqlite3_column_type(st, 4) == SQLITE_NULL ? NULL : bbf_strdup(bb_stg_col(st, 4));
        h->deleted = sqlite3_column_int(st, 5);
        h->synced_rev = sqlite3_column_type(st, 6) == SQLITE_NULL ? 0 : sqlite3_column_int64(st, 6);
        bbf_strlcpy(h->synced_sha256, bb_stg_col(st, 7), sizeof h->synced_sha256);
        h->created_ms = sqlite3_column_int64(st, 8);
        h->updated_ms = sqlite3_column_int64(st, 9);
        bbf_strlcpy(h->origin, bb_stg_col(st, 10), sizeof h->origin);
        h->parent_rev = sqlite3_column_type(st, 11) == SQLITE_NULL ? 0 : sqlite3_column_int64(st, 11);
    }
    sqlite3_finalize(st);
    h->found = found;
    return found;
}
void bb_stg_head_free(bb_stg_head *h) { if (h) { bbf_free(h->data); h->data = NULL; } }

/* scope: workspace-kind heads are visible to every brand of their workspace; everything else only to its brand.
 * NOT_FOUND when absent from the workspace, FORBIDDEN when it belongs to another brand (as Phase 02 locate()). */
int bb_stg_head_scope(const bb_stg_head *h, const char *kind, const bbf_scope *sc, bbf_error *err) {
    if (!h->found || strcmp(h->workspace_id, sc->workspace_id)) return bbf_err(err, BBF_E_NOT_FOUND, "storage", "%s not found", kind);
    if (strcmp(kind, "workspace") && strcmp(h->brand_id, sc->brand_id)) return bbf_err(err, BBF_E_FORBIDDEN, "storage", "%s belongs to another brand", kind);
    return BBF_OK;
}

int bb_stg_link_state(bbf_store *s, char out[16]) {
    sqlite3_stmt *st;
    out[0] = 0;
    if (s->schema < BB_STG_SCHEMA_SYNC) { bbf_strlcpy(out, "local", 16); return BBF_OK; }
    st = bb_stg_prep(s->db, "SELECT link_state FROM sync_state WHERE workspace_id=?", "s", s->id);
    if (st && sqlite3_step(st) == SQLITE_ROW) bbf_strlcpy(out, bb_stg_col(st, 0), 16);
    sqlite3_finalize(st);
    if (!out[0]) bbf_strlcpy(out, "local", 16);
    return BBF_OK;
}
int bb_stg_sync_active(bbf_store *s) {
    char ls[16];
    bb_stg_link_state(s, ls);
    return !strcmp(ls, "linked") || !strcmp(ls, "paused");
}

/* ---------------------------------------------------------------- projections onto the Phase 02 tables */
#define CONTENT_SNAPSHOT_SQL "json_object('id',id,'title',title,'status',status,'rev',rev,'created_ms',created_ms,'updated_ms',updated_ms,'deleted_ms',deleted_ms)"

static int content_history_row(bbf_store *s, const char *id, const char *op, bbf_error *err) {
    int rc = bb_stg_step_done(bb_stg_prep(s->db,
        "INSERT INTO content_revision(content_id,rev,parent_rev,workspace_id,brand_id,op,snapshot,created_ms)"
        " SELECT id, rev, CASE WHEN rev=1 THEN NULL ELSE rev-1 END, workspace_id, brand_id, ?, " CONTENT_SNAPSHOT_SQL ", updated_ms"
        " FROM content_item WHERE id=?", "ss", op, id));
    return rc ? bb_stg_map(s->db, rc, err, "content revision") : BBF_OK;
}

static int project(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, const bb_json *d, int create,
                   int deleted, int64_t now, bbf_error *err) {
    int rc = SQLITE_OK;
    if (!strcmp(kind, "workspace")) {
        if (deleted) return bbf_err(err, BBF_E_UNSUPPORTED, "storage", "a workspace is not deleted through entity sync");
        rc = bb_stg_step_done(bb_stg_prep(s->db, "UPDATE workspace SET name=?, rev=rev+1 WHERE id=?", "ss", bb_json_get_str(d, "name"), id));
    } else if (!strcmp(kind, "brand")) {
        if (create) {
            rc = bb_stg_step_done(bb_stg_prep(s->db, "INSERT INTO brand(id,workspace_id,name,locale,created_ms,updated_ms) VALUES(?,?,?,?,?,?)",
                                              "ssssII", id, sc->workspace_id, bb_json_get_str(d, "name"), bb_json_get_str(d, "locale"), now, now));
        } else if (deleted) {
            rc = bb_stg_step_done(bb_stg_prep(s->db, "UPDATE brand SET archived_ms=COALESCE(archived_ms,?), rev=rev+1, updated_ms=? WHERE id=? AND workspace_id=?",
                                              "IIss", now, now, id, sc->workspace_id));
        } else {
            const char *a = bb_json_get_str(d, "archived_at");
            int64_t ams = 0;
            if (a) bb_stg_utc_to_ms(a, &ams);
            rc = bb_stg_step_done(bb_stg_prep(s->db, "UPDATE brand SET name=?, locale=?, archived_ms=CASE WHEN ?=0 THEN NULL ELSE ? END, rev=rev+1, updated_ms=?"
                                                     " WHERE id=? AND workspace_id=?", "ssIIIss", bb_json_get_str(d, "name"),
                                              bb_json_get_str(d, "locale"), ams, ams, now, id, sc->workspace_id));
        }
    } else if (!strcmp(kind, "content_item")) {
        const char *ls = d ? bb_json_get_str(d, "legacy_status") : NULL, *stage = d ? bb_json_get_str(d, "stage") : NULL;
        const char *status = ls ? ls : stage;
        /* an unknown (future) stage stays verbatim in the entity data; the local columns keep a known stage and mirror the
         * token in status only when it fits (read-only for the Phase 02 API, compat.v1 ContentStage fallback) */
        if (stage && !bb_stg_stage_valid(stage)) { if (!ls && strlen(stage) > 40) status = NULL; stage = NULL; }
        if (create) {
            rc = bb_stg_step_done(bb_stg_prep(s->db, "INSERT INTO content_item(id,workspace_id,brand_id,title,status,stage,legacy_status,rev,created_ms,updated_ms)"
                                                     " VALUES(?,?,?,?,COALESCE(?,'draft'),COALESCE(?,'draft'),?,1,?,?)", "sssssssII", id, sc->workspace_id, sc->brand_id,
                                              bb_json_get_str(d, "title"), status, stage, ls, now, now));
            if (!rc) return content_history_row(s, id, "create", err);
        } else if (deleted) {
            rc = bb_stg_step_done(bb_stg_prep(s->db, "UPDATE content_item SET rev=rev+1, updated_ms=?, deleted_ms=? WHERE id=? AND workspace_id=? AND brand_id=?",
                                              "IIsss", now, now, id, sc->workspace_id, sc->brand_id));
            if (!rc) return content_history_row(s, id, "delete", err);
        } else {
            rc = bb_stg_step_done(bb_stg_prep(s->db, "UPDATE content_item SET title=?, status=COALESCE(?,status), stage=COALESCE(?,stage), legacy_status=?, rev=rev+1, updated_ms=?,"
                                                     " deleted_ms=NULL WHERE id=? AND workspace_id=? AND brand_id=?", "ssssIsss",
                                              bb_json_get_str(d, "title"), status, stage, ls, now, id, sc->workspace_id, sc->brand_id));
            if (!rc) return content_history_row(s, id, "update", err);
        }
    }
    return rc ? bb_stg_map(s->db, rc, err, "entity projection") : BBF_OK;
}

/* ---------------------------------------------------------------- core write (inside a write transaction) */
static int insert_revision(bbf_store *s, const bb_stg_rev_in *r, bbf_error *err) {
    int rc = bb_stg_step_done(bb_stg_prep(s->db,
        "INSERT INTO entity_revision(kind,id,rev,sha256,parent_rev,parent_sha256,workspace_id,brand_id,op,data,deleted,origin,op_id,"
        "origin_device_id,changed_fields,created_ms) VALUES(?,?,?,?,CASE WHEN ?>1 THEN ?-1 ELSE NULL END,?,?,?,?,json(?),?,?,?,?,?,?)"
        " ON CONFLICT(kind,id,rev,sha256) DO NOTHING",
        "ssIsIIsssssissssI", r->kind, r->id, r->rev, r->sha256, r->rev, r->rev, r->parent_sha256, r->workspace_id, r->brand_id, r->op,
        r->data, r->deleted, r->origin, r->op_id, r->origin_device, r->changed_fields, r->created_ms));
    return rc ? bb_stg_map(s->db, rc, err, "entity revision") : BBF_OK;
}
int bb_stg_revision_insert(bbf_store *s, const bb_stg_rev_in *r, bbf_error *err) { return insert_revision(s, r, err); }

int bb_stg_head_put(bbf_store *s, const bb_stg_rev_in *r, int64_t created_ms, int insert, bbf_error *err) {
    int rc;
    if (insert)
        rc = bb_stg_step_done(bb_stg_prep(s->db,
            "INSERT INTO entity_head(kind,id,workspace_id,brand_id,rev,parent_rev,sha256,data,deleted_ms,created_ms,updated_ms,origin)"
            " VALUES(?,?,?,?,?,CASE WHEN ?>1 THEN ?-1 ELSE NULL END,?,json(?),CASE WHEN ?=1 THEN ? ELSE NULL END,?,?,?)",
            "ssssIIIssIIIIs", r->kind, r->id, r->workspace_id, r->brand_id, r->rev, r->rev, r->rev, r->sha256, r->data,
            (int64_t)r->deleted, r->created_ms, created_ms, r->created_ms, r->origin));
    else
        rc = bb_stg_step_done(bb_stg_prep(s->db,
            "UPDATE entity_head SET rev=?, parent_rev=CASE WHEN ?>1 THEN ?-1 ELSE NULL END, sha256=?, data=json(?),"
            " deleted_ms=CASE WHEN ?=1 THEN COALESCE(deleted_ms,?) ELSE NULL END, updated_ms=?, origin=? WHERE kind=? AND id=?",
            "IIIssIIIsss", r->rev, r->rev, r->rev, r->sha256, r->data, (int64_t)r->deleted, r->created_ms, r->created_ms, r->origin,
            r->kind, r->id));
    if (rc) return bb_stg_map(s->db, rc, err, "entity head");
    if (!insert && sqlite3_changes(s->db) != 1) return bbf_err(err, BBF_E_INTERNAL, "storage", "entity head vanished");
    return BBF_OK;
}

/* queues the synced op of a revision; joins the open transaction */
int bb_stg_enqueue_rev(bbf_store *s, const bbf_scope *sc, const bb_stg_rev_in *r, int64_t base_rev, const char *base_sha,
                       char out_op_id[37], bbf_error *err) {
    char key[192], kindtok[64], op_id[37];
    int64_t now = bbf_unix_ms();
    int rc;
    /* BB-SYNC-I01: a local-only entity never enters the outbox (canonical emission boundary, fail closed) */
    if ((rc = bb_stg_emit_enqueue_check(s, r->kind, r->id, r->deleted ? NULL : r->data, err))) return rc;
    snprintf(kindtok, sizeof kindtok, "%s.%s", r->kind, r->op);
    snprintf(key, sizeof key, "%s:%s:%s:%lld", kindtok, r->kind, r->id, (long long)r->rev);
    {
        /* the plain SPEC §4.3 key while this device never used it; the same revision (same key and digest) is queued once */
        sqlite3_stmt *st = bb_stg_prep(s->db, "SELECT op_id, sha256 IS ? FROM pending_operation WHERE idempotency_key=?", "ss",
                                       r->deleted ? NULL : r->sha256, key);
        int same = -1, op_keyed;
        if (st && sqlite3_step(st) == SQLITE_ROW) { bbf_strlcpy(op_id, bb_stg_col(st, 0), sizeof op_id); same = sqlite3_column_int(st, 1); }
        sqlite3_finalize(st);
        if (same == 1 && !(s->schema >= BB_STG_SCHEMA_SCOPE && s->rebase_of[0])) { if (out_op_id) bbf_strlcpy(out_op_id, op_id, 37); return BBF_OK; }
        if (r->op_id && r->op_id[0]) bbf_strlcpy(op_id, r->op_id, sizeof op_id);
        else if (bb_stg_uuid(op_id)) return bbf_err(err, BBF_E_INTERNAL, "storage", "no OS randomness for ids");
        /* F-2: a genuinely new operation for an already used rev number (a rebased replacement, or any revision whose number
         * this device already queued) gets a distinct durable key derived from its own op id: collision-free per device,
         * and stored once, so every retry carries the same key and payload. Schema 5 keeps the m0005 digest suffix. */
        op_keyed = (s->schema >= BB_STG_SCHEMA_SCOPE && s->rebase_of[0]) || same != -1;
        if (op_keyed) {
            size_t kl = strlen(key);
            if (s->schema >= BB_STG_SCHEMA_SCOPE) {
                if (kl + 38 > sizeof key) return bbf_err(err, BBF_E_INTERNAL, "storage", "idempotency key too long");
                key[kl] = ':';
                memcpy(key + kl + 1, op_id, 36);
                key[kl + 37] = 0;
            } else {
                const char *tag = r->deleted ? "tombstone0000000" : r->sha256;
                if (kl + 18 > sizeof key) return bbf_err(err, BBF_E_INTERNAL, "storage", "idempotency key too long");
                key[kl] = ':';
                memcpy(key + kl + 1, tag, 16);
                key[kl + 17] = 0;
                st = bb_stg_prep(s->db, "SELECT sha256 IS ? FROM pending_operation WHERE idempotency_key=?", "ss", r->deleted ? NULL : r->sha256, key);
                if (st && sqlite3_step(st) == SQLITE_ROW)
                    { sqlite3_finalize(st); return bbf_err(err, BBF_E_CONFLICT, "storage", "idempotency key %s already queued", key); }
                sqlite3_finalize(st);
            }
        }
    }
    if (s->schema >= BB_STG_SCHEMA_SCOPE) {
        /* F-3: the workspace entity's ops live in workspace scope (brand NULL), never under a brand */
        rc = bb_stg_step_done(bb_stg_prep(s->db,
            "INSERT INTO pending_operation(op_id,seq,workspace_id,brand_id,entity,entity_id,entity_rev,kind,idempotency_key,payload,state,"
            "created_ms,updated_ms,op_kind,sha256,base_rev,base_sha256,changed_fields,effect,replaces_op_id) VALUES(?,(SELECT COALESCE(MAX(seq),0)+1 FROM pending_operation),"
            "?,?,?,?,?,?,?,json_object('op',?,'base_rev',NULLIF(?,0)),'pending',?,?,?,?,NULLIF(?,0),?,?,'unsent',?)",
            "sssssIsssIIIssIsss", op_id, sc->workspace_id, !strcmp(r->kind, "workspace") ? NULL : sc->brand_id, r->kind, r->id, r->rev, kindtok, key, r->op,
            base_rev > 0 ? base_rev : (int64_t)0, now, now, r->op, r->deleted ? NULL : r->sha256, base_rev > 0 ? base_rev : (int64_t)0,
            base_sha, r->changed_fields, s->rebase_of[0] ? s->rebase_of : NULL));
        if (rc) return bb_stg_map(s->db, rc, err, "enqueue revision");
        if (out_op_id) bbf_strlcpy(out_op_id, op_id, 37);
        return BBF_OK;
    }
    rc = bb_stg_step_done(bb_stg_prep(s->db,
        "INSERT INTO pending_operation(op_id,seq,workspace_id,brand_id,entity,entity_id,entity_rev,kind,idempotency_key,payload,state,"
        "created_ms,updated_ms,op_kind,sha256,base_rev,base_sha256,changed_fields) VALUES(?,(SELECT COALESCE(MAX(seq),0)+1 FROM pending_operation),"
        "?,?,?,?,?,?,?,json_object('op',?,'base_rev',NULLIF(?,0)),'pending',?,?,?,?,NULLIF(?,0),?,?)",
        "sssssIsssIIIssIss", op_id, sc->workspace_id, sc->brand_id, r->kind, r->id, r->rev, kindtok, key, r->op,
        base_rev > 0 ? base_rev : (int64_t)0, now, now, r->op, r->deleted ? NULL : r->sha256, base_rev > 0 ? base_rev : (int64_t)0,
        base_sha, r->changed_fields));
    if (rc) return bb_stg_map(s->db, rc, err, "enqueue revision");
    if (out_op_id) bbf_strlcpy(out_op_id, op_id, 37);
    return BBF_OK;
}

int bb_stg_entity_write(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, const char *op,
                        const char *data_json, int64_t base_rev, const char *base_sha, const char *origin, int enqueue,
                        int project_tables, bb_rev_ref *out, char out_op_id[37], bbf_error *err) {
    bb_stg_head h;
    bb_json *d = NULL, *bd = NULL;
    char *canon = NULL, *changed = NULL, sha[65], pre_op[37] = "";
    bb_stg_rev_in r;
    int create = !strcmp(op, "create"), del = !strcmp(op, "delete"), rc = BBF_OK;
    int64_t now = bbf_unix_ms();
    char *policy_doc = NULL;
    if (out_op_id) out_op_id[0] = 0;
    /* PH03-W02-I02 P-01: the store's authority before any content outcome (every local writer passes here) */
    if (s->schema >= BB_STG_SCHEMA_SYNC && !s->authz_checked) {
        rc = bb_stg_authz(s, !strcmp(kind, "approval") ? "approve" : !strcmp(kind, "brand") ? "manage_brand" : del ? "delete" : "write", err);
        if (rc) return rc;
    }
    bb_stg_head_load(s, kind, id, &h);
    if (create) {
        if (h.found) { bb_stg_head_free(&h); return bbf_err(err, BBF_E_CONFLICT, "storage", "already_exists: %s %s exists (ids are never reused)", kind, id); }
    } else {
        if ((rc = bb_stg_head_scope(&h, kind, sc, err))) { bb_stg_head_free(&h); return rc; }
        if (h.deleted) { bb_stg_head_free(&h); return bbf_err(err, BBF_E_STATE, "storage", "deleted: %s %s is a tombstone", kind, id); }
        if (h.rev != base_rev || (base_sha && strcmp(base_sha, h.sha256)))
            { rc = bbf_err(err, BBF_E_CONFLICT, "storage", "stale_base: base rev %lld, head rev %lld", (long long)base_rev, (long long)h.rev); bb_stg_head_free(&h); return rc; }
    }
    /* PH03-W02-I02 D-01/D-02/D-03 + brief uniqueness: may refuse, rewrite /stage (demotion) or demote a parent first */
    rc = bb_stg_policy_write(s, sc, kind, id, op, origin, &h, data_json, &policy_doc, err);
    if (rc) { bb_stg_head_free(&h); return rc; }
    if (policy_doc) data_json = policy_doc;
    if (!del) {
        char perr[96];
        if (!data_json || strlen(data_json) > BB_STG_ENTITY_MAX_BYTES) { bb_stg_head_free(&h); return bbf_err(err, BBF_E_ARG, "storage", "entity data missing or larger than %u bytes", (unsigned)BB_STG_ENTITY_MAX_BYTES); }
        d = bb_json_parse(data_json, strlen(data_json), perr, sizeof perr);
        if (!d) { bb_stg_head_free(&h); return bbf_err(err, BBF_E_FORMAT, "storage", "entity data: %s", perr); }
        if (!create && h.data) bd = bb_json_parse(h.data, strlen(h.data), NULL, 0);
        rc = bb_stg_validate_data(kind, id, sc, d, bd ? bb_json_get_str(bd, "stage") : NULL, err);
        if (!rc && bd) {
            rc = check_immutable(kind, bd, d, err);
            if (!rc) changed = bb_stg_changed_fields(bd, d);
        }
        if (!rc) { canon = bb_json_canonical(d); if (!canon) rc = bbf_err(err, BBF_E_INTERNAL, "storage", "out of memory"); }
        if (!rc) bbf_sha256_hex(canon, strlen(canon), sha);
    } else bbf_strlcpy(sha, BB_JCS_NULL_SHA256, sizeof sha);
    if (!rc && enqueue && bb_stg_sync_active(s) && bb_stg_uuid(pre_op)) rc = bbf_err(err, BBF_E_INTERNAL, "storage", "no OS randomness for ids");
    if (!rc) {
        memset(&r, 0, sizeof r);
        r.op_id = pre_op[0] ? pre_op : NULL;
        r.kind = kind; r.id = id; r.op = op; r.origin = origin;
        r.rev = create ? 1 : h.rev + 1;
        r.sha256 = sha;
        r.parent_sha256 = create ? NULL : h.sha256;
        r.workspace_id = sc->workspace_id;
        r.brand_id = !strcmp(kind, "workspace") ? NULL : sc->brand_id;
        r.data = del ? NULL : data_json;
        r.deleted = del;
        r.changed_fields = changed;
        r.created_ms = now;
        rc = insert_revision(s, &r, err);
        if (!rc && project_tables) rc = project(s, sc, kind, id, d, create, del, now, err);   /* brand row precedes its head (FK) */
        if (!rc) rc = bb_stg_head_put(s, &r, now, create, err);
        if (!rc) bbf_crash_point("storage.entity.after_revision");
        if (!rc && pre_op[0]) {
            char opid[37] = "";
            rc = bb_stg_enqueue_rev(s, sc, &r, create ? 0 : h.rev, create ? NULL : h.sha256, opid, err);
            if (!rc && out_op_id) bbf_strlcpy(out_op_id, opid, 37);
            if (!rc) bbf_crash_point("storage.entity.after_enqueue");
        }
        if (!rc && out) { out->rev = r.rev; bbf_strlcpy(out->sha256, sha, sizeof out->sha256); }
    }
    bb_json_free(d); bb_json_free(bd); bbf_free(canon); bbf_free(changed); bb_stg_head_free(&h); bbf_free(policy_doc);
    return rc;
}

static int need5(bbf_store *s, const bbf_scope *sc, bbf_error *err) {
    int rc;
    if (!s) return bbf_err(err, BBF_E_ARG, "storage", "NULL handle");
    rc = bb_stg_check_scope(s, sc, err);
    if (rc) return rc;
    if (s->schema < BB_STG_SCHEMA_SYNC) return bbf_err(err, BBF_E_STATE, "storage", "entities require schema 5");
    return BBF_OK;
}

int bb_entity_create(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, const char *data_json,
                     char out_id[37], bb_rev_ref *out, char out_op_id[37], bbf_error *err) {
    char nid[37];
    int rc;
    if (out_id) out_id[0] = 0;
    if (out_op_id) out_op_id[0] = 0;
    if ((rc = need5(s, sc, err))) return rc;
    if (!bb_stg_kind_valid(kind)) return bbf_err(err, BBF_E_ARG, "storage", "unknown entity kind");
    if (!strcmp(kind, "workspace")) return bbf_err(err, BBF_E_UNSUPPORTED, "storage", "workspaces are created with bbf_store_create_workspace");
    if (id) { if (!bb_stg_valid_id(id) || !strcmp(id, "00000000-0000-0000-0000-000000000000")) return bbf_err(err, BBF_E_ARG, "storage", "invalid entity id"); bbf_strlcpy(nid, id, sizeof nid); }
    else if (!strcmp(kind, "brand_profile")) bbf_strlcpy(nid, sc->brand_id, sizeof nid);
    else if (bb_stg_uuid(nid)) return bbf_err(err, BBF_E_INTERNAL, "storage", "no OS randomness for ids");
    if (!strcmp(kind, "brand")) return bbf_err(err, BBF_E_UNSUPPORTED, "storage", "brands are created with bbf_brand_create (scope needs the new brand)");
    rc = bb_stg_wbegin(s, err);
    if (rc) return rc;
    rc = bb_stg_entity_write(s, sc, kind, nid, "create", data_json, 0, NULL, "local", 1, 1, out, out_op_id, err);
    rc = bb_stg_wend(s, rc, err);
    if (rc) { if (out_op_id) out_op_id[0] = 0; return rc; }
    if (out_id) bbf_strlcpy(out_id, nid, 37);
    return BBF_OK;
}

int bb_entity_update(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, int64_t base_rev, const char *base_sha256,
                     const char *data_json, bb_rev_ref *out, char out_op_id[37], bbf_error *err) {
    int rc;
    if (out_op_id) out_op_id[0] = 0;
    if ((rc = need5(s, sc, err))) return rc;
    if (!bb_stg_kind_valid(kind) || !bb_stg_valid_id(id) || base_rev < 1) return bbf_err(err, BBF_E_ARG, "storage", "invalid entity reference");
    rc = bb_stg_wbegin(s, err);
    if (rc) return rc;
    rc = bb_stg_entity_write(s, sc, kind, id, "update", data_json, base_rev, base_sha256, "local", 1, 1, out, out_op_id, err);
    rc = bb_stg_wend(s, rc, err);
    if (rc && out_op_id) out_op_id[0] = 0;
    return rc;
}

int bb_entity_delete(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, int64_t base_rev, const char *base_sha256,
                     char out_op_id[37], bbf_error *err) {
    int rc;
    if (out_op_id) out_op_id[0] = 0;
    if ((rc = need5(s, sc, err))) return rc;
    if (!bb_stg_kind_valid(kind) || !bb_stg_valid_id(id) || base_rev < 1) return bbf_err(err, BBF_E_ARG, "storage", "invalid entity reference");
    if (!strcmp(kind, "workspace")) return bbf_err(err, BBF_E_UNSUPPORTED, "storage", "a workspace is not deleted through entity sync");
    rc = bb_stg_wbegin(s, err);
    if (rc) return rc;
    rc = bb_stg_entity_write(s, sc, kind, id, "delete", NULL, base_rev, base_sha256, "local", 1, 1, NULL, out_op_id, err);
    rc = bb_stg_wend(s, rc, err);
    if (rc && out_op_id) out_op_id[0] = 0;
    return rc;
}

/* ---------------------------------------------------------------- reads */
#define ENVELOPE_SQL(alias) \
    "json_object('kind'," alias ".kind,'id'," alias ".id,'workspace_id'," alias ".workspace_id,'brand_id'," alias ".brand_id,'rev'," alias ".rev," \
    "'parent_rev'," alias ".parent_rev,'sha256'," alias ".sha256,'created_at',bb_utc(" alias ".created_ms),'updated_at',bb_utc(" alias ".updated_ms)," \
    "'deleted_at',bb_utc(" alias ".deleted_ms),'origin_device_id',(SELECT r.origin_device_id FROM entity_revision r WHERE r.kind=" alias ".kind" \
    " AND r.id=" alias ".id AND r.rev=" alias ".rev AND r.sha256=" alias ".sha256),'data',json(" alias ".data),'local',json_object('origin'," alias ".origin," \
    "'synced_rev'," alias ".synced_rev,'synced_sha256'," alias ".synced_sha256,'pending_ops',(SELECT count(*) FROM pending_operation p" \
    " WHERE p.entity=" alias ".kind AND p.entity_id=" alias ".id AND p.state NOT IN ('succeeded','failed'))))"

char *bb_entity_get_json(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, bbf_error *err) {
    bb_stg_head h;
    char *out;
    if (need5(s, sc, err)) return NULL;
    if (!bb_stg_kind_valid(kind) || !bb_stg_valid_id(id)) { bbf_err(err, BBF_E_ARG, "storage", "invalid entity reference"); return NULL; }
    bb_stg_head_load(s, kind, id, &h);
    if (bb_stg_head_scope(&h, kind, sc, err)) { bb_stg_head_free(&h); return NULL; }
    bb_stg_head_free(&h);
    out = bb_stg_query_json(s->db, "SELECT " ENVELOPE_SQL("h") " FROM entity_head h WHERE h.kind=? AND h.id=?", "ss", kind, id);
    if (!out) bbf_err(err, BBF_E_DB, "storage", "entity read failed");
    return out;
}

char *bb_entity_list_json(bbf_store *s, const bbf_scope *sc, const char *kind, int include_deleted, bbf_error *err) {
    char *out;
    if (need5(s, sc, err)) return NULL;
    if (!bb_stg_kind_valid(kind)) { bbf_err(err, BBF_E_ARG, "storage", "unknown entity kind"); return NULL; }
    out = bb_stg_query_json(s->db, "SELECT COALESCE(json_group_array(json(j)),'[]') FROM (SELECT " ENVELOPE_SQL("h") " AS j FROM entity_head h"
                                   " WHERE h.kind=?1 AND h.workspace_id=?2 AND (?1='workspace' OR h.brand_id=?3) AND (?4=1 OR h.deleted_ms IS NULL)"
                                   " ORDER BY h.created_ms, h.id)", "sssi", kind, sc->workspace_id, sc->brand_id, include_deleted ? 1 : 0);
    if (!out) bbf_err(err, BBF_E_DB, "storage", "entity list failed");
    return out;
}

char *bb_entity_history_json(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, bbf_error *err) {
    bb_stg_head h;
    if (need5(s, sc, err)) return NULL;
    if (!bb_stg_kind_valid(kind) || !bb_stg_valid_id(id)) { bbf_err(err, BBF_E_ARG, "storage", "invalid entity reference"); return NULL; }
    bb_stg_head_load(s, kind, id, &h);
    if (bb_stg_head_scope(&h, kind, sc, err)) { bb_stg_head_free(&h); return NULL; }
    bb_stg_head_free(&h);
    return bb_stg_query_json(s->db, "SELECT COALESCE(json_group_array(json_object('rev',r.rev,'sha256',r.sha256,'parent_rev',r.parent_rev,"
                                    "'parent_sha256',r.parent_sha256,'op',r.op,'deleted',json(CASE r.deleted WHEN 1 THEN 'true' ELSE 'false' END),"
                                    "'payload_purged',json(CASE r.payload_purged WHEN 1 THEN 'true' ELSE 'false' END),'origin',r.origin,'op_id',r.op_id,"
                                    "'changed_fields',json(r.changed_fields),'created_at',bb_utc(r.created_ms),'on_head',"
                                    "json(CASE WHEN r.rev=h.rev AND r.sha256=h.sha256 THEN 'true' ELSE 'false' END))),'[]')"
                                    " FROM (SELECT * FROM entity_revision WHERE kind=?1 AND id=?2 ORDER BY rev, created_ms, sha256) r"
                                    " JOIN entity_head h ON h.kind=r.kind AND h.id=r.id", "ss", kind, id);
}

/* ---------------------------------------------------------------- Phase 02 API bridge (content, brand, workspace) */
static int need5_ws(bbf_store *s, const bbf_scope *sc, bbf_error *err) {
    int rc;
    if (!s) return bbf_err(err, BBF_E_ARG, "storage", "NULL handle");
    rc = bb_stg_check_scope_ws(s, sc, err);
    if (rc) return rc;
    if (s->schema < BB_STG_SCHEMA_SYNC) return bbf_err(err, BBF_E_STATE, "storage", "entities require schema 5");
    return BBF_OK;
}

/* after a Phase 02 content write (content_item + content_revision already written): mirror it as an entity revision.
 * Starts from the stored entity document (verbatim) and sets title/stage/legacy_status from the row. */
int bb_stg_bridge_content(bbf_store *s, const bbf_scope *sc, const char *id, const char *op, int enqueue, bb_rev_ref *out,
                          char out_op_id[37], bbf_error *err) {
    bb_stg_head h;
    char *doc = NULL;
    int rc, create = !strcmp(op, "create");
    if (s->schema < BB_STG_SCHEMA_SYNC) return BBF_OK;
    bb_stg_head_load(s, "content_item", id, &h);
    if (!strcmp(op, "delete")) {
        rc = h.found ? bb_stg_entity_write(s, sc, "content_item", id, "delete", NULL, h.rev, NULL, "local", enqueue, 0, out, out_op_id, err) : BBF_OK;
        bb_stg_head_free(&h);
        return rc;
    }
    /* an unknown (future) stage in the stored document is read-only: it is kept, never replaced by the local column */
    doc = bb_stg_query_json(s->db, "SELECT json_set(CASE WHEN ?1 IS NULL THEN '{}' ELSE ?1 END,'$.title',title,'$.stage',"
                                   "CASE WHEN ?1 IS NOT NULL AND json_extract(?1,'$.stage') IS NOT NULL AND json_extract(?1,'$.stage') NOT IN (" M0005_STAGES ")"
                                   " THEN json_extract(?1,'$.stage') ELSE stage END,"
                                   "'$.legacy_status',legacy_status) FROM content_item WHERE id=?2", "ss", create ? NULL : h.data, id);
    if (doc) {   /* legacy_status null is written only when the document already had the member */
        char *d2 = NULL;
        if ((create || !h.data || !stg_has_member(h.data, "legacy_status")))
            d2 = bb_stg_query_json(s->db, "SELECT CASE WHEN json_extract(?1,'$.legacy_status') IS NULL THEN json_remove(?1,'$.legacy_status') ELSE ?1 END", "s", doc);
        if (d2) { bbf_free(doc); doc = d2; }
    }
    if (!doc) { bb_stg_head_free(&h); return bbf_err(err, BBF_E_DB, "storage", "content document"); }
    rc = bb_stg_entity_write(s, sc, "content_item", id, create || !h.found ? "create" : "update", doc, h.rev, NULL, "local", enqueue, 0, out, out_op_id, err);
    bbf_free(doc);
    bb_stg_head_free(&h);
    return rc;
}

int stg_has_member(const char *json, const char *key) {
    bb_json *j = bb_json_parse(json, strlen(json), NULL, 0);
    int has = j && bb_json_get(j, key) != NULL;
    bb_json_free(j);
    return has;
}

int bb_stg_bridge_brand_create(bbf_store *s, const char *brand_id, const char *name, const char *locale, bbf_error *err) {
    bbf_scope sc;
    bb_stg_buf b;
    char *doc;
    int rc;
    if (s->schema < BB_STG_SCHEMA_SYNC) return BBF_OK;
    memset(&sc, 0, sizeof sc);
    bbf_strlcpy(sc.workspace_id, s->id, sizeof sc.workspace_id);
    bbf_strlcpy(sc.brand_id, brand_id, sizeof sc.brand_id);
    memset(&b, 0, sizeof b);
    bb_stg_buf_add(&b, "{\"name\":"); bb_stg_buf_json_str(&b, name);
    bb_stg_buf_add(&b, ",\"locale\":"); bb_stg_buf_json_str(&b, locale);
    bb_stg_buf_add(&b, ",\"archived_at\":null}");
    doc = bb_stg_buf_take(&b);
    if (!doc) return bbf_err(err, BBF_E_INTERNAL, "storage", "out of memory");
    rc = bb_stg_entity_write(s, &sc, "brand", brand_id, "create", doc, 0, NULL, "local", 1, 0, NULL, NULL, err);
    bbf_free(doc);
    return rc;
}

/* fresh workspace (create): its entity head and its sync_state row */
int bb_stg_bridge_workspace_create(sqlite3 *db, const char *id, const char *name, int64_t now, bbf_error *err) {
    bb_stg_buf b;
    char *doc, *canon, sha[65];
    bb_json *j;
    int rc;
    memset(&b, 0, sizeof b);
    bb_stg_buf_add(&b, "{\"name\":"); bb_stg_buf_json_str(&b, name); bb_stg_buf_add(&b, "}");
    doc = bb_stg_buf_take(&b);
    if (!doc) return bbf_err(err, BBF_E_INTERNAL, "storage", "out of memory");
    j = bb_json_parse(doc, strlen(doc), NULL, 0);
    canon = j ? bb_json_canonical(j) : NULL;
    bb_json_free(j);
    if (!canon) { bbf_free(doc); return bbf_err(err, BBF_E_INTERNAL, "storage", "workspace document"); }
    bbf_sha256_hex(canon, strlen(canon), sha);
    bbf_free(canon);
    rc = bb_stg_step_done(bb_stg_prep(db, "INSERT INTO entity_revision(kind,id,rev,sha256,workspace_id,op,data,deleted,origin,created_ms)"
                                          " VALUES('workspace',?,1,?,?,'create',?,0,'local',?)", "ssssI", id, sha, id, doc, now));
    if (!rc) rc = bb_stg_step_done(bb_stg_prep(db, "INSERT INTO entity_head(kind,id,workspace_id,brand_id,rev,sha256,data,created_ms,updated_ms,origin)"
                                                   " VALUES('workspace',?,?,NULL,1,?,?,?,?,'local')", "ssssII", id, id, sha, doc, now, now));
    if (!rc) rc = bb_stg_step_done(bb_stg_prep(db, "INSERT INTO sync_state(workspace_id,updated_ms) VALUES(?,?)", "sI", id, now));
    bbf_free(doc);
    return rc ? bb_stg_map(db, rc, err, "workspace entity") : BBF_OK;
}

/* ---------------------------------------------------------------- m0005 backfill (inside the migration transaction) */
static int backfill_one(sqlite3 *db, const char *kind, const char *id, const char *ws, const char *brand, int64_t rev,
                        const char *op, const char *doc, int deleted, int64_t created_ms, const char *parent_sha, char sha_out[65]) {
    char sha[65];
    if (deleted) bbf_strlcpy(sha, BB_JCS_NULL_SHA256, sizeof sha);
    else if (bb_jcs_sha256(doc, sha)) return SQLITE_CONSTRAINT;
    if (sha_out) bbf_strlcpy(sha_out, sha, 65);
    return bb_stg_step_done(bb_stg_prep(db,
        "INSERT INTO entity_revision(kind,id,rev,sha256,parent_rev,parent_sha256,workspace_id,brand_id,op,data,deleted,origin,created_ms)"
        " VALUES(?,?,?,?,CASE WHEN ?>1 THEN ?-1 ELSE NULL END,?,?,?,?,?,?,'migrated',?) ON CONFLICT DO NOTHING",
        "ssIsIIsssssiI", kind, id, rev, sha, rev, rev, parent_sha, ws, brand, op, deleted ? NULL : doc, deleted, created_ms));
}

int bb_stg_m0005_backfill(bbf_store *s, bbf_error *err) {
    sqlite3 *db = s->db;
    sqlite3_stmt *st;
    int rc = SQLITE_OK;
    int64_t now = bbf_unix_ms();
    /* workspace (Phase 02 has exactly one row; rev is 1 since no rename API existed) */
    st = bb_stg_prep(db, "SELECT id, json_object('name',name), rev, created_ms FROM workspace", "");
    while (!rc && st && sqlite3_step(st) == SQLITE_ROW) {
        char sha[65], id[37];
        int64_t rev = sqlite3_column_int64(st, 2), cms = sqlite3_column_int64(st, 3);
        char *doc = bbf_strdup(bb_stg_col(st, 1));
        bbf_strlcpy(id, bb_stg_col(st, 0), sizeof id);
        rc = backfill_one(db, "workspace", id, id, NULL, rev, rev == 1 ? "create" : "update", doc, 0, cms, NULL, sha);
        if (!rc) rc = bb_stg_step_done(bb_stg_prep(db, "INSERT INTO entity_head(kind,id,workspace_id,brand_id,rev,parent_rev,sha256,data,created_ms,updated_ms,origin)"
                                                       " VALUES('workspace',?,?,NULL,?,CASE WHEN ?>1 THEN ?-1 ELSE NULL END,?,?,?,?,'migrated')",
                                                "ssIIIssII", id, id, rev, rev, rev, sha, doc, cms, cms));
        if (!rc) rc = bb_stg_step_done(bb_stg_prep(db, "INSERT INTO sync_state(workspace_id,updated_ms) VALUES(?,?)", "sI", id, now));
        bbf_free(doc);
    }
    sqlite3_finalize(st);
    /* brands */
    st = bb_stg_prep(db, "SELECT id, workspace_id, json_object('name',name,'locale',locale,'archived_at',CASE WHEN archived_ms IS NULL THEN NULL"
                         " ELSE bb_utc(archived_ms) END), rev, created_ms, updated_ms FROM brand ORDER BY created_ms, id", "");
    while (!rc && st && sqlite3_step(st) == SQLITE_ROW) {
        char sha[65], id[37], ws[37];
        int64_t rev = sqlite3_column_int64(st, 3), cms = sqlite3_column_int64(st, 4), ums = sqlite3_column_int64(st, 5);
        char *doc = bbf_strdup(bb_stg_col(st, 2));
        bbf_strlcpy(id, bb_stg_col(st, 0), sizeof id);
        bbf_strlcpy(ws, bb_stg_col(st, 1), sizeof ws);
        rc = backfill_one(db, "brand", id, ws, id, rev, rev == 1 ? "create" : "update", doc, 0, ums, NULL, sha);
        if (!rc) rc = bb_stg_step_done(bb_stg_prep(db, "INSERT INTO entity_head(kind,id,workspace_id,brand_id,rev,parent_rev,sha256,data,created_ms,updated_ms,origin)"
                                                       " VALUES('brand',?,?,?,?,CASE WHEN ?>1 THEN ?-1 ELSE NULL END,?,?,?,?,'migrated')",
                                                "sssIIIssII", id, ws, id, rev, rev, rev, sha, doc, cms, ums));
        bbf_free(doc);
    }
    sqlite3_finalize(st);
    /* content items: every Phase 02 revision becomes an entity revision (status mapped as for the live row) */
    st = bb_stg_prep(db, "SELECT r.content_id, r.workspace_id, r.brand_id, r.rev, r.op, r.created_ms,"
                         " json_object('title',json_extract(r.snapshot,'$.title'),'stage',CASE WHEN json_extract(r.snapshot,'$.status') IN (" M0005_STAGES ")"
                         "   THEN json_extract(r.snapshot,'$.status') ELSE 'draft' END) AS doc,"
                         " CASE WHEN json_extract(r.snapshot,'$.status') IN (" M0005_STAGES ") THEN NULL ELSE json_extract(r.snapshot,'$.status') END,"
                         " json_extract(r.snapshot,'$.deleted_ms') IS NOT NULL OR r.op='delete'"
                         " FROM content_revision r ORDER BY r.content_id, r.rev", "");
    {
        char prev_id[37] = "", prev_sha[65] = "";
        while (!rc && st && sqlite3_step(st) == SQLITE_ROW) {
            char sha[65], id[37], ws[37], br[37];
            int64_t rev = sqlite3_column_int64(st, 3), cms = sqlite3_column_int64(st, 5);
            int deleted = sqlite3_column_int(st, 8);
            char *doc = NULL;
            bbf_strlcpy(id, bb_stg_col(st, 0), sizeof id);
            bbf_strlcpy(ws, bb_stg_col(st, 1), sizeof ws);
            bbf_strlcpy(br, bb_stg_col(st, 2), sizeof br);
            if (sqlite3_column_type(st, 7) != SQLITE_NULL)
                doc = bb_stg_query_json(db, "SELECT json_set(?,'$.legacy_status',?)", "ss", bb_stg_col(st, 6), bb_stg_col(st, 7));
            else doc = bbf_strdup(bb_stg_col(st, 6));
            if (strcmp(prev_id, id)) prev_sha[0] = 0;
            rc = backfill_one(db, "content_item", id, ws, br, rev, deleted ? "delete" : rev == 1 ? "create" : "update", doc, deleted, cms,
                              prev_sha[0] ? prev_sha : NULL, sha);
            bbf_strlcpy(prev_id, id, sizeof prev_id);
            bbf_strlcpy(prev_sha, sha, sizeof prev_sha);
            bbf_free(doc);
        }
    }
    sqlite3_finalize(st);
    if (!rc) rc = bb_stg_step_done(bb_stg_prep(db,
        "INSERT INTO entity_head(kind,id,workspace_id,brand_id,rev,parent_rev,sha256,data,deleted_ms,created_ms,updated_ms,origin)"
        " SELECT 'content_item', c.id, c.workspace_id, c.brand_id, r.rev, r.parent_rev, r.sha256, r.data, c.deleted_ms, c.created_ms, c.updated_ms, 'migrated'"
        " FROM content_item c JOIN entity_revision r ON r.kind='content_item' AND r.id=c.id AND r.rev=c.rev", ""));
    if (!rc) {   /* every content row must have its head (a row without revision history would be an inconsistent Phase 02 DB) */
        st = bb_stg_prep(db, "SELECT (SELECT count(*) FROM content_item) - (SELECT count(*) FROM entity_head WHERE kind='content_item')", "");
        if (st && sqlite3_step(st) == SQLITE_ROW && sqlite3_column_int(st, 0) != 0) rc = SQLITE_CORRUPT;
        sqlite3_finalize(st);
        if (rc) return bbf_err(err, BBF_E_FORMAT, "storage", "m0005: content rows without revision history; migration refused (nothing changed)");
    }
    /* outbox: revision identity of content_item ops, exactly from the history (legacy rows stay NULL) */
    if (!rc) rc = bb_stg_step_done(bb_stg_prep(db,
        "UPDATE pending_operation SET op_kind=(SELECT r.op FROM entity_revision r WHERE r.kind='content_item' AND r.id=pending_operation.entity_id"
        "   AND r.rev=pending_operation.entity_rev),"
        " sha256=(SELECT CASE WHEN r.deleted=1 THEN NULL ELSE r.sha256 END FROM entity_revision r WHERE r.kind='content_item'"
        "   AND r.id=pending_operation.entity_id AND r.rev=pending_operation.entity_rev),"
        " base_rev=CASE WHEN entity_rev>1 THEN entity_rev-1 ELSE NULL END,"
        " base_sha256=(SELECT r.parent_sha256 FROM entity_revision r WHERE r.kind='content_item' AND r.id=pending_operation.entity_id"
        "   AND r.rev=pending_operation.entity_rev)"
        " WHERE entity='content_item' AND EXISTS (SELECT 1 FROM entity_revision r WHERE r.kind='content_item'"
        "   AND r.id=pending_operation.entity_id AND r.rev=pending_operation.entity_rev)", ""));
    /* acknowledged Phase 02 ops (fake remote only) carry no digest evidence: their acked_sha256 stays NULL */
    if (!rc) bbf_crash_point("storage.m0005.backfill");
    return rc ? bb_stg_map(db, rc, err, "m0005 backfill") : BBF_OK;
}

/* ---------------------------------------------------------------- autosave */
int bb_autosave_save(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, int64_t base_rev, const char *base_sha256,
                     const char *data_json, bbf_error *err) {
    bb_stg_head h;
    bb_json *d;
    int rc;
    int64_t now = bbf_unix_ms();
    if ((rc = need5(s, sc, err))) return rc;
    if (!bb_stg_kind_valid(kind) || !strcmp(kind, "workspace") || !bb_stg_valid_id(id) || !base_sha256 || !data_json)
        return bbf_err(err, BBF_E_ARG, "storage", "invalid autosave");
    if (strlen(data_json) > BB_STG_ENTITY_MAX_BYTES) return bbf_err(err, BBF_E_ARG, "storage", "draft too large");
    if ((rc = bb_stg_authz(s, "write", err))) return rc;   /* PH03-W02-I02 P-01 */
    d = bb_json_parse(data_json, strlen(data_json), NULL, 0);
    if (!d || d->t != BB_JOBJ) { bb_json_free(d); return bbf_err(err, BBF_E_FORMAT, "storage", "draft must be a JSON object"); }
    bb_json_free(d);
    rc = bb_stg_wbegin(s, err);
    if (rc) return rc;
    bb_stg_head_load(s, kind, id, &h);
    rc = bb_stg_head_scope(&h, kind, sc, err);
    if (!rc && h.deleted) rc = bbf_err(err, BBF_E_STATE, "storage", "deleted: cannot autosave a tombstone");
    if (!rc && (h.rev != base_rev || strcmp(h.sha256, base_sha256))) rc = bbf_err(err, BBF_E_CONFLICT, "storage", "stale_base: the entity changed since the draft started");
    if (!rc) {
        sqlite3_stmt *st = bb_stg_prep(s->db, "SELECT base_rev, base_sha256 FROM autosave_draft WHERE kind=? AND id=?", "ss", kind, id);
        if (st && sqlite3_step(st) == SQLITE_ROW && (sqlite3_column_int64(st, 0) != base_rev || strcmp(bb_stg_col(st, 1), base_sha256)))
            rc = bbf_err(err, BBF_E_CONFLICT, "storage", "a draft based on another revision exists: commit or discard it");
        sqlite3_finalize(st);
    }
    if (!rc) {
        rc = bb_stg_step_done(bb_stg_prep(s->db, "INSERT INTO autosave_draft(kind,id,workspace_id,brand_id,base_rev,base_sha256,data,created_ms,updated_ms)"
                                                 " VALUES(?,?,?,?,?,?,json(?),?,?) ON CONFLICT(kind,id) DO UPDATE SET data=excluded.data,"
                                                 " saves=saves+1, updated_ms=excluded.updated_ms", "ssssIssII", kind, id, sc->workspace_id,
                                          sc->brand_id, base_rev, base_sha256, data_json, now, now));
        rc = rc ? bb_stg_map(s->db, rc, err, "autosave") : BBF_OK;
    }
    bb_stg_head_free(&h);
    return bb_stg_wend(s, rc, err);
}

int bb_autosave_commit(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, bb_rev_ref *out, char out_op_id[37],
                       bbf_error *err) {
    sqlite3_stmt *st;
    char *data = NULL, bsha[65] = "";
    int64_t brev = 0;
    int rc;
    if (out_op_id) out_op_id[0] = 0;
    if ((rc = need5(s, sc, err))) return rc;
    if (!bb_stg_kind_valid(kind) || !bb_stg_valid_id(id)) return bbf_err(err, BBF_E_ARG, "storage", "invalid entity reference");
    rc = bb_stg_wbegin(s, err);
    if (rc) return rc;
    st = bb_stg_prep(s->db, "SELECT base_rev, base_sha256, data FROM autosave_draft WHERE kind=? AND id=? AND workspace_id=? AND brand_id=?",
                     "ssss", kind, id, sc->workspace_id, sc->brand_id);
    if (st && sqlite3_step(st) == SQLITE_ROW) { brev = sqlite3_column_int64(st, 0); bbf_strlcpy(bsha, bb_stg_col(st, 1), sizeof bsha); data = bbf_strdup(bb_stg_col(st, 2)); }
    sqlite3_finalize(st);
    if (!data) rc = bbf_err(err, BBF_E_NOT_FOUND, "storage", "no draft in this scope");
    if (!rc) rc = bb_stg_entity_write(s, sc, kind, id, "update", data, brev, bsha, "local", 1, 1, out, out_op_id, err);
    if (!rc) bbf_crash_point("storage.autosave.before_draft_delete");
    if (!rc) {
        rc = bb_stg_step_done(bb_stg_prep(s->db, "DELETE FROM autosave_draft WHERE kind=? AND id=?", "ss", kind, id));
        rc = rc ? bb_stg_map(s->db, rc, err, "autosave commit") : BBF_OK;
    }
    bbf_free(data);
    rc = bb_stg_wend(s, rc, err);
    if (rc && out_op_id) out_op_id[0] = 0;
    return rc;
}

int bb_autosave_discard(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, bbf_error *err) {
    int rc;
    if ((rc = need5(s, sc, err))) return rc;
    if (!bb_stg_kind_valid(kind) || !bb_stg_valid_id(id)) return bbf_err(err, BBF_E_ARG, "storage", "invalid entity reference");
    rc = bb_stg_wbegin(s, err);
    if (rc) return rc;
    rc = bb_stg_step_done(bb_stg_prep(s->db, "DELETE FROM autosave_draft WHERE kind=? AND id=? AND workspace_id=? AND brand_id=?", "ssss",
                                      kind, id, sc->workspace_id, sc->brand_id));
    if (rc) rc = bb_stg_map(s->db, rc, err, "autosave discard");
    else if (sqlite3_changes(s->db) != 1) rc = bbf_err(err, BBF_E_NOT_FOUND, "storage", "no draft in this scope");
    return bb_stg_wend(s, rc, err);
}

char *bb_autosave_list_json(bbf_store *s, const bbf_scope *sc, bbf_error *err) {
    if (need5(s, sc, err)) return NULL;
    return bb_stg_query_json(s->db, "SELECT COALESCE(json_group_array(json_object('kind',a.kind,'id',a.id,'base_rev',a.base_rev,'base_sha256',a.base_sha256,"
                                    "'saves',a.saves,'updated_ms',a.updated_ms,'stale',json(CASE WHEN h.rev=a.base_rev AND h.sha256=a.base_sha256 THEN 'false' ELSE 'true' END),"
                                    "'data',json(a.data))),'[]') FROM (SELECT * FROM autosave_draft WHERE workspace_id=? AND brand_id=? ORDER BY updated_ms, id) a"
                                    " JOIN entity_head h ON h.kind=a.kind AND h.id=a.id", "ss", sc->workspace_id, sc->brand_id);
}

/* ---------------------------------------------------------------- workspace / brand lifecycle */
int bb_workspace_rename(bbf_store *s, const bbf_scope *sc, int64_t base_rev, const char *name, bb_rev_ref *out, char out_op_id[37],
                        bbf_error *err) {
    bb_stg_buf b;
    bb_stg_head h;
    char *doc;
    int rc;
    if (out_op_id) out_op_id[0] = 0;
    if ((rc = need5_ws(s, sc, err))) return rc;
    if (!name) return bbf_err(err, BBF_E_ARG, "storage", "invalid name");
    rc = bb_stg_wbegin(s, err);
    if (rc) return rc;
    bb_stg_head_load(s, "workspace", s->id, &h);
    memset(&b, 0, sizeof b);
    bb_stg_buf_add(&b, "{\"name\":"); bb_stg_buf_json_str(&b, name); bb_stg_buf_add(&b, "}");
    doc = bb_stg_buf_take(&b);
    if (h.data && doc) {   /* keep members storage does not know */
        char *m = bb_stg_query_json(s->db, "SELECT json_set(?,'$.name',?)", "ss", h.data, name);
        if (m) { bbf_free(doc); doc = m; }
    }
    rc = doc ? bb_stg_entity_write(s, sc, "workspace", s->id, "update", doc, base_rev, NULL, "local", 1, 1, out, out_op_id, err)
             : bbf_err(err, BBF_E_INTERNAL, "storage", "out of memory");
    bbf_free(doc);
    bb_stg_head_free(&h);
    rc = bb_stg_wend(s, rc, err);
    if (rc && out_op_id) out_op_id[0] = 0;
    return rc;
}

int bb_workspace_set_archived(bbf_store *s, int archived, bbf_error *err) {
    int rc;
    if (!s) return bbf_err(err, BBF_E_ARG, "storage", "NULL handle");
    if (s->schema < BB_STG_SCHEMA_SYNC) return bbf_err(err, BBF_E_STATE, "storage", "requires schema 5");
    rc = bb_stg_wbegin(s, err);
    if (rc) return rc;
    rc = bb_stg_step_done(bb_stg_prep(s->db, "UPDATE workspace SET archived_ms=CASE WHEN ?=1 THEN COALESCE(archived_ms,?) ELSE NULL END WHERE id=?",
                                      "iIs", archived ? 1 : 0, bbf_unix_ms(), s->id));
    if (rc) rc = bb_stg_map(s->db, rc, err, "archive workspace");
    return bb_stg_wend(s, rc, err);
}

int bb_brand_set_archived(bbf_store *s, const bbf_scope *sc, int archived, bb_rev_ref *out, char out_op_id[37], bbf_error *err) {
    bb_stg_head h;
    char *doc = NULL, utc[32];
    int rc;
    if (out_op_id) out_op_id[0] = 0;
    if ((rc = need5(s, sc, err))) return rc;
    rc = bb_stg_wbegin(s, err);
    if (rc) return rc;
    bb_stg_head_load(s, "brand", sc->brand_id, &h);
    rc = bb_stg_head_scope(&h, "brand", sc, err);
    if (!rc && h.deleted) rc = bbf_err(err, BBF_E_STATE, "storage", "deleted brand");
    if (!rc) {
        bb_stg_ms_to_utc(bbf_unix_ms(), utc);
        doc = archived ? bb_stg_query_json(s->db, "SELECT CASE WHEN json_extract(?1,'$.archived_at') IS NULL THEN json_set(?1,'$.archived_at',?2) ELSE ?1 END", "ss", h.data, utc)
                       : bb_stg_query_json(s->db, "SELECT json_set(?1,'$.archived_at',json('null'))", "s", h.data);
        if (!doc) rc = bbf_err(err, BBF_E_DB, "storage", "brand document");
    }
    if (!rc && h.data && !strcmp(doc, h.data)) { /* already in that state */ }
    else if (!rc) rc = bb_stg_entity_write(s, sc, "brand", sc->brand_id, "update", doc, h.rev, h.sha256, "local", 1, 1, out, out_op_id, err);
    bbf_free(doc);
    bb_stg_head_free(&h);
    rc = bb_stg_wend(s, rc, err);
    if (rc && out_op_id) out_op_id[0] = 0;
    return rc;
}

char *bb_brand_list_json(bbf_store *s, bbf_error *err) {
    if (!s) { bbf_err(err, BBF_E_ARG, "storage", "NULL handle"); return NULL; }
    if (s->schema < BB_STG_SCHEMA_SYNC) { bbf_err(err, BBF_E_STATE, "storage", "requires schema 5"); return NULL; }
    return bb_stg_query_json(s->db, "SELECT COALESCE(json_group_array(json_object('id',b.id,'name',b.name,'locale',b.locale,"
                                    "'archived',json(CASE WHEN b.archived_ms IS NULL THEN 'false' ELSE 'true' END),"
                                    "'deleted',json(CASE WHEN h.deleted_ms IS NULL THEN 'false' ELSE 'true' END),'rev',h.rev,'sha256',h.sha256)),'[]')"
                                    " FROM (SELECT * FROM brand WHERE workspace_id=? ORDER BY created_ms, id) b JOIN entity_head h ON h.kind='brand' AND h.id=b.id",
                             "s", s->id);
}

/* ---------------------------------------------------------------- persistent selection */
static int sel_path(const bbf_store_config *cfg, char *out, size_t cap) { return bb_stg_join(out, cap, cfg->user_root, "storage-selection.json"); }

/* 1 when (ws, brand) is selectable: opens, brand live and unarchived, workspace unarchived */
static int selectable(const bbf_store_config *cfg, const char *ws, const char *brand, bbf_error *err) {
    bbf_error e2;
    bbf_store *s = bbf_store_open(cfg, ws, err ? err : &e2);
    int ok = 0;
    if (!s) return 0;
    if (s->schema >= BB_STG_SCHEMA_SYNC) {
        sqlite3_stmt *st = bb_stg_prep(s->db, "SELECT count(*) FROM brand b JOIN entity_head h ON h.kind='brand' AND h.id=b.id JOIN workspace w ON w.id=b.workspace_id"
                                              " WHERE b.id=? AND b.workspace_id=? AND b.archived_ms IS NULL AND h.deleted_ms IS NULL AND w.archived_ms IS NULL",
                                       "ss", brand, ws);
        if (st && sqlite3_step(st) == SQLITE_ROW) ok = sqlite3_column_int(st, 0) == 1;
        sqlite3_finalize(st);
    }
    bbf_store_close(s);
    if (!ok && err) bbf_err(err, BBF_E_NOT_FOUND, "storage", "brand not selectable (missing, deleted or archived)");
    return ok;
}

int bb_selection_set(const bbf_store_config *cfg, const char *workspace_id, const char *brand_id, bbf_error *err) {
    char p[BB_STG_PATH_MAX], body[256];
    int rc;
    if ((rc = bb_stg_cfg_ok(cfg, err))) return rc;
    if (!bb_stg_valid_id(workspace_id) || !bb_stg_valid_id(brand_id)) return bbf_err(err, BBF_E_ARG, "storage", "invalid selection");
    if (!selectable(cfg, workspace_id, brand_id, err)) return err && err->code ? err->code : BBF_E_NOT_FOUND;
    if (sel_path(cfg, p, sizeof p)) return bbf_err(err, BBF_E_ARG, "storage", "path too long");
    snprintf(body, sizeof body, "{\"schema\":1,\"workspace_id\":\"%s\",\"brand_id\":\"%s\",\"updated_ms\":%lld}\n", workspace_id, brand_id,
             (long long)bbf_unix_ms());
    rc = bb_stg_write_file_atomic(p, body, strlen(body));
    return rc ? bbf_err(err, rc, "storage", "cannot persist selection") : BBF_OK;
}

typedef struct first_ctx { const bbf_store_config *cfg; char ws[37], brand[37]; int found; } first_ctx;
static void first_cb(const char *name, int is_dir, void *u) {
    first_ctx *c = (first_ctx *)u;
    bbf_error e;
    bbf_store *s;
    if (c->found || !is_dir || !bb_stg_valid_id(name)) return;
    s = bbf_store_open(c->cfg, name, &e);
    if (!s) return;
    if (s->schema >= BB_STG_SCHEMA_SYNC) {
        sqlite3_stmt *st = bb_stg_prep(s->db, "SELECT b.id FROM brand b JOIN entity_head h ON h.kind='brand' AND h.id=b.id JOIN workspace w ON w.id=b.workspace_id"
                                              " WHERE b.archived_ms IS NULL AND h.deleted_ms IS NULL AND w.archived_ms IS NULL ORDER BY b.created_ms, b.id LIMIT 1", "");
        if (st && sqlite3_step(st) == SQLITE_ROW) { bbf_strlcpy(c->brand, bb_stg_col(st, 0), sizeof c->brand); bbf_strlcpy(c->ws, name, sizeof c->ws); c->found = 1; }
        sqlite3_finalize(st);
    }
    bbf_store_close(s);
}

int bb_selection_restore(const bbf_store_config *cfg, char out_ws[37], char out_brand[37], int *fell_back, bbf_error *err) {
    char p[BB_STG_PATH_MAX], *data = NULL;
    size_t len = 0;
    int rc;
    if (out_ws) out_ws[0] = 0;
    if (out_brand) out_brand[0] = 0;
    if (fell_back) *fell_back = 0;
    if ((rc = bb_stg_cfg_ok(cfg, err))) return rc;
    if (!out_ws || !out_brand) return bbf_err(err, BBF_E_ARG, "storage", "output buffers required");
    if (sel_path(cfg, p, sizeof p)) return bbf_err(err, BBF_E_ARG, "storage", "path too long");
    if (bb_stg_read_file(p, &data, &len, 4096) == BBF_OK && data) {
        bb_json *j = bb_json_parse(data, len, NULL, 0);
        const char *ws = bb_json_get_str(j, "workspace_id"), *br = bb_json_get_str(j, "brand_id");
        if (ws && br && bb_stg_valid_id(ws) && bb_stg_valid_id(br) && selectable(cfg, ws, br, NULL)) {
            bbf_strlcpy(out_ws, ws, 37); bbf_strlcpy(out_brand, br, 37);
            bb_json_free(j); bbf_free(data);
            return BBF_OK;
        }
        bb_json_free(j);
    }
    bbf_free(data);
    if (fell_back) *fell_back = 1;
    {
        char base[BB_STG_PATH_MAX];
        first_ctx c;
        memset(&c, 0, sizeof c);
        c.cfg = cfg;
        if (bb_stg_join(base, sizeof base, cfg->user_root, "workspaces") == BBF_OK && bb_stg_exists(base) == 2) bb_stg_list_dir(base, first_cb, &c);
        if (!c.found) return bbf_err(err, BBF_E_NOT_FOUND, "storage", "no selectable workspace/brand");
        bbf_strlcpy(out_ws, c.ws, 37); bbf_strlcpy(out_brand, c.brand, 37);
    }
    return BBF_OK;
}
