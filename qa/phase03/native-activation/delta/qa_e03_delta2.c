/* PH03-E03-DELTA02 independent targeted checks (QA-owned) of the PH03-A04 remediation (QA-D-1, QA-D-2, ΔO2).
 * Additive to qa_e03_delta.c (unchanged). Every check is repeated QA_REPS times (default 8).
 *   E-1  storm accounting: 4 processes x 40 open/get/CAS-commit/close from an EMPTY root (with a legacy registry.json:
 *        first creation + one-time import) and on a pre-created registry, each with and without an external observer
 *        (bbf_sqlite_peek every loop, bbf_pkg_diagnose_json every 4th). Strict: 0 refused opens, 0 commit errors other
 *        than CONFLICT/BUSY (SQLITE_READONLY counted separately), final revision == base + sum of the children's
 *        successful commits, schema 3, exactly one legacy import event, no file beside the registry set.
 *   E-2  concurrent MIGRATION: a schema-1 and a schema-2 registry (exact historical SQL fixtures) + legacy registry.json;
 *        4 processes open at once (+ observer). Strict: every open succeeds (BUSY retried, bounded), exactly one
 *        pre-migration backup, schema 3, steps 1..3 registered once each, legacy imported exactly once.
 *   E-3  init lock: (a) another process holds the init lock (byte 1 of packages.lock): a steady open is not delayed,
 *        a creating open waits, returns BBF_E_BUSY after the documented bound and changes nothing; (b) after every
 *        E-1/E-2/E-4 sequence byte 0 and byte 1 of packages.lock are free (released).
 *   E-4  genuine errors stay errors (no hidden retry, no READONLY->BUSY): (a) packages.db read-only attribute;
 *        (b) Windows: an external share-read-only handle on packages.db (the QA-D-2 mechanism, deliberately) - the
 *        peer's commit must FAIL (not BUSY, not retried for long) and the next commit after release succeeds.
 *   E-5  ΔO2 timing: persistent refusals x QA_REPS (elapsed min/median/max) - re-examined classes bounded by 0.4 s +
 *        one examination, immediate classes immediate; file sets unchanged (bytes + mtimes).
 *   E-6  diagnosis of a quiescent registry 50x + peeks: file set byte- and mtime-identical.
 * Child modes: --e-storm <root> <iters> <tag> | --e-open <root> <ms> <tag> | --e-hold <root> <ms> <ready> |
 *              --e-commit <root> <x> <tag> */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "qa_e03_common.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_file.h"
#include "bbf/bbf_pkgreg.h"
#include "cJSON.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#if defined(_WIN32)
#include <windows.h>
#else
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#if defined(__linux__) && !defined(F_OFD_SETLK)
#define F_OFD_SETLK 37
#endif
#endif
#include <sqlite3.h>

#ifndef QA_HAVE_A04
#define QA_HAVE_A04 1   /* 0: negative-control build (3e276f2): no init lock in the product */
#endif
#if !QA_HAVE_A04 && defined(__GNUC__)
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
static char g_base[700];
static int g_reps = 8;

static double now_ms(void) {
#if defined(_WIN32)
    LARGE_INTEGER f, c;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (double)c.QuadPart * 1000.0 / (double)f.QuadPart;
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
#endif
}
static bbf_pkgreg_commit_req req(int64_t rev, const char *doc) {
    bbf_pkgreg_commit_req q;
    memset(&q, 0, sizeof q);
    q.abi = 1;
    q.size = (uint32_t)sizeof q;
    q.expected_rev = rev;
    q.doc = doc;
    return q;
}
static void wr(const char *p, const char *s) { fx_write(p, s, strlen(s)); }
static const char *LEGACY = "{\"packages\":{\"bb.legacy\":{\"version\":\"1.0.0\",\"state\":\"installed\"}}}";

/* ------------------------------------------------------------------ byte-range locks on packages.lock (QA side) */
typedef struct qlock { intptr_t h; int held; } qlock;
static int qlock_try(const char *root, int byte, qlock *l) {
    char p[900];
    snprintf(p, sizeof p, "%s/packages.lock", root);
    l->held = 0;
#if defined(_WIN32)
    {
        wchar_t w[1024];
        HANDLE h;
        OVERLAPPED ov;
        MultiByteToWideChar(CP_UTF8, 0, p, -1, w, 1024);
        h = CreateFileW(w, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        if (h == INVALID_HANDLE_VALUE) return -1;
        memset(&ov, 0, sizeof ov);
        ov.Offset = (DWORD)byte;
        if (!LockFileEx(h, LOCKFILE_FAIL_IMMEDIATELY | LOCKFILE_EXCLUSIVE_LOCK, 0, 1, 0, &ov)) { CloseHandle(h); return 0; }
        l->h = (intptr_t)h;
    }
#else
    {
        struct flock fl;
        int fd = open(p, O_RDWR);
        if (fd < 0) return -1;
        memset(&fl, 0, sizeof fl);
        fl.l_type = F_WRLCK;
        fl.l_whence = SEEK_SET;
        fl.l_start = byte;
        fl.l_len = 1;
        if (fcntl(fd, F_OFD_SETLK, &fl) != 0) { close(fd); return 0; }
        l->h = (intptr_t)fd;
    }
#endif
    l->held = 1;
    return 1;
}
static void qlock_release(qlock *l) {
    if (!l->held) return;
#if defined(_WIN32)
    CloseHandle((HANDLE)l->h);
#else
    close((int)l->h);
#endif
    l->held = 0;
}
/* both bytes of packages.lock can be taken exclusively now: nothing (in another process) still holds them */
static int locks_free(const char *root) {
    qlock a, b;
    int ra = qlock_try(root, 0, &a), rb = qlock_try(root, 1, &b);
    qlock_release(&a);
    qlock_release(&b);
    return ra == 1 && rb == 1;
}

/* ------------------------------------------------------------------ registry facts through SQLite (read-only) */
typedef struct facts { int uv; long long legacy_events, steps, steps_distinct, backups, extra; int64_t rev; int legacy_checked; } facts;
static long long q1(sqlite3 *db, const char *sql) {
    sqlite3_stmt *st = NULL;
    long long v = -1;
    if (sqlite3_prepare_v2(db, sql, -1, &st, NULL) == SQLITE_OK && sqlite3_step(st) == SQLITE_ROW) v = sqlite3_column_int64(st, 0);
    sqlite3_finalize(st);
    return v;
}
static void count_files(const char *root, facts *f) {
    char *s = qa_snapshot(root), *line = s;
    f->backups = 0;
    f->extra = 0;
    while (line && *line) {
        char *nl = strchr(line, '\n');
        char name[600];
        size_t k = nl ? (size_t)(nl - line) : strlen(line);
        char *bar;
        if (k >= sizeof name) k = sizeof name - 1;
        memcpy(name, line, k);
        name[k] = 0;
        bar = strchr(name, '|');
        if (bar) *bar = 0;
        if (strstr(name, "pre-migration")) f->backups++;
        else if (strcmp(name, "packages.db") && strcmp(name, "packages.db-wal") && strcmp(name, "packages.db-shm") && strcmp(name, "packages.lock") &&
                 strcmp(name, "registry.json") && strncmp(name, "res-", 4)) {
            f->extra++;
            printf("E-FILE unexpected %s\n", name);
        }
        line = nl ? nl + 1 : NULL;
    }
    free(s);
}
static void get_facts(const char *root, facts *f) {
    char p[900];
    sqlite3 *db = NULL;
    memset(f, 0, sizeof *f);
    f->uv = -1;
    f->rev = -1;
    snprintf(p, sizeof p, "%s/packages.db", root);
    if (sqlite3_open_v2(p, &db, SQLITE_OPEN_READONLY, NULL) == SQLITE_OK) {
        f->uv = (int)q1(db, "PRAGMA user_version");
        f->legacy_events = q1(db, "SELECT count(*) FROM pkgreg_member_event WHERE note='legacy_import'");
        f->steps = q1(db, "SELECT count(*) FROM pkgreg_migration");
        f->steps_distinct = q1(db, "SELECT count(DISTINCT version) FROM pkgreg_migration");
        f->rev = q1(db, "SELECT rev FROM pkgreg_doc WHERE id=1");
        f->legacy_checked = (int)q1(db, "SELECT count(*) FROM pkgreg_meta WHERE k='legacy_checked'");
    }
    sqlite3_close(db);
    count_files(root, f);
}

/* ------------------------------------------------------------------ children */
static int child_storm(const char *root, int iters, const char *tag) {
    int i, ok = 0, conflict = 0, busy_open = 0, busy_commit = 0, refused = 0, readonly = 0, other = 0;
    char doc[256], rp[900];
    for (i = 0; i < iters; i++) {
        bbf_error e;
        bbf_pkgreg *r;
        int64_t rev = 0, nr = 0;
        char *d;
        int rc;
        memset(&e, 0, sizeof e);
        r = bbf_pkgreg_open(root, NULL, &e);
        if (!r) {
            if (e.code == BBF_E_BUSY) busy_open++;
            else { refused++; printf("E-STORM-REFUSED %s iter=%d code=%d msg=%s\n", tag, i, e.code, e.message); fflush(stdout); }
            bbf_sleep_ms(2);
            continue;
        }
        d = bbf_pkgreg_get(r, &rev, &e);
        bbf_free(d);
        snprintf(doc, sizeof doc, "{\"writer\":\"%s\",\"i\":%d}", tag, i);
        {
            bbf_pkgreg_commit_req q = req(rev, doc);
            rc = bbf_pkgreg_commit(r, &q, &nr, &e);
        }
        if (rc == BBF_OK) ok++;
        else if (rc == BBF_E_CONFLICT) conflict++;
        else if (rc == BBF_E_BUSY) busy_commit++;
        else {
            if (strstr(e.message, "readonly")) readonly++; else other++;
            printf("E-STORM-COMMIT-ERR %s iter=%d code=%d msg=%s\n", tag, i, rc, e.message);
        }
        bbf_pkgreg_close(r);
    }
    snprintf(rp, sizeof rp, "%s/res-%s.txt", root, strrchr(tag, '/') ? strrchr(tag, '/') + 1 : tag);
    snprintf(doc, sizeof doc, "%d %d %d %d %d %d %d\n", ok, conflict, busy_open, busy_commit, refused, readonly, other);
    wr(rp, doc);
    return (refused || readonly || other) ? 3 : 0;
}
/* open (BUSY retried within ms), get, close: for the migration storm */
static int child_open(const char *root, int ms, const char *tag) {
    double end = now_ms() + ms;
    int busy = 0;
    char rp[900], line[128];
    for (;;) {
        bbf_error e;
        bbf_pkgreg *r;
        memset(&e, 0, sizeof e);
        r = bbf_pkgreg_open(root, NULL, &e);
        if (r) {
            int64_t rev = 0;
            char *d = bbf_pkgreg_get(r, &rev, &e);
            bbf_free(d);
            bbf_pkgreg_close(r);
            snprintf(rp, sizeof rp, "%s/res-%s.txt", root, tag);
            snprintf(line, sizeof line, "ok busy=%d\n", busy);
            wr(rp, line);
            return 0;
        }
        if (e.code != BBF_E_BUSY || now_ms() > end) {
            printf("E-OPEN-REFUSED %s code=%d msg=%s\n", tag, e.code, e.message);
            fflush(stdout);
            return 3;
        }
        busy++;
        bbf_sleep_ms(3);
    }
}
static int child_hold(const char *root, int ms, const char *ready) {
    qlock l;
    if (qlock_try(root, 1, &l) != 1) return 7;
    wr(ready, "1");
    bbf_sleep_ms(ms);
    qlock_release(&l);
    return 0;
}
/* one open + commit; prints the outcome (used beside an external share-read-only handle) */
static int child_commit(const char *root, const char *tag) {
    bbf_error e;
    bbf_pkgreg *r;
    int64_t rev = 0, nr = 0;
    char *d;
    int rc;
    double t0 = now_ms();
    memset(&e, 0, sizeof e);
    r = bbf_pkgreg_open(root, NULL, &e);
    if (!r) { printf("E-COMMIT %s open code=%d ms=%.1f msg=%s\n", tag, e.code, now_ms() - t0, e.message); fflush(stdout); return 20 + (-e.code) % 50; }
    d = bbf_pkgreg_get(r, &rev, &e);
    bbf_free(d);
    {
        bbf_pkgreg_commit_req q = req(rev, "{\"c\":1}");
        rc = bbf_pkgreg_commit(r, &q, &nr, &e);
    }
    printf("E-COMMIT %s commit code=%d ms=%.1f msg=%s\n", tag, rc, now_ms() - t0, rc ? e.message : "");
    fflush(stdout);
    bbf_pkgreg_close(r);
    return rc == BBF_OK ? 0 : 20 + (-rc) % 50;
}

/* ------------------------------------------------------------------ helpers */
static void mk_registry(const char *root, int legacy) {
    bbf_error e;
    bbf_pkgreg *r;
    int64_t nr = 0;
    bbf_rmtree(root);
    bbf_mkdirs(root);
    if (legacy) { char p[900]; snprintf(p, sizeof p, "%s/registry.json", root); wr(p, LEGACY); }
    r = bbf_pkgreg_open(root, NULL, &e);
    QA_CHECK(r != NULL);
    if (r) {
        int64_t rev = 0;
        char *d = bbf_pkgreg_get(r, &rev, &e);
        bbf_free(d);
        {
            bbf_pkgreg_commit_req q = req(rev, "{\"packages\":{}}");
            QA_CHECK(bbf_pkgreg_commit(r, &q, &nr, &e) == BBF_OK);
        }
        bbf_pkgreg_close(r);
    }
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
/* an older registry exactly as C v1.x left it: schema steps 1(..2) applied, user_version = schema, WAL */
static int mk_old(const char *root, int schema) {
    char p[900];
    sqlite3 *db = NULL;
    char *s1 = slurp_sql("pkgreg_schema1_c6b979c.sql"), *s2 = schema >= 2 ? slurp_sql("pkgreg_schema2_68d1314.sql") : NULL;
    int rc;
    bbf_rmtree(root);
    bbf_mkdirs(root);
    snprintf(p, sizeof p, "%s/registry.json", root);
    wr(p, LEGACY);
    snprintf(p, sizeof p, "%s/packages.db", root);
    if (!s1 || (schema >= 2 && !s2)) { free(s1); free(s2); return -1; }
    rc = sqlite3_open(p, &db);
    if (rc == SQLITE_OK) rc = sqlite3_exec(db, "PRAGMA journal_mode=WAL;", NULL, NULL, NULL);
    if (rc == SQLITE_OK) rc = sqlite3_exec(db, s1, NULL, NULL, NULL);
    if (rc == SQLITE_OK && s2) rc = sqlite3_exec(db, s2, NULL, NULL, NULL);
    if (rc == SQLITE_OK) rc = sqlite3_exec(db, "INSERT INTO pkgreg_meta(k, v) VALUES('created_by', 'c-storage-v1.x (QA fixture)');", NULL, NULL, NULL);
    if (rc == SQLITE_OK) { char q[64]; snprintf(q, sizeof q, "PRAGMA user_version=%d;", schema); rc = sqlite3_exec(db, q, NULL, NULL, NULL); }
    sqlite3_close(db);
    free(s1);
    free(s2);
    return rc;
}
static int sum_results(const char *root, int n, int *ok, int *conflict, int *ro, int *other, int *refused) {
    int i, got = 0;
    *ok = *conflict = *ro = *other = *refused = 0;
    for (i = 0; i < n; i++) {
        char p[900], *t;
        int a, b, c, d, r, ro1, ot;
        snprintf(p, sizeof p, "%s/res-w%d.txt", root, i);
        t = fx_read(p, NULL);
        if (t && sscanf(t, "%d %d %d %d %d %d %d", &a, &b, &c, &d, &r, &ro1, &ot) == 7) { *ok += a; *conflict += b; *refused += r; *ro += ro1; *other += ot; got++; }
        free(t);
    }
    return got;
}
/* observer loop until the children exit: peek every loop, diagnose every 4th */
static void observe_until_done(const char *root, qa_child *c, int n, int *rc, int observe, int *peeks, int *diags) {
    char db[900];
    double end = now_ms() + 120000;
    int i, k = 0;
    snprintf(db, sizeof db, "%s/packages.db", root);
    for (;;) {
        int done = 1;
        if (observe && bbf_exists(db)) {
            unsigned char pg[4096];
            size_t m = 0;
            bbf_sqlite_peek_info pi;
            bbf_error e;
            memset(&pi, 0, sizeof pi);
            (void)bbf_sqlite_peek(db, pg, sizeof pg, &m, &pi, &e);
            (*peeks)++;
            if ((k++ % 4) == 0) {
                char *j = bbf_pkg_diagnose_json(root, NULL, &e);
                bbf_free(j);
                (*diags)++;
            }
        } else
            bbf_sleep_ms(2);
        for (i = 0; i < n; i++) {
#if defined(_WIN32)
            if (c[i].ok && WaitForSingleObject((HANDLE)c[i].h, 0) != WAIT_OBJECT_0) done = 0;
#else
            if (c[i].ok) {
                int st = 0;
                pid_t r = waitpid((pid_t)c[i].pid, &st, WNOHANG);
                if (r == 0) done = 0;
                else { c[i].ok = 0; rc[i] = r == (pid_t)c[i].pid && WIFEXITED(st) ? WEXITSTATUS(st) : -100; }
            }
#endif
        }
        if (done || now_ms() > end) break;
    }
    for (i = 0; i < n; i++)
        if (c[i].ok) rc[i] = qa_wait(&c[i], 60000);
}

/* ------------------------------------------------------------------ E-1 */
static int e1_phase(const char *name, int precreate, int observe, int rep) {
    char root[800];
    qa_child c[4];
    int i, rc[4] = {0, 0, 0, 0}, peeks = 0, diags = 0, ok, conflict, ro, other, refused, got, clean = 0, good;
    facts f;
    int64_t base;
    snprintf(root, sizeof root, "%s/e1-%s-%d", g_base, name, rep);
    if (precreate) mk_registry(root, 1);
    else {
        char p[900];
        bbf_rmtree(root);
        bbf_mkdirs(root);
        snprintf(p, sizeof p, "%s/registry.json", root);
        wr(p, LEGACY);
    }
    base = precreate ? 2 : 1;   /* precreate: import (rev 1) + one commit (rev 2); empty root: import (rev 1) */
    for (i = 0; i < 4; i++) {
        char tag[48];
        snprintf(tag, sizeof tag, "%s/w%d", name, i);
        c[i] = qa_spawn("--e-storm", root, "40", tag);
        QA_CHECK(c[i].ok);
    }
    observe_until_done(root, c, 4, rc, observe, &peeks, &diags);
    for (i = 0; i < 4; i++) if (rc[i] == 0) clean++;
    got = sum_results(root, 4, &ok, &conflict, &ro, &other, &refused);
    get_facts(root, &f);
    good = clean == 4 && got == 4 && refused == 0 && ro == 0 && other == 0 && f.rev == base + ok && f.uv == 3 && f.legacy_events == 1 &&
           f.legacy_checked == 1 && f.backups == 0 && f.extra == 0 && locks_free(root);
    printf("E-1 phase=%s rep=%d locks_free=%d legacy_checked=%d children_clean=%d/4 commits_ok=%d conflict=%d refused=%d readonly=%d other=%d final_rev=%lld expected=%lld "
           "schema=%d legacy_import_events=%lld backups=%lld extra_files=%lld peeks=%d diagnoses=%d %s\n",
           name, rep, locks_free(root), f.legacy_checked, clean, ok, conflict, refused, ro, other, (long long)f.rev, (long long)(base + ok), f.uv, f.legacy_events, f.backups,
           f.extra, peeks, diags, good ? "OK" : "BAD");
    fflush(stdout);
    QA_CHECK(good);
    bbf_rmtree(root);
    return good;
}
static void t_e1(void) {
    int r, g[4] = {0, 0, 0, 0};
    for (r = 0; r < g_reps; r++) {
        g[0] += e1_phase("create", 0, 0, r);
        g[1] += e1_phase("create_observe", 0, 1, r);
        g[2] += e1_phase("steady_observe", 1, 1, r);
        g[3] += e1_phase("steady", 1, 0, r);
    }
    printf("E-1 summary create=%d/%d create_observe=%d/%d steady_observe=%d/%d steady=%d/%d\n", g[0], g_reps, g[1], g_reps, g[2], g_reps, g[3], g_reps);
    printf("qa_e_storm=checked reps=%d\n", g_reps);
}

/* ------------------------------------------------------------------ E-2 */
static int e2_case(int schema, int rep) {
    char root[800];
    qa_child c[4];
    int i, rc[4] = {0, 0, 0, 0}, peeks = 0, diags = 0, clean = 0, good;
    facts f;
    snprintf(root, sizeof root, "%s/e2-s%d-%d", g_base, schema, rep);
    QA_CHECK(mk_old(root, schema) == SQLITE_OK);
    for (i = 0; i < 4; i++) {
        char tag[16];
        snprintf(tag, sizeof tag, "w%d", i);
        c[i] = qa_spawn("--e-open", root, "20000", tag);
        QA_CHECK(c[i].ok);
    }
    observe_until_done(root, c, 4, rc, 1, &peeks, &diags);
    for (i = 0; i < 4; i++) if (rc[i] == 0) clean++;
    get_facts(root, &f);
    good = clean == 4 && f.uv == 3 && f.backups == 1 && f.steps == 3 && f.steps_distinct == 3 && f.legacy_events == 1 && f.legacy_checked == 1 &&
           f.rev == 1 && f.extra == 0 && locks_free(root);
    printf("E-2 schema=%d rep=%d opens_ok=%d/4 schema_after=%d pre_migration_backups=%lld steps=%lld/%lld legacy_import_events=%lld doc_rev=%lld "
           "extra_files=%lld peeks=%d diagnoses=%d %s\n", schema, rep, clean, f.uv, f.backups, f.steps, f.steps_distinct, f.legacy_events,
           (long long)f.rev, f.extra, peeks, diags, good ? "OK" : "BAD");
    fflush(stdout);
    QA_CHECK(good);
    bbf_rmtree(root);
    return good;
}
static void t_e2(void) {
    int r, g1 = 0, g2 = 0;
    for (r = 0; r < g_reps; r++) { g1 += e2_case(1, r); g2 += e2_case(2, r); }
    printf("E-2 summary schema1=%d/%d schema2=%d/%d\n", g1, g_reps, g2, g_reps);
    printf("qa_e_migrate=checked reps=%d\n", g_reps);
}

/* ------------------------------------------------------------------ E-3 */
static void t_e3(void) {
    char steady[800], empty[800], ready[900], lk[900];
    qa_child h;
    bbf_error e;
    bbf_pkgreg *r;
    double t0, d_steady, d_create;
    char *b, *a;
    int code;
    snprintf(steady, sizeof steady, "%s/e3-steady", g_base);
    snprintf(empty, sizeof empty, "%s/e3-empty", g_base);
    mk_registry(steady, 0);
    bbf_rmtree(empty);
    bbf_mkdirs(empty);
    snprintf(lk, sizeof lk, "%s/packages.lock", empty);
    wr(lk, "");   /* the lock file the product creates on its first open; nothing else */
    /* (a) holder of the init lock on the steady registry: a steady open is not delayed */
    snprintf(ready, sizeof ready, "%s/../e3-ready-1", steady);
    bbf_rmtree(ready);
    h = qa_spawn("--e-hold", steady, "3000", ready);
    QA_CHECK(h.ok);
    t0 = now_ms();
    while (!bbf_exists(ready) && now_ms() - t0 < 10000) bbf_sleep_ms(5);
    QA_CHECK(bbf_exists(ready));
    t0 = now_ms();
    r = bbf_pkgreg_open(steady, NULL, &e);
    d_steady = now_ms() - t0;
    QA_CHECK(r != NULL);
    if (r) bbf_pkgreg_close(r);
    QA_CHECK(qa_wait(&h, 20000) == 0);
    printf("E-3 steady open while another process holds the init lock: %s in %.1f ms\n", r ? "OK" : "REFUSED", d_steady);
    QA_CHECK(d_steady < 1000);
    /* (b) a creating open while the init lock is held for 18 s: waits, BUSY after the bound, nothing changed */
    snprintf(ready, sizeof ready, "%s/../e3-ready-2", empty);
    bbf_rmtree(ready);
    h = qa_spawn("--e-hold", empty, "18000", ready);
    QA_CHECK(h.ok);
    t0 = now_ms();
    while (!bbf_exists(ready) && now_ms() - t0 < 10000) bbf_sleep_ms(5);
    b = qa_snapshot(empty);
    t0 = now_ms();
    memset(&e, 0, sizeof e);
    r = bbf_pkgreg_open(empty, NULL, &e);
    d_create = now_ms() - t0;
    code = r ? 0 : e.code;
    if (r) bbf_pkgreg_close(r);
    a = qa_snapshot(empty);
    printf("E-3 creating open while the init lock is held: %s code=%d elapsed_ms=%.0f unchanged=%d msg=%s\n", r ? "OPENED" : "refused", code,
           d_create, !strcmp(a, b), r ? "" : e.message);
    QA_CHECK(r == NULL && code == BBF_E_BUSY);
    QA_CHECK(d_create >= 14000 && d_create <= 17500);   /* documented bound 15 s */
    QA_CHECK(!strcmp(a, b));
    free(a); free(b);
    QA_CHECK(qa_wait(&h, 30000) == 0);
    /* (c) after the holder exits the same open succeeds, and releases both lock bytes */
    r = bbf_pkgreg_open(empty, NULL, &e);
    QA_CHECK(r != NULL);
    if (r) bbf_pkgreg_close(r);
    QA_CHECK(locks_free(empty));
    QA_CHECK(locks_free(steady));
    printf("E-3 after release: open %s, packages.lock bytes 0/1 free=%d\n", r ? "OK" : "REFUSED", locks_free(empty));
    /* (d) persistent refusal while the init lock is held by another process: recorded (fail closed either way) */
    {
        char p[900];
        snprintf(p, sizeof p, "%s/packages.db-journal", steady);
        fx_write(p, "\xd9\xd5\x05\xf9\x20\xa1\x63\xd7 synthetic hot journal", 30);
        snprintf(ready, sizeof ready, "%s/../e3-ready-3", steady);
        bbf_rmtree(ready);
        h = qa_spawn("--e-hold", steady, "4000", ready);
        t0 = now_ms();
        while (!bbf_exists(ready) && now_ms() - t0 < 10000) bbf_sleep_ms(5);
        t0 = now_ms();
        memset(&e, 0, sizeof e);
        r = bbf_pkgreg_open(steady, NULL, &e);
        printf("E-3 hot journal while the init lock is held for 4 s: %s code=%d elapsed_ms=%.0f msg=%s\n", r ? "OPENED" : "refused", r ? 0 : e.code,
               now_ms() - t0, r ? "" : e.message);
        QA_CHECK(r == NULL && e.code == BBF_E_STATE);   /* judged once the lock is free: still STATE, never opened */
        if (r) bbf_pkgreg_close(r);
        qa_wait(&h, 20000);
    }
    printf("qa_e_initlock=checked\n");
}

/* ------------------------------------------------------------------ E-4 */
static void t_e4(void) {
    char root[800], db[900];
    bbf_error e;
    bbf_pkgreg *r;
    double t0;
    int rc;
    /* (a) read-only attribute on packages.db */
    snprintf(root, sizeof root, "%s/e4-ro", g_base);
    mk_registry(root, 0);
    snprintf(db, sizeof db, "%s/packages.db", root);
#if defined(_WIN32)
    {
        wchar_t w[1024];
        MultiByteToWideChar(CP_UTF8, 0, db, -1, w, 1024);
        SetFileAttributesW(w, FILE_ATTRIBUTE_READONLY);
#else
    {
        chmod(db, 0444);
#endif
        t0 = now_ms();
        memset(&e, 0, sizeof e);
        r = bbf_pkgreg_open(root, NULL, &e);
        if (r) {
            int64_t rev = 0, nr = 0;
            char *d = bbf_pkgreg_get(r, &rev, &e);
            bbf_pkgreg_commit_req q = req(rev, "{\"ro\":1}");
            bbf_free(d);
            rc = bbf_pkgreg_commit(r, &q, &nr, &e);
            bbf_pkgreg_close(r);
        } else rc = e.code;
        printf("E-4a read-only attribute: %s code=%d elapsed_ms=%.1f msg=%s\n", r ? "opened, commit" : "open refused", rc, now_ms() - t0, rc ? e.message : "");
#if defined(_WIN32)
        QA_CHECK(rc != BBF_OK && rc != BBF_E_BUSY);   /* a genuine read-only state is an error, never BUSY, never success */
        QA_CHECK(now_ms() - t0 < 3000);              /* and not retried for long */
        SetFileAttributesW(w, FILE_ATTRIBUTE_NORMAL);
#else
        printf("E-4a POSIX: recorded only (the sandbox may run as root)\n");
        chmod(db, 0644);
#endif
    }
#if defined(_WIN32)
    /* (b) external share-read-only handle (the QA-D-2 mechanism, made deliberately): the peer's commit must fail */
    {
        wchar_t w[1024];
        HANDLE h;
        int fails = 0, busy = 0, oks = 0, i;
        MultiByteToWideChar(CP_UTF8, 0, db, -1, w, 1024);
        for (i = 0; i < g_reps; i++) {
            qa_child c;
            int x;
            h = CreateFileW(w, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
            QA_CHECK(h != INVALID_HANDLE_VALUE);
            c = qa_spawn("--e-commit", root, "x", "held");
            x = qa_wait(&c, 30000);
            CloseHandle(h);
            if (x == 0) oks++; else if (x == 20 + (-BBF_E_BUSY) % 50) busy++; else fails++;
            c = qa_spawn("--e-commit", root, "x", "released");
            QA_CHECK(qa_wait(&c, 30000) == 0);   /* the next commit after the release succeeds */
        }
        printf("E-4b external share-read-only handle on packages.db x%d: commit failed %d, BUSY %d, succeeded %d (genuine failure preserved)\n",
               g_reps, fails, busy, oks);
        QA_CHECK(fails == g_reps && busy == 0 && oks == 0);
    }
#endif
    QA_CHECK(locks_free(root));
    bbf_rmtree(root);
    printf("qa_e_genuine=checked\n");
}

/* ------------------------------------------------------------------ E-5 */
static int cmpd(const void *a, const void *b) { double x = *(const double *)a, y = *(const double *)b; return x < y ? -1 : x > y; }
static void m_bad_wal(const char *root) {
    char p[900], buf[4096];
    int i;
    for (i = 0; i < (int)sizeof buf; i++) buf[i] = (char)(i * 37 + 11);
    snprintf(p, sizeof p, "%s/packages.db-wal", root);
    fx_write(p, buf, sizeof buf);
}
static void m_truncated(const char *root) {
    char p[900];
    size_t n = 0;
    char *t;
    snprintf(p, sizeof p, "%s/packages.db", root);
    t = fx_read(p, &n);
    if (t && n > 8192) fx_write(p, t, n / 2 + 100);
    free(t);
}
static void m_hot_journal(const char *root) {
    char p[900];
    snprintf(p, sizeof p, "%s/packages.db-journal", root);
    fx_write(p, "\xd9\xd5\x05\xf9\x20\xa1\x63\xd7 synthetic hot journal", 30);
}
static void m_orphans(const char *root) {
    char p[900], q[900];
    snprintf(p, sizeof p, "%s/packages.db", root);
    snprintf(q, sizeof q, "%s/moved-away.db", root);
    bbf_rename(p, q);
    snprintf(p, sizeof p, "%s/packages.db-wal", root);
    fx_write(p, "orphan wal", 10);
}
static void m_marker(const char *root) {
    char p[900];
    snprintf(p, sizeof p, "%s/set-aside.pending.json", root);
    fx_write(p, "{\"dir\":\"x\"}", 11);
}
static void e5_case(const char *name, int expect, int reexamined, void (*mutate)(const char *)) {
    double t[64];
    int i, n = g_reps < 64 ? g_reps : 64, bad = 0;
    char root[800];
    snprintf(root, sizeof root, "%s/e5-%s", g_base, name);
    for (i = 0; i < n; i++) {
        char *b, *a;
        bbf_error e;
        bbf_pkgreg *r;
        double t0;
        mk_registry(root, 0);
        mutate(root);
        b = qa_snapshot(root);
        t0 = now_ms();
        memset(&e, 0, sizeof e);
        r = bbf_pkgreg_open(root, NULL, &e);
        t[i] = now_ms() - t0;
        if (r) bbf_pkgreg_close(r);
        a = qa_snapshot(root);
        if (r || e.code != expect || strcmp(a, b)) { bad++; printf("E-5 %s rep=%d open=%s code=%d unchanged=%d\n", name, i, r ? "OK" : "refused", r ? 0 : e.code, !strcmp(a, b)); }
        free(a); free(b);
        if (!locks_free(root)) bad++;
    }
    qsort(t, (size_t)n, sizeof t[0], cmpd);
    printf("E-5 %-18s %s x%d refused code=%d unchanged, elapsed_ms min=%.1f median=%.1f max=%.1f\n", name,
           reexamined ? "re-examined" : "immediate  ", n, expect, t[0], t[n / 2], t[n - 1]);
    QA_CHECK(bad == 0);
#if QA_HAVE_A04
    if (reexamined) QA_CHECK(t[0] >= 380 && t[n - 1] <= 650);   /* 0.4 s monotonic + at most one final examination */
    else QA_CHECK(t[n - 1] <= 50);
#endif
    bbf_rmtree(root);
}
static void t_e5(void) {
    e5_case("invalid_wal", BBF_E_FORMAT, 1, m_bad_wal);
    e5_case("truncated_main", BBF_E_FORMAT, 1, m_truncated);
    e5_case("hot_journal", BBF_E_STATE, 0, m_hot_journal);
    e5_case("orphan_companions", BBF_E_STATE, 0, m_orphans);
    e5_case("pending_marker", BBF_E_STATE, 0, m_marker);
    printf("qa_e_timing=checked\n");
}

/* ------------------------------------------------------------------ E-6 */
static void t_e6(void) {
    char root[800], db[900];
    char *b, *a;
    int i;
    snprintf(root, sizeof root, "%s/e6", g_base);
    mk_registry(root, 1);
    snprintf(db, sizeof db, "%s/packages.db", root);
    b = qa_snapshot(root);
    bbf_sleep_ms(50);
    for (i = 0; i < 50; i++) {
        bbf_error e;
        unsigned char pg[4096];
        size_t m = 0;
        bbf_sqlite_peek_info pi;
        char *j = bbf_pkg_diagnose_json(root, NULL, &e);
        QA_CHECK(j != NULL);
        bbf_free(j);
        memset(&pi, 0, sizeof pi);
        QA_CHECK(bbf_sqlite_peek(db, pg, sizeof pg, &m, &pi, &e) == BBF_OK);
    }
    a = qa_snapshot(root);
    printf("E-6 50 diagnoses + 50 peeks of a quiescent registry: file set unchanged=%d\n", !strcmp(a, b));
    QA_CHECK(!strcmp(a, b));
    free(a); free(b);
    bbf_rmtree(root);
    printf("qa_e_readonly_diag=checked\n");
}

int main(int argc, char **argv) {
    bbf_error pe;
    const char *rp = getenv("QA_REPS");
    qa_self = argv[0];
    bbf_platform_init(&pe);
    if (rp && atoi(rp) > 0) g_reps = atoi(rp);
    if (argc >= 5 && !strcmp(argv[1], "--e-storm")) return child_storm(argv[2], atoi(argv[3]), argv[4]);
    if (argc >= 5 && !strcmp(argv[1], "--e-open")) return child_open(argv[2], atoi(argv[3]), argv[4]);
    if (argc >= 5 && !strcmp(argv[1], "--e-hold")) return child_hold(argv[2], atoi(argv[3]), argv[4]);
    if (argc >= 5 && !strcmp(argv[1], "--e-commit")) return child_commit(argv[2], argv[4]);
    fx_root(g_base, sizeof g_base, "qa-e03-delta2");
    printf("E-INFO reps=%d a04=%d\n", g_reps, QA_HAVE_A04);
    t_e5();
    t_e6();
    t_e4();
    t_e1();
    t_e2();
#if QA_HAVE_A04
    t_e3();
#else
    printf("E-3 not applicable: the negative-control source has no registry init lock\n");
#endif
    bbf_rmtree(g_base);
    return qa_done("qa_e03_delta2");
}
