/* TB-006 / C3 migrations: fresh vs upgrade, pre-migration backup, idempotent re-open, interruption (process killed inside
 * the migration transaction and just before COMMIT), unsupported newer version, tampered registry, foreign/corrupt file,
 * rollback plan + reversible downgrade + refusal when lossy, backup/restore consistency. Final durable state is inspected
 * with raw SQLite reads after every scenario. */
#include "stg_test_util.h"
#include "bbf_check.h"
#include <stdlib.h>
#include <string.h>

static const char *g_self;

static int raw_int(const char *dbpath, const char *sql) {
    sqlite3 *db = NULL;
    sqlite3_stmt *st = NULL;
    int v = -1;
    if (sqlite3_open_v2(dbpath, &db, SQLITE_OPEN_READWRITE, NULL) == SQLITE_OK &&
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
typedef struct cnt { const char *prefix; int n; } cnt;
static void count_cb(const char *name, int is_dir, void *u) {
    cnt *c = (cnt *)u;
    if (!is_dir && !strncmp(name, c->prefix, strlen(c->prefix))) c->n++;
}
static int count_backups(stg_env *v, const char *ws, const char *prefix) {
    char d[BB_STG_PATH_MAX];
    cnt c;
    c.prefix = prefix; c.n = 0;
    bb_stg_join(d, sizeof d, v->backups, ws);
    bb_stg_list_dir(d, count_cb, &c);
    return c.n;
}
typedef struct fnd { const char *prefix; char name[300]; } fnd;
static void find_cb(const char *name, int is_dir, void *u) {
    fnd *f = (fnd *)u;
    if (!is_dir && !strncmp(name, f->prefix, strlen(f->prefix))) bbf_strlcpy(f->name, name, sizeof f->name);
}
static int find_backup(stg_env *v, const char *ws, const char *prefix, char *out, size_t cap) {
    char d[BB_STG_PATH_MAX];
    fnd f;
    memset(&f, 0, sizeof f);
    f.prefix = prefix;
    bb_stg_join(d, sizeof d, v->backups, ws);
    bb_stg_list_dir(d, find_cb, &f);
    return f.name[0] && bb_stg_join(out, cap, d, f.name) == BBF_OK;
}
static void save_id(stg_env *v, const char *ws) {
    char p[BB_STG_PATH_MAX];
    bb_stg_join(p, sizeof p, v->root, "wsid.txt");
    stg_write_text(p, ws);
}

/* creates a v1 workspace with one brand + one content item */
static void make_v1(stg_env *v, char ws[37], char brand[37], char cid[37]) {
    bbf_error e;
    bbf_store *s;
    bbf_scope sc;
    int64_t rev;
    bb_stg_test_set_target_schema(1);
    CHECK(bbf_store_create_workspace(&v->cfg, "legacy", ws, &e) == BBF_OK);
    s = bbf_store_open(&v->cfg, ws, &e);
    CHECK(s && bbf_store_schema_version(s) == 1);
    if (!s) { bb_stg_test_set_target_schema(0); return; }
    CHECK(bbf_brand_create(s, "B", "fa", brand, &e) == BBF_OK);
    stg_scope(s, brand, &sc);
    CHECK(bbf_content_create(s, &sc, "kept across migration", cid, &rev, &e) == BBF_OK);
    bbf_store_close(s);
    bb_stg_test_set_target_schema(0);
}

/* "pre-migration-v1-to-v<latest>-" (the latest schema grows with every release; Phase 03 m0005 made it 5) */
static const char *pre_v1_latest(void) {
    static char p[48];
    snprintf(p, sizeof p, "pre-migration-v1-to-v%d-", bb_stg_latest_schema());
    return p;
}

static void test_upgrade_and_idempotent(stg_env *v) {
    bbf_error e;
    char ws[37], brand[37], cid[37], db[BB_STG_PATH_MAX];
    bbf_store *s;
    make_v1(v, ws, brand, cid);
    dbpath_of(v, ws, db, sizeof db);
    CHECK(raw_int(db, "PRAGMA user_version") == 1);
    s = bbf_store_open(&v->cfg, ws, &e);
    CHECK(s != NULL);
    if (!s) return;
    CHECK_EQ_INT(bbf_store_schema_version(s), bb_stg_latest_schema());
    CHECK(stg_contains(bbf_store_open_report(s), "pre-migration backup") && stg_contains(bbf_store_open_report(s), "migrated schema 1 -> 2"));
    CHECK(stg_sql_int(s, "SELECT count(*) FROM schema_migration") == bb_stg_latest_schema());
    CHECK(stg_sql_int(s, "SELECT count(*) FROM content_item WHERE title='kept across migration'") == 1);
    bbf_store_close(s);
    CHECK_EQ_INT(count_backups(v, ws, pre_v1_latest()), 1);
    {   /* the backup is a sound v1 snapshot with the data */
        char bp[BB_STG_PATH_MAX];
        CHECK(find_backup(v, ws, pre_v1_latest(), bp, sizeof bp));
        CHECK_EQ_INT(raw_int(bp, "PRAGMA user_version"), 1);
        CHECK_EQ_INT(raw_int(bp, "SELECT count(*) FROM content_item WHERE title='kept across migration'"), 1);
        CHECK_EQ_INT(raw_int(bp, "SELECT count(*) FROM sqlite_schema WHERE name='pending_operation'"), 0);
    }
    /* re-open: nothing to do, no second backup, nothing migrated */
    s = bbf_store_open(&v->cfg, ws, &e);
    CHECK(s && !stg_contains(bbf_store_open_report(s), "migrated"));
    bbf_store_close(s);
    CHECK_EQ_INT(count_backups(v, ws, "pre-migration-"), 1);
    CHECK(raw_int(db, "PRAGMA user_version") == bb_stg_latest_schema());
}

static void test_interrupted(stg_env *v, const char *point) {
    bbf_error e;
    char ws[37], brand[37], cid[37], db[BB_STG_PATH_MAX];
    bbf_store *s;
    int code;
    make_v1(v, ws, brand, cid);
    save_id(v, ws);
    dbpath_of(v, ws, db, sizeof db);
    code = stg_child(g_self, "open", v->root, point);
    CHECK_EQ_INT(code, 77);                               /* the child really died at the crash point */
    /* durable state after the crash: still exactly v1, registry consistent, data intact, no partial v2 tables */
    CHECK_EQ_INT(raw_int(db, "PRAGMA user_version"), 1);
    CHECK_EQ_INT(raw_int(db, "SELECT max(version) FROM schema_migration"), 1);
    CHECK_EQ_INT(raw_int(db, "SELECT count(*) FROM sqlite_schema WHERE name='pending_operation'"), 0);
    CHECK_EQ_INT(raw_int(db, "SELECT count(*) FROM content_item"), 1);
    s = bbf_store_open(&v->cfg, ws, &e);                  /* retry completes the migration */
    CHECK(s && bbf_store_schema_version(s) == bb_stg_latest_schema());
    if (s) {
        char ic[32];
        CHECK(bbf_store_integrity(s, ic, sizeof ic) == BBF_OK);
        CHECK(stg_sql_int(s, "SELECT count(*) FROM content_item") == 1);
        bbf_store_close(s);
    }
}

static void test_refusals(stg_env *v) {
    bbf_error e;
    char ws[37], db[BB_STG_PATH_MAX], dir[BB_STG_PATH_MAX], *j;
    bbf_store *s;
    /* newer schema: refused, file untouched, listed as newer_schema */
    CHECK(bbf_store_create_workspace(&v->cfg, "future", ws, &e) == BBF_OK);
    dbpath_of(v, ws, db, sizeof db);
    CHECK(raw_exec(db, "INSERT INTO schema_migration VALUES(99,'9999_future','" "0000000000000000000000000000000000000000000000000000000000000000"
                       "',0,0); PRAGMA user_version=99;") == SQLITE_OK);
    s = bbf_store_open(&v->cfg, ws, &e);
    CHECK(s == NULL && e.code == BBF_E_INCOMPATIBLE);
    CHECK(raw_int(db, "PRAGMA user_version") == 99);
    j = bbf_store_list_workspaces_json(&v->cfg, &e);
    CHECK(stg_contains(j, "newer_schema"));
    bbf_free(j);
    /* registry/user_version disagreement or tampered checksum: refused, never "repaired" */
    CHECK(bbf_store_create_workspace(&v->cfg, "tampered", ws, &e) == BBF_OK);
    dbpath_of(v, ws, db, sizeof db);
    CHECK(raw_exec(db, "UPDATE schema_migration SET checksum='" "1111111111111111111111111111111111111111111111111111111111111111" "' WHERE version=2") == SQLITE_OK);
    s = bbf_store_open(&v->cfg, ws, &e);
    CHECK(s == NULL && e.code == BBF_E_FORMAT);
    CHECK(bbf_store_create_workspace(&v->cfg, "skewed", ws, &e) == BBF_OK);
    dbpath_of(v, ws, db, sizeof db);
    CHECK(raw_exec(db, "PRAGMA user_version=1") == SQLITE_OK);
    s = bbf_store_open(&v->cfg, ws, &e);
    CHECK(s == NULL && e.code == BBF_E_FORMAT);
    /* foreign SQLite database and non-database bytes under a workspace id */
    {
        const char *fid = "00000000-0000-4000-8000-00000000f00d", *gid = "00000000-0000-4000-8000-00000000beef";
        bb_stg_ws_dir(&v->cfg, fid, dir, sizeof dir);
        bb_stg_mkdirs(dir);
        bb_stg_join(db, sizeof db, dir, BB_STG_DB_NAME);
        {
            sqlite3 *x = NULL;
            sqlite3_open(db, &x);
            sqlite3_exec(x, "CREATE TABLE foo(a)", NULL, NULL, NULL);
            sqlite3_close(x);
        }
        s = bbf_store_open(&v->cfg, fid, &e);
        CHECK(s == NULL && e.code == BBF_E_FORMAT);
        CHECK(raw_int(db, "SELECT count(*) FROM sqlite_schema WHERE name='workspace'") == 0);   /* not "migrated" */
        bb_stg_ws_dir(&v->cfg, gid, dir, sizeof dir);
        bb_stg_mkdirs(dir);
        bb_stg_join(db, sizeof db, dir, BB_STG_DB_NAME);
        stg_write_text(db, "this is not a database, it is a corrupted file with some bytes in it............................");
        s = bbf_store_open(&v->cfg, gid, &e);
        CHECK(s == NULL && (e.code == BBF_E_FORMAT));
    }
}

/* Phase 02 rollback semantics over the reversible Phase 02 steps 2..4, exactly as accepted: run with this build's
 * migrations limited to schema 4 (test hook). Step 5 (m0005, irreversible) is covered by test_storage_m0005. */
static void test_rollback(stg_env *v) {
    bbf_error e;
    char ws[37], brand[37], cid[37], db[BB_STG_PATH_MAX], op[37], *plan;
    bbf_store *s;
    bbf_scope sc;
    make_v1(v, ws, brand, cid);
    bb_stg_test_set_target_schema(4);
    dbpath_of(v, ws, db, sizeof db);
    s = bbf_store_open(&v->cfg, ws, &e);                  /* -> v2, writes pre-migration backup */
    CHECK(s != NULL);
    if (!s) { bb_stg_test_set_target_schema(0); return; }
    bbf_store_close(s);
    plan = bbf_store_rollback_plan_json(&v->cfg, ws, 1, &e);
    CHECK(stg_contains(plan, "\"current\":4") && stg_contains(plan, "\"reversible\":true") && stg_contains(plan, "pre-migration-v1-to-v4-"));
    bbf_free(plan);
    s = bbf_store_open(&v->cfg, ws, &e);
    CHECK(bbf_store_downgrade(&v->cfg, ws, 1, &e) == BBF_E_BUSY);   /* open handle */
    bbf_store_close(s);
    CHECK(bbf_store_downgrade(&v->cfg, ws, 1, &e) == BBF_OK);
    CHECK_EQ_INT(raw_int(db, "PRAGMA user_version"), 1);
    CHECK_EQ_INT(raw_int(db, "SELECT count(*) FROM sqlite_schema WHERE name='pending_operation'"), 0);
    CHECK_EQ_INT(raw_int(db, "SELECT count(*) FROM content_item"), 1);
    CHECK_EQ_INT(count_backups(v, ws, "pre-downgrade-"), 1);
    /* upgrade again, queue data in a v2-only table: downgrade becomes lossy -> refused, restore is the path */
    s = bbf_store_open(&v->cfg, ws, &e);
    CHECK(s && bbf_store_schema_version(s) == 4);
    if (!s) { bb_stg_test_set_target_schema(0); return; }
    stg_scope(s, brand, &sc);
    CHECK(bbf_outbox_enqueue(s, &sc, "content_item", cid, 1, "metadata.update", "{}", op, &e) == BBF_OK);
    bbf_store_close(s);
    plan = bbf_store_rollback_plan_json(&v->cfg, ws, 1, &e);
    CHECK(stg_contains(plan, "\"reversible\":false") && stg_contains(plan, "pending_operation") && stg_contains(plan, "pre-migration-v1-to-v4-"));
    bbf_free(plan);
    CHECK(bbf_store_downgrade(&v->cfg, ws, 1, &e) == BBF_E_UNSUPPORTED);
    CHECK_EQ_INT(raw_int(db, "PRAGMA user_version"), 4);
    CHECK_EQ_INT(raw_int(db, "SELECT count(*) FROM pending_operation"), 1);
    bb_stg_test_set_target_schema(0);
}

static void test_backup_restore(stg_env *v) {
    bbf_error e;
    char ws[37], ws2[37], brand[37], c1[37], c2[37], bk[BB_STG_PATH_MAX], bk2[BB_STG_PATH_MAX], bad[BB_STG_PATH_MAX];
    int64_t rev;
    bbf_store *s, *s2;
    bbf_scope sc;
    CHECK(bbf_store_create_workspace(&v->cfg, "restore me", ws, &e) == BBF_OK);
    s = bbf_store_open(&v->cfg, ws, &e);
    if (!s) { CHECK(0); return; }
    CHECK(bbf_brand_create(s, "B", "en", brand, &e) == BBF_OK);
    stg_scope(s, brand, &sc);
    CHECK(bbf_content_create(s, &sc, "before backup", c1, &rev, &e) == BBF_OK);
    bb_stg_join(bk, sizeof bk, v->root, "manual backup \xd9\xbe.db");
    CHECK(bbf_store_backup(s, bk, &e) == BBF_OK);
    CHECK(bbf_store_backup(s, bk, &e) == BBF_E_STATE);     /* never overwrites */
    CHECK(bbf_content_create(s, &sc, "after backup", c2, &rev, &e) == BBF_OK);
    CHECK(bbf_store_restore(&v->cfg, ws, bk, &e) == BBF_E_BUSY);
    bbf_store_close(s);
    /* a backup of another workspace and a corrupt file are refused before anything changes */
    CHECK(bbf_store_create_workspace(&v->cfg, "other", ws2, &e) == BBF_OK);
    s2 = bbf_store_open(&v->cfg, ws2, &e);
    bb_stg_join(bk2, sizeof bk2, v->root, "other.db");
    CHECK(s2 && bbf_store_backup(s2, bk2, &e) == BBF_OK);
    bbf_store_close(s2);
    CHECK(bbf_store_restore(&v->cfg, ws, bk2, &e) == BBF_E_VERIFY);
    bb_stg_join(bad, sizeof bad, v->root, "bad.db");
    stg_write_text(bad, "garbage garbage garbage garbage garbage garbage garbage garbage garbage garbage garbage garbage");
    CHECK(bbf_store_restore(&v->cfg, ws, bad, &e) == BBF_E_VERIFY);
    s = bbf_store_open(&v->cfg, ws, &e);
    CHECK(s && stg_sql_int(s, "SELECT count(*) FROM content_item") == 2);
    bbf_store_close(s);
    /* restore: exact snapshot state comes back, replaced database preserved */
    CHECK(bbf_store_restore(&v->cfg, ws, bk, &e) == BBF_OK);
    CHECK_EQ_INT(count_backups(v, ws, "pre-restore-"), 1);
    s = bbf_store_open(&v->cfg, ws, &e);
    CHECK(s != NULL);
    if (s) {
        char ic[32];
        CHECK(stg_sql_int(s, "SELECT count(*) FROM content_item") == 1);
        CHECK(stg_sql_int(s, "SELECT count(*) FROM content_item WHERE title='before backup'") == 1);
        CHECK(bbf_store_integrity(s, ic, sizeof ic) == BBF_OK);
        bbf_store_close(s);
    }
}

int main(int argc, char **argv) {
    stg_env v;
    g_self = stg_arg(argc, argv, 0) ? stg_arg(argc, argv, 0) : argv[0];
    if (argc == 3 && !strcmp(argv[1], "open")) {          /* child: open the saved workspace (crash point may fire) */
        char p[BB_STG_PATH_MAX], *id = NULL;
        size_t n;
        bbf_error e;
        bbf_store *s;
        if (!stg_arg(argc, argv, 2)) return 9;
        stg_env_reuse(&v, stg_arg(argc, argv, 2));
        bb_stg_join(p, sizeof p, v.root, "wsid.txt");
        if (bb_stg_read_file(p, &id, &n, 64)) { fprintf(stderr, "child: cannot read fixture %s\n", p); return 2; }
        s = bbf_store_open(&v.cfg, id, &e);
        bbf_free(id);
        bbf_store_close(s);
        return s ? 0 : 3;
    }
    stg_env_init(&v, "migrate");
    test_upgrade_and_idempotent(&v);
    test_interrupted(&v, "storage.migrate.v2.mid");
    test_interrupted(&v, "storage.migrate.v2.before_commit");
    test_refusals(&v);
    test_rollback(&v);
    test_backup_restore(&v);
    stg_rmtree(v.root);
    return CHECK_DONE("test_storage_migrate");
}
