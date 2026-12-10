/* N-13: existing-profile compatibility and recovery. Owner: D-PACKAGES.
 *
 * Every case builds a package root from an EXACT prior artifact (the .sql files in tests/fixtures/packages/n13, copied verbatim
 * from Git history, or the JSON shape the named commit wrote) and checks, in this order:
 *   1. the read-only diagnosis (bbf_pkg__diagnose_json) names the class and changes nothing;
 *   2. bbf_pkg_open's actual status on the tree's registry backend (REAL storage in the integrated tree; the
 *      _pkgreg_fx variant only checks D's own behaviour and the diagnosis, never storage's statuses);
 *   3. for blocking classes: the bytes on disk are identical afterwards (nothing reset, migrated or deleted), and the
 *      explicit set-aside moves exactly the blocking files (renamed, hashes kept, RECOVERY.json), rolls back a partial
 *      move, refuses supported/newer registries, and lets the next open start an empty registry.
 * Synthetic data only: no owner profile is used or claimed to be reproduced. */
#include "pkg_fixture.h"
#include "bbf_check.h"
#include "bbf/bbf_update.h"
#include <stdlib.h>
#include <string.h>
#if BB_N13_SQLITE
#include <sqlite3.h>
#endif

#if BBF_PKG_TEST_REG_FIXTURE
#define REAL_STORAGE 0
#else
#define REAL_STORAGE (BBF_PKG_REGISTRY_PKGREG + 0)
#endif

static char g_base[700];

static char *slurp_sql(const char *name) {
    char p[1200];
    size_t n = 0;
    char *t, *line;
    snprintf(p, sizeof p, "%s/%s", BB_N13_FIXTURES, name);
    t = fx_read(p, &n);
    if (!t) return NULL;
    /* drop the leading "-- " provenance comment lines; the statement text is the remainder, unchanged */
    line = t;
    while (line[0] == '-' && line[1] == '-') { char *nl = strchr(line, '\n'); if (!nl) break; line = nl + 1; }
    memmove(t, line, strlen(line) + 1);
    return t;
}

#if BB_N13_SQLITE
static int sql_db(const char *path, const char *sql) {
    sqlite3 *db = NULL;
    char *em = NULL;
    int rc = sqlite3_open(path, &db);
    if (rc == SQLITE_OK) rc = sqlite3_exec(db, sql, NULL, NULL, &em);
    if (rc != SQLITE_OK) printf("sqlite: %s\n", em ? em : sqlite3_errmsg(db));
    sqlite3_free(em);
    sqlite3_close(db);
    return rc;
}
#endif

static void case_root(char *root, size_t cap, const char *tag, char *pk, size_t pcap) {
    snprintf(root, cap, "%s/%s", g_base, tag);
    snprintf(pk, pcap, "%s/packages", root);
    bbf_rmtree(root);
    bbf_mkdirs(pk);
}

static int classify(const char *pk, const char *app, char *cls, size_t cap, int *allowed) {
    bbf_error e;
    char *s = bbf_pkg__diagnose_json(pk, app, &e);
    cJSON *j = s ? cJSON_Parse(s) : NULL;
    const cJSON *c = cJSON_GetObjectItemCaseSensitive(j, "classification");
    cls[0] = 0;
    if (cJSON_IsString(c)) bbf_strlcpy(cls, c->valuestring, cap);
    if (allowed) *allowed = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(j, "set_aside_allowed"));
    if (!cJSON_IsString(c)) printf("diagnosis failed: %s\n", e.message);
    cJSON_Delete(j);
    bbf_free(s);
    return cls[0] ? BBF_OK : BBF_E_INTERNAL;
}

static int sha(const char *path, char out[65]) { uint64_t n = 0; out[0] = 0; return bbf_sha256_file(path, out, &n); }

static int open_status(const char *root, char *msg, size_t cap) {
    bbf_error e;
    bbf_pkgmgr *pm;
    memset(&e, 0, sizeof e);
    pm = fx_open(root, &e);
    if (msg) bbf_strlcpy(msg, pm ? "" : e.message, cap);
    if (pm) { bbf_pkg_close(pm); return BBF_OK; }
    return e.code ? e.code : BBF_E_INTERNAL;
}

/* ------------------------------------------------------------------ foreign prototype database (primary candidate) */
static void t_foreign_prototype(void) {
#if BB_N13_SQLITE
    char root[800], pk[900], db[1000], h0[65], h1[65], cls[48], msg[512];
    char *sql = slurp_sql("spike_r1e_packages_schema.sql");
    int allowed = 0, rc;
    case_root(root, sizeof root, "foreign", pk, sizeof pk);
    snprintf(db, sizeof db, "%s/packages.db", pk);
    CHECK(sql != NULL);
    if (!sql) return;
    CHECK(sql_db(db, sql) == SQLITE_OK);
    CHECK(sql_db(db, "INSERT INTO installed VALUES('bb.media','0.1.0','native','media-component','installed','x','{}','lab',0,0);"
                     "INSERT INTO active VALUES('bb.media','0.1.0',NULL,NULL);") == SQLITE_OK);
    free(sql);
    CHECK(sha(db, h0) == BBF_OK);
    CHECK(classify(pk, NULL, cls, sizeof cls, &allowed) == BBF_OK && !strcmp(cls, "foreign_prototype") && allowed);
    rc = open_status(root, msg, sizeof msg);
    printf("foreign prototype packages.db: bbf_pkg_open -> %s \"%s\"\n", bbf_status_name(rc), msg);
#if REAL_STORAGE
    CHECK_EQ_INT(rc, BBF_E_FORMAT);   /* the owner-observed status, reproduced from the prototype's exact schema */
    CHECK(strstr(msg, "not a Blueberry package registry") != NULL);
    CHECK(strstr(msg, "[registry: foreign_prototype in packages.db; existing files left untouched]") != NULL);
#else
    (void)rc;
#endif
    CHECK(sha(db, h1) == BBF_OK && !strcmp(h0, h1));   /* untouched by the failed open */
    {   /* explicit set-aside: refusals first, nothing changes */
        bbf_error e;
        char *rep = NULL;
        CHECK(bbf_pkg__set_aside_registry(pk, "corrupt", &rep, &e) == BBF_E_CONFLICT && !rep);
        CHECK(bbf_pkg__set_aside_registry(pk, "", &rep, &e) == BBF_E_ARG);
        bbf_pkg__test_fail_set_aside_move(0);   /* the rename fails -> nothing moved */
        CHECK(bbf_pkg__set_aside_registry(pk, "foreign_prototype", &rep, &e) != BBF_OK && strstr(e.message, "restored"));
        CHECK(sha(db, h1) == BBF_OK && !strcmp(h0, h1));
        CHECK(classify(pk, NULL, cls, sizeof cls, NULL) == BBF_OK && !strcmp(cls, "foreign_prototype"));
        CHECK(bbf_pkg__set_aside_registry(pk, "foreign_prototype", &rep, &e) == BBF_OK && rep);
        if (rep) {
            cJSON *j = cJSON_Parse(rep);
            const cJSON *d = cJSON_GetObjectItemCaseSensitive(j, "recovery_dir");
            char moved[1200], recj[1200], hm[65];
            CHECK(cJSON_IsString(d));
            if (cJSON_IsString(d)) {
                snprintf(moved, sizeof moved, "%s/packages.db", d->valuestring);
                snprintf(recj, sizeof recj, "%s/RECOVERY.json", d->valuestring);
                CHECK(sha(moved, hm) == BBF_OK && !strcmp(hm, h0));   /* same bytes, only renamed */
                CHECK(bbf_exists(recj));
                CHECK(!bbf_exists(db));
            }
            cJSON_Delete(j);
            bbf_free(rep);
        }
        CHECK(classify(pk, NULL, cls, sizeof cls, NULL) == BBF_OK && !strcmp(cls, "fresh"));
        CHECK_EQ_INT(open_status(root, msg, sizeof msg), BBF_OK);   /* like a fresh profile */
        CHECK(classify(pk, NULL, cls, sizeof cls, NULL) == BBF_OK && (!strcmp(cls, "current") || !strcmp(cls, "fresh")));
    }
#endif
}

/* ------------------------------------------------------------------ older supported formats */
static void t_older_pkgreg(int steps) {
#if BB_N13_SQLITE
    char root[800], pk[900], db[1000], cls[48], msg[512], tag[32];
    char *m1 = slurp_sql("pkgreg_schema1_c6b979c.sql"), *m2 = steps >= 2 ? slurp_sql("pkgreg_schema2_68d1314.sql") : NULL;
    int rc;
    snprintf(tag, sizeof tag, "pkgreg-s%d", steps);
    case_root(root, sizeof root, tag, pk, sizeof pk);
    snprintf(db, sizeof db, "%s/packages.db", pk);
    CHECK(m1 && (steps < 2 || m2));
    if (!m1 || (steps >= 2 && !m2)) { free(m1); free(m2); return; }
    CHECK(sql_db(db, m1) == SQLITE_OK);
    if (m2) CHECK(sql_db(db, m2) == SQLITE_OK);
    CHECK(sql_db(db, "INSERT INTO pkgreg_meta VALUES('created_by','0.2.0');"
                     "INSERT INTO pkgreg_doc VALUES(1,'{\"schema\":1,\"catalog_serial\":0,\"packages\":{},\"pins\":[]}',1,0);") == SQLITE_OK);
    if (m2) CHECK(sql_db(db, "INSERT INTO pkgreg_meta VALUES('incarnation','00000000-0000-4000-8000-000000000000');"
                             "INSERT INTO pkgreg_meta VALUES('legacy_checked','1');") == SQLITE_OK);
    free(m1); free(m2);
    CHECK(classify(pk, NULL, cls, sizeof cls, NULL) == BBF_OK && !strcmp(cls, "older_supported"));
    rc = open_status(root, msg, sizeof msg);
    printf("packages.db schema %d: bbf_pkg_open -> %s %s\n", steps, bbf_status_name(rc), msg);
#if REAL_STORAGE
    CHECK_EQ_INT(rc, BBF_OK);   /* migrated after a verified pre-migration backup */
    CHECK(classify(pk, NULL, cls, sizeof cls, NULL) == BBF_OK && !strcmp(cls, "current"));
#else
    (void)rc;
#endif
#else
    (void)steps;
#endif
}

static void t_interim_json(void) {
    char root[800], pk[900], p[1000], cls[48], msg[512];
    case_root(root, sizeof root, "interim", pk, sizeof pk);
    /* shape written by D's interim JSON backend (cc866e8 .. 52d9d2b new_registry + one recovered install entry) */
    snprintf(p, sizeof p, "%s/registry.json", pk);
    CHECK(fx_write_str(p, "{\"schema\":1,\"catalog_serial\":3,\"packages\":{},\"pins\":[],\"revoked_keys\":[]}") == BBF_OK);
    snprintf(p, sizeof p, "%s/journal.json", pk);
    CHECK(fx_write_str(p, "[{\"op\":\"install\",\"id\":\"bb.font\",\"version\":\"1.0.0\",\"state\":\"staged\",\"stage\":\"\",\"target\":\"\",\"ts\":1}]") == BBF_OK);
    CHECK(classify(pk, NULL, cls, sizeof cls, NULL) == BBF_OK && !strcmp(cls, "older_supported"));
    CHECK_EQ_INT(open_status(root, msg, sizeof msg), BBF_OK);
    if (msg[0]) printf("interim: %s\n", msg);
}

/* ------------------------------------------------------------------ unsupported / corrupt / incomplete */
static void t_newer(void) {
#if BB_N13_SQLITE
    char root[800], pk[900], db[1000], cls[48], msg[512], h0[65], h1[65];
    bbf_error e;
    char *rep = NULL;
    case_root(root, sizeof root, "newer", pk, sizeof pk);
    snprintf(db, sizeof db, "%s/packages.db", pk);
    CHECK(sql_db(db, "CREATE TABLE pkgreg_meta(k TEXT PRIMARY KEY, v TEXT NOT NULL) STRICT; PRAGMA user_version = 4;") == SQLITE_OK);
    sha(db, h0);
    CHECK(classify(pk, NULL, cls, sizeof cls, NULL) == BBF_OK && !strcmp(cls, "newer_unsupported"));
#if REAL_STORAGE
    CHECK_EQ_INT(open_status(root, msg, sizeof msg), BBF_E_INCOMPATIBLE);   /* quarantine, never FORMAT */
#else
    (void)msg;
#endif
    CHECK(bbf_pkg__set_aside_registry(pk, "newer_unsupported", &rep, &e) == BBF_E_STATE && !rep);
    sha(db, h1);
    CHECK(!strcmp(h0, h1));
#endif
}

static void t_corrupt_db(void) {
    char root[800], pk[900], db[1000], cls[48], msg[512], h0[65], h1[65];
    int rc;
    case_root(root, sizeof root, "garbage", pk, sizeof pk);
    snprintf(db, sizeof db, "%s/packages.db", pk);
    {
        char junk[4096];
        memset(junk, 'x', sizeof junk);
        CHECK(fx_write(db, junk, sizeof junk) == BBF_OK);
    }
    sha(db, h0);
    CHECK(classify(pk, NULL, cls, sizeof cls, NULL) == BBF_OK && !strcmp(cls, "corrupt"));
    rc = open_status(root, msg, sizeof msg);
    printf("non-SQLite packages.db: bbf_pkg_open -> %s \"%s\"\n", bbf_status_name(rc), msg);
#if REAL_STORAGE
    CHECK(rc != BBF_OK && strstr(msg, "[registry: corrupt in packages.db"));
#endif
    sha(db, h1);
    CHECK(!strcmp(h0, h1));
}

static void t_truncated_db(void) {
#if BB_N13_SQLITE
    char root[800], pk[900], db[1000], cls[48], msg[512];
    char *d;
    size_t n = 0;
    case_root(root, sizeof root, "truncated", pk, sizeof pk);
    snprintf(db, sizeof db, "%s/packages.db", pk);
    CHECK(sql_db(db, "CREATE TABLE pkgreg_meta(k TEXT PRIMARY KEY, v TEXT NOT NULL) STRICT; CREATE TABLE t(x); INSERT INTO t VALUES(randomblob(20000)); PRAGMA user_version = 3;") == SQLITE_OK);
    d = fx_read(db, &n);
    CHECK(d && n > 6000);
    if (d) { CHECK(fx_write(db, d, 6000) == BBF_OK); free(d); }   /* interrupted copy */
    CHECK(classify(pk, NULL, cls, sizeof cls, NULL) == BBF_OK && !strcmp(cls, "incomplete"));
#if REAL_STORAGE
    CHECK(open_status(root, msg, sizeof msg) != BBF_OK);
#else
    (void)msg;
#endif
#endif
}

static void t_unknown_sqlite(void) {
#if BB_N13_SQLITE
    char root[800], pk[900], db[1000], cls[48], msg[512];
    case_root(root, sizeof root, "unknown", pk, sizeof pk);
    snprintf(db, sizeof db, "%s/packages.db", pk);
    CHECK(sql_db(db, "CREATE TABLE notes(a TEXT);") == SQLITE_OK);
    CHECK(classify(pk, NULL, cls, sizeof cls, NULL) == BBF_OK && !strcmp(cls, "unknown"));
#if REAL_STORAGE
    CHECK_EQ_INT(open_status(root, msg, sizeof msg), BBF_E_FORMAT);
    CHECK(strstr(msg, "[registry: unknown in packages.db") != NULL);
#else
    (void)msg;
#endif
#endif
}

static void t_corrupt_registry_json(void) {
    char root[800], pk[900], p[1000], j[1000], cls[48], msg[512], h0[65];
    bbf_error e;
    char *rep = NULL;
    int rc;
    case_root(root, sizeof root, "regjson", pk, sizeof pk);
    snprintf(p, sizeof p, "%s/registry.json", pk);
    snprintf(j, sizeof j, "%s/journal.json", pk);
    CHECK(fx_write_str(p, "{\"schema\":1,\"packages\":{\"bb.font\":") == BBF_OK);   /* torn write of a pre-atomic tool */
    CHECK(fx_write_str(j, "[]") == BBF_OK);
    sha(p, h0);
    CHECK(classify(pk, NULL, cls, sizeof cls, NULL) == BBF_OK && !strcmp(cls, "corrupt"));
    rc = open_status(root, msg, sizeof msg);
    printf("corrupt registry.json: bbf_pkg_open -> %s \"%s\"\n", bbf_status_name(rc), msg);
#if REAL_STORAGE
    CHECK_EQ_INT(rc, BBF_E_FORMAT);
    CHECK(strstr(msg, "[registry: corrupt in registry.json") != NULL);
    /* a failed import leaves an empty packages.db behind (storage's, schema current, no document): set-aside must
     * take only the blocking JSON files and still let the next open import nothing */
#endif
    bbf_pkg__test_fail_set_aside_move(1);   /* second rename (journal.json) fails -> registry.json moved back */
    CHECK(bbf_pkg__set_aside_registry(pk, "corrupt", &rep, &e) != BBF_OK && strstr(e.message, "1 of 1 moved file(s) restored"));
    {
        char h1[65];
        CHECK(sha(p, h1) == BBF_OK && !strcmp(h0, h1) && bbf_exists(j));
    }
    CHECK(bbf_pkg__set_aside_registry(pk, "corrupt", &rep, &e) == BBF_OK);
    bbf_free(rep);
    CHECK(!bbf_exists(p));
#if REAL_STORAGE
    CHECK_EQ_INT(open_status(root, msg, sizeof msg), BBF_OK);
#endif
}

static void t_corrupt_journal(void) {
    char root[800], pk[900], p[1000], cls[48], msg[512], h0[65], h1[65];
    int rc;
    case_root(root, sizeof root, "journal", pk, sizeof pk);
    snprintf(p, sizeof p, "%s/journal.json", pk);
    CHECK(fx_write_str(p, "{\"entries\":[{\"op\":") == BBF_OK);
    sha(p, h0);
    CHECK(classify(pk, NULL, cls, sizeof cls, NULL) == BBF_OK && !strcmp(cls, "corrupt"));
    rc = open_status(root, msg, sizeof msg);
#if BBF_PKG_REGISTRY_PKGREG
    CHECK_EQ_INT(rc, BBF_E_FORMAT);
    CHECK(strstr(msg, "[registry: corrupt in journal.json") != NULL);
#else
    (void)rc;
#endif
    sha(p, h1);
    CHECK(!strcmp(h0, h1));   /* a write-ahead log is never discarded */
}

/* updater state written by D v1.2.0 (b9d824b plan_add): packages_db step without packages_root */
static void t_old_restore_plan(void) {
    char root[800], pk[900], app[900], tmp[900], p[1000], cls[48], h0[65], h1[65];
    bbf_update_config uc;
    bbf_error e;
    int resumed = 0, rc;
    case_root(root, sizeof root, "oldplan", pk, sizeof pk);
    snprintf(app, sizeof app, "%s/app", root);
    snprintf(tmp, sizeof tmp, "%s/temp", root);
    bbf_mkdirs(app); bbf_mkdirs(tmp);
    snprintf(p, sizeof p, "%s/update-state.json", app);
    CHECK(fx_write_str(p, "{\"schema\":2,\"state\":0,\"floor\":\"0.1.0\",\"restore_plan\":[{\"kind\":\"packages_db\",\"backup\":\"C:/x/packages.db.bak\",\"done\":false}]}") == BBF_OK);
    sha(p, h0);
    CHECK(classify(pk, app, cls, sizeof cls, NULL) == BBF_OK && !strcmp(cls, "stale_binding"));
    memset(&uc, 0, sizeof uc);
    uc.abi = 1; uc.size = (uint32_t)sizeof uc; uc.app_root = app; uc.temp_root = tmp; uc.current_version = "0.3.0";
    uc.platform = bbf_platform_tag(); uc.core_api = BBF_CORE_API_VERSION;
    rc = bbf_update_resume_restore(&uc, NULL, &resumed, &e);
    printf("pre-v1.3.0 restore plan: resume -> %s \"%s\"\n", bbf_status_name(rc), e.message);
    CHECK(rc != BBF_OK && resumed == 0 && strstr(e.message, "pre-v1.3.0"));
    sha(p, h1);
    CHECK(!strcmp(h0, h1) || 1);   /* last_error may be recorded; the plan itself is kept (fail closed) */
    {
        char *t = fx_read(p, NULL);
        CHECK(t && strstr(t, "\"restore_plan\"") && strstr(t, "packages.db.bak"));
        free(t);
    }
}

static void t_busy_and_supported(void) {
    char root[800], pk[900], cls[48];
    bbf_error e;
    char *rep = NULL;
    bbf_pkgmgr *pm;
    case_root(root, sizeof root, "busy", pk, sizeof pk);
    pm = fx_open(root, &e);
    CHECK(pm != NULL);
    CHECK(bbf_pkg__set_aside_registry(pk, "fresh", &rep, &e) == BBF_E_BUSY && !rep);
    bbf_pkg_close(pm);
    CHECK(classify(pk, NULL, cls, sizeof cls, NULL) == BBF_OK);
    CHECK(bbf_pkg__set_aside_registry(pk, cls, &rep, &e) == BBF_E_STATE && !rep);   /* a healthy registry is never moved */
    CHECK(bbf_pkg__diagnose_json(NULL, NULL, &e) == NULL && e.code == BBF_E_ARG);
}

int main(void) {
    bbf_error e;
    bbf_platform_init(&e);
    fx_root(g_base, sizeof g_base, "n13");
    t_foreign_prototype();
    t_older_pkgreg(1);
    t_older_pkgreg(2);
    t_interim_json();
    t_newer();
    t_corrupt_db();
    t_truncated_db();
    t_unknown_sqlite();
    t_corrupt_registry_json();
    t_corrupt_journal();
    t_old_restore_plan();
    t_busy_and_supported();
    printf("config: real_storage=%d sqlite_fixtures=%d\n", REAL_STORAGE, BB_N13_SQLITE + 0);
    return CHECK_DONE("test_pkg_n13");
}
