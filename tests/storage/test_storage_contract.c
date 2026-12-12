/* Contract fixtures (contracts/v1, blueberry.* 1.0.0) mapped onto storage. Inputs:
 *   tests/storage/fixtures/sync_golden.json  every push result, reconcile answer and change page the contract's
 *       reference server (tools/contracts/refmodel.py) produces for contracts/v1/fixtures/sync/01..11, plus every
 *       (data, sha256) pair of those fixtures and of contracts/v1/examples (generator: gen_sync_golden.py)
 *   contracts/v1/policy/merge.v1.json, state-machines.v1.json  read directly
 * Checks:
 *   JCS        storage's RFC 8785 digest equals the contract digest for every pair
 *   wire       a linked workspace with fixture 01's ids and documents produces exactly fixture 01's PushOps
 *   push       every recorded OpResult moves an in-flight op to the state the contract maps it to
 *   reconcile  every recorded ReconcileResult maps per SPEC §4.6 (validate.py OUTBOX_AFTER_RECONCILE), and storage's
 *              ReconcileRequest carries exactly the fixture query
 *   changes    recorded change pages apply (fast-forward, tombstone) idempotently with the cursor stored
 *   policy     storage's merge table equals merge.v1.json; every outbox move storage makes is a state-machine edge */
#include "stg_test_util.h"
#include "bbf_check.h"
#include "bb_stg_sync_internal.h"
#include <stdlib.h>
#include <string.h>
int bb_store_set_authority(bbf_store *s, const char *role, int live, const char *account_id, int64_t as_of_ms, bbf_error *err);   /* storage-private (bb_stg_policy.h) */

#ifndef BB_STG_FIXTURES
#define BB_STG_FIXTURES "fixtures"
#endif
#ifndef BB_CONTRACTS_DIR
#define BB_CONTRACTS_DIR "contracts/v1"
#endif

#define WS01 "6f1c2a4e-8b7d-4c3e-9a21-5d4e3f2a1b0c"
#define BR01 "1a2b3c4d-5e6f-4a1b-8c2d-3e4f5a6b7c8d"
#define DEV01 "0d1e2f3a-4b5c-4d0e-8f1a-2b3c4d5e6f7a"
#define ACC01 "1e2f3a4b-5c6d-4e1f-9a2b-3c4d5e6f7a8b"
#define TEN01 "2f3a4b5c-6d7e-4f2a-8b3c-4d5e6f7a8b9c"

static char *g_text;   /* golden file text */

static char *span(const char *text, const bb_json *n) {
    char *p = (char *)bbf_alloc(n->len + 1);
    if (!p) return NULL;
    memcpy(p, text + n->off, n->len);
    p[n->len] = 0;
    return p;
}
static char *read_all(const char *path) {
    char *d = NULL;
    size_t n = 0;
    if (bb_stg_read_file(path, &d, &n, 8u * 1024u * 1024u) != BBF_OK) { printf("cannot read %s\n", path); return NULL; }
    return d;
}

/* ---------------------------------------------------------------- JCS */
static void test_jcs(const bb_json *g) {
    const bb_json *pairs = bb_json_get(g, "jcs");
    size_t i;
    int bad = 0;
    CHECK(pairs && pairs->t == BB_JARR && pairs->n >= 40);
    for (i = 0; pairs && i < pairs->n; i++) {
        const bb_json *d = bb_json_get(pairs->v[i], "data");
        const char *want = bb_json_get_str(pairs->v[i], "sha256");
        char *c = d ? bb_json_canonical(d) : NULL, sha[65] = "";
        if (c) bbf_sha256_hex(c, strlen(c), sha);
        if (!want || strcmp(sha, want)) { bad++; printf("JCS mismatch %zu: %s\n", i, c ? c : "(null)"); }
        bbf_free(c);
    }
    CHECK_EQ_INT(bad, 0);
    printf("EVIDENCE jcs_pairs=%zu mismatches=%d\n", pairs ? pairs->n : 0, bad);
    {   /* null is the tombstone digest; strictness: duplicates, lone surrogates, BOM and trailing data are refused */
        char sha[65];
        CHECK(bb_jcs_sha256("null", sha) == BBF_OK && !strcmp(sha, BB_JCS_NULL_SHA256));
        CHECK(bb_jcs_sha256("{\"a\":1,\"a\":2}", sha) == BBF_E_FORMAT);
        CHECK(bb_jcs_sha256("\"\\ud800\"", sha) == BBF_E_FORMAT);
        CHECK(bb_jcs_sha256("\xef\xbb\xbf{}", sha) == BBF_E_FORMAT);
        CHECK(bb_jcs_sha256("{} x", sha) == BBF_E_FORMAT);
        CHECK(bb_jcs_sha256("{\"a\":\"\xc0\xaf\"}", sha) == BBF_E_FORMAT);   /* overlong UTF-8 */
        CHECK(bb_jcs_sha256("[1e400]", sha) == BBF_E_FORMAT);                  /* non-finite */
    }
}

/* ---------------------------------------------------------------- helpers */
typedef struct ws_ctx { char ws[37], brand[37]; bbf_store *s; bbf_scope sc; } ws_ctx;

static int open_ws(stg_env *v, ws_ctx *w, const char *ws_id, const char *ws_name, const char *brand_id, const char *brand_name,
                   const char *locale, int link) {
    bbf_error e;
    memset(w, 0, sizeof *w);
    if (ws_id) bb_stg_test_force_uuid(ws_id);
    if (bbf_store_create_workspace(&v->cfg, ws_name, w->ws, &e) != BBF_OK) return 0;
    w->s = bbf_store_open(&v->cfg, w->ws, &e);
    if (!w->s) return 0;
    if (brand_id) bb_stg_test_force_uuid(brand_id);
    if (bbf_brand_create(w->s, brand_name, locale, w->brand, &e) != BBF_OK) return 0;
    stg_scope(w->s, w->brand, &w->sc);
    if (link && bb_sync_link(w->s, ACC01, TEN01, DEV01, &e) != BBF_OK) { printf("link: %s\n", e.message); return 0; }
    if (link && bb_store_set_authority(w->s, "admin", 1, ACC01, 0, &e)) { printf("authority: %s\n", e.message); return 0; }   /* R01 B-2: link alone = unknown until /me; the composition root's role */
    return 1;
}
static void close_ws(ws_ctx *w) { bbf_store_close(w->s); w->s = NULL; }

static int insert_op(ws_ctx *w, const bb_json *op, const char *state, int seq) {
    char sql[1400], *key;
    const char *kind = bb_json_get_str(op, "op"), *sha = bb_json_get_str(op, "sha256");
    int64_t rev = 0;
    bb_json_get_int(op, "entity_rev", &rev);
    key = (char *)bb_json_get_str(op, "idempotency_key");
    snprintf(sql, sizeof sql,
             "INSERT INTO pending_operation(op_id,seq,workspace_id,brand_id,entity,entity_id,entity_rev,kind,idempotency_key,payload,state,"
             "created_ms,updated_ms,op_kind,sha256) VALUES('%s',%d,'%s','%s','%s','%s',%lld,'%s.%s','%s','{}','%s',1,1,'%s',%s%s%s)",
             bb_json_get_str(op, "op_id"), seq, w->ws, w->brand, bb_json_get_str(op, "entity"), bb_json_get_str(op, "entity_id"), (long long)rev,
             bb_json_get_str(op, "entity"), kind, key, state, kind, sha ? "'" : "", sha ? sha : "NULL", sha ? "'" : "");
    return stg_sql_exec(w->s, sql) == SQLITE_OK;
}
static char *op_field(ws_ctx *w, const char *op_id, const char *col) {
    char sql[300];
    snprintf(sql, sizeof sql, "SELECT %s FROM pending_operation WHERE op_id='%s'", col, op_id);
    return stg_sql_text(w->s, sql);
}

/* ---------------------------------------------------------------- push results */
static void test_push_results(stg_env *v, const bb_json *g) {
    const bb_json *cases = bb_json_get(g, "push");
    size_t i;
    int counts[5] = { 0, 0, 0, 0, 0 };
    CHECK(cases && cases->n >= 60);
    for (i = 0; cases && i < cases->n; i++) {
        const bb_json *op = bb_json_get(cases->v[i], "op"), *res = bb_json_get(cases->v[i], "result");
        const char *status = bb_json_get_str(res, "status"), *op_id = bb_json_get_str(op, "op_id");
        char *rtxt = span(g_text, res), st[16], *x, name[40];
        ws_ctx w;
        bbf_error e;
        stg_env cv;
        int rc;
        /* the recorded server heads belong to the fixture workspace: each case gets its own root with the fixture ids */
        snprintf(name, sizeof name, "contract push %zu", i);
        stg_env_init(&cv, name);
        (void)v;
        if (!open_ws(&cv, &w, WS01, "Personal", BR01, "کافه بلوبری", "fa", 0)) { CHECK(0); bbf_free(rtxt); stg_rmtree(cv.root); continue; }
        CHECK(insert_op(&w, op, "in_flight", 100000 + (int)i));
        rc = bb_sync_push_result(w.s, &w.sc, op_id, rtxt, bbf_unix_ms(), 0, st, &e);
        CHECK_EQ_INT(rc, BBF_OK);
        if (!strcmp(status, "accepted")) {
            CHECK(!strcmp(st, "succeeded"));
            x = op_field(&w, op_id, "acked_rev = entity_rev AND acked_sha256 IS sha256 AND server_seq >= 1");
            CHECK(x && !strcmp(x, "1"));
            bbf_free(x);
            counts[0]++;
        } else if (!strcmp(status, "conflict")) {
            char sql[300];
            const bb_json *head = bb_json_get(res, "server_head");
            CHECK(!strcmp(st, "conflict"));
            snprintf(sql, sizeof sql, "SELECT count(*) FROM conflict WHERE op_id='%s' AND reason='%s'", op_id, bb_json_get_str(res, "reason"));
            CHECK_EQ_INT(stg_sql_int(w.s, sql), 1);
            if (head && head->t == BB_JOBJ) {   /* the server head passed the reader profile + digest check and is cached */
                snprintf(sql, sizeof sql, "SELECT count(*) FROM remote_revision WHERE id='%s' AND sha256='%s'", bb_json_get_str(head, "id"), bb_json_get_str(head, "sha256"));
                CHECK_EQ_INT(stg_sql_int(w.s, sql), 1);
            }
            if (bb_json_get(res, "merge") && bb_json_get(res, "merge")->t == BB_JOBJ) {
                snprintf(sql, sizeof sql, "SELECT count(*) FROM conflict WHERE op_id='%s' AND merge IS NOT NULL", op_id);
                CHECK_EQ_INT(stg_sql_int(w.s, sql), 1);
            }
            counts[1]++;
        } else if (!strcmp(status, "rejected")) {
            CHECK(!strcmp(st, "failed"));
            x = op_field(&w, op_id, "last_error");
            CHECK(x && stg_contains(x, bb_json_get_str(bb_json_get(res, "problem"), "code")));
            bbf_free(x);
            counts[2]++;
        } else if (!strcmp(status, "blocked")) {
            CHECK(!strcmp(st, "blocked"));
            counts[3]++;
        } else { CHECK(!strcmp(st, "retry_wait")); counts[4]++; }
        /* a second copy of the same result changes nothing: the op is no longer in flight */
        CHECK(bb_sync_push_result(w.s, &w.sc, op_id, rtxt, bbf_unix_ms(), 0, st, &e) == BBF_E_STATE);
        close_ws(&w);
        stg_rmtree(cv.root);
        bbf_free(rtxt);
    }
    printf("EVIDENCE push_results accepted=%d conflict=%d rejected=%d blocked=%d retry=%d\n", counts[0], counts[1], counts[2], counts[3], counts[4]);
    {   /* unprocessable items -> unknown (never guessed): bad JSON, other op_id, unknown status, inexact ACK, bad server head */
        static const char *const bad[] = {
            "not json", "{\"op_id\":\"00000000-0000-4000-8000-000000000000\",\"status\":\"accepted\"}", "{\"op_id\":\"%s\",\"status\":\"exploded\"}",
            "{\"op_id\":\"%s\",\"status\":\"accepted\",\"acked_rev\":2,\"acked_sha256\":\"%s\",\"server_seq\":1,\"duplicate\":false}",
            "{\"op_id\":\"%s\",\"status\":\"accepted\",\"acked_rev\":1,\"acked_sha256\":\"%s0\",\"server_seq\":1,\"duplicate\":false}",
            "{\"op_id\":\"%s\",\"status\":\"accepted\",\"acked_rev\":1,\"acked_sha256\":\"%s\",\"server_seq\":1}",
            "{\"op_id\":\"%s\",\"status\":\"conflict\",\"reason\":\"stale_base\",\"server_head\":{\"kind\":\"content_item\"},\"merge\":null}", NULL };
        const char *sha = "272baf6ca54cc6cd458b571a32ddf823e8fd99c873d438a7a7120deb899f4379";
        int k;
        for (k = 0; bad[k]; k++) {
            ws_ctx w;
            bbf_error e;
            char body[600], st[16], opj[600];
            const char *oid = "3a4b5c6d-7e8f-4a3b-9c4d-000000000003";
            bb_json *op;
            if (!open_ws(v, &w, NULL, "bad result", NULL, "B", "en", 1)) { CHECK(0); continue; }
            snprintf(opj, sizeof opj, "{\"op_id\":\"%s\",\"entity\":\"content_item\",\"entity_id\":\"9c8b7a6d-5e4f-4d3c-8b2a-1f0e9d8c7b6a\","
                                      "\"entity_rev\":1,\"op\":\"create\",\"idempotency_key\":\"k%d\",\"sha256\":\"%s\"}", oid, k, sha);
            op = bb_json_parse(opj, strlen(opj), NULL, 0);
            CHECK(insert_op(&w, op, "in_flight", 900000));
            snprintf(body, sizeof body, bad[k], oid, sha);
            CHECK(bb_sync_push_result(w.s, &w.sc, oid, body, bbf_unix_ms(), 0, st, &e) == BBF_OK && !strcmp(st, "unknown"));
            bb_json_free(op);
            close_ws(&w);
        }
    }
}

/* ---------------------------------------------------------------- reconcile answers */
static void test_reconcile(stg_env *v, const bb_json *g) {
    const bb_json *cases = bb_json_get(g, "reconcile");
    size_t i;
    CHECK(cases && cases->n >= 10);
    for (i = 0; cases && i < cases->n; i++) {
        const bb_json *q = bb_json_get(cases->v[i], "query"), *a = bb_json_get(cases->v[i], "answer");
        const char *state = bb_json_get_str(a, "state"), *op_id = bb_json_get_str(q, "op_id");
        const bb_json *same = bb_json_get(a, "same_effect");
        char *atxt = span(g_text, a), *qtxt = span(g_text, q), st[16], *req;
        const char *want;
        ws_ctx w;
        bbf_error e;
        if (!open_ws(v, &w, NULL, "reconcile case", NULL, "B", "en", 1)) { CHECK(0); continue; }
        CHECK(insert_op(&w, q, "unknown", 900000));
        /* storage's query is exactly the fixture query (all seven members, sha256 null exactly for delete) */
        req = bb_sync_reconcile_request(w.s, &w.sc, &e);
        {
            bb_json *rj = req ? bb_json_parse(req, strlen(req), NULL, 0) : NULL;
            const bb_json *ops = bb_json_get(rj, "ops");
            if (!(ops && ops->n == 1 && bb_json_equal(ops->v[0], q))) printf("query differs: %s\n", req ? req : "(null)");
            CHECK(ops && ops->n == 1 && bb_json_equal(ops->v[0], q));
            CHECK(rj && !strcmp(bb_json_get_str(rj, "device_id"), DEV01));
            bb_json_free(rj);
        }
        bbf_free(req);
        CHECK(bb_sync_reconcile_result(w.s, &w.sc, op_id, atxt, st, &e) == BBF_OK);
        if (!strcmp(state, "applied")) want = "succeeded";
        else if (!strcmp(state, "not_applied")) want = "pending";
        else if (!strcmp(state, "in_progress")) want = "unknown";
        else if (!strcmp(state, "superseded") && same && same->t == BB_JTRUE) want = "failed";   /* same effect: resolved automatically */
        else want = "conflict";   /* superseded, indeterminate */
        if (strcmp(st, want)) printf("reconcile %s (%s): got %s want %s\n", bb_json_get_str(cases->v[i], "fixture"), state, st, want);
        CHECK(!strcmp(st, want));
        if (!strcmp(want, "pending")) {   /* same key, never a new op */
            char *k = op_field(&w, op_id, "idempotency_key");
            CHECK(k && !strcmp(k, bb_json_get_str(q, "idempotency_key")));
            bbf_free(k);
        }
        if (!strcmp(want, "conflict") || !strcmp(want, "failed")) {
            char sql[200];
            snprintf(sql, sizeof sql, "SELECT count(*) FROM conflict WHERE op_id='%s'", op_id);
            CHECK_EQ_INT(stg_sql_int(w.s, sql), 1);
        }
        close_ws(&w);
        bbf_free(atxt); bbf_free(qtxt);
    }
    {   /* unknown state token -> indeterminate (conflict); "not_applied" without revision evidence is never pending */
        static const char *const ans[] = {
            "{\"idempotency_key\":\"k\",\"op_id\":\"%s\",\"state\":\"maybe_later\",\"evidence\":\"none\",\"acked_rev\":null,\"acked_sha256\":null,"
            "\"server_seq\":null,\"server_head\":null,\"same_effect\":null}",
            "{\"idempotency_key\":\"k\",\"op_id\":\"%s\",\"state\":\"not_applied\",\"evidence\":\"none\",\"acked_rev\":null,\"acked_sha256\":null,"
            "\"server_seq\":null,\"server_head\":null,\"same_effect\":null}",
            "{\"idempotency_key\":\"k\",\"op_id\":\"%s\",\"state\":\"not_applied\",\"evidence\":\"revision_history\",\"acked_rev\":null,\"acked_sha256\":null,"
            "\"server_seq\":null,\"server_head\":{\"rev\":3,\"sha256\":\"" BB_JCS_NULL_SHA256 "\",\"deleted\":true},\"same_effect\":null}",
            "{\"idempotency_key\":\"k\",\"op_id\":\"%s\",\"state\":\"applied\",\"evidence\":\"revision_history\",\"acked_rev\":1,\"acked_sha256\":\"" BB_JCS_NULL_SHA256 "\","
            "\"server_seq\":4,\"server_head\":null,\"same_effect\":null}", NULL };
        int k;
        for (k = 0; ans[k]; k++) {
            ws_ctx w;
            bbf_error e;
            char body[700], st[16], opj[500];
            const char *oid = "3a4b5c6d-7e8f-4a3b-9c4d-0000000000aa";
            bb_json *op;
            if (!open_ws(v, &w, NULL, "bad answer", NULL, "B", "en", 1)) { CHECK(0); continue; }
            snprintf(opj, sizeof opj, "{\"op_id\":\"%s\",\"entity\":\"content_item\",\"entity_id\":\"9c8b7a6d-5e4f-4d3c-8b2a-1f0e9d8c7b6a\",\"entity_rev\":2,"
                                      "\"op\":\"update\",\"idempotency_key\":\"k\",\"sha256\":\"272baf6ca54cc6cd458b571a32ddf823e8fd99c873d438a7a7120deb899f4379\"}", oid);
            op = bb_json_parse(opj, strlen(opj), NULL, 0);
            CHECK(insert_op(&w, op, "unknown", 900000));
            snprintf(body, sizeof body, ans[k], oid);
            CHECK(bb_sync_reconcile_result(w.s, &w.sc, oid, body, st, &e) == BBF_OK && !strcmp(st, "conflict"));
            bb_json_free(op);
            close_ws(&w);
        }
    }
}

/* ---------------------------------------------------------------- fixture 01: exact wire identity of the first push */
static void test_wire_01(stg_env *v, const bb_json *g) {
    const bb_json *cases = bb_json_get(g, "push");
    ws_ctx w;
    bbf_error e;
    char *body, cid[37];
    bb_json *bj;
    const bb_json *ops;
    size_t i, n = 0;
    bb_rev_ref ref;
    if (!open_ws(v, &w, WS01, "Personal", BR01, "کافه بلوبری", "fa", 0)) { CHECK(0); return; }
    CHECK(bb_entity_create(w.s, &w.sc, "content_item", "9c8b7a6d-5e4f-4d3c-8b2a-1f0e9d8c7b6a", "{\"title\":\"ریل معرفی\",\"stage\":\"draft\",\"tags\":[]}",
                           cid, &ref, NULL, &e) == BBF_OK);
    CHECK(!strcmp(ref.sha256, "272baf6ca54cc6cd458b571a32ddf823e8fd99c873d438a7a7120deb899f4379"));
    CHECK(bb_sync_link(w.s, ACC01, TEN01, DEV01, &e) == BBF_OK);
    CHECK(bb_store_set_authority(w.s, "admin", 1, ACC01, 0, &e) == BBF_OK);   /* R01 B-2: link alone = unknown until /me; the composition root's role */
    body = bb_sync_push_begin(w.s, &w.sc, bbf_unix_ms(), 100, &e);
    bj = body ? bb_json_parse(body, strlen(body), NULL, 0) : NULL;
    ops = bb_json_get(bj, "ops");
    CHECK(ops && ops->n == 3);
    CHECK(bj && !strcmp(bb_json_get_str(bj, "device_id"), DEV01) && !strcmp(bb_json_get_str(bj, "workspace_id"), WS01));
    for (i = 0; cases && i < cases->n && ops; i++) {
        const bb_json *fop = bb_json_get(cases->v[i], "op");
        static const char *const keys[] = { "idempotency_key", "entity", "entity_id", "entity_rev", "op", "base_rev", "base_sha256", "data", "sha256", NULL };
        int k, ok = 1;
        if (strcmp(bb_json_get_str(cases->v[i], "fixture"), "01-exact-ack-and-duplicate.json")) continue;
        if (n >= 3) break;
        for (k = 0; keys[k]; k++) if (!bb_json_equal(bb_json_get(fop, keys[k]), bb_json_get(ops->v[n], keys[k]))) { ok = 0; printf("wire 01 op %zu differs in %s\n", n, keys[k]); }
        CHECK(ok);
        CHECK(bb_json_is(ops->v[n], "client_created_at", BB_JSTR) && bb_json_is(ops->v[n], "op_id", BB_JSTR) && bb_json_is(ops->v[n], "seq", BB_JNUM));
        {   /* the recorded server ACK, addressed to our op id, is exact */
            char *r = span(g_text, bb_json_get(cases->v[i], "result")), *r2, st[16];
            r2 = bb_stg_query_json((sqlite3 *)bb_stg_test_sqlite(w.s), "SELECT json_set(?,'$.op_id',?)", "ss", r, bb_json_get_str(ops->v[n], "op_id"));
            CHECK(bb_sync_push_result(w.s, &w.sc, bb_json_get_str(ops->v[n], "op_id"), r2, bbf_unix_ms(), 0, st, &e) == BBF_OK && !strcmp(st, "succeeded"));
            bbf_free(r); bbf_free(r2);
        }
        n++;
    }
    CHECK_EQ_INT(n, 3);
    CHECK_EQ_INT(stg_sql_int(w.s, "SELECT count(*) FROM entity_head WHERE synced_rev = rev AND synced_sha256 = sha256"), 3);
    {   /* nothing left to send; the head is synced, so a pulled echo of the same heads is a no-op */
        char *b2 = bb_sync_push_begin(w.s, &w.sc, bbf_unix_ms(), 100, &e);
        CHECK(b2 == NULL && e.code == BBF_E_NOT_FOUND);
    }
    bb_json_free(bj);
    bbf_free(body);
    close_ws(&w);
}

/* ---------------------------------------------------------------- recorded change pages */
static void test_changes(stg_env *v, const bb_json *g) {
    const bb_json *pages = bb_json_get(g, "changes");
    size_t i;
    CHECK(pages && pages->n >= 2);
    for (i = 0; pages && i < pages->n; i++) {
        const bb_json *page = bb_json_get(pages->v[i], "page"), *ch = bb_json_get(page, "changes");
        char *ptxt = span(g_text, page), *cur;
        ws_ctx w;
        bbf_error e;
        bb_pull_stats st;
        size_t k;
        int tomb = 0;
        stg_env cv;
        char name[40];
        snprintf(name, sizeof name, "contract changes %zu", i);
        stg_env_init(&cv, name);
        (void)v;
        if (!open_ws(&cv, &w, WS01, "Personal", BR01, "کافه بلوبری", "fa", 1)) { CHECK(0); bbf_free(ptxt); stg_rmtree(cv.root); continue; }
        /* the workspace and brand were pushed and acknowledged earlier in the fixture: mark them so here */
        CHECK(stg_sql_exec(w.s, "UPDATE entity_head SET synced_rev=rev, synced_sha256=sha256") == SQLITE_OK);
        /* PH03-INT02 R3: marked as exactly acknowledged (the m0007 edge guard refuses pending -> failed unless proven obsolete) */
        CHECK(stg_sql_exec(w.s, "UPDATE pending_operation SET state='succeeded', acked_rev=entity_rev, acked_sha256=sha256, server_seq=seq WHERE 1") == SQLITE_OK);
        CHECK(bb_sync_apply_changes(w.s, ptxt, &st, &e) == BBF_OK);
        CHECK_EQ_INT(st.quarantined, 0);
        CHECK_EQ_INT(st.applied + st.unchanged + st.cached, (int)ch->n);
        for (k = 0; k < ch->n; k++) if (bb_json_get(ch->v[k], "deleted_at")->t != BB_JNULL) tomb++;
        CHECK(st.applied >= 1);
        cur = stg_sql_text(w.s, "SELECT cursor FROM sync_state");
        CHECK(cur && !strcmp(cur, bb_json_get_str(page, "next_cursor")));
        bbf_free(cur);
        for (k = 0; k < ch->n; k++) {
            char sql[300];
            const bb_json *it = ch->v[k];
            snprintf(sql, sizeof sql, "SELECT count(*) FROM entity_head WHERE kind='%s' AND id='%s' AND sha256='%s' AND synced_sha256=sha256",
                     bb_json_get_str(it, "kind"), bb_json_get_str(it, "id"), bb_json_get_str(it, "sha256"));
            CHECK_EQ_INT(stg_sql_int(w.s, sql), 1);
        }
        /* replaying the same page is idempotent */
        CHECK(bb_sync_apply_changes(w.s, ptxt, &st, &e) == BBF_OK);
        CHECK_EQ_INT(st.applied, 0);
        CHECK_EQ_INT(st.unchanged, (int)ch->n);
        printf("EVIDENCE changes %s items=%zu tombstones=%d\n", bb_json_get_str(pages->v[i], "fixture"), ch->n, tomb);
        close_ws(&w);
        stg_rmtree(cv.root);
        bbf_free(ptxt);
    }
}

/* ---------------------------------------------------------------- policy tables */
static void test_policy(void) {
    char p[BB_STG_PATH_MAX], *t;
    bb_json *j;
    const bb_json *ind;
    size_t i, k;
    bb_stg_join(p, sizeof p, BB_CONTRACTS_DIR, "policy/merge.v1.json");
    t = read_all(p);
    j = t ? bb_json_parse(t, strlen(t), NULL, 0) : NULL;
    ind = bb_json_get(j, "independent_fields");
    CHECK(ind && ind->n == 10);
    for (i = 0; ind && i < ind->n; i++) {
        const char *const *mine = bb_stg_merge_fields(ind->keys[i]);
        size_t nm = 0;
        while (mine[nm]) nm++;
        CHECK_EQ_INT(nm, ind->v[i]->n);
        for (k = 0; k < ind->v[i]->n && k < nm; k++) CHECK(!strcmp(mine[k], ind->v[i]->v[k]->s));
    }
    bb_json_free(j); bbf_free(t);
    /* every transition storage performs is an edge of state-machines.v1 outbox_op */
    bb_stg_join(p, sizeof p, BB_CONTRACTS_DIR, "policy/state-machines.v1.json");
    t = read_all(p);
    j = t ? bb_json_parse(t, strlen(t), NULL, 0) : NULL;
    {
        static const char *const moves[][2] = { { "pending", "in_flight" }, { "retry_wait", "in_flight" }, { "pending", "blocked" },
            { "in_flight", "succeeded" }, { "in_flight", "retry_wait" }, { "in_flight", "failed" }, { "in_flight", "unknown" },
            { "in_flight", "blocked" }, { "in_flight", "conflict" }, { "unknown", "succeeded" }, { "unknown", "pending" },
            { "unknown", "conflict" }, { "blocked", "pending" }, { "conflict", "failed" },
            { "pending", "failed" }, { "blocked", "failed" },   /* PH03-INT02 R3 / m0007: obsoleted_by_resolution (O-OD2) */
            { NULL, NULL } };
        const bb_json *tr = bb_json_get(bb_json_get(bb_json_get(j, "machines"), "outbox_op"), "transitions");
        int m;
        for (m = 0; moves[m][0]; m++) {
            int found = 0;
            for (i = 0; tr && i < tr->n; i++)
                if (!strcmp(bb_json_get_str(tr->v[i], "from"), moves[m][0]) && !strcmp(bb_json_get_str(tr->v[i], "to"), moves[m][1])) found = 1;
            if (!found) printf("move %s -> %s is not a contract edge\n", moves[m][0], moves[m][1]);
            CHECK(found);
        }
        /* storage's "obsolete" marking: schema 6 interim used pending -> blocked (existing edge); schema >= 7 (m0007) uses the
         * guarded obsoleted_by_resolution edges pending|blocked -> failed, which must be phase 3 and carry a guard */
        {
            int ob = 0;
            for (i = 0; tr && i < tr->n; i++) {
                const char *on = bb_json_get_str(tr->v[i], "on");
                if (on && !strcmp(on, "obsoleted_by_resolution")) {
                    int64_t ph = 0;
                    ob++;
                    CHECK(!strcmp(bb_json_get_str(tr->v[i], "to"), "failed"));
                    CHECK(bb_json_get_int(tr->v[i], "since_phase", &ph) && ph == 3);
                    CHECK(bb_json_get_str(tr->v[i], "guard") != NULL);
                }
            }
            CHECK(ob == 2);
        }
    }
    bb_json_free(j); bbf_free(t);
}

int main(int argc, char **argv) {
    stg_env v;
    char p[BB_STG_PATH_MAX];
    bb_json *g;
    (void)argc; (void)argv;
    stg_env_init(&v, "contract");
    bb_stg_join(p, sizeof p, BB_STG_FIXTURES, "sync_golden.json");
    g_text = read_all(p);
    g = g_text ? bb_json_parse(g_text, strlen(g_text), NULL, 0) : NULL;
    CHECK(g != NULL);
    if (g) {
        test_jcs(g);
        test_wire_01(&v, g);
        test_push_results(&v, g);
        test_reconcile(&v, g);
        test_changes(&v, g);
    }
    test_policy();
    bb_json_free(g);
    bbf_free(g_text);
    stg_rmtree(v.root);
    return CHECK_DONE("test_storage_contract");
}
