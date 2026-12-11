/* PH03-W06-I02 negative controls: the QA01 blocker probes run against the ORIGINAL candidate 933c6069 (no board digest).
 * Built by dropping this file in place of tests/storage/test_storage_batch.c in a checkout of 933c6069 (same target,
 * same bb_storage_testhooks link). Each probe PASSES when the original candidate exhibits the blocker, i.e. it proves
 * the I02 regression tests would have caught it. Not part of the maintained suites (it targets the old interface). */
#include "stg_test_util.h"
#include "bbf_check.h"
#include "bbf/bbf_storage_sync.h"
#include "bbf/bbf_content_policy.h"
#include "bbf/bbf_content_batch.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *const DATA[4] = { "{\"title\":\"A\",\"format\":\"reel\"}", "{\"title\":\"B\",\"format\":\"reel\"}", "{\"title\":\"C\",\"format\":\"reel\"}",
                                     "{\"title\":\"D\",\"format\":\"reel\"}" };
static const char *const DATES[4] = { "2026-12-12", "2026-12-14", "2026-12-16", "2026-12-19" };
#define PLAN0 "{\"title\":\"P\",\"status\":\"draft\",\"items\":[]}"
static long long q(bbf_store *s, const char *sql) { return stg_sql_int(s, sql); }
static bbf_store *fresh(stg_env *v, const char *name, char b1[37], bbf_scope *sc) {
    bbf_error e;
    char ws[37];
    bbf_store *s;
    if (bbf_store_create_workspace(&v->cfg, name, ws, &e)) return NULL;
    s = bbf_store_open(&v->cfg, ws, &e);
    if (!s || bbf_brand_create(s, "A", "fa", b1, &e)) { bbf_store_close(s); return NULL; }
    stg_scope(s, b1, sc);
    return s;
}
/* every live content head as the preview's expected-head list (at most cap, as bb_plan_apply builds it) */
static size_t heads(bbf_store *s, bbf_batch_expect *x, char (*ids)[37], char (*shas)[65], size_t cap) {
    sqlite3_stmt *st;
    size_t n = 0;
    sqlite3_prepare_v2((sqlite3 *)bb_stg_test_sqlite(s), "SELECT id, rev, sha256 FROM entity_head WHERE kind='content_item' AND deleted_ms IS NULL ORDER BY created_ms, id",
                       -1, &st, NULL);
    while (n < cap && sqlite3_step(st) == SQLITE_ROW) {
        bbf_strlcpy(ids[n], (const char *)sqlite3_column_text(st, 0), 37);
        bbf_strlcpy(shas[n], (const char *)sqlite3_column_text(st, 2), 65);
        x[n].kind = "content_item"; x[n].id = ids[n]; x[n].rev = sqlite3_column_int64(st, 1); x[n].sha256 = shas[n];
        n++;
    }
    sqlite3_finalize(st);
    return n;
}
static int apply(bbf_store *s, const bbf_scope *sc, const bbf_batch_expect *x, size_t nx, bbf_error *e) {
    bbf_content_batch b;
    bbf_content_batch_result r;
    char ids[4][37];
    BBF_STRUCT_INIT_HEADER(b, bbf_content_batch, 1);
    BBF_STRUCT_INIT_HEADER(r, bbf_content_batch_result, 1);
    b.n = 3; b.data_json = DATA; b.slot_dates = DATES; b.to_stage = "planned"; b.plan_data_json = PLAN0; b.expect = x; b.nexpect = nx;
    return bbf_content_create_staged_batch(s, sc, &b, ids, &r, e);
}

int main(void) {
    stg_env v;
    bbf_error e;
    char b1[37], id[37];
    bbf_scope sc;
    bbf_rev_ref r;
    static bbf_batch_expect x[1100];
    static char ids[1100][37], shas[1100][65];
    size_t nx;
    int rc, i;
    setvbuf(stdout, NULL, _IONBF, 0);
    bb_stg_test_set_target_schema(0);
    stg_env_init(&v, "negctl");
    {   /* NC-1 (B-1): content created by another connection after the preview */
        bbf_store *s = fresh(&v, "nc1", b1, &sc), *s2;
        BBF_STRUCT_INIT_HEADER(r, bbf_rev_ref, 1);
        CHECK_EQ_INT(bbf_content_create_staged(s, &sc, DATA[3], "planned", id, &r, &e), BBF_OK);
        nx = heads(s, x, ids, shas, 1000);
        s2 = bbf_store_open(&v.cfg, s->id, &e);
        CHECK_EQ_INT(bbf_content_create_staged(s2, &sc, DATA[2], "planned", id, &r, &e), BBF_OK);
        rc = apply(s, &sc, x, nx, &e);
        printf("NEGCTL NC-1 B-1 created after preview on 933c6069: rc=%s items=%lld (blocker reproduced: %s)\n", bbf_status_name(rc),
               q(s, "SELECT count(*) FROM entity_head WHERE kind='content_item'"), rc == BBF_OK ? "yes" : "no");
        CHECK(rc == BBF_OK);
        bbf_store_close(s2);
        bbf_store_close(s);
    }
    {   /* NC-2 (B-2): duplicate first Apply, two sessions, one preview */
        bbf_store *s = fresh(&v, "nc2", b1, &sc), *s2;
        int rc2;
        nx = heads(s, x, ids, shas, 1000);
        s2 = bbf_store_open(&v.cfg, s->id, &e);
        rc = apply(s, &sc, x, nx, &e);
        rc2 = apply(s2, &sc, x, nx, &e);
        printf("NEGCTL NC-2 B-2 duplicate first apply on 933c6069: rc=%s,%s plans=%lld items=%lld (blocker reproduced: %s)\n", bbf_status_name(rc),
               bbf_status_name(rc2), q(s, "SELECT count(*) FROM entity_head WHERE kind='plan'"), q(s, "SELECT count(*) FROM entity_head WHERE kind='content_item'"),
               rc == BBF_OK && rc2 == BBF_OK ? "yes" : "no");
        CHECK(rc == BBF_OK && rc2 == BBF_OK && q(s, "SELECT count(*) FROM entity_head WHERE kind='plan'") == 2);
        bbf_store_close(s2);
        bbf_store_close(s);
    }
    {   /* NC-3 (B-3): the inventory bb_plan_apply builds stops at 1000; a change past it is unchecked */
        bbf_store *s = fresh(&v, "nc3", b1, &sc);
        char op[37];
        bbf_rev_ref o;
        BBF_STRUCT_INIT_HEADER(r, bbf_rev_ref, 1);
        CHECK_EQ_INT(bbf_tx_begin(s, &e), BBF_OK);
        for (i = 0; i < 1001; i++) {
            char d[100];
            snprintf(d, sizeof d, "{\"title\":\"N%04d\",\"stage\":\"draft\",\"format\":\"reel\"}", i);
            if (bbf_entity_create(s, &sc, "content_item", NULL, d, id, &r, op, &e)) break;
        }
        CHECK_EQ_INT(bbf_tx_commit(s, &e), BBF_OK);
        nx = heads(s, x, ids, shas, 1000);   /* rows 0..999 */
        {
            static char all_ids[1100][37], all_sha[1100][65];
            static bbf_batch_expect all[1100];
            size_t na = heads(s, all, all_ids, all_sha, 1100);
            BBF_STRUCT_INIT_HEADER(o, bbf_rev_ref, 1);
            CHECK(na == 1001);
            CHECK_EQ_INT(bbf_entity_update(s, &sc, "content_item", all_ids[1000], all[1000].rev, all_sha[1000],
                                           "{\"title\":\"changed past the bound\",\"stage\":\"draft\",\"format\":\"reel\"}", &o, op, &e), BBF_OK);
        }
        rc = apply(s, &sc, x, nx, &e);
        printf("NEGCTL NC-3 B-3 change to head 1001 with a 1000-head inventory on 933c6069: rc=%s (blocker reproduced: %s)\n", bbf_status_name(rc),
               rc == BBF_OK ? "yes" : "no");
        CHECK(rc == BBF_OK);
        bbf_store_close(s);
    }
    stg_rmtree(v.root);
    return CHECK_DONE("negative_controls_933c6069");
}
