/* C-STORAGE PRIVATE Analytics classification, emission checkpoint and write policy (PH08-ANL-I02). See bb_stg_anl.h. */
#include "bb_stg_internal.h"
#include "bb_stg_sync_internal.h"
#include "bb_stg_json.h"
#include "bb_stg_anl.h"
#include <string.h>

static const char *const k_metrics[] = { "views", "reach", "likes", "comments", "shares", "saves", "profile_visits", "follows", NULL };

static int refuse(bbf_error *err, int code, const char *reason, const char *detail) {
    return bbf_err(err, code, "storage", "%s: %s", reason, detail);
}
static int classified_schema(const char *schema) {
    return schema && (!strcmp(schema, BB_STG_ANL_RECORD_SCHEMA) || !strcmp(schema, BB_STG_ANL_FINDINGS_SCHEMA));
}
static char *schema_of(bbf_store *s, const char *json) {
    return json ? bb_stg_query_json(s->db, "SELECT CASE WHEN json_valid(?1) THEN json_extract(?1,'$.schema') END", "s", json) : NULL;
}
/* the classified schema of the stored history ("" when none); the history is stable (schema immutability) */
static void stored_schema(bbf_store *s, const char *id, char out[64]) {
    char *v = bb_stg_query_json(s->db,
        "SELECT json_extract(data,'$.schema') FROM entity_revision WHERE kind='document' AND id=?1 AND data IS NOT NULL AND json_valid(data)"
        " AND json_extract(data,'$.schema') IN ('" BB_STG_ANL_RECORD_SCHEMA "','" BB_STG_ANL_FINDINGS_SCHEMA "') ORDER BY rev LIMIT 1", "s", id);
    out[0] = 0;
    if (v) bbf_strlcpy(out, v, 64);
    bbf_free(v);
}

int bb_stg_anl_local_only(bbf_store *s, const char *kind, const char *id, const char *data_json) {
    char st[64];
    char *sc;
    int yes;
    if (!s || !kind || strcmp(kind, "document") || s->schema < BB_STG_SCHEMA_SYNC) return 0;
    sc = schema_of(s, data_json);
    yes = classified_schema(sc);
    bbf_free(sc);
    if (yes) return 1;
    if (!id) return 0;
    stored_schema(s, id, st);
    return st[0] != 0;
}

/* ------------------------------------------------------------------ the emission checkpoint */
static int count_q(bbf_store *s, const char *sql, int64_t *n) {
    sqlite3_stmt *st = bb_stg_prep(s->db, sql, "s", s->id);
    int rc = st ? sqlite3_step(st) : SQLITE_ERROR;
    *n = rc == SQLITE_ROW ? sqlite3_column_int64(st, 0) : -1;
    sqlite3_finalize(st);
    return rc == SQLITE_ROW ? 0 : -1;
}
int bb_stg_anl_emission_check(bbf_store *s, const char *point, bbf_error *err) {
    int64_t held = 0, live = 0;
    if (!s || s->schema < BB_STG_SCHEMA_SYNC) return BBF_OK;
    /* an op of a classified document that is not settled (any state but succeeded) */
    if (count_q(s, "SELECT count(*) FROM pending_operation o WHERE o.workspace_id=?1 AND o.state<>'succeeded' AND "
                   BB_STG_ANL_LOCAL_ONLY_SQL("o.entity", "o.entity_id"), &held))
        return refuse(err, BBF_E_DB, BB_STG_ANL_REASON, "the analytics emission check could not run");
    if (held > 0)
        return refuse(err, BBF_E_STATE, BB_STG_ANL_REASON,
                      "the workspace holds queued operations of local-only performance records (ANL-CR-01 not admitted); they are kept and never sent");
    if (point && !strcmp(point, "link")) {
        if (count_q(s, "SELECT count(*) FROM entity_head e WHERE e.workspace_id=?1 AND e.deleted_ms IS NULL AND "
                       BB_STG_ANL_LOCAL_ONLY_SQL("e.kind", "e.id"), &live))
            return refuse(err, BBF_E_DB, BB_STG_ANL_REASON, "the analytics emission check could not run");
        if (live > 0)
            return refuse(err, BBF_E_STATE, BB_STG_ANL_REASON,
                          "the workspace holds local-only performance records (ANL-CR-01 not admitted); linking waits for the storage emission filter");
    }
    return BBF_OK;
}

/* ------------------------------------------------------------------ the write policy */
static int is_sha(const char *x) {
    size_t i;
    if (!x || strlen(x) != 64) return 0;
    for (i = 0; i < 64; i++) if (!((x[i] >= '0' && x[i] <= '9') || (x[i] >= 'a' && x[i] <= 'f'))) return 0;
    return 1;
}
/* exact JSON type of a member (bb_json_is treats true and false as one boolean type) */
static int member_is(const bb_json *o, const char *k, bb_json_type t) {
    const bb_json *v = bb_json_get(o, k);
    return v && v->t == t;
}
static int same_member(const bb_json *a, const bb_json *b, const char *k) {
    const bb_json *x = a ? bb_json_get(a, k) : NULL, *y = b ? bb_json_get(b, k) : NULL;
    if (!x || !y) return x == y;
    return bb_json_equal(x, y);
}
static int validate_record(bbf_store *s, const bbf_scope *sc, const char *op, const bb_json *d, const bb_json *base, bbf_error *err) {
    const bb_json *b = bb_json_get(d, "body"), *c, *prov, *met, *v;
    const char *cid = bb_json_get_str(d, "content_id"), *x;
    int64_t crev = 0;
    int i, any = 0, rc = BBF_OK;
    if (!bb_json_get_str(d, "doc_kind") || strcmp(bb_json_get_str(d, "doc_kind"), "note"))
        return refuse(err, BBF_E_ARG, "analytics_record_shape", "a performance record is a note document (no new DocumentKind)");
    if (!cid || !bb_stg_valid_id(cid)) return refuse(err, BBF_E_ARG, "analytics_record_shape", "content_id must name the measured content item");
    if (!b || b->t != BB_JOBJ) return refuse(err, BBF_E_ARG, "analytics_record_shape", "body is an object");
    /* identity: immutable across revisions (F08) */
    if (base) {
        const bb_json *bb = bb_json_get(base, "body");
        if (!same_member(d, base, "content_id") || !same_member(d, base, "doc_kind") || !same_member(d, base, "schema") ||
            !same_member(b, bb, "content") || !same_member(b, bb, "platform"))
            return refuse(err, BBF_E_ARG, "analytics_identity_immutable",
                          "content_id, doc_kind, schema, body.platform and body.content are fixed when the record is created");
    }
    x = bb_json_get_str(b, "platform");
    if (!x || strcmp(x, "instagram")) return refuse(err, BBF_E_ARG, "analytics_record_shape", "platform is \"instagram\"");
    c = bb_json_get(b, "content");
    if (!c || c->t != BB_JOBJ || !bb_json_get_str(c, "id") || strcmp(bb_json_get_str(c, "id"), cid) || !bb_json_get_int(c, "rev", &crev) ||
        crev < 1 || !is_sha(bb_json_get_str(c, "sha256")))
        return refuse(err, BBF_E_ARG, "analytics_identity", "body.content is the exact content identity {id = content_id, rev, sha256}");
    {   /* the measured content item: this workspace and brand; live on create; the named revision exists in its history */
        bb_stg_head ch;
        bb_stg_head_load(s, "content_item", cid, &ch);
        if (!ch.found || strcmp(ch.workspace_id, sc->workspace_id)) rc = refuse(err, BBF_E_NOT_FOUND, "analytics_content_missing", "no such content item");
        else if (strcmp(ch.brand_id, sc->brand_id)) rc = refuse(err, BBF_E_FORBIDDEN, "analytics_content_scope", "the content item belongs to another brand");
        else if (!strcmp(op, "create") && ch.deleted) rc = refuse(err, BBF_E_STATE, "analytics_content_deleted", "the content item is deleted");
        bb_stg_head_free(&ch);
        if (rc) return rc;
        if (!strcmp(op, "create")) {
            sqlite3_stmt *st = bb_stg_prep(s->db, "SELECT 1 FROM entity_revision WHERE kind='content_item' AND id=?1 AND rev=?2 AND sha256=?3",
                                           "sIs", cid, crev, bb_json_get_str(c, "sha256"));
            int found = st && sqlite3_step(st) == SQLITE_ROW;
            sqlite3_finalize(st);
            if (!found) return refuse(err, BBF_E_ARG, "analytics_identity", "body.content names no stored revision of the content item");
        }
    }
    /* provenance (F02/F05): only user-verified manual entry is a performance record */
    prov = bb_json_get(b, "provenance");
    if (!prov || prov->t != BB_JOBJ || !bb_json_get_str(prov, "source") || strcmp(bb_json_get_str(prov, "source"), "manual_entry") ||
        !member_is(prov, "verified_by_user", BB_JTRUE) || !member_is(prov, "provider_fetched", BB_JFALSE))
        return refuse(err, BBF_E_ARG, "analytics_provenance",
                      "provenance is {source: manual_entry, verified_by_user: true, provider_fetched: false} (no provider data is admitted)");
    /* metrics: null = not provided; integers 0..10^12 */
    met = bb_json_get(b, "metrics");
    if (!met || met->t != BB_JOBJ) return refuse(err, BBF_E_ARG, "analytics_metrics", "metrics is an object");
    for (i = 0; k_metrics[i]; i++) {
        int64_t n;
        v = bb_json_get(met, k_metrics[i]);
        if (!v || v->t == BB_JNULL) continue;
        if (v->t != BB_JNUM || !bb_json_get_int(met, k_metrics[i], &n) || n < 0 || n > BB_STG_ANL_METRIC_MAX)
            return refuse(err, BBF_E_ARG, "analytics_metrics", "a metric is null or an integer 0..10^12");
        any = 1;
    }
    if (!any) return refuse(err, BBF_E_ARG, "analytics_metrics", "at least one metric is provided");
    return BBF_OK;
}

int bb_stg_anl_policy_write(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, const char *op,
                            const bb_stg_head *h, const char *data_json, int *handled, bbf_error *err) {
    char was[64] = "", ls[16];
    char *now = NULL;
    int create, del, rc = BBF_OK;
    *handled = 0;
    if (!s || s->schema < BB_STG_SCHEMA_SYNC || strcmp(kind, "document")) return BBF_OK;
    create = !strcmp(op, "create");
    del = !strcmp(op, "delete");
    if (!create) stored_schema(s, id, was);
    if (!del) now = schema_of(s, data_json);
    if (!create && !del && (was[0] != 0) != (classified_schema(now) != 0)) {
        bbf_free(now);
        return refuse(err, BBF_E_ARG, "analytics_schema_immutable", "a document does not change into or out of a performance record / findings schema");
    }
    if (!create && !del && was[0] && now && strcmp(was, now)) {
        bbf_free(now);
        return refuse(err, BBF_E_ARG, "analytics_schema_immutable", "a performance record does not change its schema");
    }
    if (!was[0] && !classified_schema(now)) { bbf_free(now); return BBF_OK; }
    *handled = 1;
    bb_stg_link_state(s, ls);
    if (strcmp(ls, "local")) {
        bbf_free(now);
        return refuse(err, BBF_E_UNSUPPORTED, BB_STG_ANL_REASON,
                      "performance records and findings are written only in a never-linked local workspace (ANL-CR-01/02 not admitted)");
    }
    if (!del && !strcmp(create ? now : was, BB_STG_ANL_RECORD_SCHEMA)) {
        bb_json *d = data_json ? bb_json_parse(data_json, strlen(data_json), NULL, 0) : NULL;
        bb_json *bd = (!create && h && h->data) ? bb_json_parse(h->data, strlen(h->data), NULL, 0) : NULL;
        if (!d || d->t != BB_JOBJ) rc = refuse(err, BBF_E_FORMAT, "analytics_record_shape", "data is a JSON object");
        else rc = validate_record(s, sc, op, d, bd, err);
        bb_json_free(d);
        bb_json_free(bd);
    }
    bbf_free(now);
    return rc;
}

char *bb_stg_anl_local_only_json(bbf_store *s, const bbf_scope *sc, bbf_error *err) {
    char *out;
    if (!s) { bbf_err(err, BBF_E_ARG, "storage", "NULL handle"); return NULL; }
    if (bb_stg_check_scope(s, sc, err)) return NULL;
    if (s->schema < BB_STG_SCHEMA_SYNC) return bbf_strdup("[]");
    out = bb_stg_query_json(s->db,
        "SELECT COALESCE(json_group_array(json_object('id',e.id,"
        " 'schema',(SELECT json_extract(r.data,'$.schema') FROM entity_revision r WHERE r.kind='document' AND r.id=e.id AND r.data IS NOT NULL ORDER BY r.rev LIMIT 1),"
        " 'content_id',(SELECT json_extract(r.data,'$.content_id') FROM entity_revision r WHERE r.kind='document' AND r.id=e.id AND r.data IS NOT NULL ORDER BY r.rev LIMIT 1),"
        " 'deleted',json(CASE WHEN e.deleted_ms IS NULL THEN 'false' ELSE 'true' END),"
        " 'held_ops',(SELECT count(*) FROM pending_operation p WHERE p.entity=e.kind AND p.entity_id=e.id AND p.state<>'succeeded'))),'[]')"
        " FROM (SELECT * FROM entity_head e WHERE e.workspace_id=?1 AND e.brand_id=?2 AND " BB_STG_ANL_LOCAL_ONLY_SQL("e.kind", "e.id")
        " ORDER BY e.created_ms, e.id) e", "ss", sc->workspace_id, sc->brand_id);
    if (!out) bbf_err(err, BBF_E_DB, "storage", "local-only list");
    return out;
}
