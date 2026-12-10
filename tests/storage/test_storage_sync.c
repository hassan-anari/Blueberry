/* Phase 03 sync storage behaviour on real SQLite (deterministic in-test remote; no network):
 * entity writes + atomic outbox op, offline queue across restarts, exact ACK, per-entity ordering and the Phase 03 claim
 * predicate (resolved conflict stops blocking, blocked -> pending), conflict resolution (take_remote, keep_local, merged
 * with merge.v1 policy refusals), tombstones/no resurrection, remote change application (fast-forward, divergent cache,
 * quarantine + retry, cursor durability under a crash), snapshot recovery, account separation and logout purge, purge
 * of tombstoned payloads, autosave with crash recovery, scope isolation, selection restore, crash after claim. */
#include "stg_test_util.h"
#include "bbf_check.h"
#include "bb_stg_sync_internal.h"
#include <stdlib.h>
#include <string.h>
int bb_store_set_authority(bbf_store *s, const char *role, int live, const char *account_id, int64_t as_of_ms, bbf_error *err);   /* storage-private (bb_stg_policy.h) */
void bb_stg_test_linked_approval_primitives(bbf_store *s, int on);   /* BB_STG_TEST_HOOKS (bb_stg_policy.h) */

#define ACC "1e2f3a4b-5c6d-4e1f-9a2b-3c4d5e6f7a8b"
#define ACC2 "b2b2b2b2-5c6d-4e1f-9a2b-3c4d5e6f7a8b"
#define TEN "2f3a4b5c-6d7e-4f2a-8b3c-4d5e6f7a8b9c"
#define DEV "0d1e2f3a-4b5c-4d0e-8f1a-2b3c4d5e6f7a"

static const char *g_self;

typedef struct w_t { char ws[37], brand[37], brand2[37]; bbf_store *s; bbf_scope sc, sc2; } w_t;

static int mk(stg_env *v, w_t *w, int link) {
    bbf_error e;
    memset(w, 0, sizeof *w);
    if (bbf_store_create_workspace(&v->cfg, "sync \xd9\xbe", w->ws, &e)) return 0;
    w->s = bbf_store_open(&v->cfg, w->ws, &e);
    if (!w->s || bbf_brand_create(w->s, "برند", "fa", w->brand, &e) || bbf_brand_create(w->s, "Other", "en", w->brand2, &e)) return 0;
    stg_scope(w->s, w->brand, &w->sc);
    stg_scope(w->s, w->brand2, &w->sc2);
    if (link && bb_sync_link(w->s, ACC, TEN, DEV, &e)) { printf("link: %s\n", e.message); return 0; }
    if (link && bb_store_set_authority(w->s, "admin", 1, ACC, 0, &e)) { printf("authority: %s\n", e.message); return 0; }   /* R01 B-2: link alone = unknown until /me; the composition root's role */
    return 1;
}
static void reopen(stg_env *v, w_t *w) {
    bbf_error e;
    bbf_store_close(w->s);
    w->s = bbf_store_open(&v->cfg, w->ws, &e);
}
static char *q(bbf_store *s, const char *sql, const char *a) {   /* first column, one bound text arg */
    return bb_stg_query_json((sqlite3 *)bb_stg_test_sqlite(s), sql, "s", a);
}
static long long qi(bbf_store *s, const char *sql, const char *a) {
    char *t = q(s, sql, a);
    long long v = t ? atoll(t) : -1;
    bbf_free(t);
    return v;
}

/* the in-test remote ACKs every op of a push body exactly */
static int ack_all(w_t *w, const bbf_scope *sc, int64_t *server_seq) {
    bbf_error e;
    char *body = bb_sync_push_begin(w->s, sc, bbf_unix_ms(), 100, &e);
    bb_json *j;
    const bb_json *ops;
    size_t i;
    int n = 0;
    if (!body) return e.code == BBF_E_NOT_FOUND ? 0 : -1;
    j = bb_json_parse(body, strlen(body), NULL, 0);
    ops = bb_json_get(j, "ops");
    for (i = 0; ops && i < ops->n; i++) {
        const bb_json *op = ops->v[i];
        const char *sha = bb_json_get_str(op, "sha256");
        int64_t rev = 0;
        char res[400], st[16];
        bb_json_get_int(op, "entity_rev", &rev);
        snprintf(res, sizeof res, "{\"op_id\":\"%s\",\"status\":\"accepted\",\"acked_rev\":%lld,\"acked_sha256\":%s%s%s,\"server_seq\":%lld,\"duplicate\":false}",
                 bb_json_get_str(op, "op_id"), (long long)rev, sha ? "\"" : "", sha ? sha : "null", sha ? "\"" : "", (long long)++*server_seq);
        if (bb_sync_push_result(w->s, sc, bb_json_get_str(op, "op_id"), res, bbf_unix_ms(), 0, st, &e) == BBF_OK && !strcmp(st, "succeeded")) n++;
        else n = -1000;
    }
    bb_json_free(j);
    bbf_free(body);
    return n;
}

/* a server Entity envelope for (kind, id, rev, data) in this workspace/brand */
static char *entity_json(const char *kind, const char *id, const char *ws, const char *brand, int64_t rev, const char *data /* NULL = tombstone */,
                         const char *device) {
    char sha[65], buf[4096];
    if (data) bb_jcs_sha256(data, sha); else bbf_strlcpy(sha, BB_JCS_NULL_SHA256, sizeof sha);
    snprintf(buf, sizeof buf, "{\"kind\":\"%s\",\"id\":\"%s\",\"workspace_id\":\"%s\",\"brand_id\":%s%s%s,\"rev\":%lld,\"parent_rev\":%s,\"sha256\":\"%s\","
             "\"created_at\":\"2026-12-09T09:00:00Z\",\"updated_at\":\"2026-12-09T09:00:00.5Z\",\"deleted_at\":%s,\"origin_device_id\":%s%s%s,\"data\":%s}",
             kind, id, ws, brand ? "\"" : "", brand ? brand : "null", brand ? "\"" : "", (long long)rev, rev > 1 ? "x" : "null", sha,
             data ? "null" : "\"2026-12-09T09:00:01Z\"", device ? "\"" : "", device ? device : "null", device ? "\"" : "", data ? data : "null");
    if (rev > 1) {   /* parent_rev */
        char *p = strstr(buf, "\"parent_rev\":x");
        char tail[4096], pr[24];
        snprintf(pr, sizeof pr, "%lld", (long long)(rev - 1));
        bbf_strlcpy(tail, p + strlen("\"parent_rev\":x"), sizeof tail);
        snprintf(p, sizeof buf - (size_t)(p - buf), "\"parent_rev\":%s%s", pr, tail);
    }
    return bbf_strdup(buf);
}
static char *page_of(const char **items, int n, const char *cursor) {
    bb_stg_buf b;
    int i;
    memset(&b, 0, sizeof b);
    bb_stg_buf_add(&b, "{\"changes\":[");
    for (i = 0; i < n; i++) { if (i) bb_stg_buf_add(&b, ","); bb_stg_buf_add(&b, items[i]); }
    bb_stg_buf_fmt(&b, "],\"next_cursor\":\"%s\",\"has_more\":false,\"server_time\":\"2026-12-09T09:00:02Z\"}", cursor);
    return bb_stg_buf_take(&b);
}

/* ---------------------------------------------------------------- local-only, link, offline queue, exact ACK */
static void test_link_and_queue(stg_env *v) {
    bbf_error e;
    w_t w;
    char cid[37], op[37], *j;
    bb_rev_ref r1, r2;
    int64_t seq = 0;
    if (!mk(v, &w, 0)) { CHECK(0); return; }
    /* local-only workspaces never need an account and queue nothing */
    CHECK(bb_entity_create(w.s, &w.sc, "content_item", NULL, "{\"title\":\"local\",\"stage\":\"draft\",\"x_future\":{\"keep\":[1,2]}}", cid, &r1, op, &e) == BBF_OK);
    CHECK(op[0] == 0 && stg_sql_int(w.s, "SELECT count(*) FROM pending_operation") == 0);
    CHECK(bb_entity_update(w.s, &w.sc, "content_item", cid, 1, r1.sha256, "{\"title\":\"local 2\",\"stage\":\"draft\",\"x_future\":{\"keep\":[1,2]}}", &r2, op, &e) == BBF_OK);
    CHECK(bb_sync_push_begin(w.s, &w.sc, bbf_unix_ms(), 10, &e) == NULL && e.code == BBF_E_STATE);
    /* link: workspace, both brands and the content chain (rev 1 create, rev 2 update) are queued in order */
    CHECK(bb_sync_link(w.s, ACC, TEN, DEV, &e) == BBF_OK);
    CHECK(bb_store_set_authority(w.s, "admin", 1, ACC, 0, &e) == BBF_OK);   /* R01 B-2: link alone = unknown until /me; the composition root's role */
    CHECK(bb_sync_link(w.s, ACC2, TEN, DEV, &e) == BBF_E_FORBIDDEN);
    CHECK_EQ_INT(stg_sql_int(w.s, "SELECT count(*) FROM pending_operation WHERE op_kind IS NOT NULL"), 5);
    j = stg_sql_text(w.s, "SELECT group_concat(entity || ':' || entity_rev || ':' || op_kind, ',') FROM (SELECT * FROM pending_operation ORDER BY seq)");
    CHECK(j && !strcmp(j, "workspace:1:create,brand:1:create,brand:1:create,content_item:1:create,content_item:2:update"));
    bbf_free(j);
    /* unknown members are kept verbatim through the store and on the wire */
    j = bb_entity_get_json(w.s, &w.sc, "content_item", cid, &e);
    CHECK(j && stg_contains(j, "\"x_future\":{\"keep\":[1,2]}"));
    bbf_free(j);
    /* the queue survives a restart; per-entity ordering: rev 2 is sent only after rev 1 is acknowledged */
    reopen(v, &w);
    CHECK(w.s != NULL);
    if (!w.s) return;
    {
        char *body = bb_sync_push_begin(w.s, &w.sc, bbf_unix_ms(), 100, &e);
        CHECK(body && stg_contains(body, "\"entity_rev\":1") && !stg_contains(body, "\"entity_rev\":2") && stg_contains(body, "x_future"));
        bbf_free(body);
        CHECK(stg_sql_exec(w.s, "UPDATE pending_operation SET state='pending' WHERE state='in_flight'") == SQLITE_OK);   /* reset for ack_all */
    }
    CHECK_EQ_INT(ack_all(&w, &w.sc, &seq), 3);   /* workspace + brand + content rev 1 (the other brand's op is in its own scope) */
    CHECK_EQ_INT(ack_all(&w, &w.sc, &seq), 1);   /* content rev 2 */
    CHECK_EQ_INT(ack_all(&w, &w.sc2, &seq), 1);  /* the other brand */
    CHECK_EQ_INT(stg_sql_int(w.s, "SELECT count(*) FROM pending_operation WHERE state<>'succeeded'"), 0);
    CHECK_EQ_INT(stg_sql_int(w.s, "SELECT count(*) FROM entity_head WHERE synced_rev=rev AND synced_sha256=sha256"), 4);
    /* the database refuses a non-exact ACK even through raw SQL */
    CHECK(bb_entity_update(w.s, &w.sc, "content_item", cid, 2, r2.sha256, "{\"title\":\"3\",\"stage\":\"draft\"}", NULL, op, &e) == BBF_OK && op[0]);
    {
        char sql[300];
        snprintf(sql, sizeof sql, "UPDATE pending_operation SET state='succeeded', acked_rev=entity_rev, acked_sha256='%064d' WHERE op_id='%s'", 0, op);
        CHECK((stg_sql_exec(w.s, sql) & 0xff) == SQLITE_CONSTRAINT);
    }
    bbf_store_close(w.s);
}

/* ---------------------------------------------------------------- claim predicate, conflicts, resolution, merge policy */
static void push_one(w_t *w, const char *expect_op, char op_id[37]) {
    bbf_error e;
    char *b = bb_sync_push_begin(w->s, &w->sc, bbf_unix_ms(), 1, &e);
    bb_json *j = b ? bb_json_parse(b, strlen(b), NULL, 0) : NULL;
    const bb_json *ops = bb_json_get(j, "ops");
    op_id[0] = 0;
    if (ops && ops->n == 1) bbf_strlcpy(op_id, bb_json_get_str(ops->v[0], "op_id"), 37);
    CHECK(op_id[0] && (!expect_op || !strcmp(op_id, expect_op)));
    bb_json_free(j);
    bbf_free(b);
}

static void test_conflicts(stg_env *v) {
    bbf_error e;
    w_t w;
    char cid[37], op1[37], op2[37], got[37], st[16], res[3000], *ent, *cl, conflict_id[37];
    bb_rev_ref r1, r2, r3, rr;
    int64_t seq = 0;
    const char *base = "{\"title\":\"base\",\"stage\":\"draft\",\"tags\":[]}";
    if (!mk(v, &w, 1)) { CHECK(0); return; }
    CHECK(bb_entity_create(w.s, &w.sc, "content_item", NULL, base, cid, &r1, NULL, &e) == BBF_OK);
    ack_all(&w, &w.sc, &seq); ack_all(&w, &w.sc2, &seq);
    /* local: title change (rev 2) then another (rev 3); remote: another device changed tags at rev 2 */
    CHECK(bb_entity_update(w.s, &w.sc, "content_item", cid, 1, r1.sha256, "{\"title\":\"mine\",\"stage\":\"draft\",\"tags\":[]}", &r2, op1, &e) == BBF_OK);
    CHECK(bb_entity_update(w.s, &w.sc, "content_item", cid, 2, r2.sha256, "{\"title\":\"mine 2\",\"stage\":\"draft\",\"tags\":[]}", &r3, op2, &e) == BBF_OK);
    push_one(&w, op1, got);
    ent = entity_json("content_item", cid, w.ws, w.brand, 2, "{\"title\":\"base\",\"stage\":\"draft\",\"tags\":[\"x\"]}", NULL);
    {
        char mdata[200], msha[65];
        snprintf(mdata, sizeof mdata, "{\"title\":\"mine\",\"stage\":\"draft\",\"tags\":[\"x\"]}");
        bb_jcs_sha256(mdata, msha);
        snprintf(res, sizeof res, "{\"op_id\":\"%s\",\"status\":\"conflict\",\"reason\":\"stale_base\",\"server_head\":%s,"
                                  "\"merge\":{\"possible\":true,\"fields\":[\"/title\",\"/tags\"],\"merged_data\":%s,\"merged_sha256\":\"%s\"}}", op1, ent, mdata, msha);
    }
    CHECK(bb_sync_push_result(w.s, &w.sc, op1, res, bbf_unix_ms(), 0, st, &e) == BBF_OK && !strcmp(st, "conflict"));
    /* local data is never overwritten by a conflict; the later op stays blocked behind the unresolved conflict */
    CHECK(qi(w.s, "SELECT rev=3 FROM entity_head WHERE id=?", cid) == 1);
    CHECK(bb_sync_push_begin(w.s, &w.sc, bbf_unix_ms(), 10, &e) == NULL && e.code == BBF_E_NOT_FOUND);
    {   /* Phase 02 claim sees the same rule */
        bbf_outbox_op o;
        memset(&o, 0, sizeof o); o.abi = 1; o.size = sizeof o;
        CHECK(bbf_outbox_claim(w.s, &w.sc, bbf_unix_ms(), &o, &e) == BBF_E_NOT_FOUND);
    }
    cl = bb_conflict_list_json(w.s, &w.sc, 0, &e);
    CHECK(cl && stg_contains(cl, "\"reason\":\"stale_base\"") && stg_contains(cl, "\"possible\":true"));
    {
        bb_json *j = cl ? bb_json_parse(cl, strlen(cl), NULL, 0) : NULL;
        bbf_strlcpy(conflict_id, j && j->n ? bb_json_get_str(j->v[0], "id") : "", sizeof conflict_id);
        bb_json_free(j);
    }
    bbf_free(cl);
    /* merged: a proposal that violates policy is refused (stage is never merged; wrong digest; not the policy result) */
    CHECK(bb_conflict_resolve(w.s, &w.sc, conflict_id, "merged", "{\"title\":\"mine\",\"stage\":\"draft\",\"tags\":[]}", &rr, op2, &e) == BBF_E_CONFLICT);
    CHECK(bb_conflict_resolve(w.s, &w.sc, conflict_id, "merged", "{\"title\":\"mine\",\"stage\":\"review\",\"tags\":[\"x\"]}", &rr, op2, &e) == BBF_E_CONFLICT);
    if (bb_conflict_resolve(w.s, &w.sc, conflict_id, "merged", "{\"title\":\"mine\",\"stage\":\"draft\",\"tags\":[\"x\"]}", &rr, op2, &e) != BBF_OK) { printf("merge: %s\n", e.message); CHECK(0); }
    /* the merged revision is rev 3 on the server head (rev 2): the conflicted op failed, the later local op is obsolete, a new op is queued */
    CHECK(rr.rev == 3);
    CHECK(qi(w.s, "SELECT state='failed' AND resolution='merged' FROM pending_operation WHERE op_id=?", op1) == 1);
    /* PH03-INT02 R3 (O-OD2, m0007): the obsolete op ends failed (schema 6 interim: blocked; see test_storage_m0006/m0007) */
    CHECK(qi(w.s, "SELECT count(*) FROM pending_operation WHERE entity_id=? AND resolution='obsolete' AND state='failed'"
                  " AND last_error='obsoleted_by_resolution'", cid) == 1);
    CHECK(qi(w.s, "SELECT origin='merge' AND rev=3 FROM entity_head WHERE id=?", cid) == 1);
    CHECK(qi(w.s, "SELECT count(*) FROM entity_revision WHERE id=? AND rev=3", cid) == 2);   /* local rev 3 (replaced) + merged rev 3 */
    push_one(&w, op2, got);   /* the resolved conflict no longer blocks; the obsolete op never does */
    CHECK(qi(w.s, "SELECT base_rev=2 AND entity_rev=3 FROM pending_operation WHERE op_id=?", op2) == 1);
    bbf_free(ent);
    /* blocked -> pending */
    {
        char op3[37];
        snprintf(res, sizeof res, "{\"op_id\":\"%s\",\"status\":\"blocked\",\"reason\":\"approval_required\",\"blocked_by\":null}", op2);
        CHECK(bb_sync_push_result(w.s, &w.sc, op2, res, bbf_unix_ms(), 0, st, &e) == BBF_OK && !strcmp(st, "blocked"));
        CHECK(bb_outbox_unblock(w.s, &w.sc, op2, &e) == BBF_OK);
        {
            char *stt = q(w.s, "SELECT state FROM pending_operation WHERE op_id=?", op2);
            CHECK(stt && !strcmp(stt, "pending"));
            bbf_free(stt);
        }
        push_one(&w, op2, op3);
    }
    bbf_store_close(w.s);
}

static void test_take_remote_keep_local_tombstone(stg_env *v) {
    bbf_error e;
    w_t w;
    char cid[37], op[37], got[37], st[16], res[3000], *ent, *cl, conflict_id[37], newop[37];
    bb_rev_ref r1, rr;
    int64_t seq = 0;
    if (!mk(v, &w, 1)) { CHECK(0); return; }
    CHECK(bb_entity_create(w.s, &w.sc, "content_item", NULL, "{\"title\":\"t\",\"stage\":\"draft\"}", cid, &r1, NULL, &e) == BBF_OK);
    ack_all(&w, &w.sc, &seq);
    CHECK(bb_entity_update(w.s, &w.sc, "content_item", cid, 1, r1.sha256, "{\"title\":\"local\",\"stage\":\"draft\"}", NULL, op, &e) == BBF_OK);
    push_one(&w, op, got);
    ent = entity_json("content_item", cid, w.ws, w.brand, 2, "{\"title\":\"remote\",\"stage\":\"editing\"}", DEV);
    snprintf(res, sizeof res, "{\"op_id\":\"%s\",\"status\":\"conflict\",\"reason\":\"future_reason\",\"server_head\":%s,\"merge\":null}", op, ent);
    CHECK(bb_sync_push_result(w.s, &w.sc, op, res, bbf_unix_ms(), 0, st, &e) == BBF_OK && !strcmp(st, "conflict"));   /* unknown reason: generic conflict */
    cl = bb_conflict_list_json(w.s, &w.sc, 0, &e);
    {
        bb_json *j = cl ? bb_json_parse(cl, strlen(cl), NULL, 0) : NULL;
        bbf_strlcpy(conflict_id, j && j->n ? bb_json_get_str(j->v[0], "id") : "", sizeof conflict_id);
        CHECK(j && j->n == 1 && !strcmp(bb_json_get_str(j->v[0], "reason"), "unknown"));
        bb_json_free(j);
    }
    bbf_free(cl);
    CHECK(bb_conflict_resolve(w.s, &w.sc, conflict_id, "merged", "{\"title\":\"x\",\"stage\":\"editing\"}", &rr, newop, &e) == BBF_E_CONFLICT);   /* coupled */
    CHECK(bb_conflict_resolve(w.s, &w.sc, conflict_id, "take_remote", NULL, &rr, newop, &e) == BBF_OK);
    CHECK(rr.rev == 2 && newop[0] == 0);
    {
        char sql[200];
        snprintf(sql, sizeof sql, "SELECT title='remote' AND stage='editing' FROM content_item WHERE id='%s'", cid);
        CHECK_EQ_INT(stg_sql_int(w.s, sql), 1);
    }
    CHECK(bb_conflict_resolve(w.s, &w.sc, conflict_id, "take_remote", NULL, &rr, newop, &e) == BBF_E_STATE);   /* once */
    bbf_free(ent);
    /* remote delete vs local update: keep_local would resurrect -> refused; take_remote tombstones locally */
    {
        bb_stg_head h;
        bb_stg_head_load(w.s, "content_item", cid, &h);
        CHECK(bb_entity_update(w.s, &w.sc, "content_item", cid, 2, h.sha256, "{\"title\":\"edit after\",\"stage\":\"editing\"}", NULL, op, &e) == BBF_OK);
        bb_stg_head_free(&h);
    }
    push_one(&w, op, got);
    ent = entity_json("content_item", cid, w.ws, w.brand, 3, NULL, NULL);
    snprintf(res, sizeof res, "{\"op_id\":\"%s\",\"status\":\"conflict\",\"reason\":\"deleted\",\"server_head\":%s,\"merge\":null}", op, ent);
    CHECK(bb_sync_push_result(w.s, &w.sc, op, res, bbf_unix_ms(), 0, st, &e) == BBF_OK && !strcmp(st, "conflict"));
    cl = bb_conflict_list_json(w.s, &w.sc, 0, &e);
    {
        bb_json *j = cl ? bb_json_parse(cl, strlen(cl), NULL, 0) : NULL;
        bbf_strlcpy(conflict_id, j && j->n ? bb_json_get_str(j->v[0], "id") : "", sizeof conflict_id);
        bb_json_free(j);
    }
    bbf_free(cl);
    CHECK(bb_conflict_resolve(w.s, &w.sc, conflict_id, "keep_local", NULL, &rr, newop, &e) == BBF_E_STATE);
    CHECK(bb_conflict_resolve(w.s, &w.sc, conflict_id, "take_remote", NULL, &rr, newop, &e) == BBF_OK);
    CHECK(qi(w.s, "SELECT deleted_ms IS NOT NULL AND synced_rev=3 FROM entity_head WHERE id=?", cid) == 1);
    /* no resurrection: update and re-create of the tombstoned id are refused, also at the database */
    CHECK(bb_entity_update(w.s, &w.sc, "content_item", cid, 3, NULL, "{\"title\":\"zombie\",\"stage\":\"draft\"}", NULL, op, &e) == BBF_E_STATE);
    CHECK(bb_entity_create(w.s, &w.sc, "content_item", cid, "{\"title\":\"zombie\",\"stage\":\"draft\"}", NULL, NULL, op, &e) == BBF_E_CONFLICT);
    {
        char sql[200];
        snprintf(sql, sizeof sql, "UPDATE entity_head SET deleted_ms=NULL, data='{}' WHERE id='%s'", cid);
        CHECK((stg_sql_exec(w.s, sql) & 0xff) == SQLITE_CONSTRAINT);
    }
    bbf_free(ent);
    /* keep_local: local wins as a NEW revision on the server head */
    {
        char c2[37];
        bb_rev_ref a;
        CHECK(bb_entity_create(w.s, &w.sc, "plan", NULL, "{\"title\":\"plan\",\"status\":\"draft\",\"items\":[]}", c2, &a, NULL, &e) == BBF_OK);
        ack_all(&w, &w.sc, &seq);
        CHECK(bb_entity_update(w.s, &w.sc, "plan", c2, 1, a.sha256, "{\"title\":\"plan mine\",\"status\":\"draft\",\"items\":[]}", NULL, op, &e) == BBF_OK);
        push_one(&w, op, got);
        ent = entity_json("plan", c2, w.ws, w.brand, 2, "{\"title\":\"plan theirs\",\"status\":\"draft\",\"items\":[]}", NULL);
        snprintf(res, sizeof res, "{\"op_id\":\"%s\",\"status\":\"conflict\",\"reason\":\"stale_base\",\"server_head\":%s,\"merge\":{\"possible\":false,\"fields\":[],"
                                  "\"merged_data\":null,\"merged_sha256\":null}}", op, ent);
        CHECK(bb_sync_push_result(w.s, &w.sc, op, res, bbf_unix_ms(), 0, st, &e) == BBF_OK);
        cl = bb_conflict_list_json(w.s, &w.sc, 0, &e);
        {
            bb_json *j = cl ? bb_json_parse(cl, strlen(cl), NULL, 0) : NULL;
            bbf_strlcpy(conflict_id, j && j->n ? bb_json_get_str(j->v[0], "id") : "", sizeof conflict_id);
            bb_json_free(j);
        }
        bbf_free(cl);
        CHECK(bb_conflict_resolve(w.s, &w.sc, conflict_id, "keep_local", NULL, &rr, newop, &e) == BBF_OK);
        CHECK(rr.rev == 3 && newop[0]);
        CHECK(qi(w.s, "SELECT base_rev=2 AND entity_rev=3 AND state='pending' FROM pending_operation WHERE op_id=?", newop) == 1);
        CHECK(qi(w.s, "SELECT json_extract(data,'$.title')='plan mine' FROM entity_head WHERE id=?", c2) == 1);
        bbf_free(ent);
    }
    bbf_store_close(w.s);
}

/* ---------------------------------------------------------------- reconcile flow from a crash in flight */
static void test_crash_in_flight(stg_env *v) {
    bbf_error e;
    w_t w;
    char cid[37], p[BB_STG_PATH_MAX], *req;
    bb_rev_ref r1;
    if (!mk(v, &w, 1)) { CHECK(0); return; }
    CHECK(bb_entity_create(w.s, &w.sc, "content_item", NULL, "{\"title\":\"t\",\"stage\":\"draft\"}", cid, &r1, NULL, &e) == BBF_OK);
    bbf_store_close(w.s);
    bb_stg_join(p, sizeof p, v->root, "wsid.txt");
    stg_write_text(p, w.ws);
    {   /* child: claims (in_flight durable) and dies before any response */
        char b[BB_STG_PATH_MAX];
        bb_stg_join(b, sizeof b, v->root, "brand.txt");
        stg_write_text(b, w.brand);
    }
    CHECK_EQ_INT(stg_child(g_self, "push", v->root, "storage.sync.push.claimed"), 77);
    w.s = bbf_store_open(&v->cfg, w.ws, &e);
    CHECK(w.s != NULL);
    if (!w.s) return;
    /* nothing was claimed durably by the crashed child (it died inside the transaction), so nothing is unknown */
    CHECK_EQ_INT(stg_sql_int(w.s, "SELECT count(*) FROM pending_operation WHERE state='pending'"), 4);
    bbf_store_close(w.s);
    CHECK_EQ_INT(stg_child(g_self, "push", v->root, "storage.never"), 0);   /* claims and exits without a response */
    w.s = bbf_store_open(&v->cfg, w.ws, &e);
    CHECK(w.s && stg_contains(bbf_store_open_report(w.s), "marked unknown"));
    if (!w.s) return;
    req = bb_sync_reconcile_request(w.s, &w.sc, &e);
    CHECK(req && stg_contains(req, "content_item.create:content_item:") && stg_contains(req, r1.sha256) && stg_contains(req, "\"device_id\":\"" DEV "\""));
    bbf_free(req);
    CHECK(bb_sync_push_begin(w.s, &w.sc, bbf_unix_ms(), 10, &e) == NULL);   /* unknown ops are never resent automatically */
    bbf_store_close(w.s);
}

/* ---------------------------------------------------------------- pull */
static void test_pull(stg_env *v) {
    bbf_error e;
    w_t w;
    char cid[37], newid[37] = "5a5a5a5a-1111-4222-8333-444455556666", op[37];
    bb_rev_ref r1;
    bb_pull_stats ps;
    int64_t seq = 0;
    char *items[4], *page;
    if (!mk(v, &w, 1)) { CHECK(0); return; }
    CHECK(bb_entity_create(w.s, &w.sc, "content_item", NULL, "{\"title\":\"mine\",\"stage\":\"draft\"}", cid, &r1, NULL, &e) == BBF_OK);
    ack_all(&w, &w.sc, &seq); ack_all(&w, &w.sc2, &seq);
    /* a fast-forward, a new item, an unknown kind, a bad digest, another workspace, a missing brand */
    items[0] = entity_json("content_item", cid, w.ws, w.brand, 2, "{\"title\":\"theirs\",\"stage\":\"future_stage\",\"y\":1}", DEV);
    items[1] = entity_json("content_item", newid, w.ws, w.brand, 1, "{\"title\":\"new\",\"stage\":\"draft\"}", NULL);
    items[2] = bbf_strdup("{\"kind\":\"hologram\",\"id\":\"7b7b7b7b-1111-4222-8333-444455556666\",\"rev\":1}");
    items[3] = entity_json("content_item", "8c8c8c8c-1111-4222-8333-444455556666", w.ws, w.brand, 1, "{\"title\":\"x\",\"stage\":\"draft\"}", NULL);
    items[3][strlen(items[3]) - 4] = 'X';   /* alter the document after the digest was computed */
    page = page_of((const char **)items, 4, "cur_1");
    CHECK(bb_sync_apply_changes(w.s, page, &ps, &e) == BBF_OK);
    { int k; for (k = 0; k < 4; k++) bbf_free(items[k]); }   /* LeakSanitizer hygiene (CR-002 I01 ASan job) */
    CHECK(ps.applied == 2 && ps.quarantined == 2);
    CHECK(qi(w.s, "SELECT json_extract(data,'$.stage')='future_stage' AND synced_rev=2 FROM entity_head WHERE id=?", cid) == 1);   /* verbatim */
    CHECK(qi(w.s, "SELECT title='theirs' AND stage='draft' FROM content_item WHERE id=?", cid) == 1);   /* unknown stage: local column keeps a known one */
    CHECK(qi(w.s, "SELECT count(*) FROM content_item WHERE id=?", newid) == 1);
    CHECK(qi(w.s, "SELECT cursor='cur_1' FROM sync_state WHERE workspace_id=?", w.ws) == 1);
    {   /* an unknown stage is read-only locally: a change to it is refused, keeping it is allowed */
        bb_stg_head h;
        bb_stg_head_load(w.s, "content_item", cid, &h);
        CHECK(bb_entity_update(w.s, &w.sc, "content_item", cid, 2, h.sha256, "{\"title\":\"t\",\"stage\":\"other_future\"}", NULL, op, &e) == BBF_E_ARG);
        CHECK(bb_entity_update(w.s, &w.sc, "content_item", cid, 2, h.sha256, "{\"title\":\"t2\",\"stage\":\"future_stage\",\"y\":1}", NULL, op, &e) == BBF_OK);
        bb_stg_head_free(&h);
    }
    {
        char *ql = bb_sync_quarantine_list_json(w.s, &e);
        CHECK(ql && stg_contains(ql, "\"reason\":\"unknown_kind\"") && stg_contains(ql, "\"reason\":\"digest_mismatch\""));
        bbf_free(ql);
    }
    bbf_free(page);
    /* divergent: local has an unacknowledged revision, the remote one is cached and local data untouched */
    {
        char *it = entity_json("content_item", cid, w.ws, w.brand, 3, "{\"title\":\"remote 3\",\"stage\":\"draft\"}", NULL);
        page = page_of((const char **)&it, 1, "cur_2");
        CHECK(bb_sync_apply_changes(w.s, page, &ps, &e) == BBF_OK && ps.cached == 1);
        CHECK(qi(w.s, "SELECT json_extract(data,'$.title')='t2' FROM entity_head WHERE id=?", cid) == 1);
        CHECK(qi(w.s, "SELECT count(*) FROM remote_revision WHERE id=? AND rev=3", cid) == 1);
        bbf_free(page); bbf_free(it);
    }
    /* dependency: an item for a brand not yet known is quarantined, then applied by retry once the brand arrives */
    {
        const char *nb = "9d9d9d9d-1111-4222-8333-444455556666", *nc = "9e9e9e9e-1111-4222-8333-444455556666";
        char *it = entity_json("content_item", nc, w.ws, nb, 1, "{\"title\":\"dep\",\"stage\":\"draft\"}", NULL), *br;
        int applied = 0;
        page = page_of((const char **)&it, 1, "cur_3");
        CHECK(bb_sync_apply_changes(w.s, page, &ps, &e) == BBF_OK && ps.quarantined == 1);
        bbf_free(page);
        br = entity_json("brand", nb, w.ws, nb, 1, "{\"name\":\"remote brand\",\"locale\":\"en\",\"archived_at\":null}", NULL);
        page = page_of((const char **)&br, 1, "cur_4");
        CHECK(bb_sync_apply_changes(w.s, page, &ps, &e) == BBF_OK && ps.applied == 1);
        CHECK(bb_sync_quarantine_retry(w.s, &applied, &e) == BBF_OK && applied == 1);
        CHECK(qi(w.s, "SELECT count(*) FROM content_item WHERE id=?", nc) == 1);
        bbf_free(page); bbf_free(it); bbf_free(br);
    }
    /* an unreadable page changes nothing, not even the cursor */
    CHECK(bb_sync_apply_changes(w.s, "{\"changes\":[],\"has_more\":false}", &ps, &e) == BBF_E_FORMAT);
    CHECK(qi(w.s, "SELECT cursor='cur_4' FROM sync_state WHERE workspace_id=?", w.ws) == 1);
    /* snapshot recovery */
    CHECK(bb_sync_snapshot_begin(w.s, &e) == BBF_OK);
    CHECK(qi(w.s, "SELECT cursor IS NULL AND snapshot_state='in_progress' FROM sync_state WHERE workspace_id=?", w.ws) == 1);
    {
        char *it = entity_json("content_item", newid, w.ws, w.brand, 1, "{\"title\":\"new\",\"stage\":\"draft\"}", NULL), body[4300];
        snprintf(body, sizeof body, "{\"items\":[%s],\"page\":{\"next_cursor\":null,\"limit\":50}}", it);
        CHECK(bb_sync_apply_snapshot_page(w.s, body, &ps, &e) == BBF_OK && ps.unchanged == 1);
        bbf_free(it);
    }
    CHECK(bb_sync_snapshot_finish(w.s, 77, "cur_after_snapshot", &e) == BBF_OK);
    CHECK(qi(w.s, "SELECT snapshot_watermark=77 AND cursor='cur_after_snapshot' AND snapshot_state='none' FROM sync_state WHERE workspace_id=?", w.ws) == 1);
    /* logout: server-only caches purged, outbox and local data kept, cursor reset because quarantined items were dropped */
    {
        long long ops_before = stg_sql_int(w.s, "SELECT count(*) FROM pending_operation");
        char *qa = NULL;
        CHECK(stg_sql_exec(w.s, "INSERT INTO sync_quarantine(id,workspace_id,source,reason,payload,received_ms) SELECT '00000000-0000-4000-8000-0000000000aa',"
                                "workspace_id,'change','test','{}',1 FROM sync_state") == SQLITE_OK);
        CHECK(bb_sync_logout(w.s, &e) == BBF_OK);
        CHECK_EQ_INT(stg_sql_int(w.s, "SELECT count(*) FROM remote_revision"), 0);
        CHECK_EQ_INT(stg_sql_int(w.s, "SELECT count(*) FROM sync_quarantine WHERE state='quarantined'"), 0);
        CHECK_EQ_INT(stg_sql_int(w.s, "SELECT count(*) FROM pending_operation"), ops_before);
        qa = stg_sql_text(w.s, "SELECT link_state || '/' || paused_reason || '/' || COALESCE(cursor,'none') FROM sync_state");
        CHECK(qa && !strcmp(qa, "paused/logged_out/none"));
        bbf_free(qa);
        CHECK(bb_sync_push_begin(w.s, &w.sc, bbf_unix_ms(), 10, &e) == NULL && e.code == BBF_E_STATE);
        CHECK(bb_sync_resume(w.s, ACC2, &e) == BBF_E_FORBIDDEN);   /* another account never syncs this workspace */
        CHECK(bb_sync_account_check(w.s, ACC2, &e) == BBF_E_FORBIDDEN);
        CHECK((stg_sql_exec(w.s, "UPDATE sync_state SET account_id='" ACC2 "'") & 0xff) == SQLITE_CONSTRAINT);
        CHECK(bb_sync_resume(w.s, ACC, &e) == BBF_OK);
    }
    bbf_store_close(w.s);
}

/* the page and its cursor commit together: a crash before COMMIT leaves neither */
static void test_pull_crash(stg_env *v) {
    bbf_error e;
    w_t w;
    char p[BB_STG_PATH_MAX];
    if (!mk(v, &w, 1)) { CHECK(0); return; }
    bbf_store_close(w.s);
    bb_stg_join(p, sizeof p, v->root, "wsid.txt");
    stg_write_text(p, w.ws);
    bb_stg_join(p, sizeof p, v->root, "brand.txt");
    stg_write_text(p, w.brand);
    CHECK_EQ_INT(stg_child(g_self, "pull", v->root, "storage.sync.pull.before_commit"), 77);
    w.s = bbf_store_open(&v->cfg, w.ws, &e);
    CHECK(w.s && stg_sql_int(w.s, "SELECT cursor IS NULL FROM sync_state") == 1);
    CHECK(w.s && stg_sql_int(w.s, "SELECT count(*) FROM entity_head WHERE kind='plan'") == 0);
    bbf_store_close(w.s);
    CHECK_EQ_INT(stg_child(g_self, "pull", v->root, NULL), 0);
    w.s = bbf_store_open(&v->cfg, w.ws, &e);
    CHECK(w.s && stg_sql_int(w.s, "SELECT cursor='crash_cursor' FROM sync_state") == 1);
    CHECK(w.s && stg_sql_int(w.s, "SELECT count(*) FROM entity_head WHERE kind='plan'") == 1);
    bbf_store_close(w.s);
}

/* ---------------------------------------------------------------- autosave, scope, purge, selection */
static void test_autosave_scope_purge(stg_env *v) {
    bbf_error e;
    w_t w;
    char cid[37], p[BB_STG_PATH_MAX], *j, op[37];
    bb_rev_ref r1, r2;
    int purged = 0;
    if (!mk(v, &w, 0)) { CHECK(0); return; }
    CHECK(bb_entity_create(w.s, &w.sc, "document", NULL, "{\"title\":\"script\",\"doc_kind\":\"script\",\"body\":\"a\",\"content_id\":null}", cid, &r1, NULL, &e) == BBF_OK);
    CHECK(bb_autosave_save(w.s, &w.sc, "document", cid, 1, r1.sha256, "{\"title\":\"script\",\"doc_kind\":\"script\",\"body\":\"ab\",\"content_id\":null}", &e) == BBF_OK);
    CHECK(bb_autosave_save(w.s, &w.sc, "document", cid, 1, r1.sha256, "{\"title\":\"script\",\"doc_kind\":\"script\",\"body\":\"abc\",\"content_id\":null}", &e) == BBF_OK);
    CHECK(qi(w.s, "SELECT saves=2 FROM autosave_draft WHERE id=?", cid) == 1);
    CHECK(qi(w.s, "SELECT count(*) FROM entity_revision WHERE id=?", cid) == 1);   /* no revision per save */
    /* scope: the other brand sees nothing and cannot commit it */
    CHECK(bb_autosave_commit(w.s, &w.sc2, "document", cid, &r2, op, &e) == BBF_E_NOT_FOUND);
    CHECK(bb_entity_get_json(w.s, &w.sc2, "document", cid, &e) == NULL && e.code == BBF_E_FORBIDDEN);
    j = bb_entity_list_json(w.s, &w.sc2, "document", 1, &e);
    CHECK(j && !strcmp(j, "[]"));
    bbf_free(j);
    CHECK(bb_entity_update(w.s, &w.sc2, "document", cid, 1, NULL, "{\"title\":\"x\",\"doc_kind\":\"script\",\"body\":\"\",\"content_id\":null}", NULL, op, &e) == BBF_E_FORBIDDEN);
    /* immutable fields (merge.v1) cannot change */
    CHECK(bb_entity_update(w.s, &w.sc, "document", cid, 1, NULL, "{\"title\":\"x\",\"doc_kind\":\"shot_list\",\"body\":\"\",\"content_id\":null}", NULL, op, &e) == BBF_E_ARG);
    /* a crash after the draft became a revision but before the draft row was removed rolls back both */
    bbf_store_close(w.s);
    bb_stg_join(p, sizeof p, v->root, "wsid.txt"); stg_write_text(p, w.ws);
    bb_stg_join(p, sizeof p, v->root, "brand.txt"); stg_write_text(p, w.brand);
    bb_stg_join(p, sizeof p, v->root, "doc.txt"); stg_write_text(p, cid);
    CHECK_EQ_INT(stg_child(g_self, "commit", v->root, "storage.autosave.before_draft_delete"), 77);
    w.s = bbf_store_open(&v->cfg, w.ws, &e);
    if (!w.s) { CHECK(0); return; }
    CHECK(qi(w.s, "SELECT count(*) FROM entity_revision WHERE id=?", cid) == 1);
    j = bb_autosave_list_json(w.s, &w.sc, &e);
    CHECK(j && stg_contains(j, "\"body\":\"abc\"") && stg_contains(j, "\"stale\":false"));
    bbf_free(j);
    CHECK(bb_autosave_commit(w.s, &w.sc, "document", cid, &r2, op, &e) == BBF_OK && r2.rev == 2);
    CHECK(qi(w.s, "SELECT count(*) FROM autosave_draft WHERE id=?", cid) == 0);
    /* a draft on a stale base is refused */
    CHECK(bb_autosave_save(w.s, &w.sc, "document", cid, 1, r1.sha256, "{\"title\":\"old\",\"doc_kind\":\"script\",\"body\":\"\",\"content_id\":null}", &e) == BBF_E_CONFLICT);
    /* delete + purge: payloads go, content-free evidence stays */
    CHECK(bb_entity_delete(w.s, &w.sc, "document", cid, 2, r2.sha256, op, &e) == BBF_OK);
    CHECK(bb_purge_tombstoned_payloads(w.s, bbf_unix_ms() + 1000, &purged, &e) == BBF_OK && purged == 2);
    CHECK(qi(w.s, "SELECT count(*) FROM entity_revision WHERE id=? AND data IS NULL AND length(sha256)=64", cid) == 3);
    CHECK((stg_sql_exec(w.s, "DELETE FROM entity_revision") & 0xff) == SQLITE_CONSTRAINT);
    CHECK((stg_sql_exec(w.s, "UPDATE entity_revision SET sha256=sha256 || '' , origin='remote'") & 0xff) == SQLITE_CONSTRAINT);
    /* brand lifecycle and selection */
    CHECK(bb_brand_set_archived(w.s, &w.sc2, 1, NULL, op, &e) == BBF_OK);
    j = bb_brand_list_json(w.s, &e);
    CHECK(j && stg_contains(j, "\"archived\":true") && stg_contains(j, "\"archived\":false"));
    bbf_free(j);
    bbf_store_close(w.s);
    CHECK(bb_selection_set(&v->cfg, w.ws, w.brand2, &e) == BBF_E_NOT_FOUND);   /* archived brand is not selectable */
    CHECK(bb_selection_set(&v->cfg, w.ws, w.brand, &e) == BBF_OK);
    {
        char ws[37], br[37];
        int fb = -1;
        CHECK(bb_selection_restore(&v->cfg, ws, br, &fb, &e) == BBF_OK && fb == 0 && !strcmp(ws, w.ws) && !strcmp(br, w.brand));
        w.s = bbf_store_open(&v->cfg, w.ws, &e);
        CHECK(bb_brand_set_archived(w.s, &w.sc, 1, NULL, op, &e) == BBF_OK);
        CHECK(bb_brand_set_archived(w.s, &w.sc2, 0, NULL, op, &e) == BBF_OK);
        bbf_store_close(w.s);
        /* the stored brand became unselectable: safe fallback to a selectable one, stored file untouched */
        CHECK(bb_selection_restore(&v->cfg, ws, br, &fb, &e) == BBF_OK && fb == 1 && strcmp(br, w.brand) != 0);
    }
}

/* ---------------------------------------------------------------- concurrency: two handles write the same workspace */
typedef struct thr { stg_env *v; const char *ws, *brand; int ok; } thr;
static void *writer(void *u) {
    thr *t = (thr *)u;
    bbf_error e;
    bbf_store *s = bbf_store_open(&t->v->cfg, t->ws, &e);
    bbf_scope sc;
    int i;
    char id[37];
    if (!s) return NULL;
    stg_scope(s, t->brand, &sc);
    for (i = 0; i < 40; i++) {
        char doc[80];
        snprintf(doc, sizeof doc, "{\"title\":\"t%d\",\"stage\":\"draft\"}", i);
        if (bb_entity_create(s, &sc, "content_item", NULL, doc, id, NULL, NULL, &e) == BBF_OK) t->ok++;
    }
    bbf_store_close(s);
    return NULL;
}
#if defined(_WIN32)
#include <windows.h>
static DWORD WINAPI writer_w(LPVOID u) { writer(u); return 0; }
#else
#include <pthread.h>
#endif
static void test_concurrency(stg_env *v) {
    w_t w;
    thr a, b;
    if (!mk(v, &w, 1)) { CHECK(0); return; }
    bbf_store_close(w.s);
    a.v = b.v = v; a.ws = b.ws = w.ws; a.brand = w.brand; b.brand = w.brand2; a.ok = b.ok = 0;
#if defined(_WIN32)
    {
        HANDLE h1 = CreateThread(NULL, 0, writer_w, &a, 0, NULL), h2 = CreateThread(NULL, 0, writer_w, &b, 0, NULL);
        WaitForSingleObject(h1, INFINITE); WaitForSingleObject(h2, INFINITE); CloseHandle(h1); CloseHandle(h2);
    }
#else
    {
        pthread_t t1, t2;
        pthread_create(&t1, NULL, writer, &a); pthread_create(&t2, NULL, writer, &b);
        pthread_join(t1, NULL); pthread_join(t2, NULL);
    }
#endif
    CHECK_EQ_INT(a.ok + b.ok, 80);
    {
        bbf_error e;
        w.s = bbf_store_open(&v->cfg, w.ws, &e);
        CHECK(w.s && stg_sql_int(w.s, "SELECT count(*) FROM entity_head WHERE kind='content_item'") == 80);
        CHECK(w.s && stg_sql_int(w.s, "SELECT count(*) FROM pending_operation WHERE entity='content_item'") == 80);
        CHECK(w.s && stg_sql_int(w.s, "SELECT count(DISTINCT seq) FROM pending_operation") == stg_sql_int(w.s, "SELECT count(*) FROM pending_operation"));
        bbf_store_close(w.s);
    }
}

/* ---------------------------------------------------------------- children */
static int child(int argc, char **argv) {
    stg_env v;
    char p[BB_STG_PATH_MAX], *ws = NULL, *br = NULL, *doc = NULL;
    size_t n;
    bbf_error e;
    bbf_store *s;
    bbf_scope sc;
    const char *mode = argv[1];
    (void)argc;
    stg_env_reuse(&v, stg_arg(argc, argv, 2));
    bb_stg_join(p, sizeof p, v.root, "wsid.txt");
    if (bb_stg_read_file(p, &ws, &n, 64)) return 2;
    bb_stg_join(p, sizeof p, v.root, "brand.txt");
    if (bb_stg_read_file(p, &br, &n, 64)) return 2;
    s = bbf_store_open(&v.cfg, ws, &e);
    if (!s) return 3;
    stg_scope(s, br, &sc);
    if (!strcmp(mode, "push")) {
        char *b = bb_sync_push_begin(s, &sc, bbf_unix_ms(), 10, &e);
        bbf_free(b);
        _Exit(0);   /* the process ends with the ops in flight and no response */
    } else if (!strcmp(mode, "pull")) {
        char *it = entity_json("plan", "4f4f4f4f-1111-4222-8333-444455556666", ws, br, 1, "{\"title\":\"p\",\"status\":\"draft\",\"items\":[]}", NULL);
        char *page = page_of((const char **)&it, 1, "crash_cursor");
        int rc = bb_sync_apply_changes(s, page, NULL, &e);
        bbf_store_close(s);
        bbf_free(it); bbf_free(page); bbf_free(ws); bbf_free(br);   /* LeakSanitizer hygiene (CR-002 I01 ASan job) */
        return rc ? 4 : 0;
    } else if (!strcmp(mode, "commit")) {
        bb_rev_ref r;
        bb_stg_join(p, sizeof p, v.root, "doc.txt");
        if (bb_stg_read_file(p, &doc, &n, 64)) return 2;
        bb_autosave_commit(s, &sc, "document", doc, &r, NULL, &e);
        bbf_store_close(s);
        bbf_free(doc); bbf_free(ws); bbf_free(br);
        return 0;
    }
    return 5;
}

int main(int argc, char **argv) {
    stg_env v;
    g_self = stg_arg(argc, argv, 0) ? stg_arg(argc, argv, 0) : argv[0];
    if (argc == 3) return child(argc, argv);
    stg_env_init(&v, "sync");
    test_link_and_queue(&v);
    test_conflicts(&v);
    test_take_remote_keep_local_tombstone(&v);
    test_crash_in_flight(&v);
    test_pull(&v);
    test_pull_crash(&v);
    test_autosave_scope_purge(&v);
    test_concurrency(&v);
    stg_rmtree(v.root);
    return CHECK_DONE("test_storage_sync");
}
