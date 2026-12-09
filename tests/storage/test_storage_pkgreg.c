/* Shared package registry persistence (include/bbf/bbf_pkgreg.h, PH02-DEC-011, contract v1.2.0; schema 3 since v1.3.0) and the storage-owned
 * part of the CR-002 r2 conditions D11-1..D11-9. Owner: C-STORAGE. Every root contains Persian text and spaces.
 *
 *   PR-01 open/migrate/info, empty document            PR-10 crash inside commit (child killed): all-or-nothing
 *   PR-02 CAS, JSON-object validation, request abi     PR-11 legacy import once, pending legacy journal refused
 *   PR-03 atomic document + journal + fence commit     PR-12 repeated open / migration from schema 1 / D11-8 divergence
 *   PR-04 journal first-put order, retire NOT_FOUND    PR-13 newer schema / damaged / foreign database refused
 *   PR-05 fences: set/duplicate/clear, history         PR-14 backup + restore, monotonic rev, new incarnation (D11-7)
 *   PR-06 bbf_pkgreg_fenced fresh read (other handle)  PR-15 restore refused: open handle (other process), journal/
 *   PR-07 CAS across 4 processes (no lost update)            fences open, damaged/foreign/newer backups
 *   PR-08 bounded BUSY (2 s) while another writer      PR-16 disk full during commit (fault VFS) and restore staging
 *   PR-09 disk full: nothing changed                   PR-20.. pins (D11-1/2/3/5/6/9), see below
 * Children: "commit <root>", "cas <root>", "hold <root>", "pincrash <root>". */
#include "stg_test_util.h"
#include "bbf_check.h"
#include "bbf/bbf_pkgreg.h"
#include <stdlib.h>
#include <string.h>

static const char *g_self;

static bbf_pkgreg_commit_req req(int64_t rev) {
    bbf_pkgreg_commit_req q;
    memset(&q, 0, sizeof q);
    q.abi = 1;
    q.size = (uint32_t)sizeof q;
    q.expected_rev = rev;
    return q;
}
static int pkdir(const char *root, char *out, size_t cap) { return bb_stg_join(out, cap, root, "\xd8\xa8\xd8\xb3\xd8\xaa\xd9\x87 packages"); }   /* "بسته packages" */

/* ---------------------------------------------------------------- children */
static int child_commit(const char *root) {
    bbf_error e;
    char dir[BB_STG_PATH_MAX];
    int64_t nr = 0;
    bbf_pkgreg *r;
    bbf_pkgreg_commit_req q = req(1);
    if (!root) return 9;
    pkdir(root, dir, sizeof dir);
    r = bbf_pkgreg_open(dir, NULL, &e);
    if (!r) return 3;
    q.doc = "{\"packages\":{\"a\":{\"active\":\"2.0.0\"}}}";
    q.journal_retire_txid = "tx-1";
    q.fence_set_id = "a"; q.fence_set_version = "1.0.0"; q.fence_txid = "tx-rm";
    bbf_pkgreg_commit(r, &q, &nr, &e);   /* the crash point fires inside the transaction */
    bbf_pkgreg_close(r);
    return 0;
}

static int child_cas(const char *root) {   /* 50 read-modify-write increments of "n", retrying CONFLICT and BUSY */
    bbf_error e;
    char dir[BB_STG_PATH_MAX], doc[64];
    bbf_pkgreg *r;
    int done = 0, tries = 0;
    if (!root) return 9;
    pkdir(root, dir, sizeof dir);
    r = bbf_pkgreg_open(dir, NULL, &e);
    if (!r) return 3;
    for (; done < 50 && tries < 5000; tries++) {
        int64_t rev = 0, nr = 0;
        char *j = bbf_pkgreg_get(r, &rev, &e);
        long long n = 0;
        const char *p = j ? strstr(j, "\"n\":") : NULL;
        bbf_pkgreg_commit_req q = req(rev);
        int rc;
        if (p) n = atoll(p + 4);
        bbf_free(j);
        snprintf(doc, sizeof doc, "{\"n\":%lld}", n + 1);
        q.doc = doc;
        rc = bbf_pkgreg_commit(r, &q, &nr, &e);
        if (rc == BBF_OK) done++;
        else if (rc != BBF_E_CONFLICT && rc != BBF_E_BUSY) { bbf_pkgreg_close(r); return 4; }
    }
    bbf_pkgreg_close(r);
    return done == 50 ? 0 : 5;
}

static int child_hold(const char *root) {   /* holds a registry handle until <root>/stop exists (max 30 s) */
    bbf_error e;
    char dir[BB_STG_PATH_MAX], ready[BB_STG_PATH_MAX], stop[BB_STG_PATH_MAX];
    bbf_pkgreg *r;
    if (!root) return 9;
    pkdir(root, dir, sizeof dir);
    bb_stg_join(ready, sizeof ready, root, "ready");
    bb_stg_join(stop, sizeof stop, root, "stop");
    r = bbf_pkgreg_open(dir, NULL, &e);
    if (!r) return 3;
    stg_write_text(ready, "1");
    stg_wait_file(stop, 30000);
    bbf_pkgreg_close(r);
    return 0;
}

static int child_pincrash(const char *root) {   /* bbf_pin_add dies after the pin commit (P1), before the fence read (P2) */
    bbf_error e;
    stg_env v;
    char ws[37], br[37], pin[37], p[BB_STG_PATH_MAX], *id = NULL;
    size_t n = 0;
    bbf_store *s;
    bbf_scope sc;
    if (!root) return 9;
    stg_env_reuse(&v, root);
    if (stg_bind_registry(&v, NULL, 0) != BBF_OK) return 3;
    bb_stg_join(p, sizeof p, root, "pinws.txt");
    if (bb_stg_read_file(p, &id, &n, 0) != BBF_OK) return 4;
    bbf_strlcpy(ws, id, sizeof ws);
    bbf_free(id);
    bb_stg_join(p, sizeof p, root, "pinbr.txt");
    if (bb_stg_read_file(p, &id, &n, 0) != BBF_OK) return 4;
    bbf_strlcpy(br, id, sizeof br);
    bbf_free(id);
    s = bbf_store_open(&v.cfg, ws, &e);
    if (!s) return 5;
    stg_scope(s, br, &sc);
    bbf_pin_add(s, &sc, "brand", br, "pkg.crash", "1.0.0", pin, &e);
    bbf_store_close(s);
    return 0;
}

/* ---------------------------------------------------------------- registry */
static void test_basics(stg_env *v) {
    bbf_error e;
    bbf_pkgreg_info info;
    bbf_pkgreg *r, *r2;
    char dir[BB_STG_PATH_MAX], *j;
    int64_t rev = -1, nr = 0;
    bbf_pkgreg_commit_req q;
    pkdir(v->root, dir, sizeof dir);
    CHECK(bbf_pkgreg_open(NULL, NULL, &e) == NULL && e.code == BBF_E_ARG);
    CHECK(bbf_pkgreg_open("", &info, &e) == NULL && e.code == BBF_E_ARG && info.abi == 1 && info.size == sizeof info);
    /* PR-01 */
    r = bbf_pkgreg_open(dir, &info, &e);
    CHECK(r != NULL);
    if (!r) return;
    CHECK(info.abi == 1 && info.schema_version == 3 && info.legacy_imported == 0 && info.journal_entries == 0 && info.fences == 0 && info.rev == 0);
    CHECK(stg_contains(info.report, "0 -> 1") && stg_contains(info.report, "1 -> 2") && stg_contains(info.report, "2 -> 3"));
    CHECK(stg_contains(info.report, "membership INVALID") && !stg_contains(info.report, "pre-migration backup"));   /* new db: no backup needed */
    j = bbf_pkgreg_get(r, &rev, &e);
    CHECK(j && !strcmp(j, "{}") && rev == 0);
    bbf_free(j);
    /* PR-02 */
    q = req(0); q.doc = "[1,2]";
    CHECK(bbf_pkgreg_commit(r, &q, &nr, &e) == BBF_E_FORMAT);
    q.doc = "{not json";
    CHECK(bbf_pkgreg_commit(r, &q, &nr, &e) == BBF_E_FORMAT);
    q.doc = "{}"; q.abi = 2;
    CHECK(bbf_pkgreg_commit(r, &q, &nr, &e) == BBF_E_ARG);
    q.abi = 1; q.size = 8;
    CHECK(bbf_pkgreg_commit(r, &q, &nr, &e) == BBF_E_ARG);
    q = req(0); q.doc = "{\"packages\":{\"a\":{\"active\":\"1.0.0\"}},\"name\":\"\xd8\xaa\xd8\xb3\xd8\xaa\"}";
    CHECK(bbf_pkgreg_commit(r, &q, &nr, &e) == BBF_OK && nr == 1);
    q = req(0); q.doc = "{\"packages\":{}}";
    CHECK(bbf_pkgreg_commit(r, &q, &nr, &e) == BBF_E_CONFLICT && nr == 0);
    j = bbf_pkgreg_get(r, &rev, &e);
    CHECK(j && rev == 1 && stg_contains(j, "\"1.0.0\"") && stg_contains(j, "\xd8\xaa\xd8\xb3\xd8\xaa"));
    bbf_free(j);
    /* doc NULL keeps the body, rev still advances */
    q = req(1);
    CHECK(bbf_pkgreg_commit(r, &q, &nr, &e) == BBF_OK && nr == 2);
    j = bbf_pkgreg_get(r, &rev, &e);
    CHECK(j && rev == 2 && stg_contains(j, "\"1.0.0\""));
    bbf_free(j);
    /* PR-04 journal */
    q = req(2); q.journal_put_txid = "bad id!"; q.journal_put_entry = "{}";
    CHECK(bbf_pkgreg_commit(r, &q, &nr, &e) == BBF_E_ARG);
    q.journal_put_txid = "tx-1"; q.journal_put_entry = "\"x\"";
    CHECK(bbf_pkgreg_commit(r, &q, &nr, &e) == BBF_E_FORMAT);
    q.journal_put_entry = NULL;
    CHECK(bbf_pkgreg_commit(r, &q, &nr, &e) == BBF_E_ARG);
    q = req(2); q.journal_put_txid = "tx-1"; q.journal_put_entry = "{\"state\":\"staged\"}";
    CHECK(bbf_pkgreg_commit(r, &q, &nr, &e) == BBF_OK && nr == 3);
    q = req(3); q.journal_put_txid = "tx-2"; q.journal_put_entry = "{\"state\":\"begin\"}";
    CHECK(bbf_pkgreg_commit(r, &q, &nr, &e) == BBF_OK);
    q = req(4); q.journal_put_txid = "tx-1"; q.journal_put_entry = "{\"state\":\"moving\"}";
    CHECK(bbf_pkgreg_commit(r, &q, &nr, &e) == BBF_OK && nr == 5);
    j = bbf_pkgreg_journal_json(r, &e);
    CHECK(j && stg_contains(j, "[{\"txid\":\"tx-1\",\"entry\":{\"state\":\"moving\"}") && stg_contains(j, "tx-2"));   /* first-put order */
    bbf_free(j);
    q = req(5); q.journal_retire_txid = "tx-2";
    CHECK(bbf_pkgreg_commit(r, &q, &nr, &e) == BBF_OK && nr == 6);
    q = req(6); q.journal_retire_txid = "tx-2"; q.doc = "{\"changed\":true}";
    CHECK(bbf_pkgreg_commit(r, &q, &nr, &e) == BBF_E_NOT_FOUND && nr == 0);   /* nothing changed: doc, rev */
    j = bbf_pkgreg_get(r, &rev, &e);
    CHECK(j && rev == 6 && !stg_contains(j, "changed"));
    bbf_free(j);
    /* PR-05 fences */
    q = req(6); q.fence_set_id = "a"; q.fence_set_version = "1.0.0+build"; q.fence_txid = "rm-1";
    CHECK(bbf_pkgreg_commit(r, &q, &nr, &e) == BBF_E_ARG);
    q.fence_set_version = "1.0.0"; q.fence_txid = NULL;
    CHECK(bbf_pkgreg_commit(r, &q, &nr, &e) == BBF_E_ARG);
    /* PR-03 R1 shape: fence + journal + document in one commit */
    q = req(6); q.fence_set_id = "a"; q.fence_set_version = "1.0.0"; q.fence_txid = "rm-1";
    q.journal_put_txid = "rm-1"; q.journal_put_entry = "{\"state\":\"removing:fenced\"}"; q.doc = "{\"packages\":{\"a\":{\"inactive\":\"1.0.0\"}}}";
    CHECK(bbf_pkgreg_commit(r, &q, &nr, &e) == BBF_OK && nr == 7);
    CHECK(bbf_pkgreg_fenced(r, "a", "1.0.0") == 1 && bbf_pkgreg_fenced(r, "a", "1.0.1") == 0 && bbf_pkgreg_fenced(r, "a", "1.0.0-rc.1") == 0);
    CHECK(bbf_pkgreg_fenced(r, "A!", "1.0.0") < 0 && bbf_pkgreg_fenced(r, "a", "x") < 0 && bbf_pkgreg_fenced(NULL, "a", "1.0.0") < 0);
    q = req(7); q.fence_set_id = "a"; q.fence_set_version = "1.0.0"; q.fence_txid = "rm-2"; q.doc = "{\"dup\":1}";
    CHECK(bbf_pkgreg_commit(r, &q, &nr, &e) == BBF_E_CONFLICT);   /* already fenced: nothing changed */
    j = bbf_pkgreg_fences_json(r, &e);
    CHECK(j && stg_contains(j, "\"package_id\":\"a\"") && stg_contains(j, "\"txid\":\"rm-1\"") && !stg_contains(j, "rm-2"));
    bbf_free(j);
    /* PR-06: another handle sees the fence on its next read (no cached snapshot) */
    r2 = bbf_pkgreg_open(dir, &info, &e);
    CHECK(r2 && info.fences == 1 && info.journal_entries == 2 && info.rev == 7);
    q = req(7); q.fence_clear_id = "a"; q.fence_clear_version = "1.0.1";
    CHECK(bbf_pkgreg_commit(r, &q, &nr, &e) == BBF_E_NOT_FOUND);
    q = req(7); q.fence_clear_id = "a"; q.fence_clear_version = "1.0.0"; q.journal_retire_txid = "rm-1";
    CHECK(r2 && bbf_pkgreg_fenced(r2, "a", "1.0.0") == 1);
    CHECK(bbf_pkgreg_commit(r, &q, &nr, &e) == BBF_OK && nr == 8);
    CHECK(r2 && bbf_pkgreg_fenced(r2, "a", "1.0.0") == 0);
    bbf_pkgreg_close(r2);
    {   /* fence history is append-only */
        sqlite3 *db = NULL;
        char p[BB_STG_PATH_MAX];
        bb_stg_join(p, sizeof p, dir, "packages.db");
        CHECK(sqlite3_open(p, &db) == SQLITE_OK);
        CHECK(sqlite3_exec(db, "DELETE FROM pkgreg_fence_event", NULL, NULL, NULL) != SQLITE_OK);
        CHECK(sqlite3_exec(db, "UPDATE pkgreg_fence_event SET kind='set'", NULL, NULL, NULL) != SQLITE_OK);
        sqlite3_close(db);
    }
    bbf_pkgreg_close(r);
    bbf_pkgreg_close(NULL);
    printf("registry_basics=checked\n");
}

static void test_crash(stg_env *v) {
    bbf_error e;
    char dir[BB_STG_PATH_MAX], *j;
    bbf_pkgreg *r;
    int64_t rev = 0, nr = 0;
    bbf_pkgreg_commit_req q;
    pkdir(v->root, dir, sizeof dir);
    r = bbf_pkgreg_open(dir, NULL, &e);
    if (!r) { CHECK(0); return; }
    q = req(0); q.doc = "{\"packages\":{\"a\":{\"active\":\"1.0.0\"}}}"; q.journal_put_txid = "tx-1"; q.journal_put_entry = "{\"s\":1}";
    CHECK(bbf_pkgreg_commit(r, &q, &nr, &e) == BBF_OK && nr == 1);
    bbf_pkgreg_close(r);
    /* PR-10: killed inside the transaction at two points: neither the document, the retire nor the fence is visible */
    CHECK_EQ_INT(stg_child(g_self, "commit", v->root, "storage.pkgreg.commit.after_doc"), 77);
    CHECK_EQ_INT(stg_child(g_self, "commit", v->root, "storage.pkgreg.commit.before_commit"), 77);
    r = bbf_pkgreg_open(dir, NULL, &e);
    j = r ? bbf_pkgreg_get(r, &rev, &e) : NULL;
    CHECK(rev == 1 && j && stg_contains(j, "\"1.0.0\""));
    bbf_free(j);
    j = r ? bbf_pkgreg_journal_json(r, &e) : NULL;
    CHECK(j && stg_contains(j, "tx-1"));
    bbf_free(j);
    CHECK(r && bbf_pkgreg_fenced(r, "a", "1.0.0") == 0);
    bbf_pkgreg_close(r);
    CHECK(stg_child(g_self, "commit", v->root, NULL) == 0);   /* the same commit uninterrupted: all of it */
    r = bbf_pkgreg_open(dir, NULL, &e);
    j = r ? bbf_pkgreg_get(r, &rev, &e) : NULL;
    CHECK(rev == 2 && j && stg_contains(j, "\"2.0.0\""));
    bbf_free(j);
    j = r ? bbf_pkgreg_journal_json(r, &e) : NULL;
    CHECK(j && !strcmp(j, "[]"));
    bbf_free(j);
    CHECK(r && bbf_pkgreg_fenced(r, "a", "1.0.0") == 1);
    bbf_pkgreg_close(r);
    printf("registry_crash=checked\n");
}

static void test_concurrency(stg_env *v) {
    bbf_error e;
    char dir[BB_STG_PATH_MAX], *j;
    bbf_pkgreg *r;
    intptr_t ch[4];
    int i, ok = 1;
    int64_t rev = 0;
    double t0;
    pkdir(v->root, dir, sizeof dir);
    r = bbf_pkgreg_open(dir, NULL, &e);
    if (!r) { CHECK(0); return; }
    bbf_pkgreg_close(r);
    /* PR-07: four processes, 50 CAS increments each: no lost update, rev counts every commit */
    for (i = 0; i < 4; i++) ch[i] = stg_spawn(g_self, "cas", v->root);
    for (i = 0; i < 4; i++) { int c = ch[i] == -1 ? -1 : stg_wait(ch[i]); if (c != 0) { ok = 0; printf("cas child %d exit %d\n", i, c); } }
    CHECK(ok);
    r = bbf_pkgreg_open(dir, NULL, &e);
    j = r ? bbf_pkgreg_get(r, &rev, &e) : NULL;
    CHECK(j && stg_contains(j, "\"n\":200") && rev == 200);
    bbf_free(j);
    /* PR-08: another connection holds the write lock: bounded BUSY (2 s), nothing changed */
    {
        sqlite3 *db = NULL;
        char p[BB_STG_PATH_MAX];
        int64_t nr = 0;
        bbf_pkgreg_commit_req q = req(200);
        int rc;
        q.doc = "{\"n\":-1}";
        bb_stg_join(p, sizeof p, dir, "packages.db");
        CHECK(sqlite3_open(p, &db) == SQLITE_OK && sqlite3_exec(db, "BEGIN IMMEDIATE", NULL, NULL, NULL) == SQLITE_OK);
        t0 = stg_now();
        rc = r ? bbf_pkgreg_commit(r, &q, &nr, &e) : -1;
        CHECK(rc == BBF_E_BUSY);
        CHECK(stg_now() - t0 < 10.0);
        printf("busy_wait_s=%.2f\n", stg_now() - t0);
        sqlite3_exec(db, "ROLLBACK", NULL, NULL, NULL);
        sqlite3_close(db);
        j = r ? bbf_pkgreg_get(r, &rev, &e) : NULL;
        CHECK(j && stg_contains(j, "\"n\":200") && rev == 200);
        bbf_free(j);
    }
    bbf_pkgreg_close(r);
    printf("registry_cas_processes=checked\n");
}

static void test_disk_full(stg_env *v) {
    bbf_error e;
    char dir[BB_STG_PATH_MAX], *j;
    bbf_pkgreg *r;
    int64_t rev = 0, nr = 0;
    bbf_pkgreg_commit_req q;
    bb_stg_join(dir, sizeof dir, v->root, "full packages");
    stg_fault_vfs_register();
    bb_stg_test_set_vfs("bbfault_util");
    r = bbf_pkgreg_open(dir, NULL, &e);
    CHECK(r != NULL);
    if (r) {
        q = req(0); q.doc = "{\"k\":1}";
        CHECK(bbf_pkgreg_commit(r, &q, &nr, &e) == BBF_OK);
        stg_fault_vfs_full(1);   /* PR-09 */
        q = req(1); q.doc = "{\"k\":2}"; q.journal_put_txid = "t"; q.journal_put_entry = "{}"; q.fence_set_id = "p"; q.fence_set_version = "1.0.0"; q.fence_txid = "t";
        CHECK(bbf_pkgreg_commit(r, &q, &nr, &e) == BBF_E_DISK_FULL && nr == 0);
        stg_fault_vfs_full(0);
        j = bbf_pkgreg_get(r, &rev, &e);
        CHECK(j && rev == 1 && stg_contains(j, "\"k\":1"));
        bbf_free(j);
        j = bbf_pkgreg_journal_json(r, &e);
        CHECK(j && !strcmp(j, "[]") && bbf_pkgreg_fenced(r, "p", "1.0.0") == 0);
        bbf_free(j);
        CHECK(bbf_pkgreg_commit(r, &q, &nr, &e) == BBF_OK && nr == 2);   /* space back: the same commit succeeds */
        bbf_pkgreg_close(r);
    }
    stg_fault_vfs_full(0);
    bb_stg_test_set_vfs(NULL);
    printf("registry_disk_full=checked\n");
}

static void test_legacy(stg_env *v) {
    bbf_error e;
    bbf_pkgreg_info info;
    bbf_pkgreg *r;
    char d2[BB_STG_PATH_MAX], reg[BB_STG_PATH_MAX], jn[BB_STG_PATH_MAX], *j, *now;
    size_t n;
    int64_t rev = 0, nr = 0;
    static const char legacy[] = "{\"schema\":1,\"catalog_serial\":7,\"packages\":{\"fonts.vazirmatn\":{\"active\":\"33.3.0\"}},\"pins\":[]}";
    bb_stg_join(d2, sizeof d2, v->root, "legacy \xd9\x82\xd8\xaf\xdb\x8c\xd9\x85\xdb\x8c");   /* "legacy قدیمی" */
    bb_stg_mkdirs(d2);
    bb_stg_join(reg, sizeof reg, d2, "registry.json");
    bb_stg_join(jn, sizeof jn, d2, "journal.json");
    CHECK(stg_write_text(reg, legacy) == BBF_OK);
    CHECK(stg_write_text(jn, "{\"entries\":[{\"txid\":\"t\",\"state\":\"moving\"}]}") == BBF_OK);
    CHECK(bbf_pkgreg_open(d2, NULL, &e) == NULL && e.code == BBF_E_STATE);   /* PR-11: D recovers first */
    CHECK(stg_write_text(jn, "{\"entries\":[]}") == BBF_OK);
    r = bbf_pkgreg_open(d2, &info, &e);
    CHECK(r != NULL && info.legacy_imported == 1 && info.rev == 1 && stg_contains(info.report, "imported registry.json"));
    j = r ? bbf_pkgreg_get(r, &rev, &e) : NULL;
    CHECK(rev == 1 && j && stg_contains(j, "33.3.0") && stg_contains(j, "\"catalog_serial\":7"));
    bbf_free(j);
    bbf_pkgreg_close(r);
    CHECK(bb_stg_read_file(reg, &now, &n, 0) == BBF_OK && !strcmp(now, legacy));   /* never modified */
    bbf_free(now);
    /* PR-12: repeated open never imports again */
    r = bbf_pkgreg_open(d2, &info, &e);
    CHECK(r && info.legacy_imported == 0 && !stg_contains(info.report, "imported"));
    if (r) {
        bbf_pkgreg_commit_req q = req(1);
        q.doc = "{\"packages\":{}}";
        CHECK(bbf_pkgreg_commit(r, &q, &nr, &e) == BBF_OK && nr == 2);
    }
    bbf_pkgreg_close(r);
    /* D11-8: an older build rewrites registry.json after the import: recorded and reported, never re-imported */
    CHECK(stg_write_text(reg, "{\"schema\":1,\"packages\":{\"old.build\":{\"active\":\"9.9.9\"}}}") == BBF_OK);
    r = bbf_pkgreg_open(d2, &info, &e);
    CHECK(r && info.legacy_imported == 0 && stg_contains(info.report, "registry.json changed after") && info.rev == 2);
    j = r ? bbf_pkgreg_get(r, &rev, &e) : NULL;
    CHECK(j && rev == 2 && !stg_contains(j, "old.build"));
    bbf_free(j);
    bbf_pkgreg_close(r);
    r = bbf_pkgreg_open(d2, &info, &e);
    CHECK(r && stg_contains(info.report, "recorded earlier"));
    bbf_pkgreg_close(r);
    /* no registry.json at the first open: the decision is taken then; a file appearing later is divergence */
    {
        char d4[BB_STG_PATH_MAX], r4[BB_STG_PATH_MAX];
        bb_stg_join(d4, sizeof d4, v->root, "fresh packages");
        r = bbf_pkgreg_open(d4, &info, &e);
        CHECK(r && info.legacy_imported == 0);
        bbf_pkgreg_close(r);
        bb_stg_join(r4, sizeof r4, d4, "registry.json");
        CHECK(stg_write_text(r4, legacy) == BBF_OK);
        r = bbf_pkgreg_open(d4, &info, &e);
        CHECK(r && info.legacy_imported == 0 && info.rev == 0 && stg_contains(info.report, "registry.json changed after"));
        bbf_pkgreg_close(r);
    }
    /* migration across the DEC-011 boundary: a schema-1 database (the storage-private proposal) keeps its document,
     * gains fences, and is never re-imported from a registry.json lying beside it */
    {
        char d5[BB_STG_PATH_MAX], db5[BB_STG_PATH_MAX], r5[BB_STG_PATH_MAX];
        sqlite3 *db = NULL;
        bb_stg_join(d5, sizeof d5, v->root, "schema1 packages");
        bb_stg_mkdirs(d5);
        bb_stg_join(db5, sizeof db5, d5, "packages.db");
        bb_stg_join(r5, sizeof r5, d5, "registry.json");
        CHECK(sqlite3_open(db5, &db) == SQLITE_OK);
        CHECK(sqlite3_exec(db,
            "CREATE TABLE pkgreg_meta(k TEXT PRIMARY KEY, v TEXT NOT NULL) STRICT;"
            "CREATE TABLE pkgreg_doc(id INTEGER PRIMARY KEY CHECK(id = 1), body TEXT NOT NULL CHECK(json_valid(body) AND"
            "  json_type(body) = 'object'), rev INTEGER NOT NULL CHECK(rev >= 1), updated_ms INTEGER NOT NULL) STRICT;"
            "CREATE TABLE pkgreg_journal(seq INTEGER PRIMARY KEY AUTOINCREMENT, txid TEXT NOT NULL UNIQUE CHECK(length(txid)"
            "  BETWEEN 1 AND 64 AND txid NOT GLOB '*[^A-Za-z0-9._-]*'), entry TEXT NOT NULL CHECK(json_valid(entry) AND"
            "  json_type(entry) = 'object'), updated_ms INTEGER NOT NULL);"
            "INSERT INTO pkgreg_meta VALUES('created_by','0.1');"
            "INSERT INTO pkgreg_doc VALUES(1,'{\"from\":\"schema1\"}',5,0);"
            "PRAGMA user_version = 1;", NULL, NULL, NULL) == SQLITE_OK);
        sqlite3_close(db);
        CHECK(stg_write_text(r5, legacy) == BBF_OK);
        r = bbf_pkgreg_open(d5, &info, &e);
        CHECK(r && info.schema_version == 3 && info.legacy_imported == 0 && info.rev == 5 && stg_contains(info.report, "1 -> 2") &&
              stg_contains(info.report, "pre-migration backup of schema 1"));
        j = r ? bbf_pkgreg_get(r, &rev, &e) : NULL;
        CHECK(j && rev == 5 && stg_contains(j, "schema1") && !stg_contains(j, "vazirmatn"));
        bbf_free(j);
        bbf_pkgreg_close(r);
    }
    printf("registry_legacy=checked\n");
}

static void test_refusals(stg_env *v) {
    bbf_error e;
    bbf_pkgreg *r;
    char d[BB_STG_PATH_MAX], p[BB_STG_PATH_MAX], *before = NULL, *after = NULL;
    size_t n1 = 0, n2 = 0;
    sqlite3 *db = NULL;
    /* PR-13 newer schema */
    bb_stg_join(d, sizeof d, v->root, "future");
    r = bbf_pkgreg_open(d, NULL, &e);
    bbf_pkgreg_close(r);
    bb_stg_join(p, sizeof p, d, "packages.db");
    CHECK(sqlite3_open(p, &db) == SQLITE_OK && sqlite3_exec(db, "PRAGMA user_version=9", NULL, NULL, NULL) == SQLITE_OK);
    sqlite3_close(db);
    CHECK(bbf_pkgreg_open(d, NULL, &e) == NULL && e.code == BBF_E_INCOMPATIBLE);
    /* damaged: refused, never reset */
    bb_stg_join(d, sizeof d, v->root, "corrupt");
    bb_stg_mkdirs(d);
    bb_stg_join(p, sizeof p, d, "packages.db");
    CHECK(stg_write_text(p, "SQLite format 3\0garbage that is not a database") == BBF_OK);
    bb_stg_read_file(p, &before, &n1, 0);
    CHECK(bbf_pkgreg_open(d, NULL, &e) == NULL && (e.code == BBF_E_FORMAT || e.code == BBF_E_DB));
    bb_stg_read_file(p, &after, &n2, 0);
    CHECK(before && after && n1 == n2 && !memcmp(before, after, n1));
    bbf_free(before); bbf_free(after);
    /* foreign SQLite database: refused, not migrated */
    bb_stg_join(d, sizeof d, v->root, "foreign");
    bb_stg_mkdirs(d);
    bb_stg_join(p, sizeof p, d, "packages.db");
    db = NULL;
    CHECK(sqlite3_open(p, &db) == SQLITE_OK && sqlite3_exec(db, "CREATE TABLE foo(a)", NULL, NULL, NULL) == SQLITE_OK);
    sqlite3_close(db);
    CHECK(bbf_pkgreg_open(d, NULL, &e) == NULL && e.code == BBF_E_FORMAT);
    printf("registry_refusals=checked\n");
}

static void test_backup_restore(stg_env *v) {
    bbf_error e;
    bbf_pkgreg_info info;
    bbf_pkgreg *r;
    char dir[BB_STG_PATH_MAX], b1[BB_STG_PATH_MAX], b2[BB_STG_PATH_MAX], p[BB_STG_PATH_MAX], inc1[64] = "", inc2[64] = "", *j;
    int64_t rev = 0, nr = 0;
    int rc;
    bbf_pkgreg_commit_req q;
    bb_stg_join(dir, sizeof dir, v->root, "restore \xd9\xbe\xda\xa9\xdb\x8c\xd8\xac");   /* "restore پکیج" */
    bb_stg_join(b1, sizeof b1, v->backups, "packages-1.db");
    bb_stg_mkdirs(v->backups);
    r = bbf_pkgreg_open(dir, NULL, &e);
    if (!r) { CHECK(0); return; }
    q = req(0); q.doc = "{\"v\":\"one\"}";
    CHECK(bbf_pkgreg_commit(r, &q, &nr, &e) == BBF_OK);
    CHECK(bbf_pkgreg_backup(r, b1, &e) == BBF_OK);
    CHECK(bbf_pkgreg_backup(r, b1, &e) == BBF_E_STATE);          /* destination exists */
    CHECK(bbf_pkgreg_backup(NULL, b2, &e) == BBF_E_ARG);
    q = req(1); q.doc = "{\"v\":\"two\"}";
    CHECK(bbf_pkgreg_commit(r, &q, &nr, &e) == BBF_OK);
    q = req(2); q.doc = "{\"v\":\"three\"}";
    CHECK(bbf_pkgreg_commit(r, &q, &nr, &e) == BBF_OK && nr == 3);
    /* PR-15: a handle is open in this process */
    CHECK(bbf_pkgreg_restore(dir, b1, &e) == BBF_E_BUSY);
    /* open removal state: refused while a fence or journal entry is open */
    q = req(3); q.fence_set_id = "x"; q.fence_set_version = "2.0.0"; q.fence_txid = "rm"; q.journal_put_txid = "rm"; q.journal_put_entry = "{\"state\":\"removing:fenced\"}";
    CHECK(bbf_pkgreg_commit(r, &q, &nr, &e) == BBF_OK && nr == 4);
    bbf_pkgreg_close(r);
    CHECK(bbf_pkgreg_restore(dir, b1, &e) == BBF_E_STATE);
    r = bbf_pkgreg_open(dir, NULL, &e);
    q = req(4); q.fence_clear_id = "x"; q.fence_clear_version = "2.0.0"; q.journal_retire_txid = "rm";
    CHECK(r && bbf_pkgreg_commit(r, &q, &nr, &e) == BBF_OK && nr == 5);
    bb_stg_join(p, sizeof p, dir, "packages.db");
    {
        sqlite3 *db = NULL;
        sqlite3_stmt *st = NULL;
        if (sqlite3_open(p, &db) == SQLITE_OK && sqlite3_prepare_v2(db, "SELECT v FROM pkgreg_meta WHERE k='incarnation'", -1, &st, NULL) == SQLITE_OK &&
            sqlite3_step(st) == SQLITE_ROW) bbf_strlcpy(inc1, (const char *)sqlite3_column_text(st, 0), sizeof inc1);
        sqlite3_finalize(st);
        sqlite3_close(db);
    }
    bbf_pkgreg_close(r);
    /* another process holds a handle */
    {
        char ready[BB_STG_PATH_MAX], stop[BB_STG_PATH_MAX];
        intptr_t ch;
        bb_stg_join(ready, sizeof ready, v->root, "ready");
        bb_stg_join(stop, sizeof stop, v->root, "stop");
        bb_stg_remove(ready); bb_stg_remove(stop);
        {   /* the child opens <root>/<pkdir>: point that one at a copy of the scenario */
            char cd[BB_STG_PATH_MAX];
            pkdir(v->root, cd, sizeof cd);
            r = bbf_pkgreg_open(cd, NULL, &e);
            bbf_pkgreg_close(r);
            ch = stg_spawn(g_self, "hold", v->root);
            CHECK(ch != -1 && stg_wait_file(ready, 20000));
            CHECK(bbf_pkgreg_restore(cd, b1, &e) == BBF_E_BUSY);
            stg_write_text(stop, "1");
            CHECK(ch != -1 && stg_wait(ch) == 0);
        }
        printf("restore_busy_other_process=checked\n");
    }
    /* damaged / foreign / newer backups: refused, live database unchanged */
    {
        char *raw = NULL;
        size_t n = 0;
        sqlite3 *db = NULL;
        CHECK(bb_stg_read_file(b1, &raw, &n, 0) == BBF_OK && n >= 8192);
        if (raw && n >= 8192) {
            memset(raw + 4096, 0x5a, n - 4096 > 2048 ? 2048 : n - 4096);
            bb_stg_join(b2, sizeof b2, v->backups, "damaged.db");
            CHECK(bb_stg_write_file_atomic(b2, raw, n) == BBF_OK);
            rc = bbf_pkgreg_restore(dir, b2, &e);
            CHECK(rc == BBF_E_VERIFY);
            if (rc != BBF_E_VERIFY) printf("damaged backup (%zu bytes) -> %s: %s\n", n, bbf_status_name(rc), e.message);
        }
        bbf_free(raw);
        bb_stg_join(b2, sizeof b2, v->backups, "foreign.db");
        CHECK(sqlite3_open(b2, &db) == SQLITE_OK && sqlite3_exec(db, "CREATE TABLE foo(a); INSERT INTO foo VALUES(1)", NULL, NULL, NULL) == SQLITE_OK);
        sqlite3_close(db);
        CHECK(bbf_pkgreg_restore(dir, b2, &e) == BBF_E_VERIFY);
        bb_stg_join(b2, sizeof b2, v->backups, "newer.db");
        CHECK(bb_stg_copy_file(b1, b2) == BBF_OK);
        db = NULL;
        CHECK(sqlite3_open(b2, &db) == SQLITE_OK && sqlite3_exec(db, "PRAGMA user_version=7", NULL, NULL, NULL) == SQLITE_OK);
        sqlite3_close(db);
        CHECK(bbf_pkgreg_restore(dir, b2, &e) == BBF_E_INCOMPATIBLE);
        bb_stg_join(b2, sizeof b2, v->backups, "missing.db");
        CHECK(bbf_pkgreg_restore(dir, b2, &e) == BBF_E_NOT_FOUND);
        {   /* a workspace backup is not a registry backup */
            char ws[37];
            bbf_store *s;
            CHECK(bbf_store_create_workspace(&v->cfg, "not a registry", ws, &e) == BBF_OK);
            s = bbf_store_open(&v->cfg, ws, &e);
            bb_stg_join(b2, sizeof b2, v->backups, "workspace.db");
            CHECK(s && bbf_store_backup(s, b2, &e) == BBF_OK);
            bbf_store_close(s);
            CHECK(bbf_pkgreg_restore(dir, b2, &e) == BBF_E_VERIFY);
        }
        r = bbf_pkgreg_open(dir, NULL, &e);
        j = r ? bbf_pkgreg_get(r, &rev, &e) : NULL;
        CHECK(j && rev == 5 && stg_contains(j, "three"));
        bbf_free(j);
        bbf_pkgreg_close(r);
    }
#if defined(BBF_FAULT_INJECTION)
    {   /* disk full while staging the restore: refused, live database intact, nothing staged */
        char staged[BB_STG_PATH_MAX + 16];
        int rc;
        CHECK(bbf_fault_set(BBF_FAULT_DISK_FULL, dir, 0) == BBF_OK);
        rc = bbf_pkgreg_restore(dir, b1, &e);
        bbf_fault_clear_all();
        CHECK(rc == BBF_E_DISK_FULL);
        snprintf(staged, sizeof staged, "%s.restoring", p);
        CHECK(bb_stg_exists(staged) == 0);
        r = bbf_pkgreg_open(dir, NULL, &e);
        j = r ? bbf_pkgreg_get(r, &rev, &e) : NULL;
        CHECK(j && rev == 5 && stg_contains(j, "three"));
        bbf_free(j);
        bbf_pkgreg_close(r);
        printf("restore_disk_full=checked\n");
    }
#else
    printf("NOT RUN restore_disk_full (fault injection compiled out in this configuration)\n");
#endif
    /* PR-14: restore succeeds; rev continues above both histories; a stale CAS fails; new incarnation */
    CHECK(bbf_pkgreg_restore(dir, b1, &e) == BBF_OK);
    r = bbf_pkgreg_open(dir, &info, &e);
    j = r ? bbf_pkgreg_get(r, &rev, &e) : NULL;
    CHECK(j && stg_contains(j, "\"one\"") && rev == 6 && info.rev == 6 && info.legacy_imported == 0);
    bbf_free(j);
    q = req(1); q.doc = "{\"stale\":1}";
    CHECK(r && bbf_pkgreg_commit(r, &q, &nr, &e) == BBF_E_CONFLICT);
    q = req(5);
    CHECK(r && bbf_pkgreg_commit(r, &q, &nr, &e) == BBF_E_CONFLICT);
    q = req(6); q.doc = "{\"v\":\"after\"}";
    CHECK(r && bbf_pkgreg_commit(r, &q, &nr, &e) == BBF_OK && nr == 7);
    bbf_pkgreg_close(r);
    {
        sqlite3 *db = NULL;
        sqlite3_stmt *st = NULL;
        if (sqlite3_open(p, &db) == SQLITE_OK && sqlite3_prepare_v2(db, "SELECT v FROM pkgreg_meta WHERE k='incarnation'", -1, &st, NULL) == SQLITE_OK &&
            sqlite3_step(st) == SQLITE_ROW) bbf_strlcpy(inc2, (const char *)sqlite3_column_text(st, 0), sizeof inc2);
        sqlite3_finalize(st);
        sqlite3_close(db);
    }
    CHECK(inc1[0] && inc2[0] && strcmp(inc1, inc2) != 0);
    printf("registry_backup_restore=checked\n");
}

/* ---------------------------------------------------------------- pins (D11) */
typedef struct hook_ctx { char root[BB_STG_PATH_MAX]; int mode; int64_t rev; } hook_ctx;
static void pin_hook(void *u) {   /* runs between P1 (pin committed) and P2 (fresh fence read) */
    hook_ctx *h = (hook_ctx *)u;
    bbf_error e;
    bbf_pkgreg *r = bbf_pkgreg_open(h->root, NULL, &e);
    int64_t nr = 0;
    bbf_pkgreg_commit_req q;
    if (!r) return;
    q = req(h->rev);
    if (h->mode == 1 || h->mode == 2) {        /* R1 fence set (mode 2: and R3/R4: the fence is already gone at P2) */
        q.fence_set_id = "pkg.race"; q.fence_set_version = "1.0.0"; q.fence_txid = "rm-race";
        q.journal_put_txid = "rm-race"; q.journal_put_entry = "{\"state\":\"removing:fenced\"}";
        if (bbf_pkgreg_commit(r, &q, &nr, &e) == BBF_OK) h->rev = nr;
        if (h->mode == 2) {
            q = req(h->rev); q.journal_put_txid = "rm-race"; q.journal_put_entry = "{\"state\":\"removing:committed\"}";
            if (bbf_pkgreg_commit(r, &q, &nr, &e) == BBF_OK) h->rev = nr;
            q = req(h->rev); q.journal_retire_txid = "rm-race"; q.fence_clear_id = "pkg.race"; q.fence_clear_version = "1.0.0";
            if (bbf_pkgreg_commit(r, &q, &nr, &e) == BBF_OK) h->rev = nr;
        }
    }
    bbf_pkgreg_close(r);
    if (h->mode == 3) {   /* packages.db restored in between (incarnation changes) */
        char b[BB_STG_PATH_MAX];
        bb_stg_join(b, sizeof b, h->root, "hook-backup.db");
        bb_stg_remove(b);
        r = bbf_pkgreg_open(h->root, NULL, &e);
        if (r) { bbf_pkgreg_backup(r, b, &e); bbf_pkgreg_close(r); }
        bbf_pkgreg_restore(h->root, b, &e);
    }
}

static int count_ref(stg_env *v, const char *pkg, const char *ver, int *n) {
    bbf_error e;
    return bbf_store_package_referenced(&v->cfg, pkg, ver, n, &e);
}

static void test_pins(stg_env *v) {
    bbf_error e;
    char pk[BB_STG_PATH_MAX], ws[37], br[37], pin[37], p[BB_STG_PATH_MAX], *j;
    bbf_store *s;
    bbf_scope sc;
    bbf_pkgreg *r;
    int64_t nr = 0, rev = 0;
    int n = -1, rc;
    bbf_pkgreg_commit_req q;
    hook_ctx h;
    CHECK(bbf_store_create_workspace(&v->cfg, "pins \xd9\xbe\xdb\x8c\xd9\x86", ws, &e) == BBF_OK);   /* "pins پین" */
    s = bbf_store_open(&v->cfg, ws, &e);
    if (!s) { CHECK(0); return; }
    CHECK(bbf_brand_create(s, "B", "fa", br, &e) == BBF_OK);
    stg_scope(s, br, &sc);
    /* PR-20 unbound: fail closed */
    bb_stg_test_unbind_pkgreg();
    CHECK(bbf_pin_add(s, &sc, "brand", br, "pkg.a", "1.0.0", pin, &e) == BBF_E_UNAVAILABLE && pin[0] == 0);
    CHECK(stg_sql_int(s, "SELECT count(*) FROM package_pin") == 0);
    CHECK(bbf_pkgreg_bind_storage("", &e) == BBF_E_ARG);
    CHECK(stg_bind_registry(v, pk, sizeof pk) == BBF_OK);
    CHECK(bbf_pkgreg_bind_storage(pk, &e) == BBF_OK);                       /* same root again: fine */
    bb_stg_join(p, sizeof p, v->root, "elsewhere");
    CHECK(bbf_pkgreg_bind_storage(p, &e) == BBF_E_STATE);                   /* once at startup */
    /* PR-21 verified pin */
    CHECK(bbf_pin_add(s, &sc, "brand", br, "pkg.a", "1.0.0", pin, &e) == BBF_OK && pin[0]);
    j = bbf_pin_list_json(s, &sc, &e);
    CHECK(j && stg_contains(j, "\"state\":\"verified\"") && stg_contains(j, "\"fenced\":false") && stg_contains(j, "\"released_reason\":null"));
    bbf_free(j);
    CHECK(stg_sql_int(s, "SELECT count(*) FROM package_pin_state") == 0);
    /* PR-22 D11-3: inside an explicit transaction the pin would commit after P2: refused */
    CHECK(bbf_tx_begin(s, &e) == BBF_OK);
    CHECK(bbf_pin_add(s, &sc, "brand", br, "pkg.a", "1.0.1", pin, &e) == BBF_E_STATE);
    CHECK(bbf_tx_rollback(s) == BBF_OK);
    /* PR-23 D11-5 (storage side): a fenced version cannot be pinned */
    r = bbf_pkgreg_open(pk, NULL, &e);
    bbf_free(r ? bbf_pkgreg_get(r, &rev, &e) : NULL);
    q = req(rev); q.fence_set_id = "pkg.b"; q.fence_set_version = "2.0.0"; q.fence_txid = "rm-b";
    CHECK(r && bbf_pkgreg_commit(r, &q, &nr, &e) == BBF_OK);
    rev = nr;
    CHECK(bbf_pin_add(s, &sc, "brand", br, "pkg.b", "2.0.0", pin, &e) == BBF_E_STATE && pin[0] == 0);
    CHECK(stg_sql_int(s, "SELECT count(*) FROM package_pin WHERE package_id='pkg.b'") == 0);
    CHECK(bbf_pin_add(s, &sc, "brand", br, "pkg.b", "2.0.1", pin, &e) == BBF_OK);   /* exact identity: other version fine */
    q = req(rev); q.fence_clear_id = "pkg.b"; q.fence_clear_version = "2.0.0";   /* removal reverted (R2e) */
    CHECK(r && bbf_pkgreg_commit(r, &q, &nr, &e) == BBF_OK);
    /* PR-24 D11-2 adversarial interleavings between P1 and P2 (test hook): fence set; full removal so the fence is
     * already retired at P2; packages.db restored. Each: the pin is released with a reason, the call fails. */
    bbf_pkgreg_close(r);
    {
        static const char *const why[4] = { "", "fenced", "fence_changed", "fence_changed" };
        int mode;
        for (mode = 1; mode <= 3; mode++) {
            r = bbf_pkgreg_open(pk, NULL, &e);
            bbf_free(r ? bbf_pkgreg_get(r, &rev, &e) : NULL);
            bbf_pkgreg_close(r);
            memset(&h, 0, sizeof h);
            bbf_strlcpy(h.root, pk, sizeof h.root);
            h.mode = mode;
            h.rev = rev;
            bb_stg_test_set_pin_hook(pin_hook, &h);
            rc = bbf_pin_add(s, &sc, "brand", br, "pkg.race", "1.0.0", pin, &e);
            bb_stg_test_set_pin_hook(NULL, NULL);
            CHECK(rc == BBF_E_STATE && pin[0] == 0);
            if (rc != BBF_E_STATE) printf("interleaving mode %d -> %s (%s)\n", mode, bbf_status_name(rc), e.message);
            {
                char sql[256];
                snprintf(sql, sizeof sql, "SELECT count(*) FROM package_pin p JOIN package_pin_state ps ON ps.pin_id=p.id WHERE p.package_id='pkg.race'"
                                          " AND p.released_ms IS NOT NULL AND ps.state='released' AND ps.reason='%s'", why[mode]);
                CHECK(stg_sql_int(s, sql) >= 1);
            }
            CHECK(stg_sql_int(s, "SELECT count(*) FROM package_pin WHERE package_id='pkg.race' AND released_ms IS NULL") == 0);
            if (mode == 1) {   /* recover: clear the fence the hook left */
                r = bbf_pkgreg_open(pk, NULL, &e);
                bbf_free(r ? bbf_pkgreg_get(r, &rev, &e) : NULL);
                q = req(rev); q.fence_clear_id = "pkg.race"; q.fence_clear_version = "1.0.0"; q.journal_retire_txid = "rm-race";
                CHECK(r && bbf_pkgreg_commit(r, &q, &nr, &e) == BBF_OK);
                bbf_pkgreg_close(r);
            }
        }
        j = bbf_pin_list_json(s, &sc, &e);
        CHECK(j && stg_contains(j, "\"released_reason\":\"fenced\"") && stg_contains(j, "\"released_reason\":\"fence_changed\""));
        bbf_free(j);
        printf("pin_interleavings=checked (fence set, fence retired before P2, registry restored)\n");
    }
    /* CR-C-06 case (kept as an observation of the documented legacy guarantee, contract v1.3.0): a version removed COMPLETELY (R1..R4: fence set, then the
     * fence retired) before bbf_pin_add starts leaves no fence and an unchanged epoch across P0..P2, so the pin succeeds
     * although the version is gone. bbf_pin_add has no input naming the registry state the caller observed. */
    {
        r = bbf_pkgreg_open(pk, NULL, &e);
        bbf_free(r ? bbf_pkgreg_get(r, &rev, &e) : NULL);
        q = req(rev); q.fence_set_id = "pkg.gone"; q.fence_set_version = "1.0.0"; q.fence_txid = "rm-gone";
        q.doc = "{\"packages\":{\"pkg.gone\":{\"inactive\":\"1.0.0\"}}}";
        CHECK(r && bbf_pkgreg_commit(r, &q, &nr, &e) == BBF_OK);
        q = req(nr); q.fence_clear_id = "pkg.gone"; q.fence_clear_version = "1.0.0"; q.doc = "{\"packages\":{}}";
        CHECK(r && bbf_pkgreg_commit(r, &q, &nr, &e) == BBF_OK);
        bbf_pkgreg_close(r);
        rc = bbf_pin_add(s, &sc, "brand", br, "pkg.gone", "1.0.0", pin, &e);
        printf("OBSERVED CR-C-06 legacy bbf_pin_add: pin of a fully removed version -> %s (documented v1.3.0 guarantee: never proof of installation)\n", bbf_status_name(rc));
        if (rc == BBF_OK) CHECK(bbf_pin_release(s, &sc, pin, &e) == BBF_OK);
        /* CR-003 §7 C5 / S1: the verified path refuses it (here the set is not even VALID; test_storage_membership covers S1..S19) */
        CHECK(bbf_pin_add_verified(s, &sc, "brand", br, "pkg.gone", "1.0.0", pin, &e) == BBF_E_STATE && pin[0] == 0);
        CHECK(stg_sql_int(s, "SELECT count(*) FROM package_pin WHERE package_id='pkg.gone' AND released_ms IS NULL") == 0);
    }
    /* the registry cannot be read: fail closed */
    {
        bb_stg_lock lk;
        CHECK(bb_stg_lock_named(pk, "packages.lock", 1, &lk) == BBF_OK);   /* a restore holds it exclusively */
        rc = bbf_pin_add(s, &sc, "brand", br, "pkg.c", "1.0.0", pin, &e);
        CHECK(rc == BBF_E_BUSY && pin[0] == 0);
        bb_stg_lock_release(&lk);
        j = bbf_pin_list_json(s, &sc, &e);
        CHECK(j != NULL);
        bbf_free(j);
    }
    /* PR-25 D11-9: crash between P1 and P3 -> pending pin, listed "unverified", counted, removable */
    bbf_store_close(s);
    bb_stg_join(p, sizeof p, v->root, "pinws.txt");
    stg_write_text(p, ws);
    bb_stg_join(p, sizeof p, v->root, "pinbr.txt");
    stg_write_text(p, br);
    CHECK_EQ_INT(stg_child(g_self, "pincrash", v->root, "storage.pin.after_commit"), 77);
    s = bbf_store_open(&v->cfg, ws, &e);
    if (!s) { CHECK(0); return; }
    stg_scope(s, br, &sc);
    j = bbf_pin_list_json(s, &sc, &e);
    CHECK(j && stg_contains(j, "\"package_id\":\"pkg.crash\"") && stg_contains(j, "\"state\":\"unverified\""));
    bbf_free(j);
    CHECK(count_ref(v, "pkg.crash", "1.0.0", &n) == BBF_OK && n == 1);   /* counted: never collected under it */
    {
        char *id = stg_sql_text(s, "SELECT id FROM package_pin WHERE package_id='pkg.crash'");
        CHECK(id && bbf_pin_release(s, &sc, id, &e) == BBF_OK);
        bbf_free(id);
    }
    j = bbf_pin_list_json(s, &sc, &e);
    CHECK(j && stg_contains(j, "\"released_reason\":\"released_by_holder\""));
    bbf_free(j);
    CHECK(count_ref(v, "pkg.crash", "1.0.0", &n) == BBF_OK && n == 0);
    /* a pin whose version becomes fenced later is listed with "fenced":true (stale candidate), never released silently */
    r = bbf_pkgreg_open(pk, NULL, &e);
    bbf_free(r ? bbf_pkgreg_get(r, &rev, &e) : NULL);
    q = req(rev); q.fence_set_id = "pkg.a"; q.fence_set_version = "1.0.0"; q.fence_txid = "rm-a";
    CHECK(r && bbf_pkgreg_commit(r, &q, &nr, &e) == BBF_OK);
    bbf_pkgreg_close(r);
    j = bbf_pin_list_json(s, &sc, &e);
    CHECK(j && stg_contains(j, "\"package_id\":\"pkg.a\",\"version\":\"1.0.0\"") && stg_contains(j, "\"fenced\":true"));
    bbf_free(j);
    CHECK(count_ref(v, "pkg.a", "1.0.0", &n) == BBF_OK && n == 1);   /* R2 counts it: the remover reverts */
    printf("pin_stale_reporting=checked\n");

    /* PR-26 D11-6: a workspace restore brings back pins that never passed P2 against the current registry */
    {
        char b[BB_STG_PATH_MAX];
        bb_stg_join(b, sizeof b, v->backups, "ws-with-pin.db");
        CHECK(bbf_pin_add(s, &sc, "brand", br, "pkg.d", "3.0.0", pin, &e) == BBF_OK);
        CHECK(bbf_store_backup(s, b, &e) == BBF_OK);
        CHECK(bbf_pin_release(s, &sc, pin, &e) == BBF_OK);
        bbf_store_close(s);
        CHECK(bbf_store_restore(&v->cfg, ws, b, &e) == BBF_OK);
        s = bbf_store_open(&v->cfg, ws, &e);
        if (!s) { CHECK(0); return; }
        CHECK(stg_contains(bbf_store_open_report(s), "restored with the workspace"));
        j = bbf_pin_list_json(s, &sc, &e);
        CHECK(j && stg_contains(j, "\"package_id\":\"pkg.d\"") && stg_contains(j, "\"state\":\"restored\""));
        bbf_free(j);
        CHECK(count_ref(v, "pkg.d", "3.0.0", &n) == BBF_OK && n == 1);
        bbf_store_close(s);
        s = bbf_store_open(&v->cfg, ws, &e);   /* reconciled once: the marker is gone */
        CHECK(s && !stg_contains(bbf_store_open_report(s), "restored with the workspace"));
        bb_stg_ws_dir(&v->cfg, ws, b, sizeof b);
        bb_stg_join(b, sizeof b, b, "pins.reconcile");
        CHECK(bb_stg_exists(b) == 0);
        printf("pin_restore_reconcile=checked\n");
    }
    bbf_store_close(s);

    /* PR-27 D11-1: the workspace set is persistent; a known workspace that cannot be counted fails closed */
    {
        char ws2[37], d2[BB_STG_PATH_MAX], moved[BB_STG_PATH_MAX], mk[BB_STG_PATH_MAX];
        bb_stg_lock lk;
        CHECK(bbf_store_create_workspace(&v->cfg, "second", ws2, &e) == BBF_OK);
        bb_stg_join(mk, sizeof mk, v->user, "workspace-set");
        bb_stg_join(mk, sizeof mk, mk, ws2);
        CHECK(bb_stg_exists(mk) == 1);
        CHECK(count_ref(v, "pkg.a", "1.0.0", &n) == BBF_OK && n == 1);
        bb_stg_ws_dir(&v->cfg, ws2, d2, sizeof d2);
        CHECK(bb_stg_lock_acquire(d2, 1, &lk) == BBF_OK);          /* restore/downgrade in progress */
        CHECK(count_ref(v, "pkg.a", "1.0.0", &n) == BBF_E_BUSY);
        bb_stg_lock_release(&lk);
        bb_stg_join(moved, sizeof moved, v->root, "moved-away");
        CHECK(bb_stg_rename(d2, moved) == BBF_OK);                   /* the directory disappears */
        rc = count_ref(v, "pkg.a", "1.0.0", &n);
        CHECK(rc == BBF_E_NOT_FOUND);
        CHECK(bb_stg_rename(moved, d2) == BBF_OK);
        CHECK(count_ref(v, "pkg.a", "1.0.0", &n) == BBF_OK && n == 1);
        printf("workspace_set_fail_closed=checked\n");
    }
}

int main(int argc, char **argv) {
    stg_env v;
    bbf_error e;
    g_self = stg_arg(argc, argv, 0) ? stg_arg(argc, argv, 0) : argv[0];
    if (argc == 3 && !strcmp(argv[1], "commit")) return child_commit(stg_arg(argc, argv, 2));
    if (argc == 3 && !strcmp(argv[1], "cas")) return child_cas(stg_arg(argc, argv, 2));
    if (argc == 3 && !strcmp(argv[1], "hold")) return child_hold(stg_arg(argc, argv, 2));
    if (argc == 3 && !strcmp(argv[1], "pincrash")) return child_pincrash(stg_arg(argc, argv, 2));
    bbf_platform_init(&e);
    stg_env_init(&v, "pkgreg a"); test_basics(&v); stg_rmtree(v.root);
    stg_env_init(&v, "pkgreg b"); test_crash(&v); stg_rmtree(v.root);
    stg_env_init(&v, "pkgreg c"); test_concurrency(&v); stg_rmtree(v.root);
    stg_env_init(&v, "pkgreg d"); test_disk_full(&v); stg_rmtree(v.root);
    stg_env_init(&v, "pkgreg e"); test_legacy(&v); stg_rmtree(v.root);
    stg_env_init(&v, "pkgreg f"); test_refusals(&v); stg_rmtree(v.root);
    stg_env_init(&v, "pkgreg g"); test_backup_restore(&v); stg_rmtree(v.root);
    stg_env_init(&v, "pkgreg h"); test_pins(&v); stg_rmtree(v.root);
    return CHECK_DONE("test_storage_pkgreg");
}
