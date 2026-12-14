/* Phase 03 m0005 (workspace schema 5): upgrade from the actual Phase 02 schema (steps 1..4 exactly as released, their
 * checksums asserted against the values computed from main@001b541's migration sources), data preservation incl.
 * legacy_status, entity heads + full revision history with RFC 8785 digests, outbox reconcile fields, interrupted
 * migration (process killed inside the step and inside the backfill) and restart, fail-closed newer schema, rollback
 * plan (irreversible -> restore the pre-migration backup) and restore of that backup. Real SQLite files throughout. */
#include "stg_test_util.h"
#include "bbf_check.h"
#include "bb_stg_sync_internal.h"
#include <stdlib.h>
#include <string.h>

static const char *g_self;

/* SHA-256 of the released statements of steps 1..4 as in main@001b5419 (computed independently from the git sources) */
static const char *const PHASE02_SUMS[4] = {
    "637478cb05713c3cc88e3e15f13342429d14ad0f2da27ae610b6c02ae74056be",
    "d0987fc0d6f0b78e6aab17802be2c53f4ee0351e14d8c1bf284a05f73e04f308",
    "b1a9419ce691e6a4eae5d9a1cec32aed8699583404b80014a0664ab236ab0ce7",
    "792fa91cd426e174d850feaa1149e4d13e8cab0a738dc9fa240372e2262b945f",
};

static int raw_int(const char *dbpath, const char *sql) {
    sqlite3 *db = NULL;
    sqlite3_stmt *st = NULL;
    int v = -1;
    if (sqlite3_open_v2(dbpath, &db, SQLITE_OPEN_READONLY, NULL) == SQLITE_OK &&
        sqlite3_prepare_v2(db, sql, -1, &st, NULL) == SQLITE_OK && sqlite3_step(st) == SQLITE_ROW)
        v = sqlite3_column_int(st, 0);
    sqlite3_finalize(st);
    sqlite3_close(db);
    return v;
}
static int raw_exec(const char *dbpath, const char *sql) {
    sqlite3 *db = NULL;
    int rc = sqlite3_open_v2(dbpath, &db, SQLITE_OPEN_READWRITE, NULL);
    if (rc == SQLITE_OK) rc = sqlite3_exec(db, sql, NULL, NULL, NULL);
    sqlite3_close(db);
    return rc;
}
static void dbpath_of(stg_env *v, const char *ws, char *out, size_t cap) {
    char d[BB_STG_PATH_MAX];
    bb_stg_ws_dir(&v->cfg, ws, d, sizeof d);
    bb_stg_join(out, cap, d, BB_STG_DB_NAME);
}
static void save_text(stg_env *v, const char *name, const char *t) {
    char p[BB_STG_PATH_MAX];
    bb_stg_join(p, sizeof p, v->root, name);
    stg_write_text(p, t);
}

typedef struct p02 { char ws[37], brand[37], brand2[37], c_draft[37], c_legacy[37], c_review[37], c_deleted[37], op_synced[37], op_generic[37]; } p02;

/* a Phase 02 workspace (schema 4) with every kind of Phase 02 state that m0005 must carry */
static void make_phase02(stg_env *v, p02 *x) {
    bbf_error e;
    bbf_store *s;
    bbf_scope sc, sc2;
    int64_t r;
    char ap[37], cf[37];
    bbf_outbox_op op;
    memset(x, 0, sizeof *x);
    bb_stg_test_set_target_schema(4);
    CHECK(bbf_store_create_workspace(&v->cfg, "کار \xd9\xbe phase 02", x->ws, &e) == BBF_OK);
    s = bbf_store_open(&v->cfg, x->ws, &e);
    CHECK(s && bbf_store_schema_version(s) == 4);
    if (!s) { bb_stg_test_set_target_schema(5); return; }
    CHECK(bbf_brand_create(s, "کافه", "fa", x->brand, &e) == BBF_OK);
    CHECK(bbf_brand_create(s, "Second", "en", x->brand2, &e) == BBF_OK);
    stg_scope(s, x->brand, &sc);
    stg_scope(s, x->brand2, &sc2);
    CHECK(bbf_content_create(s, &sc, "ریل معرفی", x->c_draft, &r, &e) == BBF_OK);
    CHECK(bbf_content_create(s, &sc, "legacy status", x->c_legacy, &r, &e) == BBF_OK);
    CHECK(bbf_content_update(s, &sc, x->c_legacy, 1, "{\"status\":\"in_progress\"}", &r, &e) == BBF_OK && r == 2);
    CHECK(bbf_content_update(s, &sc, x->c_legacy, 2, "{\"title\":\"legacy \\\"quoted\\\" \xe2\x9c\x93\"}", &r, &e) == BBF_OK && r == 3);
    CHECK(bbf_content_create(s, &sc2, "in review", x->c_review, &r, &e) == BBF_OK);
    CHECK(bbf_content_update(s, &sc2, x->c_review, 1, "{\"status\":\"review\"}", &r, &e) == BBF_OK);
    CHECK(bbf_content_create(s, &sc, "deleted", x->c_deleted, &r, &e) == BBF_OK);
    CHECK(bbf_content_delete(s, &sc, x->c_deleted, 1, &e) == BBF_OK);
    CHECK(bbf_approval_grant(s, &sc, x->c_draft, 1, "owner", ap, &e) == BBF_OK);
    CHECK(bbf_content_update_synced(s, &sc, x->c_draft, 1, "{\"title\":\"synced title\"}", "metadata.update", &r, x->op_synced, &e) == BBF_OK);
    CHECK(bbf_outbox_enqueue(s, &sc, "template", "11111111-2222-4333-8444-555555555555", 1, "template.pin", "{\"x\":1}", x->op_generic, &e) == BBF_OK);
    /* a conflicted op and an in-flight op (crash -> unknown) to carry */
    memset(&op, 0, sizeof op); op.abi = 1; op.size = sizeof op;
    CHECK(bbf_outbox_claim(s, &sc, bbf_unix_ms(), &op, &e) == BBF_OK);
    CHECK(bbf_outbox_conflict(s, &sc, op.op_id, 3, "phase 02 conflict", cf, &e) == BBF_OK);
    CHECK(bbf_outbox_claim(s, &sc, bbf_unix_ms(), &op, &e) == BBF_OK);   /* generic op, stays in flight */
    bbf_store_close(s);
    bb_stg_test_set_target_schema(5);
}

static void test_upgrade(stg_env *v) {
    bbf_error e;
    p02 x;
    char db[BB_STG_PATH_MAX], sql[512], *j, sha[65];
    bbf_store *s;
    bbf_scope sc;
    int i;
    make_phase02(v, &x);
    dbpath_of(v, x.ws, db, sizeof db);
    CHECK_EQ_INT(raw_int(db, "PRAGMA user_version"), 4);
    {   /* the Phase 02 file really is the released Phase 02 schema */
        sqlite3 *d = NULL;
        sqlite3_stmt *st = NULL;
        sqlite3_open_v2(db, &d, SQLITE_OPEN_READONLY, NULL);
        for (i = 1; i <= 4; i++) {
            int ok = 0;
            sqlite3_prepare_v2(d, "SELECT checksum FROM schema_migration WHERE version=?", -1, &st, NULL);
            sqlite3_bind_int(st, 1, i);
            if (sqlite3_step(st) == SQLITE_ROW) ok = !strcmp((const char *)sqlite3_column_text(st, 0), PHASE02_SUMS[i - 1]);
            sqlite3_finalize(st);
            if (!ok) printf("step %d checksum differs from main@001b541\n", i);
            CHECK(ok);
        }
        sqlite3_close(d);
    }
    s = bbf_store_open(&v->cfg, x.ws, &e);
    CHECK(s && bbf_store_schema_version(s) == 5);
    if (!s) return;
    CHECK(stg_contains(bbf_store_open_report(s), "pre-migration backup written (v4 -> v5)"));
    CHECK(stg_contains(bbf_store_open_report(s), "migrated schema 4 -> 5 (0005_sync)"));
    CHECK(stg_contains(bbf_store_open_report(s), "in-flight operation(s) marked unknown"));
    /* every Phase 02 row and column kept; nothing dropped */
    CHECK_EQ_INT(stg_sql_int(s, "SELECT count(*) FROM content_item"), 4);
    CHECK_EQ_INT(stg_sql_int(s, "SELECT count(*) FROM content_revision"), 9);
    CHECK_EQ_INT(stg_sql_int(s, "SELECT count(*) FROM approval"), 1);
    CHECK_EQ_INT(stg_sql_int(s, "SELECT count(*) FROM pending_operation"), 2);
    CHECK_EQ_INT(stg_sql_int(s, "SELECT count(*) FROM conflict"), 1);
    snprintf(sql, sizeof sql, "SELECT status='in_progress' AND stage='draft' AND legacy_status='in_progress' FROM content_item WHERE id='%s'", x.c_legacy);
    CHECK_EQ_INT(stg_sql_int(s, sql), 1);
    snprintf(sql, sizeof sql, "SELECT status='review' AND stage='review' AND legacy_status IS NULL FROM content_item WHERE id='%s'", x.c_review);
    CHECK_EQ_INT(stg_sql_int(s, sql), 1);
    snprintf(sql, sizeof sql, "SELECT stage='draft' AND legacy_status IS NULL FROM content_item WHERE id='%s'", x.c_draft);
    CHECK_EQ_INT(stg_sql_int(s, sql), 1);
    /* entity heads: workspace, 2 brands, 4 content items; history = every Phase 02 content revision */
    CHECK_EQ_INT(stg_sql_int(s, "SELECT count(*) FROM entity_head"), 7);
    CHECK_EQ_INT(stg_sql_int(s, "SELECT count(*) FROM entity_revision WHERE kind='content_item'"), 9);
    CHECK_EQ_INT(stg_sql_int(s, "SELECT count(*) FROM entity_head h JOIN content_item c ON c.id=h.id WHERE h.rev=c.rev"), 4);
    CHECK_EQ_INT(stg_sql_int(s, "SELECT count(*) FROM entity_head WHERE origin='migrated' AND synced_rev IS NULL"), 7);
    /* digests are RFC 8785 of the stored document, recomputed here */
    {
        sqlite3 *d = (sqlite3 *)bb_stg_test_sqlite(s);
        sqlite3_stmt *st = NULL;
        int bad = 0, n = 0;
        sqlite3_prepare_v2(d, "SELECT data, sha256, deleted FROM entity_revision", -1, &st, NULL);
        while (sqlite3_step(st) == SQLITE_ROW) {
            const char *dt = (const char *)sqlite3_column_text(st, 0);
            n++;
            if (sqlite3_column_int(st, 2)) { if (strcmp((const char *)sqlite3_column_text(st, 1), BB_JCS_NULL_SHA256)) bad++; continue; }
            if (bb_jcs_sha256(dt, sha) || strcmp(sha, (const char *)sqlite3_column_text(st, 1))) bad++;
        }
        sqlite3_finalize(st);
        CHECK(n == 12 && bad == 0);
    }
    /* the legacy item's document: stage draft + legacy_status preserved verbatim; title with quotes and UTF-8 */
    stg_scope(s, x.brand, &sc);
    j = bb_entity_get_json(s, &sc, "content_item", x.c_legacy, &e);
    CHECK(j && stg_contains(j, "\"legacy_status\":\"in_progress\"") && stg_contains(j, "\"stage\":\"draft\"") && stg_contains(j, "\"rev\":3"));
    CHECK(j && stg_contains(j, "legacy \\\"quoted\\\" \xe2\x9c\x93"));
    bbf_free(j);
    j = bb_entity_get_json(s, &sc, "content_item", x.c_deleted, &e);
    CHECK(j && stg_contains(j, "\"data\":null") && stg_contains(j, "\"sha256\":\"" BB_JCS_NULL_SHA256 "\"") && !stg_contains(j, "\"deleted_at\":null"));
    bbf_free(j);
    /* the revision chain is linked by parent digests */
    snprintf(sql, sizeof sql, "SELECT count(*) FROM entity_revision c JOIN entity_revision p ON p.kind=c.kind AND p.id=c.id AND p.rev=c.rev-1"
                              " AND p.sha256=c.parent_sha256 WHERE c.id='%s'", x.c_legacy);
    CHECK_EQ_INT(stg_sql_int(s, sql), 2);
    /* outbox: the content op got its exact revision identity, the generic op stays a legacy row, and the in-flight op is unknown */
    snprintf(sql, sizeof sql, "SELECT op_kind='update' AND sha256=(SELECT sha256 FROM entity_revision WHERE id='%s' AND rev=2) AND base_rev=1"
                              " AND base_sha256=(SELECT sha256 FROM entity_revision WHERE id='%s' AND rev=1) FROM pending_operation WHERE op_id='%s'",
             x.c_draft, x.c_draft, x.op_synced);
    CHECK_EQ_INT(stg_sql_int(s, sql), 1);
    snprintf(sql, sizeof sql, "SELECT op_kind IS NULL AND sha256 IS NULL AND state='unknown' FROM pending_operation WHERE op_id='%s'", x.op_generic);
    CHECK_EQ_INT(stg_sql_int(s, sql), 1);
    CHECK_EQ_INT(stg_sql_int(s, "SELECT link_state='local' FROM sync_state"), 1);
    {   /* integrity after migration */
        char ic[64];
        CHECK(bbf_store_integrity(s, ic, sizeof ic) == BBF_OK);
    }
    bbf_store_close(s);
    /* idempotent: no second migration, no second backup */
    s = bbf_store_open(&v->cfg, x.ws, &e);
    CHECK(s && !stg_contains(bbf_store_open_report(s), "migrated"));
    bbf_store_close(s);
    save_text(v, "p02.txt", x.ws);
}

/* the rollback plan names the verified pre-migration backup; restoring it gives back the Phase 02 database */
static void test_rollback_plan_and_restore(stg_env *v) {
    bbf_error e;
    char ws[37], db[BB_STG_PATH_MAX], *plan, *id = NULL, p[BB_STG_PATH_MAX], bk[BB_STG_PATH_MAX];
    size_t n;
    bb_stg_join(p, sizeof p, v->root, "p02.txt");
    if (bb_stg_read_file(p, &id, &n, 64)) { CHECK(0); return; }
    bbf_strlcpy(ws, id, sizeof ws);
    bbf_free(id);
    dbpath_of(v, ws, db, sizeof db);
    plan = bbf_store_rollback_plan_json(&v->cfg, ws, 4, &e);
    CHECK(plan && stg_contains(plan, "\"current\":5") && stg_contains(plan, "\"reversible\":false") && stg_contains(plan, "0005_sync")
          && stg_contains(plan, "pre-migration-v4-to-v5-"));
    CHECK(bbf_store_downgrade(&v->cfg, ws, 4, &e) == BBF_E_UNSUPPORTED);
    CHECK_EQ_INT(raw_int(db, "PRAGMA user_version"), 5);
    {   /* restore the pre-migration backup: schema 4 data comes back exactly; a later open migrates again */
        bb_json *pj = plan ? bb_json_parse(plan, strlen(plan), NULL, 0) : NULL;
        const char *b = bb_json_get_str(pj, "backup");
        bbf_strlcpy(bk, b ? b : "", sizeof bk);
        bb_json_free(pj);
    }
    bbf_free(plan);
    CHECK_EQ_INT(raw_int(bk, "PRAGMA user_version"), 4);
    CHECK_EQ_INT(raw_int(bk, "SELECT count(*) FROM content_item"), 4);
    CHECK(bbf_store_restore(&v->cfg, ws, bk, &e) == BBF_OK);
    CHECK_EQ_INT(raw_int(db, "PRAGMA user_version"), 4);
    CHECK_EQ_INT(raw_int(db, "SELECT count(*) FROM sqlite_schema WHERE name='entity_head'"), 0);
    {
        bbf_store *s = bbf_store_open(&v->cfg, ws, &e);
        CHECK(s && bbf_store_schema_version(s) == 5);
        CHECK(s && stg_sql_int(s, "SELECT count(*) FROM entity_head") == 7);
        bbf_store_close(s);
    }
}

/* a crash inside the step (after the DDL, inside the backfill, before COMMIT) leaves exactly schema 4; reopen completes */
static void test_interrupted(stg_env *v, const char *point) {
    bbf_error e;
    p02 x;
    char db[BB_STG_PATH_MAX];
    bbf_store *s;
    make_phase02(v, &x);
    save_text(v, "wsid.txt", x.ws);
    dbpath_of(v, x.ws, db, sizeof db);
    CHECK_EQ_INT(stg_child(g_self, "open", v->root, point), 77);
    CHECK_EQ_INT(raw_int(db, "PRAGMA user_version"), 4);
    CHECK_EQ_INT(raw_int(db, "SELECT max(version) FROM schema_migration"), 4);
    CHECK_EQ_INT(raw_int(db, "SELECT count(*) FROM sqlite_schema WHERE name IN ('entity_head','entity_revision','sync_state')"), 0);
    CHECK_EQ_INT(raw_int(db, "SELECT count(*) FROM pragma_table_info('content_item') WHERE name='stage'"), 0);
    CHECK_EQ_INT(raw_int(db, "SELECT count(*) FROM content_item"), 4);
    s = bbf_store_open(&v->cfg, x.ws, &e);
    CHECK(s && bbf_store_schema_version(s) == 5);
    if (s) {
        char ic[64];
        CHECK(bbf_store_integrity(s, ic, sizeof ic) == BBF_OK);
        CHECK_EQ_INT(stg_sql_int(s, "SELECT count(*) FROM entity_head"), 7);
        CHECK_EQ_INT(stg_sql_int(s, "SELECT count(*) FROM entity_revision"), 12);
        bbf_store_close(s);
    }
}

/* fail closed: a schema newer than this build (7) is refused before anything is written; a tampered step 5 checksum is refused */
static void test_fail_closed(stg_env *v) {
    bbf_error e;
    char ws[37], db[BB_STG_PATH_MAX];
    bbf_store *s;
    CHECK(bbf_store_create_workspace(&v->cfg, "future", ws, &e) == BBF_OK);
    dbpath_of(v, ws, db, sizeof db);
    CHECK_EQ_INT(raw_int(db, "PRAGMA user_version"), 5);
    /* PH03-INT02 R3: step 7 now exists (m0007); the "unknown newer version" case uses 99 so it stays a future version */
    CHECK(raw_exec(db, "INSERT INTO schema_migration VALUES(99,'0099_future','" "abababababababababababababababababababababababababababababababab" "',0,0);"
                       " PRAGMA user_version=99;") == SQLITE_OK);
    s = bbf_store_open(&v->cfg, ws, &e);
    CHECK(s == NULL && e.code == BBF_E_INCOMPATIBLE);
    CHECK_EQ_INT(raw_int(db, "PRAGMA user_version"), 99);
    CHECK(bbf_store_create_workspace(&v->cfg, "tampered5", ws, &e) == BBF_OK);
    dbpath_of(v, ws, db, sizeof db);
    CHECK(raw_exec(db, "UPDATE schema_migration SET checksum='" "1212121212121212121212121212121212121212121212121212121212121212" "' WHERE version=5") == SQLITE_OK);
    s = bbf_store_open(&v->cfg, ws, &e);
    CHECK(s == NULL && e.code == BBF_E_FORMAT);
    /* a Phase 02 database whose content has no revision history is refused by the backfill and left at schema 4 */
    {
        p02 x;
        make_phase02(v, &x);
        dbpath_of(v, x.ws, db, sizeof db);
        CHECK(raw_exec(db, "DROP TRIGGER content_revision_immutable_del; DELETE FROM content_revision WHERE content_id IN (SELECT id FROM content_item WHERE title='in review')") == SQLITE_OK);
        s = bbf_store_open(&v->cfg, x.ws, &e);
        CHECK(s == NULL);
        CHECK_EQ_INT(raw_int(db, "PRAGMA user_version"), 4);
    }
}

/* a fresh schema-5 workspace: workspace entity + sync_state at create; Phase 02 API writes are mirrored atomically */
static void test_fresh_and_bridge(stg_env *v) {
    bbf_error e;
    char ws[37], brand[37], cid[37], sql[400], *j;
    int64_t r;
    bbf_store *s;
    bbf_scope sc;
    CHECK(bbf_store_create_workspace(&v->cfg, "fresh", ws, &e) == BBF_OK);
    s = bbf_store_open(&v->cfg, ws, &e);
    if (!s) { CHECK(0); return; }
    CHECK_EQ_INT(stg_sql_int(s, "SELECT count(*) FROM entity_head WHERE kind='workspace'"), 1);
    CHECK_EQ_INT(stg_sql_int(s, "SELECT count(*) FROM sync_state WHERE link_state='local'"), 1);
    CHECK(bbf_brand_create(s, "B", "en", brand, &e) == BBF_OK);
    stg_scope(s, brand, &sc);
    CHECK(bbf_content_create(s, &sc, "one", cid, &r, &e) == BBF_OK);
    /* PH03-W02-I02 D-02 (test migration): a Phase 02 status that would CHANGE the stage is a direct stage write and is
     * refused with nothing written; a status equal to the stage, or a legacy status, is still mirrored */
    CHECK(bbf_content_update(s, &sc, cid, 1, "{\"status\":\"scripting\"}", &r, &e) == BBF_E_STATE && stg_contains(e.message, "direct_stage_write"));
    CHECK(bbf_content_update(s, &sc, cid, 1, "{\"status\":\"filming\"}", &r, &e) == BBF_E_STATE && stg_contains(e.message, "not_an_edge"));
    CHECK(bbf_content_update(s, &sc, cid, 1, "{\"status\":\"draft\"}", &r, &e) == BBF_OK);
    CHECK(bbf_content_update(s, &sc, cid, 2, "{\"status\":\"waiting_for_client\"}", &r, &e) == BBF_OK);
    j = bb_entity_get_json(s, &sc, "content_item", cid, &e);
    CHECK(j && stg_contains(j, "\"stage\":\"draft\"") && stg_contains(j, "\"legacy_status\":\"waiting_for_client\"") && stg_contains(j, "\"rev\":3"));
    bbf_free(j);
    snprintf(sql, sizeof sql, "SELECT count(*) FROM entity_revision WHERE id='%s'", cid);
    CHECK_EQ_INT(stg_sql_int(s, sql), 3);
    CHECK_EQ_INT(stg_sql_int(s, "SELECT count(*) FROM pending_operation"), 0);   /* local-only: no ops */
    bbf_store_close(s);
}

int main(int argc, char **argv) {
    stg_env v;
    g_self = stg_arg(argc, argv, 0) ? stg_arg(argc, argv, 0) : argv[0];
    if (argc == 3 && !strcmp(argv[1], "open")) {
        char p[BB_STG_PATH_MAX], *id = NULL;
        size_t n;
        bbf_error e;
        bbf_store *s;
        if (!stg_arg(argc, argv, 2)) return 9;
        bb_stg_test_set_target_schema(5);   /* this suite pins step 5; step 6 has test_storage_m0006 */
        stg_env_reuse(&v, stg_arg(argc, argv, 2));
        bb_stg_join(p, sizeof p, v.root, "wsid.txt");
        if (bb_stg_read_file(p, &id, &n, 64)) return 2;
        s = bbf_store_open(&v.cfg, id, &e);
        bbf_free(id);
        bbf_store_close(s);
        return s ? 0 : 3;
    }
    bb_stg_test_set_target_schema(5);   /* this suite pins step 5 (m0005 behaviour unchanged); step 6 has test_storage_m0006 */
    stg_env_init(&v, "m0005");
    test_upgrade(&v);
    test_rollback_plan_and_restore(&v);
    test_interrupted(&v, "storage.m0005.backfill");
    test_interrupted(&v, "storage.migrate.v5.mid");
    test_interrupted(&v, "storage.migrate.v5.before_commit");
    test_fail_closed(&v);
    test_fresh_and_bridge(&v);
    stg_rmtree(v.root);
    return CHECK_DONE("test_storage_m0005");
}
