/* PH03-E03 independent N-13 acceptance (QA-owned): public bbf_pkg_diagnose_json / bbf_pkg_set_aside_registry over the
 * REAL storage registry backend, synthetic reproducible profiles only (exact Phase 01 prototype schema text from
 * tests/fixtures/packages/n13; no owner data).
 *   N13-A  diagnosis is read-only (whole-tree snapshot: names, sizes, contents, modification times; no lock file)
 *   N13-B  confirmation token bound to the diagnosed bytes: matrix of stale / forged / foreign tokens
 *   N13-C  exclusivity: a package manager open in ANOTHER PROCESS (alias spellings of the root too)
 *   N13-D  real partial rename failure (Windows: a foreign process holds a registry file without delete sharing)
 *   N13-E  interrupted recovery (crash after the first rename) and safe restart
 *   N13-F  preservation: store/ payloads, user data, unrelated files; nothing from the prototype trusted or active
 *   N13-G  valid Phase 02 registries (schema 1, current) never set aside and still open; newer/unknown refused
 * Child modes: --open-pm <root> <ready> <ms> | --hold-noshare <path> <ready> <ms>
 * Generator:   --make-profiles <dir>  (synthetic profiles + expected classification for the PowerShell/exe cross-check) */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "qa_e03_common.h"
#include "bbf/bbf_platform.h"
#include <stdlib.h>
#include <string.h>
#if BB_N13_SQLITE
#include <sqlite3.h>
#endif

static char g_base[700];

/* a prototype database whose content lives in a REAL, valid write-ahead log (as a crashed prototype leaves it) */
static int sql_db_wal(const char *path, const char *sql) {
#if BB_N13_SQLITE
    sqlite3 *db = NULL;
    int rc = sqlite3_open(path, &db), one = 1;
    if (rc == SQLITE_OK) rc = sqlite3_exec(db, "PRAGMA journal_mode=WAL; PRAGMA wal_autocheckpoint=0;", NULL, NULL, NULL);
    if (rc == SQLITE_OK) rc = sqlite3_db_config(db, SQLITE_DBCONFIG_NO_CKPT_ON_CLOSE, 1, NULL);
    if (rc == SQLITE_OK) rc = sqlite3_file_control(db, "main", SQLITE_FCNTL_PERSIST_WAL, &one);
    if (rc == SQLITE_OK) rc = sqlite3_exec(db, sql, NULL, NULL, NULL);
    sqlite3_close(db);
    return rc;
#else
    (void)path; (void)sql;
    return -1;
#endif
}
static int sql_db(const char *path, const char *sql) {
#if BB_N13_SQLITE
    sqlite3 *db = NULL;
    int rc = sqlite3_open(path, &db);
    if (rc == SQLITE_OK) rc = sqlite3_exec(db, sql, NULL, NULL, NULL);
    sqlite3_close(db);
    return rc;
#else
    (void)path; (void)sql;
    return -1;
#endif
}
static char *slurp_sql(const char *name) {
    char f[1200], *t, *line;
    snprintf(f, sizeof f, "%s/%s", BB_N13_FIXTURES, name);
    t = fx_read(f, NULL);
    if (!t) return NULL;
    line = t;
    while (line[0] == '-' && line[1] == '-') { char *nl = strchr(line, '\n'); if (!nl) break; line = nl + 1; }
    memmove(t, line, strlen(line) + 1);
    return t;
}

/* profile: <root>/packages (+ store payload, user data, logs) with a registry of the given kind */
static void mk_profile(const char *root, const char *kind) {
    char pk[900], p[1100], d[1100];
    snprintf(pk, sizeof pk, "%s/packages", root);
    bbf_rmtree(root);
    bbf_mkdirs(pk);
    snprintf(d, sizeof d, "%s/store/bb.proto.engine/0.1.0/bin", pk);
    bbf_mkdirs(d);
    snprintf(p, sizeof p, "%s/engine.dll", d);
    fx_write(p, "MZ synthetic prototype module (never loaded)", 44);
    snprintf(d, sizeof d, "%s/user/projects", root);
    bbf_mkdirs(d);
    snprintf(p, sizeof p, "%s/demo.bbp", d);
    fx_write(p, "synthetic user project", 22);
    snprintf(d, sizeof d, "%s/logs", root);
    bbf_mkdirs(d);
    snprintf(p, sizeof p, "%s/blueberry.log", d);
    fx_write(p, "INFO [app] start\nERROR [pkg] packages.db is not a Blueberry package registry BBF_E_FORMAT\n", 88);
    snprintf(p, sizeof p, "%s/packages.db", pk);
    if (!strcmp(kind, "foreign_prototype_realwal")) {
        char *s = slurp_sql("spike_r1e_packages_schema.sql"), *all;
        QA_CHECK(s != NULL);
        all = (char *)malloc(strlen(s) + 512);
        sprintf(all, "%s;INSERT INTO installed(id,version,class,kind,state,dir) VALUES('bb.proto.engine','0.1.0','native','native_module','installed','store/bb.proto.engine/0.1.0');"
                     "INSERT INTO active(id,version) VALUES('bb.proto.engine','0.1.0');", s);
        QA_CHECK(sql_db_wal(p, all) == 0);
        free(all); free(s);
        snprintf(d, sizeof d, "%s/packages.db-wal", pk);
        QA_CHECK(bbf_exists(d));
    } else if (!strcmp(kind, "foreign_prototype_dbwal")) {
        /* schema and first rows checkpointed into packages.db; later prototype writes still in a real, valid -wal */
        char *s = slurp_sql("spike_r1e_packages_schema.sql");
        QA_CHECK(s && sql_db(p, s) == 0);
        free(s);
        QA_CHECK(sql_db_wal(p, "INSERT INTO installed(id,version,class,kind,state,dir) VALUES('bb.proto.engine','0.1.0','native','native_module','installed','store/bb.proto.engine/0.1.0');"
                               "INSERT INTO active(id,version) VALUES('bb.proto.engine','0.1.0');") == 0);
        snprintf(d, sizeof d, "%s/packages.db-wal", pk);
        QA_CHECK(bbf_exists(d));
    } else if (!strcmp(kind, "foreign_prototype") || !strcmp(kind, "foreign_prototype_wal")) {
        char *s = slurp_sql("spike_r1e_packages_schema.sql");
        QA_CHECK(s && sql_db(p, s) == 0);
        QA_CHECK(sql_db(p, "INSERT INTO installed(id,version,class,kind,state,dir) VALUES('bb.proto.engine','0.1.0','native','native_module','installed','store/bb.proto.engine/0.1.0');"
                           "INSERT INTO active(id,version) VALUES('bb.proto.engine','0.1.0');") == 0);
        free(s);
        if (!strcmp(kind, "foreign_prototype_wal")) {   /* a -wal and -shm beside it, as a crashed prototype leaves them */
            snprintf(d, sizeof d, "%s/packages.db-wal", pk); fx_write(d, "synthetic prototype wal frames", 30);
            snprintf(d, sizeof d, "%s/packages.db-shm", pk); fx_write(d, "synthetic shm", 13);
        }
    } else if (!strcmp(kind, "newer_unsupported")) {
        QA_CHECK(sql_db(p, "CREATE TABLE pkgreg_meta(k TEXT PRIMARY KEY, v TEXT NOT NULL) STRICT; PRAGMA user_version = 4;") == 0);
    } else if (!strcmp(kind, "unknown")) {
        QA_CHECK(sql_db(p, "CREATE TABLE notes(id INTEGER PRIMARY KEY, body TEXT); INSERT INTO notes(body) VALUES('unrelated');") == 0);
    } else if (!strcmp(kind, "corrupt")) {
        fx_write(p, "this is not an SQLite database at all", 37);
    } else if (!strcmp(kind, "older_supported")) {
        char *m1 = slurp_sql("pkgreg_schema1_c6b979c.sql");
        QA_CHECK(m1 && sql_db(p, m1) == 0);
        QA_CHECK(sql_db(p, "INSERT INTO pkgreg_meta VALUES('created_by','0.2.0');"
                           "INSERT INTO pkgreg_doc VALUES(1,'{\"schema\":1,\"catalog_serial\":0,\"packages\":{},\"pins\":[]}',1,0);") == 0);
        free(m1);
    } else if (!strcmp(kind, "current")) {
        bbf_error e;
        bbf_pkgmgr *pm = fx_open(root, &e);
        QA_CHECK(pm != NULL);
        if (pm) bbf_pkg_close(pm);
    }
}

static char *diag(const char *pk, char *cls, char *tok, char *allowed) {
    bbf_error e;
    char *j = bbf_pkg_diagnose_json(pk, NULL, &e);
    if (cls) qa_jfield(j, "classification", cls, 48);
    if (tok) qa_jfield(j, "confirmation", tok, 160);
    if (allowed) qa_jfield(j, "set_aside_allowed", allowed, 8);
    return j;
}
static int set_aside(const char *pk, const char *tok, char *dir, size_t dcap, char *msg, size_t mcap) {
    bbf_error e;
    char *rep = NULL;
    int rc;
    memset(&e, 0, sizeof e);
    rc = bbf_pkg_set_aside_registry(pk, tok, &rep, &e);
    if (dir) { dir[0] = 0; if (rep) qa_jfield(rep, "recovery_dir", dir, dcap); }
    if (msg) bbf_strlcpy(msg, e.message, mcap);
    bbf_free(rep);
    return rc;
}
static char *next_line(char **cur) {   /* portable strtok_r("\n") */
    char *s = *cur, *nl;
    if (!s || !*s) return NULL;
    nl = strchr(s, '\n');
    if (nl) { *nl = 0; *cur = nl + 1; } else *cur = s + strlen(s);
    return s;
}
static int open_status(const char *root) {
    bbf_error e;
    bbf_pkgmgr *pm = fx_open(root, &e);
    if (pm) { bbf_pkg_close(pm); return BBF_OK; }
    return e.code;
}
/* snapshot of the profile without the recovered/ folder (what a refused or rolled-back set-aside must leave intact) */
static char *snap_wo_recovered(const char *root) {
    char *s = qa_snapshot(root), *o = (char *)malloc(strlen(s) + 1), *line, *cur = s;
    o[0] = 0;
    while ((line = next_line(&cur)))
        if (strncmp(line, "packages/recovered", 18) && !strstr(line, "packages.lock")) { strcat(o, line); strcat(o, "\n"); }
    free(s);
    return o;
}

static void print_diff(const char *tag, const char *b, const char *a) {
    char *cb = (char *)malloc(strlen(b) + 1), *ca = (char *)malloc(strlen(a) + 1), *l, *cur;
    strcpy(cb, b); strcpy(ca, a);
    cur = cb; while ((l = next_line(&cur))) if (!strstr(a, l)) printf("%s before-only: %s\n", tag, l);
    cur = ca; while ((l = next_line(&cur))) if (!strstr(b, l)) printf("%s after-only:  %s\n", tag, l);
    free(cb); free(ca);
}
/* content-only snapshot (no modification times): for tests that rewrite a file back to its original bytes */
static char *snap_content(const char *root) {
    char *s = snap_wo_recovered(root), *o = (char *)malloc(strlen(s) + 1), *l, *cur = s;
    o[0] = 0;
    while ((l = next_line(&cur))) {
        char *p1 = strchr(l, '|'), *p2 = p1 ? strchr(p1 + 1, '|') : NULL, *p3 = p2 ? strchr(p2 + 1, '|') : NULL;
        if (p3) { *p2 = 0; strcat(o, l); strcat(o, p3); } else strcat(o, l);
        strcat(o, "\n");
    }
    free(s);
    return o;
}

/* ------------------------------------------------------------------ N13-A */
static void t_readonly(void) {
    static const char *const K[] = { "foreign_prototype_wal", "corrupt", "unknown", "newer_unsupported", "older_supported" };
    int i;
    for (i = 0; i < 5; i++) {
        char root[800], pk[900], lockp[1000], cls[48], tok[160], al[8], *b, *a;
        int k;
        snprintf(root, sizeof root, "%s/ro-%d", g_base, i);
        snprintf(pk, sizeof pk, "%s/packages", root);
        snprintf(lockp, sizeof lockp, "%s/packages.lock", pk);
        mk_profile(root, K[i]);
        bbf_sleep_ms(20);
        b = qa_snapshot(root);
        for (k = 0; k < 3; k++) bbf_free(diag(pk, cls, tok, al));
        a = qa_snapshot(root);
        printf("N13-A kind=%s classification=%s set_aside_allowed=%s token=%s\n", K[i], cls, al, tok[0] ? "yes" : "no");
        QA_CHECK(!strcmp(a, b));
        QA_CHECK(!bbf_exists(lockp));
        QA_CHECK(!strcmp(cls, !strcmp(K[i], "foreign_prototype_wal") ? "foreign_prototype" : K[i]));
        QA_CHECK((tok[0] != 0) == (!strcmp(al, "true")));
        free(a); free(b);
    }
    printf("qa_n13_readonly=checked\n");
}

/* ------------------------------------------------------------------ N13-B */
static void t_tokens(void) {
    char root[800], pk[900], db[1000], jr[1000], root2[800], pk2[900], tok[160], tok2[160], bad[200], cls[48], msg[512], *b, *a;
    char hex[65];
    size_t i;
    snprintf(root, sizeof root, "%s/tok", g_base);
    snprintf(pk, sizeof pk, "%s/packages", root);
    snprintf(db, sizeof db, "%s/packages.db", pk);
    snprintf(jr, sizeof jr, "%s/packages.db-journal", pk);
    mk_profile(root, "foreign_prototype_wal");
    bbf_free(diag(pk, cls, tok, NULL));
    QA_CHECK(!strcmp(cls, "foreign_prototype") && strlen(tok) == strlen(cls) + 65);
    b = snap_content(root);
    bbf_strlcpy(hex, strchr(tok, ':') + 1, sizeof hex);
    /* forged class prefix with the right digest */
    snprintf(bad, sizeof bad, "corrupt:%s", hex);
    QA_CHECK(set_aside(pk, bad, NULL, 0, msg, sizeof msg) == BBF_E_CONFLICT);
    /* upper-case digest, digest of wrong length, empty class, digest only */
    snprintf(bad, sizeof bad, "%s", tok);
    for (i = strlen(cls) + 1; bad[i]; i++) if (bad[i] >= 'a' && bad[i] <= 'f') bad[i] = (char)(bad[i] - 32);
    QA_CHECK(set_aside(pk, bad, NULL, 0, msg, sizeof msg) != BBF_OK);
    snprintf(bad, sizeof bad, "%s0", tok);
    QA_CHECK(set_aside(pk, bad, NULL, 0, msg, sizeof msg) == BBF_E_ARG);
    snprintf(bad, sizeof bad, ":%s", hex);
    QA_CHECK(set_aside(pk, bad, NULL, 0, msg, sizeof msg) == BBF_E_ARG);
    QA_CHECK(set_aside(pk, hex, NULL, 0, msg, sizeof msg) == BBF_E_ARG);
    /* same-size, single-byte change of packages.db after the diagnosis */
    {
        size_t n = 0;
        char *d = fx_read(db, &n), *orig = (char *)malloc(n);
        memcpy(orig, d, n);
        d[n - 1] ^= 0x01;
        fx_write(db, d, n);
        QA_CHECK(set_aside(pk, tok, NULL, 0, msg, sizeof msg) == BBF_E_CONFLICT);
        fx_write(db, orig, n);
        free(d); free(orig);
    }
    /* a new candidate file appears after the diagnosis */
    fx_write(jr, "late journal", 12);
    QA_CHECK(set_aside(pk, tok, NULL, 0, msg, sizeof msg) == BBF_E_CONFLICT);
    bbf_remove(jr);
    /* a token diagnosed on ANOTHER profile (different prototype content) */
    snprintf(root2, sizeof root2, "%s/tok2", g_base);
    snprintf(pk2, sizeof pk2, "%s/packages", root2);
    mk_profile(root2, "foreign_prototype");
    bbf_free(diag(pk2, NULL, tok2, NULL));
    QA_CHECK(tok2[0] && strcmp(tok, tok2) != 0);
    QA_CHECK(set_aside(pk, tok2, NULL, 0, msg, sizeof msg) == BBF_E_CONFLICT);
    a = snap_content(root);
    if (strcmp(a, b)) print_diff("N13-B", b, a);
    QA_CHECK(!strcmp(a, b));                                        /* every refusal changed nothing (bytes) */
    free(a); free(b);
    /* restored bytes: the original token is valid again (bound to content, not to time) */
    QA_CHECK(set_aside(pk, tok, NULL, 0, msg, sizeof msg) == BBF_OK);
    QA_CHECK(set_aside(pk, tok, NULL, 0, msg, sizeof msg) != BBF_OK);   /* single use */
    printf("qa_n13_tokens=checked\n");
}

/* ------------------------------------------------------------------ N13-C */
static void t_exclusive(void) {
    char root[800], pk[900], ready[1000], msg[512], tok[200], alias[1000], *b, *a;
    qa_child c;
    int i, rc;
    snprintf(root, sizeof root, "%s/excl", g_base);
    snprintf(pk, sizeof pk, "%s/packages", root);
    snprintf(ready, sizeof ready, "%s/ready", g_base);
    mk_profile(root, "current");
    b = snap_wo_recovered(root);
    /* a real package manager open on the root in another process */
    bbf_remove(ready);
    c = qa_spawn("--open-pm", root, ready, "2500");
    QA_CHECK(c.ok);
    for (i = 0; i < 8000 && !bbf_exists(ready); i++) bbf_sleep_ms(1);
    QA_CHECK(bbf_exists(ready));
    snprintf(tok, sizeof tok, "foreign_prototype:%064d", 0);
    rc = set_aside(pk, tok, NULL, 0, msg, sizeof msg);
    printf("N13-C other-process manager: %s \"%s\"\n", bbf_status_name(rc), msg);
    QA_CHECK(rc == BBF_E_BUSY);
    /* alias spellings of the same root are covered by the file lock, not only by the in-process root comparison */
    snprintf(alias, sizeof alias, "%s/", pk);
    QA_CHECK(set_aside(alias, tok, NULL, 0, msg, sizeof msg) == BBF_E_BUSY);
    snprintf(alias, sizeof alias, "%s/../packages", pk);
    rc = set_aside(alias, tok, NULL, 0, msg, sizeof msg);
    QA_CHECK(rc == BBF_E_BUSY || rc == BBF_E_ARG || rc == BBF_E_FORBIDDEN);
#if defined(_WIN32)
    {
        size_t k;
        bbf_strlcpy(alias, pk, sizeof alias);
        for (k = 0; alias[k]; k++) { if (alias[k] == '/') alias[k] = '\\'; else if (alias[k] >= 'a' && alias[k] <= 'z') alias[k] = (char)(alias[k] - 32); }
        rc = set_aside(alias, tok, NULL, 0, msg, sizeof msg);
        printf("N13-C upper-case backslash alias: %s\n", bbf_status_name(rc));
        QA_CHECK(rc == BBF_E_BUSY);
    }
#endif
    QA_CHECK(qa_wait(&c, 30000) == 0);
    a = snap_wo_recovered(root);
    QA_CHECK(!strcmp(a, b));
    free(a); free(b);
    printf("qa_n13_exclusive=checked\n");
}

/* ------------------------------------------------------------------ N13-D */
static void t_partial_failure(void) {
#if defined(_WIN32)
    static const char *const HOLD[] = { "packages.db", "packages.db-wal", "packages.db-shm" };
    int i;
    for (i = 0; i < 3; i++) {
        char root[800], pk[900], ready[1000], held[1000], tok[160], tok2[160], dir[1000], msg[512], *b, *a;
        qa_child c;
        int k, rc;
        snprintf(root, sizeof root, "%s/partial-%d", g_base, i);
        snprintf(pk, sizeof pk, "%s/packages", root);
        snprintf(ready, sizeof ready, "%s/ready-%d", g_base, i);
        snprintf(held, sizeof held, "%s/%s", pk, HOLD[i]);
        mk_profile(root, "foreign_prototype_wal");
        bbf_free(diag(pk, NULL, tok, NULL));
        b = snap_wo_recovered(root);
        bbf_remove(ready);
        c = qa_spawn("--hold-noshare", held, ready, "2000");
        for (k = 0; k < 8000 && !bbf_exists(ready); k++) bbf_sleep_ms(1);
        QA_CHECK(bbf_exists(ready));
        rc = set_aside(pk, tok, dir, sizeof dir, msg, sizeof msg);
        printf("N13-D held=%s set-aside=%s \"%s\"\n", HOLD[i], bbf_status_name(rc), msg);
        QA_CHECK(rc != BBF_OK);
        a = snap_wo_recovered(root);
        QA_CHECK(!strcmp(a, b));                                    /* every moved file restored, bytes identical */
        free(a);
        QA_CHECK(qa_wait(&c, 30000) == 0);
        /* safe restart: same bytes -> same token, now succeeds */
        bbf_free(diag(pk, NULL, tok2, NULL));
        QA_CHECK(!strcmp(tok, tok2));
        QA_CHECK(set_aside(pk, tok2, dir, sizeof dir, msg, sizeof msg) == BBF_OK);
        QA_CHECK(open_status(root) == BBF_OK);
        free(b);
    }
    printf("qa_n13_partial=checked mode=windows-sharing\n");
#else
    char root[800], pk[900], tok[160], msg[512], *b, *a;
    snprintf(root, sizeof root, "%s/partial", g_base);
    snprintf(pk, sizeof pk, "%s/packages", root);
    mk_profile(root, "foreign_prototype_wal");
    bbf_free(diag(pk, NULL, tok, NULL));
    b = snap_wo_recovered(root);
    bbf_pkg__test_fail_set_aside_move(2);
    QA_CHECK(set_aside(pk, tok, NULL, 0, msg, sizeof msg) != BBF_OK);
    a = snap_wo_recovered(root);
    QA_CHECK(!strcmp(a, b));
    free(a); free(b);
    printf("qa_n13_partial=checked mode=fault-hook (Windows sharing case runs on Windows only)\n");
#endif
}

/* ------------------------------------------------------------------ N13-E */
static void t_interrupted_one(const char *kind) {
    char root[800], pk[900], tok[160], dir[1000], msg[512], cls[48], al[8], src[1100], dst[1100], *j, hw[65] = "";
    int rc;
    snprintf(root, sizeof root, "%s/interrupted-%s", g_base, kind);
    snprintf(pk, sizeof pk, "%s/packages", root);
    mk_profile(root, kind);
    bbf_free(diag(pk, NULL, tok, NULL));
    QA_CHECK(set_aside(pk, tok, dir, sizeof dir, msg, sizeof msg) == BBF_OK && dir[0]);
    /* reconstruct the on-disk state of a crash right after the FIRST rename (packages.db moved, RECOVERY.json written,
     * -wal and -shm not yet moved): the set-aside order is packages.db, -wal, -shm, -journal */
    snprintf(src, sizeof src, "%s/packages.db-wal", dir); snprintf(dst, sizeof dst, "%s/packages.db-wal", pk);
    QA_CHECK(bbf_rename(src, dst) == BBF_OK);
    qa_sha(dst, hw);
    snprintf(src, sizeof src, "%s/packages.db-shm", dir); snprintf(dst, sizeof dst, "%s/packages.db-shm", pk);
    if (bbf_exists(src)) QA_CHECK(bbf_rename(src, dst) == BBF_OK);
    j = diag(pk, cls, tok, al);
    {
        char *b0 = qa_snapshot(root), *a0;
        rc = open_status(root);
        a0 = qa_snapshot(root);
        print_diff("N13-E open", b0, a0);
        free(b0); free(a0);
    }
    {
        char p[1000], hw2[65] = "";
        int wal_kept;
        bbf_error e;
        bbf_pkgmgr *pm;
        snprintf(p, sizeof p, "%s/packages.db-wal", pk);
        wal_kept = bbf_exists(p) && qa_sha(p, hw2) == BBF_OK && !strcmp(hw, hw2);
        printf("N13-E kind=%s after a crash between renames: classification=%s set_aside_allowed=%s open=%s orphan_wal_kept=%d\n",
               kind, cls, al, bbf_status_name(rc), wal_kept);
        /* the documented behaviour (N13_RECOVERY.md section 2: "-wal without db -> incomplete, error, never reset"):
         * the open refuses and the orphan files stay byte-identical; never deleted, replayed or adopted */
        QA_KNOWN("QA-N13-2 (orphan prototype -wal/-shm deleted or adopted by the next open after an interrupted set-aside)",
                 rc != BBF_OK && wal_kept);
        pm = rc == BBF_OK ? fx_open(root, &e) : NULL;
        if (pm) {   /* if it opened: nothing from the prototype may be visible or active */
            char *l = bbf_pkg_list_json(pm, &e);
            QA_CHECK(l && !strstr(l, "bb.proto.engine"));
            QA_CHECK(bbf_pkg_active(pm, "bb.proto.engine", NULL, 0, NULL, 0) == 0);
            bbf_free(l);
            bbf_pkg_close(pm);
        }
    }
    /* recoverability: the product offers a way forward (complete / set aside the remainder) without manual file work */
    QA_KNOWN("QA-N13-1 (interrupted set-aside: orphan -wal/-shm classified, set-aside refused, manual file action needed)",
             !strcmp(al, "true") && set_aside(pk, tok, NULL, 0, msg, sizeof msg) == BBF_OK && open_status(root) == BBF_OK);
    bbf_free(j);
}
static void t_interrupted(void) {
    t_interrupted_one("foreign_prototype_wal");       /* synthetic -wal bytes */
    t_interrupted_one("foreign_prototype_dbwal");     /* a real SQLite WAL holding later prototype pages */
    printf("qa_n13_interrupted=checked\n");
}

/* ------------------------------------------------------------------ N13-H: prototype content held in a real WAL */
static void t_wal_prototype(void) {
    char root[800], pk[900], cls[48], al[8], tok[160], blocks[8], *j, *b, *a;
    int rc;
    snprintf(root, sizeof root, "%s/walproto", g_base);
    snprintf(pk, sizeof pk, "%s/packages", root);
    mk_profile(root, "foreign_prototype_realwal");   /* packages.db = header page only; schema + rows in packages.db-wal */
    j = diag(pk, cls, tok, al);
    qa_jfield(j, "blocks_open", blocks, sizeof blocks);
    bbf_free(j);
    printf("N13-H prototype in a real WAL: classification=%s blocks_open=%s set_aside_allowed=%s\n", cls, blocks, al);
    QA_KNOWN("QA-N13-3 (prototype registry whose content is in its -wal is diagnosed as not blocking)",
             strcmp(cls, "fresh") && strcmp(cls, "current") && strcmp(cls, "older_supported"));
    b = qa_snapshot(root);
    rc = open_status(root);
    a = qa_snapshot(root);
    printf("N13-H open=%s\n", bbf_status_name(rc));
    if (strcmp(a, b)) print_diff("N13-H open", b, a);
    QA_CHECK(rc != BBF_OK);                                         /* never adopted as a Blueberry registry */
    {   /* "existing files left untouched": the refused open must not change the registry files */
        char *x = (char *)malloc(strlen(a) + 1), *y = (char *)malloc(strlen(b) + 1), *l, *cur;
        x[0] = y[0] = 0;
        cur = a; while ((l = next_line(&cur))) if (!strncmp(l, "packages/packages.db", 20)) { strcat(x, l); strcat(x, "\n"); }
        cur = b; while ((l = next_line(&cur))) if (!strncmp(l, "packages/packages.db", 20)) { strcat(y, l); strcat(y, "\n"); }
        QA_KNOWN("QA-N13-4 (a refused open checkpoints a foreign -wal into packages.db and deletes it: files not left untouched)", !strcmp(x, y));
        free(x); free(y);
    }
    free(a); free(b);
    bbf_free(diag(pk, cls, tok, al));
    printf("N13-H after the refused open: classification=%s set_aside_allowed=%s\n", cls, al);
    printf("qa_n13_wal_prototype=checked\n");
}

/* ------------------------------------------------------------------ N13-F/G */
static void t_preserve_and_formats(void) {
    char root[800], pk[900], tok[160], dir[1000], msg[512], cls[48], al[8], *b, *a, *bs, *as;
    int rc;
    /* F: everything outside the moved registry files is byte-identical; nothing from the prototype becomes active */
    snprintf(root, sizeof root, "%s/preserve", g_base);
    snprintf(pk, sizeof pk, "%s/packages", root);
    mk_profile(root, "foreign_prototype_wal");
    bs = qa_snapshot(root);
    bbf_free(diag(pk, NULL, tok, NULL));
    QA_CHECK(set_aside(pk, tok, dir, sizeof dir, msg, sizeof msg) == BBF_OK);
    as = qa_snapshot(root);
    {
        char *line, *copy = (char *)malloc(strlen(bs) + 1), *cur;
        int missing = 0;
        strcpy(copy, bs);
        cur = copy;
        while ((line = next_line(&cur))) {
            if (!strncmp(line, "packages/packages.db", 20)) continue;          /* the moved files */
            if (!strstr(as, line)) { missing++; printf("N13-F changed: %s\n", line); }
        }
        QA_CHECK(missing == 0);
        free(copy);
    }
    {
        bbf_error e;
        bbf_pkgmgr *pm = fx_open(root, &e);
        char d2[1024];
        uint32_t fl = 7;
        QA_CHECK(pm != NULL);
        if (pm) {
            char *l = bbf_pkg_list_json(pm, &e);
            QA_CHECK(l && !strstr(l, "bb.proto.engine"));
            QA_CHECK(bbf_pkg_active(pm, "bb.proto.engine", NULL, 0, NULL, 0) == 0);
            QA_CHECK(bbf_pkg_native_entry_ex(pm, "bb.proto.engine", d2, sizeof d2, &fl, &e) != BBF_OK && fl == 0);
            QA_CHECK(bbf_pkg_trust_count(pm) == 0);                   /* nothing imported into trust */
            bbf_free(l);
            bbf_pkg_close(pm);
        }
    }
    free(bs); free(as);
    /* G: supported Phase 02 registries are never set aside and still open; newer/unknown refused untouched */
    {
        static const char *const K[] = { "older_supported", "current", "newer_unsupported" };
        int i;
        for (i = 0; i < 3; i++) {
            char t2[200];
            snprintf(root, sizeof root, "%s/fmt-%d", g_base, i);
            snprintf(pk, sizeof pk, "%s/packages", root);
            mk_profile(root, K[i]);
            bbf_free(diag(pk, cls, tok, al));
            QA_CHECK(!strcmp(cls, K[i]) && !strcmp(al, "false") && !tok[0]);
            b = snap_wo_recovered(root);
            snprintf(t2, sizeof t2, "%s:%064d", K[i], 0);
            rc = set_aside(pk, t2, NULL, 0, msg, sizeof msg);
            QA_CHECK(rc == BBF_E_CONFLICT || rc == BBF_E_STATE);
            a = snap_wo_recovered(root);
            QA_CHECK(!strcmp(a, b));
            free(a);
            rc = open_status(root);
            printf("N13-G %s: set-aside refused, open=%s\n", K[i], bbf_status_name(rc));
            if (i < 2) QA_CHECK(rc == BBF_OK);
            else {
                QA_CHECK(rc == BBF_E_INCOMPATIBLE);
                a = snap_wo_recovered(root);
                {   /* empty working directories (cache/, temp/) the open creates are not registry changes */
                    char *x = (char *)malloc(strlen(a) + 1), *y = (char *)malloc(strlen(b) + 1), *l, *cur;
                    x[0] = y[0] = 0;
                    cur = a; while ((l = next_line(&cur))) if (!strstr(l, "|dir")) { strcat(x, l); strcat(x, "\n"); }
                    cur = b; while ((l = next_line(&cur))) if (!strstr(l, "|dir")) { strcat(y, l); strcat(y, "\n"); }
                    free(a); a = x; free(b); b = y;
                }
                if (strcmp(a, b)) print_diff("N13-G newer open", b, a);
                QA_CHECK(!strcmp(a, b));                               /* a refused newer registry is left untouched */
                free(a);
            }
            free(b);
        }
    }
    printf("qa_n13_preserve=checked qa_n13_formats=checked\n");
}

/* ------------------------------------------------------------------ generator for the PowerShell / exe cross-check */
static int make_profiles(const char *dir) {
    static const char *const K[] = { "foreign_prototype", "foreign_prototype_wal", "corrupt", "unknown", "newer_unsupported", "older_supported", "current" };
    char list[4096] = "";
    int i;
    for (i = 0; i < 7; i++) {
        char root[1000], pk[1100], cls[48], al[8], p[1100], line[256];
        /* layout of %LOCALAPPDATA%: <dir>/<case>/Blueberry/{packages,user,logs} */
        snprintf(root, sizeof root, "%s/%s/Blueberry", dir, K[i]);
        snprintf(pk, sizeof pk, "%s/packages", root);
        mk_profile(root, K[i]);
        if (!strcmp(K[i], "current")) { snprintf(p, sizeof p, "%s/packages.lock", pk); bbf_remove(p); }
        bbf_free(diag(pk, cls, NULL, al));
        snprintf(line, sizeof line, "%s %s %s\n", K[i], cls, al);
        strcat(list, line);
    }
    {
        char p[1100];
        snprintf(p, sizeof p, "%s/expected.txt", dir);
        fx_write(p, list, strlen(list));
    }
    printf("%s", list);
    return qa_fail ? 1 : 0;
}

int main(int argc, char **argv) {
    bbf_error e;
    qa_self = argv[0];
    bbf_platform_init(&e);
    if (argc >= 5 && !strcmp(argv[1], "--hold-noshare")) return qa_hold_noshare(argv[2], argv[3], atoi(argv[4]));
    if (argc >= 5 && !strcmp(argv[1], "--open-pm")) {
        bbf_pkgmgr *pm = fx_open(argv[2], &e);
        if (!pm) return 3;
        fx_write(argv[3], "ready", 5);
        bbf_sleep_ms(atoi(argv[4]));
        bbf_pkg_close(pm);
        return 0;
    }
    if (argc >= 3 && !strcmp(argv[1], "--make-profiles")) return make_profiles(argv[2]);
#if !BB_N13_SQLITE
    printf("QA-SKIP no SQLite in this configuration\n");
    return 0;
#else
    fx_root(g_base, sizeof g_base, "qa-e03-n13");
    t_readonly();
    t_tokens();
    t_exclusive();
    t_partial_failure();
    t_interrupted();
    t_wal_prototype();
    t_preserve_and_formats();
    return qa_done("qa_e03_n13");
#endif
}
