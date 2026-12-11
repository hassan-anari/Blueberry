/* PH03-W06-I01 ENGINEERING CANDIDATE (not admitted): atomic plan application and exact local plan approval. See
 * bb_stg_batch.h and docs/development/phase03/workstreams/W06-I01-plan-builder/BATCH_ADMISSION_PROPOSAL.md (N-14..N-16).
 * No new table, no migration, no second content database: items are content_item entities written by the accepted
 * per-item staged path, the plan is the existing "plan" entity kind and the approval is the existing "approval" kind. */
#include "bb_stg_internal.h"
#include "bb_stg_sync_internal.h"
#include "bb_stg_policy.h"
#include "bb_stg_batch.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_crypto.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef BB_STG_TEST_HOOKS
static long g_fail_at = -1;
void bb_stg_test_batch_fail_at(long k) { g_fail_at = k; }
#define INJECT(k) (g_fail_at >= 0 && g_fail_at == (long)(k))
static void (*g_snap_fn)(void *);
static void *g_snap_user;
void bb_stg_test_snapshot_hook(void (*fn)(void *), void *user) { g_snap_fn = fn; g_snap_user = user; }
#define SNAP_HOOK() do { if (g_snap_fn) g_snap_fn(g_snap_user); } while (0)
#else
#define INJECT(k) 0
#define SNAP_HOOK() do { } while (0)
#endif

/* ---------------------------------------------------------------- PH03-W06-I03 link gate (bb_stg_batch.h, QA02 AC-2) */
static int ver_ge_1_2_0(const char *v) {
    long p[3] = { 0, 0, 0 };
    int k;
    if (!v) return 0;
    for (k = 0; k < 3; k++) {
        int d = 0;
        while (*v >= '0' && *v <= '9') { p[k] = p[k] * 10 + (*v - '0'); v++; if (++d > 6) return 0; }
        if (!d) return 0;
        if (k < 2) { if (*v != '.') return 0; v++; }
    }
    if (*v) return 0;
    return p[0] != 1 ? p[0] > 1 : p[1] != 2 ? p[1] > 2 : 1;   /* >= 1.2.0 (BB_STG_PLAN_MEMBERS_SINCE) */
}

int bb_stg_plan_link_gate(bbf_store *s, bbf_error *err) {
    sqlite3_stmt *st;
    char *v;
    long long n = 0;
    char first[37] = "";
    int rc;
    if (!s || s->schema < BB_STG_SCHEMA_SYNC) return BBF_OK;
    v = bb_stg_query_json(s->db, "SELECT v FROM workspace_setting WHERE k=?", "s", BB_STG_DOMAIN_VERSION_KEY);
    if (ver_ge_1_2_0(v)) { bbf_free(v); return BBF_OK; }
    /* never-acknowledged live plans (exactly what bb_sync_link queues) with a revision that carries a PLAN-03 member */
    st = bb_stg_prep(s->db, "SELECT count(*), min(h.id) FROM entity_head h WHERE h.workspace_id=? AND h.kind='plan' AND h.synced_rev IS NULL"
                            " AND h.deleted_ms IS NULL AND EXISTS (SELECT 1 FROM entity_revision r WHERE r.kind='plan' AND r.id=h.id AND r.data IS NOT NULL"
                            " AND (json_type(r.data,'$.horizon_kind') IS NOT NULL OR json_type(r.data,'$.publishing_days') IS NOT NULL"
                            " OR json_type(r.data,'$.item_format') IS NOT NULL OR json_type(r.data,'$.blocked_dates') IS NOT NULL))", "s", s->id);
    if (!st || sqlite3_step(st) != SQLITE_ROW) {
        rc = bbf_err(err, BBF_E_DB, "storage", "link: plan compatibility check failed");
        sqlite3_finalize(st);
        bbf_free(v);
        return rc;
    }
    n = sqlite3_column_int64(st, 0);
    bbf_strlcpy(first, bb_stg_col(st, 1), sizeof first);
    sqlite3_finalize(st);
    rc = n == 0 ? BBF_OK
                : bbf_err(err, BBF_E_INCOMPATIBLE, "storage", "plan_schema_unsupported: %lld local plan(s) (first %s) carry plan settings of domain.v1 %s and"
                          " the server advertises blueberry.domain %s; the workspace stays local and nothing was queued",
                          n, first, BB_STG_PLAN_MEMBERS_SINCE, v && v[0] ? v : "(unknown)");
    bbf_free(v);
    return rc;
}

/* ---------------------------------------------------------------- PH03-W06-I02 board digest (bb_stg_batch.h) */
int bb_board_digest(bbf_store *s, const bbf_scope *sc, char out[65], int64_t *heads, bbf_error *err) {
    sqlite3_stmt *st;
    bbf_sha256_ctx c;
    uint8_t md[32];
    char line[256];
    int64_t n = 0, total;
    int rc, i;
    if (out) out[0] = 0;
    if (heads) *heads = 0;
    if (!s || !out) return bbf_err(err, BBF_E_ARG, "storage", "board digest: NULL argument");
    if ((rc = bb_stg_check_scope(s, sc, err))) return rc;
    if (s->schema < BB_STG_SCHEMA_SYNC) return bbf_err(err, BBF_E_STATE, "storage", "entities require schema 5");
    st = bb_stg_prep(s->db, "SELECT count(*) FROM entity_head WHERE workspace_id=?1 AND brand_id=?2 AND kind IN ('content_item','plan')", "ss",
                     sc->workspace_id, sc->brand_id);
    if (!st || sqlite3_step(st) != SQLITE_ROW) { rc = bb_stg_map(s->db, st ? sqlite3_errcode(s->db) : SQLITE_ERROR, err, "board digest"); sqlite3_finalize(st); return rc ? rc : BBF_E_DB; }
    total = sqlite3_column_int64(st, 0);
    sqlite3_finalize(st);
    if (heads) *heads = total;
    if (total > BB_BATCH_BOARD_MAX)
        return bbf_err(err, BBF_E_STATE, "storage", "board_too_large: the board holds %lld content and plan records; a plan application is limited to %d",
                       (long long)total, BB_BATCH_BOARD_MAX);
    bbf_sha256_init(&c);
    bbf_sha256_update(&c, BB_BOARD_DIGEST_FORMAT "\n", strlen(BB_BOARD_DIGEST_FORMAT "\n"));
    i = snprintf(line, sizeof line, "scope\t%s\t%s\n", sc->workspace_id, sc->brand_id);
    bbf_sha256_update(&c, line, (size_t)i);
    st = bb_stg_prep(s->db, "SELECT kind, id, rev, sha256, deleted_ms IS NOT NULL FROM entity_head WHERE workspace_id=?1 AND brand_id=?2"
                            " AND kind IN ('content_item','plan') ORDER BY kind, id", "ss", sc->workspace_id, sc->brand_id);
    if (!st) return bbf_err(err, BBF_E_DB, "storage", "board digest");
    while ((rc = sqlite3_step(st)) == SQLITE_ROW) {
        i = snprintf(line, sizeof line, "%s\t%s\t%lld\t%s\t%d\n", bb_stg_col(st, 0), bb_stg_col(st, 1), (long long)sqlite3_column_int64(st, 2),
                     bb_stg_col(st, 3), sqlite3_column_int(st, 4) ? 1 : 0);
        if (i <= 0 || (size_t)i >= sizeof line) { sqlite3_finalize(st); return bbf_err(err, BBF_E_INTERNAL, "storage", "board digest line"); }
        bbf_sha256_update(&c, line, (size_t)i);
        n++;
    }
    if (rc != SQLITE_DONE) { int code = bb_stg_map(s->db, rc, err, "board digest"); sqlite3_finalize(st); return code ? code : BBF_E_DB; }
    sqlite3_finalize(st);
    if (n != total) return bbf_err(err, BBF_E_INTERNAL, "storage", "board digest: count changed inside one read");
    i = snprintf(line, sizeof line, "count\t%lld\n", (long long)n);
    bbf_sha256_update(&c, line, (size_t)i);
    bbf_sha256_final(&c, md);
    for (i = 0; i < 32; i++) snprintf(out + 2 * i, 3, "%02x", md[i]);
    if (heads) *heads = n;
    return BBF_OK;
}

char *bb_board_snapshot_json(bbf_store *s, const bbf_scope *sc, bbf_error *err) {
    char dg[65], *items = NULL, *plans = NULL, *out = NULL;
    int64_t n = 0;
    int own = 0, rc;
    if (!s) { bbf_err(err, BBF_E_ARG, "storage", "NULL handle"); return NULL; }
    if (bb_stg_check_scope(s, sc, err)) return NULL;
    if (s->schema < BB_STG_SCHEMA_SYNC) { bbf_err(err, BBF_E_STATE, "storage", "entities require schema 5"); return NULL; }
    /* one read transaction: SQLite WAL gives every statement inside it the same snapshot, taken by the first read */
    if (s->tx_depth == 0 && sqlite3_get_autocommit(s->db)) {
        rc = bb_stg_exec(s->db, "BEGIN DEFERRED");
        if (rc != SQLITE_OK) { bb_stg_map(s->db, rc, err, "begin read"); return NULL; }
        own = 1;
    }
    rc = bb_board_digest(s, sc, dg, &n, err);
    if (!rc) {
        SNAP_HOOK();
        items = bb_entity_list_json(s, sc, "content_item", 0, err);
        plans = items ? bb_entity_list_json(s, sc, "plan", 0, err) : NULL;
        if (items && plans)
            out = bb_stg_query_json(s->db, "SELECT json_object('format',?1,'board_digest',?2,'heads',?3,'content_items',json(?4),'plans',json(?5))",
                                    "ssIss", BB_BOARD_DIGEST_FORMAT, dg, n, items, plans);
        if (!out && !(err && err->code)) bbf_err(err, BBF_E_DB, "storage", "board snapshot");
    }
    if (own) bb_stg_exec(s->db, out ? "COMMIT" : "ROLLBACK");
    bbf_free(items);
    bbf_free(plans);
    return out;
}

static int sha_ok(const char *x) {
    size_t i;
    if (!x || strlen(x) != 64) return 0;
    for (i = 0; i < 64; i++) if (!((x[i] >= '0' && x[i] <= '9') || (x[i] >= 'a' && x[i] <= 'f'))) return 0;
    return 1;
}
static int date_ok(const char *d) {   /* common.v1 Date: YYYY-MM-DD with a real month / day-of-month range */
    int i;
    if (!d || strlen(d) != 10 || d[4] != '-' || d[7] != '-') return 0;
    for (i = 0; i < 10; i++) if (i != 4 && i != 7 && !(d[i] >= '0' && d[i] <= '9')) return 0;
    {
        int y = (d[0] - '0') * 1000 + (d[1] - '0') * 100 + (d[2] - '0') * 10 + (d[3] - '0');
        int m = (d[5] - '0') * 10 + (d[6] - '0'), dd = (d[8] - '0') * 10 + (d[9] - '0');
        static const int ml[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
        int lim;
        if (m < 1 || m > 12 || dd < 1) return 0;
        lim = ml[m - 1] + (m == 2 && ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0));
        return dd <= lim;
    }
}

/* the approval entity approval_id is exactly bound to {plan, plan_id, rev, sha}, live and not revoked: 1, else 0 */
static int approval_exact(bbf_store *s, const bbf_scope *sc, const char *approval_id, const char *plan_id, int64_t rev, const char *sha) {
    sqlite3_stmt *st = bb_stg_prep(s->db,
        "SELECT 1 FROM entity_head WHERE kind='approval' AND id=? AND workspace_id=? AND brand_id=? AND deleted_ms IS NULL"
        " AND json_extract(data,'$.target.kind')='plan' AND json_extract(data,'$.target.id')=?"
        " AND json_extract(data,'$.target.rev')=? AND json_extract(data,'$.target.sha256')=?"
        " AND json_type(data,'$.revoked_at') IS 'null'", "ssssIs", approval_id, sc->workspace_id, sc->brand_id, plan_id, rev, sha);
    int ok = st && sqlite3_step(st) == SQLITE_ROW;
    sqlite3_finalize(st);
    return ok;
}

/* every precondition, inside the write transaction (BEGIN IMMEDIATE: nothing can interleave until COMMIT) */
static int preconditions(bbf_store *s, const bbf_scope *sc, const bb_batch_in *in, bbf_error *err) {
    size_t i;
    int rc;
    for (i = 0; i < in->nexpect; i++) {
        const bb_batch_expect *x = &in->expect[i];
        bb_stg_head h;
        if (!x->kind || !bb_stg_kind_valid(x->kind) || !bb_stg_valid_id(x->id) || x->rev < 0 || (x->rev > 0 && !sha_ok(x->sha256)))
            return bbf_err(err, BBF_E_ARG, "storage", "batch_invalid: expected head %ld is not (kind, id, rev >= 0, sha256)", (long)i);
        bb_stg_head_load(s, x->kind, x->id, &h);
        if (x->rev == 0) {
            rc = h.found ? bbf_err(err, BBF_E_CONFLICT, "storage", "stale_base: %s exists now (rev %lld) but the preview read it as absent", x->id, (long long)h.rev) : BBF_OK;
        } else if (!h.found || strcmp(h.workspace_id, sc->workspace_id) || strcmp(h.brand_id, sc->brand_id)) {
            rc = bbf_err(err, BBF_E_CONFLICT, "storage", "stale_base: %s is no longer in this scope (preview read rev %lld)", x->id, (long long)x->rev);
        } else if (h.deleted) {
            rc = bbf_err(err, BBF_E_CONFLICT, "storage", "stale_base: %s was deleted after the preview read rev %lld", x->id, (long long)x->rev);
        } else if (h.rev != x->rev || strcmp(h.sha256, x->sha256)) {
            rc = bbf_err(err, BBF_E_CONFLICT, "storage", "stale_base: %s head is rev %lld, the preview read rev %lld", x->id, (long long)h.rev, (long long)x->rev);
        } else rc = BBF_OK;
        bb_stg_head_free(&h);
        if (rc) return rc;
    }
    if (in->plan_id && in->plan_id[0]) {
        bb_stg_head h;
        if (!bb_stg_valid_id(in->plan_id) || in->plan_base_rev < 1 || !sha_ok(in->plan_base_sha256))
            return bbf_err(err, BBF_E_ARG, "storage", "batch_invalid: the plan base is (id, rev >= 1, sha256)");
        bb_stg_head_load(s, "plan", in->plan_id, &h);
        rc = BBF_OK;
        if (!h.found || strcmp(h.workspace_id, sc->workspace_id) || strcmp(h.brand_id, sc->brand_id) || h.deleted)
            rc = bbf_err(err, BBF_E_CONFLICT, "storage", "stale_base: plan %s is no longer live in this scope", in->plan_id);
        else if (h.rev != in->plan_base_rev || strcmp(h.sha256, in->plan_base_sha256))
            rc = bbf_err(err, BBF_E_CONFLICT, "storage", "stale_base: plan %s head is rev %lld, the preview read rev %lld", in->plan_id, (long long)h.rev,
                         (long long)in->plan_base_rev);
        bb_stg_head_free(&h);
        if (rc) return rc;
    }
    if (in->plan_approval_id && in->plan_approval_id[0]) {
        if (bb_stg_sync_active(s))   /* OD-PL-04: never a client assertion of approval on a linked store */
            return bbf_err(err, BBF_E_UNSUPPORTED, "storage", "linked_approval_unavailable: plan approval needs server-authoritative approval (W-5)");
        if (!in->plan_id || !in->plan_id[0] || !bb_stg_valid_id(in->plan_approval_id) ||
            !approval_exact(s, sc, in->plan_approval_id, in->plan_id, in->plan_base_rev, in->plan_base_sha256))
            return bbf_err(err, BBF_E_STATE, "storage", "approval_not_exact: approval %s is not an effective approval of exactly the plan revision shown",
                           in->plan_approval_id);
    }
    {   /* I02, checked last so the specific reasons above win: the whole board (every content_item + plan head of this
         * scope, live and deleted, and their count) is exactly the one the preview read. Covers records created after the preview (B-1), a plan created by a duplicate first
         * Apply (B-2) and every head past any list bound (B-3). Recomputed here, under the write lock, before any write. */
        char now[65];
        int64_t n = 0;
        if ((rc = bb_board_digest(s, sc, now, &n, err))) return rc;
        if (strcmp(now, in->board_digest))
            return bbf_err(err, BBF_E_CONFLICT, "storage", "stale_base: the board changed after the preview (%lld content and plan records now)", (long long)n);
    }
    return BBF_OK;
}

/* the new plan document: data with one {content_id, slot_date} appended to items[] per created item; owned */
static char *plan_doc(bbf_store *s, const bb_batch_in *in, char (*ids)[37], bbf_error *err) {
    char *doc = bb_stg_query_json(s->db, "SELECT CASE WHEN json_valid(?1) AND json_type(?1)='object' THEN"
                                         " CASE WHEN json_type(?1,'$.items')='array' THEN json(?1) ELSE json_set(?1,'$.items',json('[]')) END END",
                                  "s", in->plan_data_json);
    size_t i;
    if (!doc) { bbf_err(err, BBF_E_FORMAT, "storage", "batch_invalid: the plan data must be a JSON object"); return NULL; }
    for (i = 0; i < in->n && doc; i++) {
        const char *sd = in->slot_dates ? in->slot_dates[i] : NULL;
        char *next = sd ? bb_stg_query_json(s->db, "SELECT json_insert(?1,'$.items[#]',json_object('content_id',?2,'slot_date',?3))", "sss", doc, ids[i], sd)
                        : bb_stg_query_json(s->db, "SELECT json_insert(?1,'$.items[#]',json_object('content_id',?2))", "ss", doc, ids[i]);
        bbf_free(doc);
        doc = next;
    }
    if (!doc) { bbf_err(err, BBF_E_DB, "storage", "plan document"); return NULL; }
    {
        char *cnt = bb_stg_query_json(s->db, "SELECT json_array_length(?1,'$.items')", "s", doc);
        long items = cnt ? strtol(cnt, NULL, 10) : 0;
        bbf_free(cnt);
        if (items > BB_PLAN_ITEMS_MAX) {
            bbf_free(doc);
            bbf_err(err, BBF_E_ARG, "storage", "plan_too_large: a plan holds at most %d items", BB_PLAN_ITEMS_MAX);
            return NULL;
        }
    }
    return doc;
}

int bb_content_create_staged_batch(bbf_store *s, const bbf_scope *sc, const bb_batch_in *in, char (*out_ids)[37], bb_batch_out *out,
                                   bbf_error *err) {
    size_t i;
    int rc;
    long failed = -1;
    bb_batch_out o;
    memset(&o, 0, sizeof o);
    o.failed_index = -1;
    if (out) *out = o;
    if (in && out_ids && in->n <= BB_BATCH_MAX) for (i = 0; i < in->n; i++) out_ids[i][0] = 0;
    if (!s) return bbf_err(err, BBF_E_ARG, "storage", "NULL handle");
    if ((rc = bb_stg_check_scope(s, sc, err))) return rc;
    if (s->schema < BB_STG_SCHEMA_SYNC) return bbf_err(err, BBF_E_STATE, "storage", "entities require schema 5");
    if (!in || !out_ids || in->n < 1 || in->n > BB_BATCH_MAX || !in->data_json || !in->to_stage || (in->nexpect && !in->expect))
        return bbf_err(err, BBF_E_ARG, "storage", "batch_invalid: 1..%d items, data, to_stage and the expected heads are required", BB_BATCH_MAX);
    if (in->nexpect > BB_BATCH_EXPECT_MAX)   /* never truncated: an inventory past the bound is refused as a whole */
        return bbf_err(err, BBF_E_STATE, "storage", "board_too_large: %lu expected heads; a plan application is limited to %d board records",
                       (unsigned long)in->nexpect, BB_BATCH_BOARD_MAX);
    if (!sha_ok(in->board_digest))
        return bbf_err(err, BBF_E_ARG, "storage", "batch_invalid: the preview's board digest is required (%s)", BB_BOARD_DIGEST_FORMAT);
    for (i = 0; i < in->n; i++) {
        if (!in->data_json[i]) return bbf_err(err, BBF_E_ARG, "storage", "batch_invalid: item %ld has no data", (long)i);
        if (in->slot_dates && in->slot_dates[i] && !date_ok(in->slot_dates[i]))
            return bbf_err(err, BBF_E_ARG, "storage", "batch_invalid: item %ld slot date is not a Gregorian YYYY-MM-DD date", (long)i);
    }
    /* authority first (same check as the per-item path; also re-checked by it inside the transaction) */
    if ((rc = bb_stg_authz(s, "write", err))) return rc;
    if ((rc = bb_stg_wbegin(s, err))) return rc;
    rc = preconditions(s, sc, in, err);
    if (!rc) bbf_crash_point("storage.create_staged_batch.after_preconditions");
    for (i = 0; !rc && i < in->n; i++) {
        bb_rev_ref r;
        if (INJECT(i)) { rc = bbf_err(err, BBF_E_IO, "storage", "injected_failure: item %ld of %ld (test hook)", (long)i, (long)in->n); failed = (long)i; break; }
        memset(&r, 0, sizeof r);
        rc = bb_content_create_staged(s, sc, in->data_json[i], in->to_stage, out_ids[i], &r, err);
        if (rc) failed = (long)i;
        else bbf_crash_point("storage.create_staged_batch.after_item");
    }
    if (!rc && in->plan_data_json) {
        char *doc = NULL;
        if (INJECT(in->n)) { rc = bbf_err(err, BBF_E_IO, "storage", "injected_failure: plan record write (test hook)"); failed = (long)in->n; }
        else if (!(doc = plan_doc(s, in, out_ids, err))) { rc = err && err->code ? err->code : BBF_E_DB; failed = (long)in->n; }
        else if (in->plan_id && in->plan_id[0]) {
            char op[37];
            rc = bb_entity_update(s, sc, "plan", in->plan_id, in->plan_base_rev, in->plan_base_sha256, doc, &o.plan_ref, op, err);
            if (!rc) bbf_strlcpy(o.plan_id, in->plan_id, sizeof o.plan_id);
        } else {
            char op[37];
            rc = bb_entity_create(s, sc, "plan", NULL, doc, o.plan_id, &o.plan_ref, op, err);
        }
        if (rc && failed < 0) failed = (long)in->n;
        bbf_free(doc);
        if (!rc) bbf_crash_point("storage.create_staged_batch.after_plan");
    }
    rc = bb_stg_wend(s, rc, err);
    if (rc) {
        for (i = 0; i < in->n; i++) out_ids[i][0] = 0;
        memset(&o, 0, sizeof o);
        o.failed_index = failed;
        if (out) *out = o;
        return rc;
    }
    o.created = in->n;
    o.failed_index = -1;
    if (out) *out = o;
    return BBF_OK;
}

/* ---------------------------------------------------------------- N-15 / N-16 exact local plan approval */
int bb_plan_approve(bbf_store *s, const bbf_scope *sc, const char *plan_id, int64_t rev, const char *sha256, const char *approver,
                    char out_approval_id[37], bbf_error *err) {
    bb_stg_head h;
    char utc[32], *data = NULL, op[37];
    bb_rev_ref r;
    int rc;
    if (out_approval_id) out_approval_id[0] = 0;
    if (!s) return bbf_err(err, BBF_E_ARG, "storage", "NULL handle");
    if ((rc = bb_stg_check_scope(s, sc, err))) return rc;
    if (s->schema < BB_STG_SCHEMA_SYNC) return bbf_err(err, BBF_E_STATE, "storage", "entities require schema 5");
    if (!bb_stg_valid_id(plan_id) || rev < 1 || !sha_ok(sha256) || !approver || !approver[0] || strlen(approver) > 200 || !out_approval_id)
        return bbf_err(err, BBF_E_ARG, "storage", "invalid plan approval");
    if ((rc = bb_stg_authz(s, "approve", err))) return rc;
    if (bb_stg_sync_active(s))
        return bbf_err(err, BBF_E_UNSUPPORTED, "storage", "linked_approval_unavailable: plan approval needs server-authoritative approval (W-5)");
    if ((rc = bb_stg_wbegin(s, err))) return rc;
    bb_stg_head_load(s, "plan", plan_id, &h);
    if (!h.found || strcmp(h.workspace_id, sc->workspace_id) || strcmp(h.brand_id, sc->brand_id) || h.deleted)
        rc = bbf_err(err, BBF_E_STATE, "storage", "tombstoned: the plan is not live in this scope");
    else if (h.rev != rev || strcmp(h.sha256, sha256))
        rc = bbf_err(err, BBF_E_CONFLICT, "storage", "stale_base: plan head is rev %lld, approval asked for rev %lld", (long long)h.rev, (long long)rev);
    bb_stg_head_free(&h);
    if (!rc) {
        bb_stg_ms_to_utc(bbf_unix_ms(), utc);
        data = bb_stg_query_json(s->db, "SELECT json_object('target',json_object('kind','plan','id',?1,'rev',?2,'sha256',?3),"
                                        "'approver',json_object('account_id',NULL,'label',?4),'granted_at',?5,'revoked_at',NULL)",
                                 "sIsss", plan_id, rev, sha256, approver, utc);
        if (!data) rc = bbf_err(err, BBF_E_DB, "storage", "approval document");
    }
    if (!rc) {
        memset(&r, 0, sizeof r);
        rc = bb_entity_create(s, sc, "approval", NULL, data, out_approval_id, &r, op, err);
    }
    bbf_free(data);
    rc = bb_stg_wend(s, rc, err);
    if (rc && out_approval_id) out_approval_id[0] = 0;
    return rc;
}

char *bb_plan_approval_state_json(bbf_store *s, const bbf_scope *sc, const char *plan_id, bbf_error *err) {
    bb_stg_head h;
    char *out;
    int linked;
    if (!s) { bbf_err(err, BBF_E_ARG, "storage", "NULL handle"); return NULL; }
    if (bb_stg_check_scope(s, sc, err)) return NULL;
    if (s->schema < BB_STG_SCHEMA_SYNC) { bbf_err(err, BBF_E_STATE, "storage", "entities require schema 5"); return NULL; }
    if (!bb_stg_valid_id(plan_id)) { bbf_err(err, BBF_E_ARG, "storage", "invalid plan id"); return NULL; }
    bb_stg_head_load(s, "plan", plan_id, &h);
    if (bb_stg_head_scope(&h, "plan", sc, err)) { bb_stg_head_free(&h); return NULL; }
    linked = bb_stg_sync_active(s);
    out = bb_stg_query_json(s->db,
        "WITH a AS (SELECT id, data, updated_ms FROM entity_head WHERE kind='approval' AND workspace_id=?1 AND brand_id=?2 AND deleted_ms IS NULL"
        "  AND json_extract(data,'$.target.kind')='plan' AND json_extract(data,'$.target.id')=?3),"
        " s AS (SELECT id, data, updated_ms, CASE"
        "   WHEN ?6 THEN 'linked_approval_unavailable'"
        "   WHEN json_type(data,'$.revoked_at') IS NOT 'null' THEN 'revoked'"
        "   WHEN ?7 = 0 AND json_extract(data,'$.target.rev')=?4 AND json_extract(data,'$.target.sha256')=?5 THEN 'effective'"
        "   ELSE 'stale' END AS state FROM a)"
        " SELECT json_object('plan_id',?3,'head',json_object('rev',?4,'sha256',?5,'deleted',json(CASE WHEN ?7 THEN 'true' ELSE 'false' END)),"
        "  'linked',json(CASE WHEN ?6 THEN 'true' ELSE 'false' END),"
        "  'effective',json(CASE WHEN EXISTS(SELECT 1 FROM s WHERE state='effective') THEN 'true' ELSE 'false' END),"
        "  'approvals',json((SELECT json_group_array(json_object('id',id,'approver',json_extract(data,'$.approver.label'),"
        "     'granted_at',json_extract(data,'$.granted_at'),'revoked_at',json_extract(data,'$.revoked_at'),"
        "     'bound',json_object('rev',json_extract(data,'$.target.rev'),'sha256',json_extract(data,'$.target.sha256')),'state',state))"
        "   FROM (SELECT * FROM s ORDER BY json_extract(data,'$.granted_at') DESC, id))))",
        "sssIsii", sc->workspace_id, sc->brand_id, plan_id, h.rev, h.sha256, linked, h.deleted);
    bb_stg_head_free(&h);
    if (!out) bbf_err(err, BBF_E_DB, "storage", "plan approval state");
    return out;
}
