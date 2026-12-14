/* Contract v1.3.0 (PH02-CR-003 r2) storage adoption: installed-version membership in packages.db (bbf_pkgreg.h),
 * bbf_pin_add_verified (bbf_storage_ext.h), the storage-owned scenarios S1..S19 and the D11 conditions they touch.
 * Owner: C-STORAGE. Every root contains Persian text and spaces.
 *
 *   MB-01 new registry INVALID; commit_ex validation, CAS, abi; add/remove/duplicate/absent; mark_valid; fresh reads
 *   MB-02 invariant "a member is never fenced" (R1 together, fence_set of a member refused, add of a fenced pair refused:
 *         D11-5); removal protocol R1 -> R2e re-add (S15) and R1..R4 stays absent (S5); reset INVALID; ordering
 *   MB-03 append-only membership + fence history with commit revs; membership_json shape and order
 *   MB-04 schema increment (CR3-01): v1.2.0 schema-2 registry migrated only after a verified pre-migration backup
 *         named with its source schema; failed backup -> nothing migrated; crash inside migration 3 -> still schema 2;
 *         newer schema refused byte-for-byte unchanged (INCOMPATIBLE); step checksum mismatch refused (S17 INVALID)
 *   MB-05 restore -> INVALID (members kept, S8), older backup restored -> migrated INVALID; legacy import INVALID (S17)
 *   MB-06 crash inside bbf_pkgreg_commit_ex: all-or-nothing (S14)
 *   MB-10 verified pins: unbound/locked (S16), INVALID (S8), never installed (S2), removed before (S1, legacy observation
 *         kept), fence retired (S5), reinstall (S6), explicit transaction (D11-3), "installed" key (historical, CR3-03),
 *         reference counting of verified pins (S4), binding copy/idempotency/STATE
 *   MB-11 V1..V2 interleavings (S3 R1, S7 reinstall, S9 restore, S12 event on another version, membership reset,
 *         registry unreadable): released with a distinct reason, never a false pass
 *   MB-12 crash after V1 (S13): pending, "unverified", "installed":false, counted, releasable
 *   MB-13 concurrent verified pins of one version from two processes (S11)
 *   MB-14 workspace restore brings verified pins back as "restored", counted (S18, D11-6)
 *   MB-15 downgrade / foreign writer (S19): a schema-2 writer removes a version; re-migration leaves it a non-member
 * Children: "vpin <root> <n>", "vcrash <root>", "commitcrash <root>", "open <root>". */
#include "stg_test_util.h"
#include "bbf_check.h"
#include "bbf/bbf_pkgreg.h"
#include <stdlib.h>
#include <string.h>

static const char *g_self;

/* the v1.2.0 packages.db (schema 2) exactly as C's accepted implementation created it (bb_stg_pkgreg.c @ 494667c) */
static const char *const SCHEMA2 =
    "CREATE TABLE pkgreg_meta(k TEXT PRIMARY KEY, v TEXT NOT NULL) STRICT;"
    "CREATE TABLE pkgreg_doc(id INTEGER PRIMARY KEY CHECK(id = 1), body TEXT NOT NULL CHECK(json_valid(body) AND"
    "  json_type(body) = 'object'), rev INTEGER NOT NULL CHECK(rev >= 1), updated_ms INTEGER NOT NULL) STRICT;"
    "CREATE TABLE pkgreg_journal(seq INTEGER PRIMARY KEY AUTOINCREMENT, txid TEXT NOT NULL UNIQUE CHECK(length(txid)"
    "  BETWEEN 1 AND 64 AND txid NOT GLOB '*[^A-Za-z0-9._-]*'), entry TEXT NOT NULL CHECK(json_valid(entry) AND"
    "  json_type(entry) = 'object'), updated_ms INTEGER NOT NULL);"
    "PRAGMA user_version = 1;"
    "CREATE TABLE pkgreg_fence(package_id TEXT NOT NULL CHECK(length(package_id) BETWEEN 1 AND 128 AND"
    "  package_id NOT GLOB '*[^a-z0-9._-]*'), version TEXT NOT NULL CHECK(length(version) BETWEEN 1 AND 64),"
    "  txid TEXT NOT NULL CHECK(length(txid) BETWEEN 1 AND 64 AND txid NOT GLOB '*[^A-Za-z0-9._-]*'),"
    "  created_ms INTEGER NOT NULL, PRIMARY KEY(package_id, version)) STRICT;"
    "CREATE TABLE pkgreg_fence_event(seq INTEGER PRIMARY KEY AUTOINCREMENT, package_id TEXT NOT NULL, version TEXT NOT NULL,"
    "  txid TEXT NOT NULL, kind TEXT NOT NULL CHECK(kind IN ('set','clear')), rev INTEGER NOT NULL, ms INTEGER NOT NULL);"
    "CREATE INDEX pkgreg_fence_event_pv ON pkgreg_fence_event(package_id, version, seq);"
    "CREATE TRIGGER pkgreg_fence_event_no_update BEFORE UPDATE ON pkgreg_fence_event BEGIN"
    "  SELECT RAISE(ABORT, 'immutable: fence history is append-only'); END;"
    "CREATE TRIGGER pkgreg_fence_event_no_delete BEFORE DELETE ON pkgreg_fence_event BEGIN"
    "  SELECT RAISE(ABORT, 'immutable: fence history is append-only'); END;"
    "PRAGMA user_version = 2;"
    "INSERT INTO pkgreg_meta VALUES('created_by','1.2.0');"
    "INSERT INTO pkgreg_meta VALUES('incarnation','00000000-0000-4000-8000-000000000002');"
    "INSERT INTO pkgreg_meta VALUES('legacy_checked','1');"
    "INSERT INTO pkgreg_doc VALUES(1,'{\"packages\":{\"pkg.old\":{\"installed\":[\"1.0.0\"]}}}',4,0);";

static bbf_pkgreg_commit_req req(int64_t rev) {
    bbf_pkgreg_commit_req q;
    memset(&q, 0, sizeof q);
    q.abi = 1; q.size = (uint32_t)sizeof q; q.expected_rev = rev;
    return q;
}
static bbf_pkgreg_installed_change chg(void) {
    bbf_pkgreg_installed_change m;
    memset(&m, 0, sizeof m);
    m.abi = 1; m.size = (uint32_t)sizeof m;
    return m;
}
static int64_t cur_rev(bbf_pkgreg *r) {
    bbf_error e;
    int64_t rev = -1;
    bbf_free(bbf_pkgreg_get(r, &rev, &e));
    return rev;
}
/* one commit_ex on a fresh handle of root (the way D commits) */
static int cx(const char *root, const bbf_pkgreg_commit_req *q0, const bbf_pkgreg_installed_change *m, bbf_error *e) {
    bbf_pkgreg *r = bbf_pkgreg_open(root, NULL, e);
    bbf_pkgreg_commit_req q;
    int64_t nr = 0;
    int rc;
    if (!r) return e->code ? e->code : BBF_E_INTERNAL;
    q = *q0;
    q.expected_rev = cur_rev(r);
    rc = bbf_pkgreg_commit_ex(r, &q, m, &nr, e);
    bbf_pkgreg_close(r);
    return rc;
}
static int install(const char *root, const char *id, const char *ver) {
    bbf_error e;
    bbf_pkgreg_commit_req q = req(0);
    bbf_pkgreg_installed_change m = chg();
    m.add_id = id; m.add_version = ver;
    return cx(root, &q, &m, &e);
}
static int mark_valid(const char *root) {
    bbf_error e;
    bbf_pkgreg_commit_req q = req(0);
    bbf_pkgreg_installed_change m = chg();
    m.mark_valid = 1;
    return cx(root, &q, &m, &e);
}
static int r1(const char *root, const char *id, const char *ver, const char *tx) {   /* fence_set + membership remove */
    bbf_error e;
    bbf_pkgreg_commit_req q = req(0);
    bbf_pkgreg_installed_change m = chg();
    q.fence_set_id = id; q.fence_set_version = ver; q.fence_txid = tx;
    q.journal_put_txid = tx; q.journal_put_entry = "{\"state\":\"removing:fenced\",\"was_member\":true}";
    m.remove_id = id; m.remove_version = ver;
    return cx(root, &q, &m, &e);
}
static int r2e(const char *root, const char *id, const char *ver, const char *tx) {   /* revert: fence clear + re-add */
    bbf_error e;
    bbf_pkgreg_commit_req q = req(0);
    bbf_pkgreg_installed_change m = chg();
    q.fence_clear_id = id; q.fence_clear_version = ver; q.journal_retire_txid = tx;
    m.add_id = id; m.add_version = ver;
    return cx(root, &q, &m, &e);
}
static int r3r4(const char *root, const char *id, const char *ver, const char *tx) {   /* committed, files gone, fence retired */
    bbf_error e;
    bbf_pkgreg_commit_req q = req(0);
    int rc;
    q.journal_put_txid = tx; q.journal_put_entry = "{\"state\":\"removing:committed\"}";
    rc = cx(root, &q, NULL, &e);
    if (rc) return rc;
    q = req(0); q.journal_retire_txid = tx; q.fence_clear_id = id; q.fence_clear_version = ver;
    return cx(root, &q, NULL, &e);
}
static int installed(const char *root, const char *id, const char *ver) {
    bbf_error e;
    bbf_pkgreg *r = bbf_pkgreg_open(root, NULL, &e);
    int v;
    if (!r) return -1000;
    v = bbf_pkgreg_installed(r, id, ver);
    bbf_pkgreg_close(r);
    return v;
}
static char *mjson(const char *root) {
    bbf_error e;
    bbf_pkgreg *r = bbf_pkgreg_open(root, NULL, &e);
    char *j = r ? bbf_pkgreg_membership_json(r, &e) : NULL;
    bbf_pkgreg_close(r);
    return j;
}
static long long raw_int(const char *db, const char *sql) {
    sqlite3 *d = NULL;
    sqlite3_stmt *st = NULL;
    long long v = -1;
    if (bb_stg_sqlite_open(db, &d, SQLITE_OPEN_READONLY, NULL) == SQLITE_OK && sqlite3_prepare_v2(d, sql, -1, &st, NULL) == SQLITE_OK &&
        sqlite3_step(st) == SQLITE_ROW) v = sqlite3_column_int64(st, 0);
    sqlite3_finalize(st);
    sqlite3_close(d);
    return v;
}
static int raw_exec(const char *db, const char *sql) {
    sqlite3 *d = NULL;
    int rc = bb_stg_sqlite_open(db, &d, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, NULL);
    if (rc == SQLITE_OK) rc = sqlite3_exec(d, sql, NULL, NULL, NULL);
    sqlite3_close(d);
    return rc;
}
typedef struct find_ctx { const char *prefix; char name[300]; int n; } find_ctx;
static void find_cb(const char *name, int is_dir, void *u) {
    find_ctx *f = (find_ctx *)u;
    if (!is_dir && !strncmp(name, f->prefix, strlen(f->prefix))) { f->n++; bbf_strlcpy(f->name, name, sizeof f->name); }
}
static int count_prefix(const char *dir, const char *prefix, char *last, size_t cap) {
    find_ctx f;
    memset(&f, 0, sizeof f);
    f.prefix = prefix;
    bb_stg_list_dir(dir, find_cb, &f);
    if (last && f.n) bb_stg_join(last, cap, dir, f.name);
    return f.n;
}
static int make_schema2(const char *dir) {
    char db[BB_STG_PATH_MAX];
    bb_stg_mkdirs(dir);
    char w[BB_STG_PATH_MAX + 8];
    bb_stg_join(db, sizeof db, dir, "packages.db");
    bb_stg_remove(db);
    snprintf(w, sizeof w, "%s-wal", db); bb_stg_remove(w);
    snprintf(w, sizeof w, "%s-shm", db); bb_stg_remove(w);
    return raw_exec(db, SCHEMA2) == SQLITE_OK && raw_exec(db, "PRAGMA journal_mode=WAL") == SQLITE_OK ? BBF_OK : BBF_E_DB;
}
static int sub(const stg_env *v, const char *name, char *out, size_t cap) { return bb_stg_join(out, cap, v->root, name); }

/* ---------------------------------------------------------------- children */
static int read_line(const char *root, const char *file, char *out, size_t cap) {
    char p[BB_STG_PATH_MAX], *d = NULL;
    size_t n = 0;
    bb_stg_join(p, sizeof p, root, file);
    if (bb_stg_read_file(p, &d, &n, 0) != BBF_OK) return 0;
    bbf_strlcpy(out, d, cap);
    bbf_free(d);
    return 1;
}
static int child_vpin(const char *root, const char *idx) {   /* 15 verified pins in its own workspace */
    bbf_error e;
    stg_env v;
    char ws[40], br[40], f[32], pin[37];
    bbf_store *s;
    bbf_scope sc;
    int i, ok = 0;
    if (!root || !idx) return 9;
    stg_env_reuse(&v, root);
    if (stg_bind_registry(&v, NULL, 0) != BBF_OK) return 3;
    snprintf(f, sizeof f, "ws%s.txt", idx);
    if (!read_line(root, f, ws, sizeof ws)) return 4;
    snprintf(f, sizeof f, "br%s.txt", idx);
    if (!read_line(root, f, br, sizeof br)) return 4;
    s = bbf_store_open(&v.cfg, ws, &e);
    if (!s) return 5;
    stg_scope(s, br, &sc);
    for (i = 0; i < 15; i++) {
        int rc = bbf_pin_add_verified(s, &sc, "brand", br, "pkg.many", "1.0.0", pin, &e);
        if (rc == BBF_OK) ok++;
        else if (rc != BBF_E_BUSY) { bbf_store_close(s); return 6; }
    }
    bbf_store_close(s);
    return ok == 15 ? 0 : 7;
}
static int child_vcrash(const char *root) {   /* bbf_pin_add_verified dies after V1, before V2 */
    bbf_error e;
    stg_env v;
    char ws[40], br[40], pin[37];
    bbf_store *s;
    bbf_scope sc;
    if (!root) return 9;
    stg_env_reuse(&v, root);
    if (stg_bind_registry(&v, NULL, 0) != BBF_OK) return 3;
    if (!read_line(root, "ws0.txt", ws, sizeof ws) || !read_line(root, "br0.txt", br, sizeof br)) return 4;
    s = bbf_store_open(&v.cfg, ws, &e);
    if (!s) return 5;
    stg_scope(s, br, &sc);
    bbf_pin_add_verified(s, &sc, "brand", br, "pkg.v", "1.0.0", pin, &e);
    bbf_store_close(s);
    return 0;
}
static int child_commitcrash(const char *root) {   /* dies inside commit_ex: doc + journal + fence + membership */
    bbf_error e;
    char dir[BB_STG_PATH_MAX];
    bbf_pkgreg_commit_req q = req(0);
    bbf_pkgreg_installed_change m = chg();
    if (!root) return 9;
    bb_stg_join(dir, sizeof dir, root, "crash packages");
    q.doc = "{\"crashed\":true}";
    q.fence_set_id = "pkg.c"; q.fence_set_version = "1.0.0"; q.fence_txid = "tx-c";
    q.journal_put_txid = "tx-c"; q.journal_put_entry = "{\"state\":\"removing:fenced\"}";
    m.remove_id = "pkg.c"; m.remove_version = "1.0.0";
    m.add_id = "pkg.d"; m.add_version = "2.0.0";
    cx(dir, &q, &m, &e);
    return 0;
}
static int child_open(const char *root) {   /* opens (migrates) "mig packages"; the crash point may fire inside */
    bbf_error e;
    char dir[BB_STG_PATH_MAX];
    bbf_pkgreg *r;
    if (!root) return 9;
    bb_stg_join(dir, sizeof dir, root, "mig packages");
    r = bbf_pkgreg_open(dir, NULL, &e);
    if (!r) return 3;
    bbf_pkgreg_close(r);
    return 0;
}

/* ---------------------------------------------------------------- registry */
static void test_membership(stg_env *v) {
    bbf_error e;
    char pk[BB_STG_PATH_MAX], *j;
    bbf_pkgreg *r, *r2;
    bbf_pkgreg_commit_req q;
    bbf_pkgreg_installed_change m;
    int64_t nr = 0;
    sub(v, "\xd8\xb9\xd8\xb6\xd9\x88\xdb\x8c\xd8\xaa membership", pk, sizeof pk);   /* "عضویت membership" */
    /* MB-01 */
    r = bbf_pkgreg_open(pk, NULL, &e);
    if (!r) { CHECK(0); return; }
    r2 = bbf_pkgreg_open(pk, NULL, &e);   /* a second, long-lived handle: its reads must be fresh */
    CHECK(r2 != NULL);
    CHECK_EQ_INT(bbf_pkgreg_installed(r, "pkg.a", "1.0.0"), BBF_E_STATE);              /* new db: INVALID */
    CHECK(bbf_pkgreg_installed(r, "Pkg.A", "1.0.0") == BBF_E_ARG && bbf_pkgreg_installed(r, "pkg.a", "1.0") == BBF_E_ARG &&
          bbf_pkgreg_installed(NULL, "pkg.a", "1.0.0") == BBF_E_ARG);
    j = bbf_pkgreg_membership_json(r, &e);
    CHECK(j && !strcmp(j, "{\"valid\":false,\"rev\":0,\"installed\":[]}"));
    bbf_free(j);
    q = req(0); m = chg(); m.abi = 2;
    CHECK(bbf_pkgreg_commit_ex(r, &q, &m, &nr, &e) == BBF_E_INCOMPATIBLE);
    m = chg(); m.size = 8;
    CHECK(bbf_pkgreg_commit_ex(r, &q, &m, &nr, &e) == BBF_E_INCOMPATIBLE);
    m = chg(); m.add_id = "pkg.a"; m.add_version = "v1";
    CHECK(bbf_pkgreg_commit_ex(r, &q, &m, &nr, &e) == BBF_E_ARG);
    m = chg(); m.add_id = "pkg a"; m.add_version = "1.0.0";
    CHECK(bbf_pkgreg_commit_ex(r, &q, &m, &nr, &e) == BBF_E_ARG);
    m = chg(); m.add_id = "pkg.a"; m.add_version = "1.0.0";
    q = req(5);
    CHECK(bbf_pkgreg_commit_ex(r, &q, &m, &nr, &e) == BBF_E_CONFLICT);                 /* CAS first */
    q = req(0); q.doc = "{\"packages\":{\"pkg.a\":{\"installed\":[\"1.0.0\"]}}}";
    CHECK(bbf_pkgreg_commit_ex(r, &q, &m, &nr, &e) == BBF_OK && nr == 1);              /* install + add, one commit */
    CHECK_EQ_INT(bbf_pkgreg_installed(r2, "pkg.a", "1.0.0"), BBF_E_STATE);             /* still INVALID */
    q = req(1);
    CHECK(bbf_pkgreg_commit_ex(r, &q, &m, &nr, &e) == BBF_E_CONFLICT && cur_rev(r) == 1);   /* duplicate: nothing changed */
    m = chg(); m.remove_id = "pkg.zz"; m.remove_version = "1.0.0";
    CHECK(bbf_pkgreg_commit_ex(r, &q, &m, &nr, &e) == BBF_E_NOT_FOUND && cur_rev(r) == 1);
    m = chg(); m.mark_valid = 1;
    CHECK(bbf_pkgreg_commit_ex(r, &q, &m, &nr, &e) == BBF_OK && nr == 2);
    CHECK_EQ_INT(bbf_pkgreg_installed(r2, "pkg.a", "1.0.0"), 1);                       /* fresh read on the other handle */
    CHECK_EQ_INT(bbf_pkgreg_installed(r2, "pkg.a", "1.0.1"), 0);
    CHECK_EQ_INT(bbf_pkgreg_installed(r2, "pkg.b", "1.0.0"), 0);
    q = req(2);
    CHECK(bbf_pkgreg_commit_ex(r, &q, NULL, &nr, &e) == BBF_OK && nr == 3);            /* m == NULL is bbf_pkgreg_commit */
    q = req(3);
    CHECK(bbf_pkgreg_commit(r, &q, &nr, &e) == BBF_OK && nr == 4);
    printf("membership_basics=checked\n");

    /* MB-02 invariant + removal protocol */
    q = req(4); q.fence_set_id = "pkg.a"; q.fence_set_version = "1.0.0"; q.fence_txid = "rm-a";
    CHECK(bbf_pkgreg_commit(r, &q, &nr, &e) == BBF_E_STATE && cur_rev(r) == 4);        /* member would be fenced */
    j = bbf_pkgreg_fences_json(r, &e);
    CHECK(j && !strcmp(j, "[]"));
    bbf_free(j);
    q = req(4); q.fence_set_id = "pkg.b"; q.fence_set_version = "1.0.0"; q.fence_txid = "rm-b";
    CHECK(bbf_pkgreg_commit(r, &q, &nr, &e) == BBF_OK);                                /* non-member fence: fine */
    q = req(nr); m = chg(); m.add_id = "pkg.b"; m.add_version = "1.0.0";
    CHECK(bbf_pkgreg_commit_ex(r, &q, &m, &nr, &e) == BBF_E_STATE);                    /* D11-5: add of a fenced pair */
    q = req(cur_rev(r)); q.fence_clear_id = "pkg.b"; q.fence_clear_version = "1.0.0";
    CHECK(bbf_pkgreg_commit_ex(r, &q, &m, &nr, &e) == BBF_OK);                         /* clear applied before add */
    CHECK_EQ_INT(bbf_pkgreg_installed(r2, "pkg.b", "1.0.0"), 1);
    q = req(cur_rev(r)); m = chg(); m.add_id = "pkg.c"; m.add_version = "1.0.0";
    q.fence_set_id = "pkg.c"; q.fence_set_version = "1.0.0"; q.fence_txid = "rm-c";
    CHECK(bbf_pkgreg_commit_ex(r, &q, &m, &nr, &e) == BBF_E_STATE);                    /* add then set: invariant */
    CHECK_EQ_INT(r1(pk, "pkg.a", "1.0.0", "rm-a"), BBF_OK);                            /* R1 */
    CHECK_EQ_INT(bbf_pkgreg_installed(r2, "pkg.a", "1.0.0"), 0);
    CHECK_EQ_INT(bbf_pkgreg_fenced(r2, "pkg.a", "1.0.0"), 1);
    CHECK_EQ_INT(r2e(pk, "pkg.a", "1.0.0", "rm-a"), BBF_OK);                           /* R2e: S15 removing:fenced */
    CHECK_EQ_INT(bbf_pkgreg_installed(r2, "pkg.a", "1.0.0"), 1);
    CHECK_EQ_INT(r1(pk, "pkg.a", "1.0.0", "rm-a2"), BBF_OK);
    CHECK_EQ_INT(r3r4(pk, "pkg.a", "1.0.0", "rm-a2"), BBF_OK);                        /* S15 removing:committed, R4 */
    CHECK_EQ_INT(bbf_pkgreg_installed(r2, "pkg.a", "1.0.0"), 0);                       /* S5: retired fence, still absent */
    CHECK_EQ_INT(bbf_pkgreg_fenced(r2, "pkg.a", "1.0.0"), 0);
    q = req(cur_rev(r)); m = chg(); m.reset = 1; m.add_id = "pkg.x"; m.add_version = "9.0.0";
    CHECK(bbf_pkgreg_commit_ex(r, &q, &m, &nr, &e) == BBF_OK);                         /* reset first, add after it */
    CHECK_EQ_INT(bbf_pkgreg_installed(r2, "pkg.x", "9.0.0"), BBF_E_STATE);             /* reset -> INVALID */
    j = mjson(pk);
    CHECK(j && stg_contains(j, "\"valid\":false") && stg_contains(j, "\"package_id\":\"pkg.x\"") && !stg_contains(j, "pkg.b"));
    bbf_free(j);
    q = req(cur_rev(r)); m = chg(); m.reset = 1; m.add_id = "pkg.b"; m.add_version = "1.0.0"; m.mark_valid = 1;
    CHECK(bbf_pkgreg_commit_ex(r, &q, &m, &nr, &e) == BBF_OK);                         /* mark_valid last */
    CHECK_EQ_INT(bbf_pkgreg_installed(r2, "pkg.b", "1.0.0"), 1);
    CHECK_EQ_INT(bbf_pkgreg_installed(r2, "pkg.x", "9.0.0"), 0);
    printf("membership_invariant=checked\n");

    /* MB-03 history and JSON */
    CHECK(install(pk, "pkg.a", "2.0.0") == BBF_OK && install(pk, "pkg.a", "10.0.0") == BBF_OK);
    j = mjson(pk);
    CHECK(j && stg_contains(j, "\"valid\":true") && strstr(j, "\"version\":\"10.0.0\"") && strstr(j, "\"version\":\"2.0.0\"") &&
          strstr(j, "\"version\":\"10.0.0\"") < strstr(j, "\"version\":\"2.0.0\"") && strstr(j, "\"version\":\"2.0.0\"") < strstr(j, "pkg.b") &&
          stg_contains(j, "\"since_rev\":"));
    bbf_free(j);
    bbf_pkgreg_close(r2);
    bbf_pkgreg_close(r);
    {
        char db[BB_STG_PATH_MAX];
        bb_stg_join(db, sizeof db, pk, "packages.db");
        CHECK(raw_exec(db, "UPDATE pkgreg_member_event SET kind='add'") != SQLITE_OK);
        CHECK(raw_exec(db, "DELETE FROM pkgreg_member_event") != SQLITE_OK);
        CHECK(raw_int(db, "SELECT count(*) FROM pkgreg_member_event WHERE kind='remove' AND package_id='pkg.a' AND version='1.0.0'") == 2);
        CHECK(raw_int(db, "SELECT count(*) FROM pkgreg_member_event e JOIN pkgreg_fence_event f ON f.rev=e.rev AND f.package_id=e.package_id"
                          " WHERE e.kind='remove' AND f.kind='set'") == 2);   /* R1: one commit rev for both events */
        CHECK(raw_int(db, "SELECT count(*) FROM pkgreg_migration") == 3);
    }
    printf("membership_history=checked\n");
}

static void test_schema(stg_env *v) {
    bbf_error e;
    char d[BB_STG_PATH_MAX], db[BB_STG_PATH_MAX], bk[BB_STG_PATH_MAX], sha0[65], sha1[65];
    bbf_pkgreg_info info;
    bbf_pkgreg *r;
    /* MB-04a migration with a verified pre-migration backup */
    sub(v, "mig packages", d, sizeof d);
    bb_stg_join(db, sizeof db, d, "packages.db");
    CHECK(make_schema2(d) == BBF_OK);
    bb_stg_test_pkgreg_fail_premigration_backup(1);
    r = bbf_pkgreg_open(d, &info, &e);
    bb_stg_test_pkgreg_fail_premigration_backup(0);
    CHECK(r == NULL && stg_contains(e.message, "pre-migration backup"));
    CHECK(raw_int(db, "PRAGMA user_version") == 2 && count_prefix(d, "packages.db.pre-migration-", NULL, 0) == 0);
    CHECK_EQ_INT(stg_child(g_self, "open", v->root, "storage.pkgreg.migrate3.before_commit"), 77);   /* crash inside step 3 */
    CHECK(raw_int(db, "PRAGMA user_version") == 2);
    CHECK(count_prefix(d, "packages.db.pre-migration-s2-", bk, sizeof bk) == 1 && raw_int(bk, "PRAGMA user_version") == 2);
    r = bbf_pkgreg_open(d, &info, &e);
    CHECK(r && info.schema_version == 3 && info.rev == 4 && stg_contains(info.report, "2 -> 3") && stg_contains(info.report, "pre-migration backup of schema 2") &&
          stg_contains(info.report, "membership INVALID"));
    CHECK(r && bbf_pkgreg_installed(r, "pkg.old", "1.0.0") == BBF_E_STATE);           /* S17: migrated set INVALID */
    bbf_pkgreg_close(r);
    CHECK(count_prefix(d, "packages.db.pre-migration-s2-", bk, sizeof bk) == 2);
    CHECK(raw_int(bk, "PRAGMA user_version") == 2 && raw_int(bk, "SELECT rev FROM pkgreg_doc") == 4 && raw_int(bk, "PRAGMA quick_check") != -1);
    CHECK(raw_int(db, "SELECT count(*) FROM pkgreg_member_event WHERE kind='invalid' AND note='migrated'") == 1);
    r = bbf_pkgreg_open(d, &info, &e);                                                 /* re-open: nothing to migrate */
    CHECK(r && !stg_contains(info.report, "pre-migration") && count_prefix(d, "packages.db.pre-migration-", NULL, 0) == 2);
    bbf_pkgreg_close(r);
    printf("registry_schema_increment=checked (verified pre-migration backup, crash, refused without backup)\n");
    /* MB-04b checksum mismatch refused */
    CHECK(raw_exec(db, "UPDATE pkgreg_migration SET checksum='0000000000000000000000000000000000000000000000000000000000000000' WHERE version=2") == SQLITE_OK);
    r = bbf_pkgreg_open(d, &info, &e);
    CHECK(r == NULL && e.code == BBF_E_FORMAT);
    /* MB-04c newer schema: refused, the file untouched byte for byte */
    sub(v, "newer packages", d, sizeof d);
    CHECK(make_schema2(d) == BBF_OK);
    bb_stg_join(db, sizeof db, d, "packages.db");
    CHECK(raw_exec(db, "PRAGMA journal_mode=DELETE; PRAGMA user_version=4;") == SQLITE_OK);
    CHECK(bb_stg_sha256_file(db, sha0, NULL) == BBF_OK);
    r = bbf_pkgreg_open(d, &info, &e);
    CHECK(r == NULL && e.code == BBF_E_INCOMPATIBLE && info.schema_version == 0);
    CHECK(bb_stg_sha256_file(db, sha1, NULL) == BBF_OK && !strcmp(sha0, sha1));
    {
        char w[BB_STG_PATH_MAX + 8];
        snprintf(w, sizeof w, "%s-wal", db);
        CHECK(bb_stg_exists(w) == 0 && count_prefix(d, "packages.db.pre-", NULL, 0) == 0);
    }
    printf("registry_newer_schema_refused=checked\n");
}

static void test_restore_import(stg_env *v) {
    bbf_error e;
    char pk[BB_STG_PATH_MAX], b[BB_STG_PATH_MAX], d2[BB_STG_PATH_MAX], b2[BB_STG_PATH_MAX], db[BB_STG_PATH_MAX], *j;
    bbf_pkgreg *r;
    sub(v, "restore packages", pk, sizeof pk);
    CHECK(install(pk, "pkg.r", "1.0.0") == BBF_OK && mark_valid(pk) == BBF_OK && installed(pk, "pkg.r", "1.0.0") == 1);
    sub(v, "reg-backup.db", b, sizeof b);
    r = bbf_pkgreg_open(pk, NULL, &e);
    CHECK(r && bbf_pkgreg_backup(r, b, &e) == BBF_OK);
    bbf_pkgreg_close(r);
    CHECK(bbf_pkgreg_restore(pk, b, &e) == BBF_OK);
    CHECK_EQ_INT(installed(pk, "pkg.r", "1.0.0"), BBF_E_STATE);                        /* S8 */
    j = mjson(pk);
    CHECK(j && stg_contains(j, "\"valid\":false") && stg_contains(j, "\"package_id\":\"pkg.r\""));   /* kept for D's check */
    bbf_free(j);
    CHECK(mark_valid(pk) == BBF_OK && installed(pk, "pkg.r", "1.0.0") == 1);
    /* an older (schema 2) backup restored: migrated with the set INVALID, the backup file untouched */
    sub(v, "old src packages", d2, sizeof d2);
    CHECK(make_schema2(d2) == BBF_OK);
    bb_stg_join(b2, sizeof b2, d2, "packages.db");
    CHECK(raw_exec(b2, "PRAGMA wal_checkpoint(TRUNCATE); PRAGMA journal_mode=DELETE;") == SQLITE_OK);
    CHECK(bbf_pkgreg_restore(pk, b2, &e) == BBF_OK);
    CHECK(raw_int(b2, "PRAGMA user_version") == 2);
    r = bbf_pkgreg_open(pk, NULL, &e);
    CHECK(r && bbf_pkgreg_installed(r, "pkg.r", "1.0.0") == BBF_E_STATE);
    j = r ? bbf_pkgreg_membership_json(r, &e) : NULL;
    CHECK(j && stg_contains(j, "\"valid\":false") && stg_contains(j, "\"installed\":[]"));
    bbf_free(j);
    bbf_pkgreg_close(r);
    printf("registry_restore_membership_invalid=checked\n");
    /* S17 legacy import */
    sub(v, "legacy packages", pk, sizeof pk);
    bb_stg_mkdirs(pk);
    bb_stg_join(b, sizeof b, pk, "registry.json");
    CHECK(stg_write_text(b, "{\"packages\":{\"pkg.l\":{\"installed\":[\"1.0.0\"]}}}") == BBF_OK);
    CHECK_EQ_INT(installed(pk, "pkg.l", "1.0.0"), BBF_E_STATE);
    bb_stg_join(db, sizeof db, pk, "packages.db");
    CHECK(raw_int(db, "SELECT count(*) FROM pkgreg_member_event WHERE kind='invalid' AND note='legacy_import'") == 1);
    CHECK(raw_int(db, "SELECT count(*) FROM pkgreg_member") == 0);
    printf("registry_legacy_import_membership_invalid=checked\n");
}

static void test_commit_crash(stg_env *v) {
    char d[BB_STG_PATH_MAX], db[BB_STG_PATH_MAX], *j;
    bb_stg_join(d, sizeof d, v->root, "crash packages");
    bb_stg_join(db, sizeof db, d, "packages.db");
    CHECK(install(d, "pkg.c", "1.0.0") == BBF_OK && mark_valid(d) == BBF_OK);
    CHECK_EQ_INT(stg_child(g_self, "commitcrash", v->root, "storage.pkgreg.commit.before_commit"), 77);
    CHECK(raw_int(db, "SELECT rev FROM pkgreg_doc") == 2);
    CHECK(raw_int(db, "SELECT count(*) FROM pkgreg_journal") == 0 && raw_int(db, "SELECT count(*) FROM pkgreg_fence") == 0);
    CHECK(raw_int(db, "SELECT count(*) FROM pkgreg_member_event WHERE package_id='pkg.d'") == 0);
    j = mjson(d);
    CHECK(j && stg_contains(j, "\"valid\":true") && stg_contains(j, "pkg.c") && !stg_contains(j, "pkg.d"));
    bbf_free(j);
    CHECK_EQ_INT(stg_child(g_self, "commitcrash", v->root, NULL), 0);                  /* without the crash: all of it */
    CHECK(raw_int(db, "SELECT count(*) FROM pkgreg_fence WHERE package_id='pkg.c'") == 1 && installed(d, "pkg.d", "2.0.0") == 1 &&
          installed(d, "pkg.c", "1.0.0") == 0);
    printf("membership_commit_crash=checked\n");
}

/* ---------------------------------------------------------------- verified pins */
typedef struct vh { char root[BB_STG_PATH_MAX]; int mode; bb_stg_lock lk; } vh;
static void vhook(void *u) {   /* between V1 (pin committed) and V2 (fresh registry read) */
    vh *h = (vh *)u;
    bbf_error e;
    switch (h->mode) {
    case 1: r1(h->root, "pkg.v", "1.0.0", "rm-hook"); break;                          /* S3: R1 */
    case 2: {                                                                          /* S7: removed and reinstalled */
        bbf_pkgreg_commit_req q = req(0);
        bbf_pkgreg_installed_change m = chg();
        m.remove_id = "pkg.v"; m.remove_version = "1.0.0";
        cx(h->root, &q, &m, &e);
        install(h->root, "pkg.v", "1.0.0");
        break;
    }
    case 3: {                                                                          /* S9: packages.db restored */
        char b[BB_STG_PATH_MAX];
        bbf_pkgreg *r = bbf_pkgreg_open(h->root, NULL, &e);
        bb_stg_join(b, sizeof b, h->root, "hook.db");
        bb_stg_remove(b);
        if (r) { bbf_pkgreg_backup(r, b, &e); bbf_pkgreg_close(r); }
        bbf_pkgreg_restore(h->root, b, &e);
        break;
    }
    case 4: install(h->root, "pkg.other", "3.0.0"); break;                             /* S12: event on ANOTHER version */
    case 5: {                                                                          /* membership reset (D divergence) */
        bbf_pkgreg_commit_req q = req(0);
        bbf_pkgreg_installed_change m = chg();
        m.reset = 1;
        cx(h->root, &q, &m, &e);
        break;
    }
    case 6: bb_stg_lock_named(h->root, "packages.lock", 1, &h->lk); break;            /* a restore holds the registry */
    case 7: {                                                                          /* fence event on another version */
        bbf_pkgreg_commit_req q = req(0);
        q.fence_set_id = "pkg.zzz"; q.fence_set_version = "1.0.0"; q.fence_txid = "zzz";
        cx(h->root, &q, NULL, &e);
        break;
    }
    default: break;
    }
}

static int count_ref(stg_env *v, const char *pkg, const char *ver, int *n) {
    bbf_error e;
    return bbf_store_package_referenced(&v->cfg, pkg, ver, n, &e);
}
static long long pins_of(bbf_store *s, const char *pkg) {
    char sql[160];
    snprintf(sql, sizeof sql, "SELECT count(*) FROM package_pin WHERE package_id='%s'", pkg);
    return stg_sql_int(s, sql);
}

static void test_verified(stg_env *v) {
    bbf_error e;
    char pk[BB_STG_PATH_MAX], ws[37], ws1[37], br[37], br1[37], pin[37], pin2[37], p[BB_STG_PATH_MAX], *j;
    bbf_store *s;
    bbf_scope sc;
    int n = -1, rc, mode;
    vh h;
    CHECK(bbf_store_create_workspace(&v->cfg, "verified \xd8\xaa\xd8\xa3\xdb\x8c\xdb\x8c\xd8\xaf", ws, &e) == BBF_OK);   /* "تأیید" */
    s = bbf_store_open(&v->cfg, ws, &e);
    if (!s) { CHECK(0); return; }
    CHECK(bbf_store_schema_version(s) >= 4);
    CHECK(bbf_brand_create(s, "B", "fa", br, &e) == BBF_OK);
    stg_scope(s, br, &sc);
    /* S16 unbound: fail closed, nothing written */
    bb_stg_test_unbind_pkgreg();
    CHECK(bbf_pin_add_verified(s, &sc, "brand", br, "pkg.v", "1.0.0", pin, &e) == BBF_E_UNAVAILABLE && pin[0] == 0 && pins_of(s, "pkg.v") == 0);
    /* binding: path copied, idempotent, other path STATE */
    {
        char buf[BB_STG_PATH_MAX];
        CHECK(stg_bind_registry(v, pk, sizeof pk) == BBF_OK);
        bbf_strlcpy(buf, pk, sizeof buf);
        bb_stg_test_unbind_pkgreg();
        CHECK(bbf_pkgreg_bind_storage(buf, &e) == BBF_OK);
        memset(buf, 'x', sizeof buf - 1);                                              /* caller buffer reused */
        buf[sizeof buf - 1] = 0;
        CHECK(bbf_pkgreg_bind_storage(pk, &e) == BBF_OK);                              /* same path: OK */
        sub(v, "other packages", p, sizeof p);
        CHECK(bbf_pkgreg_bind_storage(p, &e) == BBF_E_STATE);
        printf("registry_binding=checked (copied, idempotent, other path STATE)\n");
    }
    /* S8 INVALID set: refused at V0, nothing written */
    CHECK(install(pk, "pkg.v", "1.0.0") == BBF_OK);
    rc = bbf_pin_add_verified(s, &sc, "brand", br, "pkg.v", "1.0.0", pin, &e);
    CHECK(rc == BBF_E_STATE && pin[0] == 0 && pins_of(s, "pkg.v") == 0 && stg_contains(e.message, "INVALID"));
    CHECK(mark_valid(pk) == BBF_OK);
    /* S2 never installed */
    CHECK(bbf_pin_add_verified(s, &sc, "brand", br, "pkg.never", "1.0.0", pin, &e) == BBF_E_STATE && pins_of(s, "pkg.never") == 0);
    CHECK(bbf_pin_add_verified(s, &sc, "brand", br, "pkg.v", "1.0.1", pin, &e) == BBF_E_STATE);   /* exact identity */
    CHECK(bbf_pin_add_verified(s, &sc, "brand", br, "pkg.v", "1.0", pin, &e) == BBF_E_ARG);
    CHECK(bbf_pin_add_verified(s, &sc, "brand", "not-a-brand", "pkg.v", "1.0.0", pin, &e) != BBF_OK);
    /* V4 success: verified, installed true; legacy pin installed false */
    CHECK(bbf_pin_add_verified(s, &sc, "brand", br, "pkg.v", "1.0.0", pin, &e) == BBF_OK && pin[0]);
    CHECK(bbf_pin_add(s, &sc, "brand", br, "pkg.v", "1.0.0", pin2, &e) == BBF_OK);
    j = bbf_pin_list_json(s, &sc, &e);
    {
        /* each pin's own object (list order is created_ms, id: two pins made in the same millisecond may come either way) */
        char *a = j ? strstr(j, pin) : NULL, *b = j ? strstr(j, pin2) : NULL, *ea = a ? strchr(a, '}') : NULL, *eb = b ? strchr(b, '}') : NULL;
        char *av = a ? strstr(a, "\"state\":\"verified\"") : NULL, *ai = a ? strstr(a, "\"installed\":true") : NULL;
        char *bi = b ? strstr(b, "\"installed\":false") : NULL;
        CHECK(a && b && ea && eb && av && av < ea && ai && ai < ea && bi && bi < eb);
    }
    bbf_free(j);
    CHECK(stg_sql_int(s, "SELECT count(*) FROM package_pin_installed") == 1 && stg_sql_int(s, "SELECT count(*) FROM package_pin_state") == 0);
    CHECK(stg_sql_exec(s, "DELETE FROM package_pin_installed") != SQLITE_OK);           /* historical: immutable */
    /* S4 the verified pin is counted: a removal's R2 reverts */
    CHECK(count_ref(v, "pkg.v", "1.0.0", &n) == BBF_OK && n == 2);
    CHECK(bbf_pin_release(s, &sc, pin2, &e) == BBF_OK);
    /* D11-3 explicit transaction */
    CHECK(bbf_tx_begin(s, &e) == BBF_OK);
    CHECK(bbf_pin_add_verified(s, &sc, "brand", br, "pkg.v", "1.0.0", pin2, &e) == BBF_E_STATE && pin2[0] == 0);
    CHECK(bbf_tx_rollback(s) == BBF_OK);
    /* registry locked by a restore: BUSY, nothing written */
    {
        bb_stg_lock lk;
        long long before = pins_of(s, "pkg.v");
        CHECK(bb_stg_lock_named(pk, "packages.lock", 1, &lk) == BBF_OK);
        CHECK(bbf_pin_add_verified(s, &sc, "brand", br, "pkg.v", "1.0.0", pin2, &e) == BBF_E_BUSY && pins_of(s, "pkg.v") == before);
        bb_stg_lock_release(&lk);
    }
    /* S1 removed completely (R1..R4) before the call; S5 fence retired; legacy guarantee observation kept */
    CHECK(install(pk, "pkg.gone", "1.0.0") == BBF_OK);
    CHECK(r1(pk, "pkg.gone", "1.0.0", "rm-g") == BBF_OK && r3r4(pk, "pkg.gone", "1.0.0", "rm-g") == BBF_OK);
    CHECK(bbf_pin_add_verified(s, &sc, "brand", br, "pkg.gone", "1.0.0", pin2, &e) == BBF_E_STATE && pin2[0] == 0 && pins_of(s, "pkg.gone") == 0);
    rc = bbf_pin_add(s, &sc, "brand", br, "pkg.gone", "1.0.0", pin2, &e);
    printf("OBSERVED legacy bbf_pin_add of a fully removed version -> %s (documented v1.3.0 guarantee: never proof of installation)\n", bbf_status_name(rc));
    if (rc == BBF_OK) {
        j = bbf_pin_list_json(s, &sc, &e);
        CHECK(j && strstr(j, pin2) && strstr(strstr(j, pin2), "\"installed\":false"));
        bbf_free(j);
        CHECK(bbf_pin_release(s, &sc, pin2, &e) == BBF_OK);
    }
    /* S6 reinstall after R4 */
    CHECK(install(pk, "pkg.gone", "1.0.0") == BBF_OK);
    CHECK(bbf_pin_add_verified(s, &sc, "brand", br, "pkg.gone", "1.0.0", pin2, &e) == BBF_OK);
    printf("verified_pin_refusals=checked (S1 S2 S5 S6 S8 S16 D11-3)\n");

    /* MB-11 interleavings V1..V2 */
    {
        static const char *const why[8] = { "", "fenced", "registry_changed", "registry_changed", "registry_changed", "membership_invalid",
                                            "registry_unreadable", "registry_changed" };
        for (mode = 1; mode <= 7; mode++) {
            char sql[300];
            if (installed(pk, "pkg.v", "1.0.0") != 1) {   /* restore the precondition */
                bbf_pkgreg_commit_req q = req(0);
                bbf_pkgreg_installed_change m = chg();
                bbf_error e2;
                bbf_pkgreg *r = bbf_pkgreg_open(pk, NULL, &e2);
                char *f = r ? bbf_pkgreg_fences_json(r, &e2) : NULL;
                bbf_pkgreg_close(r);
                if (f && stg_contains(f, "rm-hook")) r2e(pk, "pkg.v", "1.0.0", "rm-hook");
                bbf_free(f);
                if (installed(pk, "pkg.v", "1.0.0") != 1) {
                    m.reset = 1; m.add_id = "pkg.v"; m.add_version = "1.0.0"; m.mark_valid = 1;
                    cx(pk, &q, &m, &e2);
                }
            }
            CHECK(installed(pk, "pkg.v", "1.0.0") == 1);
            memset(&h, 0, sizeof h);
            bbf_strlcpy(h.root, pk, sizeof h.root);
            h.mode = mode;
            bb_stg_test_set_pin_hook(vhook, &h);
            rc = bbf_pin_add_verified(s, &sc, "brand", br, "pkg.v", "1.0.0", pin2, &e);
            bb_stg_test_set_pin_hook(NULL, NULL);
            if (mode == 6) { bb_stg_lock_release(&h.lk); CHECK(rc == BBF_E_BUSY || rc == BBF_E_UNAVAILABLE); }
            else CHECK(rc == BBF_E_STATE);
            CHECK(pin2[0] == 0);
            snprintf(sql, sizeof sql, "SELECT count(*) FROM package_pin p JOIN package_pin_state ps ON ps.pin_id=p.id WHERE p.package_id='pkg.v'"
                                      " AND p.released_ms IS NOT NULL AND ps.state='released' AND ps.reason='%s'", why[mode]);
            if (stg_sql_int(s, sql) < 1) { printf("interleaving %d: no pin released with %s (%s: %s)\n", mode, why[mode], bbf_status_name(rc), e.message); CHECK(0); }
        }
        CHECK(stg_sql_int(s, "SELECT count(*) FROM package_pin p LEFT JOIN package_pin_installed pi ON pi.pin_id=p.id WHERE p.package_id='pkg.v'"
                             " AND p.released_ms IS NOT NULL AND pi.pin_id IS NOT NULL") == 0);   /* never a false pass */
        j = bbf_pin_list_json(s, &sc, &e);
        CHECK(j && stg_contains(j, "\"released_reason\":\"registry_changed\"") && stg_contains(j, "\"released_reason\":\"membership_invalid\"") &&
              stg_contains(j, "\"released_reason\":\"registry_unreadable\"") && stg_contains(j, "\"released_reason\":\"fenced\""));
        bbf_free(j);
        printf("verified_pin_interleavings=checked (S3 R1, S7 reinstall, S9 restore, S12 other-version events, reset, unreadable)\n");
    }
    bbf_store_close(s);

    /* MB-12 S13 crash after V1 */
    {
        bbf_pkgreg_commit_req q = req(0);
        bbf_pkgreg_installed_change m = chg();
        m.reset = 1; m.add_id = "pkg.v"; m.add_version = "1.0.0"; m.mark_valid = 1;
        CHECK(cx(pk, &q, &m, &e) == BBF_OK);
    }
    sub(v, "ws0.txt", p, sizeof p); stg_write_text(p, ws);
    sub(v, "br0.txt", p, sizeof p); stg_write_text(p, br);
    CHECK_EQ_INT(stg_child(g_self, "vcrash", v->root, "storage.pinv.after_commit"), 77);
    s = bbf_store_open(&v->cfg, ws, &e);
    if (!s) { CHECK(0); return; }
    stg_scope(s, br, &sc);
    {
        char *id = stg_sql_text(s, "SELECT p.id FROM package_pin p JOIN package_pin_state ps ON ps.pin_id=p.id WHERE ps.state='pending'");
        j = bbf_pin_list_json(s, &sc, &e);
        CHECK(id && j && strstr(j, id) && stg_contains(strstr(j, id), "\"state\":\"unverified\"") && strstr(strstr(j, id), "\"installed\":false"));
        bbf_free(j);
        CHECK(count_ref(v, "pkg.v", "1.0.0", &n) == BBF_OK && n >= 2);                  /* counted */
        CHECK(id && bbf_pin_release(s, &sc, id, &e) == BBF_OK);
        bbf_free(id);
    }
    printf("verified_pin_crash_unverified=checked\n");

    /* MB-14 S18 workspace restore brings verified pins back */
    {
        char b[BB_STG_PATH_MAX];
        sub(v, "ws-verified.db", b, sizeof b);
        CHECK(bbf_pin_add_verified(s, &sc, "brand", br, "pkg.v", "1.0.0", pin, &e) == BBF_OK);
        CHECK(bbf_store_backup(s, b, &e) == BBF_OK);
        CHECK(bbf_pin_release(s, &sc, pin, &e) == BBF_OK);
        bbf_store_close(s);
        CHECK(bbf_store_restore(&v->cfg, ws, b, &e) == BBF_OK);
        s = bbf_store_open(&v->cfg, ws, &e);
        if (!s) { CHECK(0); return; }
        j = bbf_pin_list_json(s, &sc, &e);
        CHECK(j && strstr(j, pin) && stg_contains(strstr(j, pin), "\"state\":\"restored\"") && stg_contains(strstr(j, pin), "\"released_ms\":null"));
        bbf_free(j);
        CHECK(stg_sql_int(s, "SELECT count(*) FROM package_pin_state WHERE state='restored'") >= 1);
        printf("verified_pin_workspace_restore=checked\n");
    }
    bbf_store_close(s);

    /* MB-13 S11 two processes pin the same version concurrently */
    {
        intptr_t c0, c1;
        CHECK(bbf_store_create_workspace(&v->cfg, "many 1", ws1, &e) == BBF_OK);
        s = bbf_store_open(&v->cfg, ws1, &e);
        if (!s) { CHECK(0); return; }
        CHECK(bbf_brand_create(s, "B1", "en", br1, &e) == BBF_OK);
        bbf_store_close(s);
        CHECK(install(pk, "pkg.many", "1.0.0") == BBF_OK);
        sub(v, "ws1.txt", p, sizeof p); stg_write_text(p, ws1);
        sub(v, "br1.txt", p, sizeof p); stg_write_text(p, br1);
        c0 = stg_spawn(g_self, "vpin0", v->root);
        c1 = stg_spawn(g_self, "vpin1", v->root);
        CHECK_EQ_INT(stg_wait(c0), 0);
        CHECK_EQ_INT(stg_wait(c1), 0);
        CHECK(count_ref(v, "pkg.many", "1.0.0", &n) == BBF_OK && n == 30);
        printf("verified_pin_concurrent=checked (2 processes x 15)\n");
    }
}

/* ---------------------------------------------------------------- S19 downgrade / foreign writer */
static void test_downgrade(stg_env *v) {
    bbf_error e;
    char pk[BB_STG_PATH_MAX], db[BB_STG_PATH_MAX], bk[BB_STG_PATH_MAX], ws[37], br[37], pin[37];
    bbf_store *s;
    bbf_scope sc;
    int rc;
    CHECK(stg_bind_registry(v, pk, sizeof pk) == BBF_OK);
    bb_stg_join(db, sizeof db, pk, "packages.db");
    /* the v1.2.0 registry the older build used: pkg.old 1.0.0 installed */
    CHECK(make_schema2(pk) == BBF_OK);
    CHECK(installed(pk, "pkg.old", "1.0.0") == BBF_E_STATE);                           /* first v1.3.0 open: migrated INVALID */
    CHECK(count_prefix(pk, "packages.db.pre-migration-s2-", bk, sizeof bk) == 1);
    CHECK(install(pk, "pkg.old", "1.0.0") == BBF_OK && mark_valid(pk) == BBF_OK);      /* D adoption: verified, valid */
    CHECK(bbf_store_create_workspace(&v->cfg, "downgrade", ws, &e) == BBF_OK);
    s = bbf_store_open(&v->cfg, ws, &e);
    if (!s) { CHECK(0); return; }
    CHECK(bbf_brand_create(s, "B", "fa", br, &e) == BBF_OK);
    stg_scope(s, br, &sc);
    CHECK(bbf_pin_add_verified(s, &sc, "brand", br, "pkg.old", "1.0.0", pin, &e) == BBF_OK);
    CHECK(bbf_pin_release(s, &sc, pin, &e) == BBF_OK);
    /* rollback: the compatible pre-update registry (the pre-migration backup) is restored for the older build */
    CHECK(bbf_pkgreg_restore(pk, bk, &e) == BBF_OK);
    /* ... but an older build cannot use a schema-3 file: emulate the older build's own registry file instead */
    CHECK(make_schema2(pk) == BBF_OK);
    /* the older (schema 2) writer removes pkg.old 1.0.0: fence set, document, fence retired, no membership maintained */
    CHECK(raw_exec(db, "BEGIN;"
                       "INSERT INTO pkgreg_fence VALUES('pkg.old','1.0.0','old-rm',0);"
                       "INSERT INTO pkgreg_fence_event(package_id,version,txid,kind,rev,ms) VALUES('pkg.old','1.0.0','old-rm','set',5,0);"
                       "UPDATE pkgreg_doc SET body='{\"packages\":{}}', rev=6;"
                       "DELETE FROM pkgreg_fence;"
                       "INSERT INTO pkgreg_fence_event(package_id,version,txid,kind,rev,ms) VALUES('pkg.old','1.0.0','old-rm','clear',6,0);"
                       "COMMIT;") == SQLITE_OK);
    /* the next v1.3.0 open re-migrates INVALID: the verified pin is refused, never hidden behind stale membership */
    rc = bbf_pin_add_verified(s, &sc, "brand", br, "pkg.old", "1.0.0", pin, &e);
    CHECK(rc == BBF_E_STATE && pin[0] == 0);                                            /* still schema 2: INVALID */
    CHECK(installed(pk, "pkg.old", "1.0.0") == BBF_E_STATE);                           /* migrated now, INVALID */
    CHECK(raw_int(db, "PRAGMA user_version") == 3 && raw_int(db, "SELECT count(*) FROM pkgreg_member") == 0);
    CHECK(bbf_pin_add_verified(s, &sc, "brand", br, "pkg.old", "1.0.0", pin, &e) == BBF_E_STATE);
    CHECK(mark_valid(pk) == BBF_OK);                                                   /* D re-verified: pkg.old not installed */
    rc = bbf_pin_add_verified(s, &sc, "brand", br, "pkg.old", "1.0.0", pin, &e);
    CHECK(rc == BBF_E_STATE && pin[0] == 0 && stg_contains(e.message, "not installed"));
    CHECK(stg_sql_int(s, "SELECT count(*) FROM package_pin WHERE package_id='pkg.old' AND released_ms IS NULL") == 0);
    bbf_store_close(s);
    printf("registry_downgrade_s19=checked\n");
}

int main(int argc, char **argv) {
    stg_env v;
    bbf_error e;
    g_self = stg_arg(argc, argv, 0) ? stg_arg(argc, argv, 0) : argv[0];
    if (argc == 3 && !strcmp(argv[1], "vpin0")) return child_vpin(stg_arg(argc, argv, 2), "0");
    if (argc == 3 && !strcmp(argv[1], "vpin1")) return child_vpin(stg_arg(argc, argv, 2), "1");
    if (argc == 3 && !strcmp(argv[1], "vcrash")) return child_vcrash(stg_arg(argc, argv, 2));
    if (argc == 3 && !strcmp(argv[1], "commitcrash")) return child_commitcrash(stg_arg(argc, argv, 2));
    if (argc == 3 && !strcmp(argv[1], "open")) return child_open(stg_arg(argc, argv, 2));
    bbf_platform_init(&e);
    stg_env_init(&v, "membership a"); test_membership(&v); stg_rmtree(v.root);
    stg_env_init(&v, "membership b"); test_schema(&v); stg_rmtree(v.root);
    stg_env_init(&v, "membership c"); test_restore_import(&v); stg_rmtree(v.root);
    stg_env_init(&v, "membership d"); test_commit_crash(&v); stg_rmtree(v.root);
    stg_env_init(&v, "membership e"); test_verified(&v); stg_rmtree(v.root);
    stg_env_init(&v, "membership f"); test_downgrade(&v); stg_rmtree(v.root);
    return CHECK_DONE("test_storage_membership");
}
